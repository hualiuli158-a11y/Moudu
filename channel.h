//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_CHANNEL_H
#define SOCKET_CHANNEL_H

#include<iostream>
#include<sys/epoll.h>
#include<sys/socket.h>
#include<functional>


using EventCallback = std::function<void()>;

class poller;
class EventLoop;

class Channel
{
public:
    Channel(EventLoop* loop, const int fd);

    int Fd() const;
    uint32_t Events() const;
    void SetREvents(const uint32_t events);

    void SetReadCallback(const EventCallback& callback);
    void SetWriteCallback(const EventCallback& callback);
    void SetErrorCallback(const EventCallback& callback);
    void SetCloseCallback(const EventCallback& callback);
    void SetEventCallback(const EventCallback& callback);

    bool ReadAble() const;
    bool WriteAble() const;

    void EnableRead();

    void EnableWrite();

    void DisableRead();

    void DisableWrite();

    void Remove();

    void Update();


    void HandlerEvent() const;

private:
    int _fd;
    EventLoop* _loop;
    uint32_t _events;
    uint32_t _revents;

    EventCallback _read_callback;
    EventCallback _write_callback;
    EventCallback _error_callback;
    EventCallback _close_callback;
    EventCallback _event_callback;
};

#endif //SOCKET_CHANNEL_H
