#include "net/buffer.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

#ifdef __linux__
#include "net/acceptor.h"
#include "net/channel.h"
#include "net/connection.h"
#include "net/eventloop.h"
#include "net/loopthread.h"
#include "net/socket.h"

#include <chrono>
#include <fcntl.h>
#include <future>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <vector>
#endif

namespace {
void Check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void BufferLines()
{
    Buffer buffer;
    std::string line = "unchanged";
    buffer.WriteStringAndPush("hello");
    Check(!buffer.TryReadLine(line), "incomplete line was consumed");
    Check(line == "unchanged" && buffer.ReadAbleSize() == 5, "incomplete line changed state");
    buffer.WriteStringAndPush("\nworld\r\n\n");
    Check(buffer.GETLine() == "hello", "LF line lost a character");
    Check(buffer.TryReadLine(line) && line == "hello", "LF line parse failed");
    Check(buffer.GETLineAndPop() == "world", "CRLF line parse failed");
    Check(buffer.TryReadLine(line) && line.empty(), "empty line was not reported");
    Check(buffer.ReadAbleSize() == 0, "line delimiter remained in buffer");
    buffer.WriteStringAndPush("\n");
    Check(buffer.GETLineAndPop().empty() && buffer.ReadAbleSize() == 0,
          "leading newline was not consumed");
}

#ifdef __linux__
void LoopThreadReady()
{
    for (int i = 0; i < 30; ++i)
    {
        LoopThread thread;
        EventLoop* loop = thread.GetLoop();
        Check(loop != nullptr, "worker loop was not ready");
        auto done = std::make_shared<std::promise<void>>();
        auto future = done->get_future();
        loop->QueueInLoop([done] { done->set_value(); });
        Check(future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
              "worker loop did not process queued work");
    }
}

void PollerRegistration()
{
    EventLoop loop;
    const int source = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    Check(source >= 0, "eventfd failed");
    const int target = dup(source);
    Check(target >= 0, "dup failed");
    close(target);
    Channel invalid(&loop, target);
    bool failed = false;
    try { invalid.EnableRead(); }
    catch (const std::system_error&) { failed = true; }
    Check(failed && invalid.Events() == 0, "failed ADD changed channel state");
    Check(dup2(source, target) == target, "dup2 failed");
    Channel valid(&loop, target);
    valid.EnableRead();
    Check(valid.ReadAble(), "same fd could not be registered after failed ADD");
    valid.Remove();
    close(target);
    close(source);
}

void ChannelDispatch()
{
    EventLoop loop;
    Channel channel(&loop, -1);
    std::string calls;
    channel.SetReadCallback([&] { calls += 'R'; });
    channel.SetErrorCallback([&] { calls += 'E'; });
    channel.SetREvents(EPOLLIN | EPOLLERR);
    channel.HandlerEvent();
    Check(calls == "RE", "readable data was skipped on EPOLLERR");

    Channel no_reader(&loop, -1);
    no_reader.SetCloseCallback([&] { calls += 'C'; });
    no_reader.SetREvents(EPOLLIN | EPOLLHUP);
    no_reader.HandlerEvent();
    Check(calls == "REC", "HUP was skipped without a read callback");
}

void DirectSend()
{
    EventLoop loop;
    int fds[2]{};
    Check(socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds) == 0,
          "socketpair failed");
    auto connection = std::make_shared<Connection>(&loop, 1, fds[0]);
    bool completed = false;
    connection->SetWriteCompleteCallback([&](const PtrConnection&) { completed = true; });
    connection->Established();
    connection->Send("ping", 4);
    char data[4]{};
    Check(recv(fds[1], data, sizeof(data), 0) == 4 && std::string(data, 4) == "ping",
          "small send was not written immediately");
    connection->Shutdown();
    loop.RunAllTask();
    Check(completed, "direct send did not report completion before shutdown");
    close(fds[1]);
}

