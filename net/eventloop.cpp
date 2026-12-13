#include "eventloop.h"
#include "logger.h"

#include <cerrno>
#include <cstdlib>
#include <stdexcept>
#include <sys/eventfd.h>
#include <unistd.h>

EventLoop::EventLoop(std::chrono::milliseconds timer_tick, std::size_t timer_slots)
    : _thread_id(std::this_thread::get_id()), _event_fd(CreateEventFd()), _event_channel(this, _event_fd)
{
    try
    {
        _event_channel.SetReadCallback([this] { ReadEventfd(); });
        _event_channel.EnableRead();
        _time_wheel = std::make_unique<TimeWheel>(this, timer_tick, timer_slots);
    }
    catch (...)
    {
        close(_event_fd);
        throw;
    }
}

EventLoop::~EventLoop() { close(_event_fd); }

void EventLoop::Quit()
{
    _quit.store(true);
    WakeUpEventFd();
}

bool EventLoop::IsInLoop() const
{
    return _thread_id == std::this_thread::get_id();
}

void EventLoop::AssertInLoop() const
{
    if (!IsInLoop())throw std::logic_error("AssertInLoop");
}

void EventLoop::RunInLoop(Functor task)
{
    if (IsInLoop())
    {
        task();
    }
    else
    {
        QueueInLoop(std::move(task));
    }
}

void EventLoop::QueueInLoop(Functor task)
{
    {
        std::unique_lock lock(_mutex);
        _tasks.push_back(std::move(task));
    }
    WakeUpEventFd();
}

TimerHandle EventLoop::RunAfter(std::chrono::milliseconds delay, Functor task)
{
    if (delay.count() < 0) throw std::invalid_argument("timer delay must not be negative");
    return ScheduleTimer(delay, std::chrono::milliseconds::zero(), std::move(task));
}

TimerHandle EventLoop::RunEvery(std::chrono::milliseconds interval, Functor task)
{
    if (interval.count() <= 0) throw std::invalid_argument("timer interval must be positive");
    return ScheduleTimer(interval, interval, std::move(task));
}

TimerHandle EventLoop::ScheduleTimer(std::chrono::milliseconds delay,
                                     std::chrono::milliseconds interval, Functor task)
{
    if (!task) throw std::invalid_argument("timer callback must not be empty");
    const auto now = TimeWheel::Clock::now();
    if (delay > std::chrono::duration_cast<std::chrono::milliseconds>(TimeWheel::Clock::time_point::max() - now))
        throw std::out_of_range("timer delay is too large");
    TimerHandle handle(this, _next_timer_id.fetch_add(1), std::make_shared<std::atomic<bool>>(false));
    const auto deadline = now + delay;
    RunInLoop([this, handle, deadline, interval, task = std::move(task)]() mutable
    {
        _time_wheel->Add(handle._id, handle._cancelled, deadline, interval, std::move(task));
    });
    return handle;
}

void EventLoop::CancelTimer(const TimerHandle& handle)
{
    if (!handle) return;
    if (handle._owner != this) throw std::invalid_argument("timer belongs to another EventLoop");
    handle._cancelled->store(true);
    RunInLoop([this, id = handle._id] { _time_wheel->Cancel(id); });
}

void EventLoop::UpdateChannel(Channel* channel)
{
    AssertInLoop();
    _poller.UpdateEvent(channel);
}

void EventLoop::RemoveChannel(const Channel* channel)
{
    AssertInLoop();
    _poller.RemoveEvent(channel);
}

void EventLoop::Start()
{
    AssertInLoop();
    while (!_quit.load())
    {
        std::vector<Channel*> actives;
        _poller.Poll(&actives);
        for (const auto& channel : actives)
        {
            channel->HandlerEvent();
        }
        this->RunAllTask();
    }
    _time_wheel->Clear();
}

void EventLoop::RunAllTask()
{
    AssertInLoop();
    std::vector<Functor> functor;
    {
        std::unique_lock lock(_mutex);
        _tasks.swap(functor);
    }
    for (const auto& f : functor)
    {
        f();
    }
}

int EventLoop::CreateEventFd()
{
    int efd = eventfd(0,EFD_CLOEXEC | EFD_NONBLOCK);
    if (efd < 0)
    {
        LOG_ERROR("create eventfd failed");
        abort();
    }
    return efd;
}

void EventLoop::ReadEventfd() const
{
    uint64_t res = 0;
    const ssize_t ret = read(_event_fd, &res, sizeof(res));
    if (ret < 0)
    {
        if (errno == EAGAIN || errno == EINTR)
        {
            return;
        }
        LOG_ERROR("read eventfd failed");
        abort();
    }
}

void EventLoop::WakeUpEventFd()
{
    const uint64_t val = 1;
    ssize_t ret;
    do
    {
        ret = write(_event_fd, &val, sizeof(val));
    }
    while (ret < 0 && errno == EINTR);
    if (ret < 0)
    {
        if (errno == EAGAIN)
        {
            return;
        }
        LOG_ERROR("write eventfd failed");
        abort();
    }
}
