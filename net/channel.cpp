#include "channel.h"
#include "eventloop.h"

#include <sys/epoll.h>

Channel::Channel(EventLoop* loop, const int fd) : _fd(fd), _loop(loop), _events(0), _revents(0)
{
}

int Channel::Fd() const { return _fd; }

uint32_t Channel::Events() const { return _events; }

void Channel::SetREvents(const uint32_t events) { _revents = events; }

void Channel::SetReadCallback(const EventCallback& callback) { _read_callback = callback; }

void Channel::SetWriteCallback(const EventCallback& callback) { _write_callback = callback; }

void Channel::SetErrorCallback(const EventCallback& callback) { _error_callback = callback; }

void Channel::SetCloseCallback(const EventCallback& callback) { _close_callback = callback; }

void Channel::SetEventCallback(const EventCallback& callback) { _event_callback = callback; }

bool Channel::ReadAble() const { return (_events & EPOLLIN); }

bool Channel::WriteAble() const { return (_events & EPOLLOUT); }

void Channel::EnableRead()
{
    const uint32_t old_events = _events;
    _events |= EPOLLIN;
    try { Update(); }
    catch (...) { _events = old_events; throw; }
}

void Channel::EnableWrite()
{
    const uint32_t old_events = _events;
    _events |= EPOLLOUT;
    try { Update(); }
    catch (...) { _events = old_events; throw; }
}

void Channel::DisableRead()
{
    const uint32_t old_events = _events;
    _events &= ~EPOLLIN;
    try { Update(); }
    catch (...) { _events = old_events; throw; }
}

void Channel::DisableWrite()
{
    const uint32_t old_events = _events;
    _events &= ~EPOLLOUT;
    try { Update(); }
    catch (...) { _events = old_events; throw; }
}

void Channel::HandlerEvent() const
{
    // 挂断和可读可能同时发生，先读完剩余数据并确认 EOF。
    const bool readable = (_revents & (EPOLLIN | EPOLLPRI | EPOLLRDHUP)) != 0;
    if (readable && _read_callback)
    {
        _read_callback();
    }
    if (_revents & EPOLLERR)
    {
        if (_error_callback) _error_callback();
        return;
    }
    if ((_revents & EPOLLHUP) && (!readable || !_read_callback))
    {
        if (_close_callback) _close_callback();
    }

    if ((_revents & EPOLLOUT) && _write_callback) _write_callback();
    if (_event_callback) _event_callback();
}

// Define these after EventLoop is complete to avoid circular header dependencies.
void Channel::Remove()
{
    _loop->RemoveChannel(this);
}

void Channel::Update()
{
    _loop->UpdateChannel(this);
}