void CallbackThread()
{
    LoopThread thread;
    int fds[2]{};
    Check(socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds) == 0,
          "socketpair failed");
    auto connection = std::make_shared<Connection>(thread.GetLoop(), 2, fds[0]);
    auto established = std::make_shared<std::promise<void>>();
    auto released = std::make_shared<std::promise<void>>();
    connection->SetConnectedCallback([established](const PtrConnection&) { established->set_value(); });
    connection->SetSrvClosedCallback([released](const PtrConnection&) { released->set_value(); });
    connection->Established();
    Check(established->get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "connection was not established");
    bool rejected = false;
    try { connection->SetMessageCallback([](const PtrConnection&, Buffer*) {}); }
    catch (const std::logic_error&) { rejected = true; }
    Check(rejected, "cross-thread callback mutation was accepted after establishment");
    auto changed = std::make_shared<std::promise<void>>();
    thread.GetLoop()->QueueInLoop([connection, changed]
    {
        connection->SetMessageCallback([](const PtrConnection&, Buffer*) {});
        changed->set_value();
    });
    Check(changed->get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "in-loop callback mutation failed");
    connection->Release();
    Check(released->get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "connection was not released");
    close(fds[1]);
}

void TimerWheelOneShot()
{
    // 8 * 10 ms = 80 ms；第二个定时器跨越一整圈。
    EventLoop loop(std::chrono::milliseconds(10), 8);
    const auto started = std::chrono::steady_clock::now();
    std::string order;
    loop.RunAfter(std::chrono::milliseconds(45), [&]
    {
        loop.AssertInLoop();
        order += 'A';
    });
    loop.RunAfter(std::chrono::milliseconds(105), [&]
    {
        loop.AssertInLoop();
        order += 'B';
        loop.Quit();
    });
    std::atomic<bool> finished{false};
    std::thread watchdog([&]
    {
        for (int i = 0; i < 50 && !finished.load(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (!finished.load()) loop.Quit();
    });
    loop.Start();
    finished.store(true);
    watchdog.join();
    Check(order == "AB", "one-shot timers fired out of order or missed a wheel rotation");
    Check(std::chrono::steady_clock::now() - started >= std::chrono::milliseconds(105),
          "timer fired before its deadline");
}

void TimerWheelCancel()
{
    LoopThread worker;
    EventLoop* loop = worker.GetLoop();
    std::atomic<int> fired{0};
    auto before_add = loop->RunAfter(std::chrono::milliseconds(100), [&] { ++fired; });
    loop->CancelTimer(before_add); // 可在 Add 任务实际执行前取消。

    auto after_add = loop->RunAfter(std::chrono::milliseconds(150), [&] { ++fired; });
    auto inserted = std::make_shared<std::promise<void>>();
    auto inserted_future = inserted->get_future();
    loop->QueueInLoop([inserted] { inserted->set_value(); });
    Check(inserted_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "timer insertion did not reach the worker loop");
    loop->CancelTimer(after_add);

    auto done = std::make_shared<std::promise<void>>();
    auto done_future = done->get_future();
    loop->RunAfter(std::chrono::milliseconds(250), [done] { done->set_value(); });
    Check(done_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "timer cancellation test did not finish");
    Check(fired.load() == 0, "cancelled timer fired");
}

void TimerWheelRepeat()
{
    LoopThread worker;
    EventLoop* loop = worker.GetLoop();
    auto handle = std::make_shared<TimerHandle>();
    std::atomic<int> count{0};
    auto third = std::make_shared<std::promise<void>>();
    auto third_future = third->get_future();
    loop->RunInLoop([&, handle, third]
    {
        *handle = loop->RunEvery(std::chrono::milliseconds(40), [&, handle, third]
        {
            loop->AssertInLoop();
            if (++count == 3)
            {
                loop->CancelTimer(*handle);
                third->set_value();
            }
        });
    });
    Check(third_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "periodic timer did not fire three times");
    auto settled = std::make_shared<std::promise<void>>();
    auto settled_future = settled->get_future();
    loop->RunAfter(std::chrono::milliseconds(200), [settled] { settled->set_value(); });
    Check(settled_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "periodic cancellation check did not finish");
    Check(count.load() == 3, "periodic timer fired after self-cancellation");
}

void TimerConnectionIdle()
{
    LoopThread worker;
    int fds[2]{};
    Check(socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds) == 0,
          "socketpair failed");
    auto connection = std::make_shared<Connection>(worker.GetLoop(), 3, fds[0],
                                                    std::chrono::milliseconds(220));
    auto connected = std::make_shared<std::promise<void>>();
    auto message = std::make_shared<std::promise<void>>();
    auto closed = std::make_shared<std::promise<std::chrono::steady_clock::time_point>>();
    auto connected_future = connected->get_future();
    auto message_future = message->get_future();
    auto closed_future = closed->get_future();
    connection->SetConnectedCallback([connected](const PtrConnection&) { connected->set_value(); });
    connection->SetMessageCallback([message](const PtrConnection&, Buffer* buffer)
    {
        buffer->MoveReadOffset(buffer->ReadAbleSize());
        message->set_value();
    });
    connection->SetClosedCallback([closed](const PtrConnection&)
    {
        closed->set_value(std::chrono::steady_clock::now());
    });
    connection->Established();
    Check(connected_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "idle test connection did not establish");
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    Check(send(fds[1], "x", 1, MSG_NOSIGNAL) == 1, "idle test send failed");
    Check(message_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "idle test message did not arrive");
    const auto activity_observed = std::chrono::steady_clock::now();
    Check(closed_future.wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "idle connection was not released");
    Check(closed_future.get() - activity_observed >= std::chrono::milliseconds(190),
          "connection closed before its refreshed idle deadline");
    close(fds[1]);
}

void AcceptFdExhaustion()
{
    EventLoop loop;
    Acceptor acceptor(&loop, 0, "127.0.0.1");
    const uint16_t port = acceptor.Port();
    Socket first;
    Socket second;
    Check(first.Create() && second.Create(), "client sockets failed");
    bool accepted = false;
    acceptor.SetAcceptCallback([&](int fd)
    {
        close(fd);
        accepted = true;
        acceptor.Stop();
        loop.Quit();
    });
    acceptor.Listen();

    rlimit limit{};
    Check(getrlimit(RLIMIT_NOFILE, &limit) == 0, "getrlimit failed");
    limit.rlim_cur = std::min<rlim_t>(limit.rlim_cur, 128);
    Check(setrlimit(RLIMIT_NOFILE, &limit) == 0, "setrlimit failed");
    std::vector<int> fillers;
    for (;;)
    {
        const int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (fd < 0)
        {
            Check(errno == EMFILE, "unexpected filler open error");
            break;
        }
        fillers.push_back(fd);
    }
    Check(first.Connect("127.0.0.1", port), "first connect failed");
    std::thread recovery([&]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(350));
        for (int i = 0; i < 4 && !fillers.empty(); ++i)
        {
            close(fillers.back());
            fillers.pop_back();
        }
        second.Connect("127.0.0.1", port);
        std::this_thread::sleep_for(std::chrono::seconds(2));
        loop.Quit();
    });
    loop.Start();
    recovery.join();
    for (int fd : fillers) close(fd);
    Check(accepted, "acceptor did not recover after fd pressure eased");
}
#endif
} // namespace

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2, "expected one test scenario");
        const std::string scenario = argv[1];
        if (scenario == "buffer_lines") BufferLines();
#ifdef __linux__
        else if (scenario == "loop_thread_ready") LoopThreadReady();
        else if (scenario == "poller_registration") PollerRegistration();
        else if (scenario == "channel_dispatch") ChannelDispatch();
        else if (scenario == "direct_send") DirectSend();
        else if (scenario == "callback_thread") CallbackThread();
        else if (scenario == "timer_one_shot") TimerWheelOneShot();
        else if (scenario == "timer_cancel") TimerWheelCancel();
        else if (scenario == "timer_repeat") TimerWheelRepeat();
        else if (scenario == "timer_connection_idle") TimerConnectionIdle();
        else if (scenario == "accept_fd_exhaustion") AcceptFdExhaustion();
#endif
        else throw std::runtime_error("unknown test scenario");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
