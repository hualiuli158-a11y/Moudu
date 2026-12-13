#include "acceptor.h"
#include "channel.h"
#include "eventloop.h"
#include "logger.h"

#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <system_error>
#include <unistd.h>

Acceptor::Acceptor(EventLoop* loop, uint16_t port, const std::string& ip) : _loop(loop)
{
    if (!_loop)throw std::invalid_argument("acceptor loop must be not null");
    if (!_socket.CreateServer(port, ip, true))throw std::runtime_error("create listening socket failed");

    _channel = std::make_unique<Channel>(_loop, _socket.Fd());
    _channel->SetReadCallback([this] { HandleRead(); });
    const int retry_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (retry_fd < 0) throw std::system_error(errno, std::generic_category(), "timerfd_create failed");
    try
    {
        _retry_channel = std::make_unique<Channel>(_loop, retry_fd);
        _retry_channel->SetReadCallback([this] { HandleRetry(); });
    }
    catch (...)
    {
        close(retry_fd);
        throw;
    }
    _retry_fd = retry_fd;
    _idle_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (_idle_fd < 0) LOG_WARN("could not reserve idle fd for accept recovery");
}

Acceptor::~Acceptor()
{
    if (_state != State::Stopped)Stop();
}

void Acceptor::SetAcceptCallback(AcceptCallback callback)
{
    _loop->AssertInLoop();
    if (_state == State::Listening)throw std::logic_error("set callback before listen");
    _accept_callback = std::move(callback);
}

void Acceptor::Listen()
{
    _loop->AssertInLoop();
    if (_state == State::Stopped)throw std::logic_error("accept has stopped");
    if (_state == State::Listening)return;
    //如果已经处于listening状态了，就返回（作用：防止重复调用开启。listening状态的意思是指 当前Channel实例是否已经挂载到了epoll实例上，true表示已经挂载）
    if (!_accept_callback)throw std::logic_error("accept callback is null");
    _channel->EnableRead();
    _state = State::Listening;
}

void Acceptor::Stop()
{
    _loop->AssertInLoop();
    if (_state == State::Stopped) return;
    if (_state == State::Listening)
    {
        _channel->Remove();
    }
    if (_retry_active)
    {
        _retry_channel->Remove();
        _retry_active = false;
    }
    _socket.Close();
    if (_idle_fd >= 0) { close(_idle_fd); _idle_fd = -1; }
    if (_retry_fd >= 0) { close(_retry_fd); _retry_fd = -1; }
    _state = State::Stopped;
}

uint16_t Acceptor::Port() const
{
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    if (getsockname(_socket.Fd(), reinterpret_cast<sockaddr*>(&address), &length) < 0)
        throw std::runtime_error("getsockname failed");
    return ntohs(address.sin_port);
}

void Acceptor::HandleRead()
{
    _loop->AssertInLoop();
    while (true)
    {
        const int fd = _socket.Accept(); // 获取到可以进行数据传输的fd
        if (fd < 0)
        {
            const int error = errno;
            if (error == EINTR || error == ECONNABORTED) continue;
            if (error == EMFILE || error == ENFILE)
            {
                if (_idle_fd >= 0)
                {
                    close(_idle_fd);
                    _idle_fd = -1;
                    const int rejected = _socket.Accept();
                    if (rejected >= 0) close(rejected);
                    _idle_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
                }
                PauseAccepting();
            }
            return;
        }

        // 新连接交给子 Reactor 前设为非阻塞，并避免继承到其他进程。
        const int status = fcntl(fd, F_GETFL, 0);
        const int descriptor = fcntl(fd, F_GETFD, 0);
        if (status < 0 || descriptor < 0 || fcntl(fd, F_SETFL, status | O_NONBLOCK) < 0 || fcntl(
            fd, F_SETFD, descriptor | FD_CLOEXEC) < 0)
        {
            LOG_ERROR("configure accepted socket failed");
            close(fd);
            continue;
        }

        _accept_callback(fd);
    }
}

void Acceptor::PauseAccepting()
{
    _loop->AssertInLoop();
    if (_accept_paused || _state != State::Listening) return;
    _channel->Remove();
    _accept_paused = true;
    itimerspec delay{};
    delay.it_value.tv_nsec = 200'000'000; // 每 200 ms 重试一次，不阻塞 EventLoop。
    if (timerfd_settime(_retry_fd, 0, &delay, nullptr) < 0)
    {
        LOG_ERROR("arm accept retry failed");
        Stop();
        return;
    }
    try
    {
        _retry_channel->EnableRead();
        _retry_active = true;
    }
    catch (const std::exception& error)
    {
        LOG_ERROR("register accept retry failed: " << error.what());
        Stop();
    }
}

void Acceptor::HandleRetry()
{
    _loop->AssertInLoop();
    uint64_t expirations = 0;
    ssize_t n;
    do { n = read(_retry_fd, &expirations, sizeof(expirations)); }
    while (n < 0 && errno == EINTR);
    if (n != sizeof(expirations))
    {
        LOG_ERROR("read accept retry timer failed");
        Stop();
        return;
    }
    _retry_channel->Remove();
    _retry_active = false;
    if (_state != State::Listening || !_accept_paused) return;
    if (_idle_fd < 0) _idle_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    _accept_paused = false;
    try { _channel->EnableRead(); }
    catch (const std::exception& error)
    {
        LOG_ERROR("resume accept failed: " << error.what());
        Stop();
    }
}
