#include "eventloop.h"

EventLoop::EventLoop() : _thread_id(std::this_thread::get_id()), _event_fd(CreateEventFd()), _event_channel(this, _event_fd)
{
    try
    {
        _event_channel.SetReadCallback([this] { ReadEventfd(); });
        _event_channel.EnableRead();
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
