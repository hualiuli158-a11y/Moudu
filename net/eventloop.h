//
// Created by 徐念念 on 2026/10/17.
//

#ifndef MOUDU_EVENTLOOP_H
#define MOUDU_EVENTLOOP_H

#include "channel.h"
#include "poller.h"
#include "timerwheel.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>


class EventLoop
{
public:
    using Functor = std::function<void()>;

    explicit EventLoop(std::chrono::milliseconds timer_tick = std::chrono::milliseconds(100),
                       std::size_t timer_slots = 256);

    ~EventLoop();

    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    void Quit();

    bool IsInLoop() const;

    void AssertInLoop() const;

    void RunInLoop(Functor task);

    void QueueInLoop(Functor task);

    // 线程安全：回调在本 EventLoop 线程执行，延时向上取整到下一刻度。
    TimerHandle RunAfter(std::chrono::milliseconds delay, Functor task);
    TimerHandle RunEvery(std::chrono::milliseconds interval, Functor task);
    void CancelTimer(const TimerHandle& handle);

    void UpdateChannel(Channel* channel);

    void RemoveChannel(const Channel* channel);

    //eventloop poller channel 三者之间的关系
    void Start();

    void RunAllTask();

    static int CreateEventFd();

    void ReadEventfd() const;

    void WakeUpEventFd();

private:
    TimerHandle ScheduleTimer(std::chrono::milliseconds delay,
                              std::chrono::milliseconds interval, Functor task);

    std::thread::id _thread_id;
    poller _poller;
    int _event_fd;
    Channel _event_channel;
    std::unique_ptr<TimeWheel> _time_wheel;
    std::atomic<uint64_t> _next_timer_id{1};
    std::vector<Functor> _tasks;
    std::atomic<bool> _quit{false};
    std::mutex _mutex;
};

#endif // MOUDU_EVENTLOOP_H
