#include "channel.h"
#include "eventloop.h"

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
    _events |= EPOLLIN;
    Update();
}

void Channel::EnableWrite()
{
    _events |= EPOLLOUT;
    Update();
}

void Channel::DisableRead()
{
    _events &= ~EPOLLIN;
    Update();
}

void Channel::DisableWrite()
{
    _events &= ~EPOLLOUT;
    Update();
}

void Channel::HandlerEvent() const
{
    if (_revents & EPOLLERR)
    {
        if (_error_callback) _error_callback();
        return;
    }

    // 挂断和可读可能同时发生，先读完剩余数据并确认 EOF。
    if (_revents & (EPOLLIN | EPOLLPRI | EPOLLRDHUP))
    {
        if (_read_callback) _read_callback();
    }

    else if (_revents & EPOLLHUP)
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
