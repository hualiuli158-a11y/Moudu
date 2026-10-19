//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_EVENTLOOP_H
#define SOCKET_EVENTLOOP_H

#include <atomic>
#include<sys/epoll.h>
#include<mutex>
#include<iostream>
#include<functional>
#include"poller.h"
#include<thread>
#include <sys/eventfd.h>


class EventLoop
{
public:
    using Functor = std::function<void()>;

    EventLoop();

    ~EventLoop();

    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    void Quit();

    bool IsInLoop() const;

    void AssertInLoop() const;

    void RunInLoop(Functor task);

    void QueueInLoop(Functor task);

    void UpdateChannel(Channel* channel);

    void RemoveChannel(const Channel* channel);

    //eventloop poller channel 三者之间的关系
    void Start();

    void RunAllTask();

    static int CreateEventFd();

    void ReadEventfd() const;

    void WakeUpEventFd();

private:
    std::thread::id _thread_id;
    poller _poller;
    int _event_fd;
    Channel _event_channel;
    std::vector<Functor> _tasks;
    std::atomic<bool> _quit{false};
    std::mutex _mutex;
};

#endif //SOCKET_EVENTLOOP_H
