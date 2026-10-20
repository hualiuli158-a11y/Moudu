#ifndef MOUDU_TIMERWHEEL_H
#define MOUDU_TIMERWHEEL_H

#include "channel.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <unordered_map>
#include <vector>

class EventLoop;

// 句柄可跨线程复制；取消后同一份句柄不再用于重新启动定时器。
class TimerHandle
{
public:
    TimerHandle() = default;
    explicit operator bool() const noexcept { return _cancelled != nullptr; }

private:
    friend class EventLoop;
    TimerHandle(const EventLoop* owner, uint64_t id, std::shared_ptr<std::atomic<bool>> cancelled): _owner(owner), _id(id), _cancelled(std::move(cancelled)) {}

    const EventLoop* _owner = nullptr;
    uint64_t _id = 0;
    std::shared_ptr<std::atomic<bool>> _cancelled;
};

// 只在所属 EventLoop 线程访问。长于一圈的定时器按绝对 tick 保留在槽中。
class TimeWheel
{
public:
    using Clock = std::chrono::steady_clock;
    using Callback = std::function<void()>;

    TimeWheel(EventLoop* loop, std::chrono::milliseconds tick, std::size_t slot_count);
    ~TimeWheel();
    TimeWheel(const TimeWheel&) = delete;
    TimeWheel& operator=(const TimeWheel&) = delete;

    void Add(uint64_t id, std::shared_ptr<std::atomic<bool>> cancelled,
             Clock::time_point deadline, std::chrono::milliseconds interval, Callback callback);
    void Cancel(uint64_t id);
    void Clear();

private:
    struct Entry;
    using Bucket = std::list<std::shared_ptr<Entry>>;
    struct Entry
    {
        uint64_t id;
        uint64_t due_tick;
        std::shared_ptr<std::atomic<bool>> cancelled;
        std::chrono::milliseconds interval;
        Callback callback;
        std::size_t slot = 0;
        Bucket::iterator position;
        bool in_slot = false;
    };

    uint64_t DeadlineTick(Clock::time_point deadline) const;
    void Place(const std::shared_ptr<Entry>& entry);
    void HandleTick();
    void ProcessSlot(std::size_t index);

    EventLoop* _loop;
    std::chrono::milliseconds _tick;
    Clock::time_point _origin;
    int _timer_fd = -1;
    std::unique_ptr<Channel> _channel;
    std::vector<Bucket> _slots;
    std::unordered_map<uint64_t, std::shared_ptr<Entry>> _entries;
    uint64_t _current_tick = 0;
    bool _started = false;
};

#endif // MOUDU_TIMERWHEEL_H
