#include "timerwheel.h"
#include "channel.h"
#include "eventloop.h"

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <sys/timerfd.h>
#include <unistd.h>

TimeWheel::TimeWheel(EventLoop* loop, std::chrono::milliseconds tick, std::size_t slot_count)
    : _loop(loop), _tick(tick), _slots(slot_count)
{
    if (!_loop || _tick.count() <= 0 || slot_count < 2)
        throw std::invalid_argument("time wheel needs a loop, positive tick and at least two slots");

    const int fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "timerfd_create failed");
    try
    {
        _channel = std::make_unique<Channel>(_loop, fd);
        _channel->SetReadCallback([this] { HandleTick(); });
        _channel->EnableRead();
    }
    catch (...)
    {
        close(fd);
        throw;
    }
    _timer_fd = fd;
}

TimeWheel::~TimeWheel()
{
    if (_timer_fd >= 0) close(_timer_fd);
}

uint64_t TimeWheel::DeadlineTick(Clock::time_point deadline) const
{
    if (deadline <= _origin) return _current_tick + 1;
    const auto elapsed = deadline - _origin;
    const auto whole = elapsed / _tick;
    const auto extra = elapsed % _tick != Clock::duration::zero() ? 1 : 0;
    const auto absolute = static_cast<uint64_t>(whole + extra);
    return std::max(_current_tick + 1, absolute);
}

void TimeWheel::Place(const std::shared_ptr<Entry>& entry)
{
    const std::size_t index = entry->due_tick % _slots.size();
    auto& bucket = _slots[index];
    bucket.push_back(entry);
    entry->slot = index;
    entry->position = std::prev(bucket.end());
    entry->in_slot = true;
}

void TimeWheel::Add(uint64_t id, std::shared_ptr<std::atomic<bool>> cancelled,
                    Clock::time_point deadline, std::chrono::milliseconds interval, Callback callback)
{
    _loop->AssertInLoop();
    if (cancelled->load()) return;
    if (!_started)
    {
        itimerspec cadence{};
        cadence.it_value.tv_sec = _tick.count() / 1000;
        cadence.it_value.tv_nsec = (_tick.count() % 1000) * 1'000'000;
        cadence.it_interval = cadence.it_value;
        _origin = Clock::now();
        if (timerfd_settime(_timer_fd, 0, &cadence, nullptr) < 0)
            throw std::system_error(errno, std::generic_category(), "timerfd_settime failed");
        _started = true;
    }
    auto entry = std::make_shared<Entry>();
    entry->id = id;
    entry->due_tick = DeadlineTick(deadline);
    entry->cancelled = std::move(cancelled);
    entry->interval = interval;
    entry->callback = std::move(callback);
    const auto result = _entries.emplace(id, entry);
    if (!result.second) throw std::logic_error("duplicate timer id");
    try { Place(entry); }
    catch (...) { _entries.erase(id); throw; }
}

void TimeWheel::Cancel(uint64_t id)
{
    _loop->AssertInLoop();
    const auto it = _entries.find(id);
    if (it == _entries.end()) return;
    const auto& entry = it->second;
    entry->cancelled->store(true);
    if (entry->in_slot) _slots[entry->slot].erase(entry->position);
    _entries.erase(it);
}

void TimeWheel::Clear()
{
    _loop->AssertInLoop();
    for (auto& item : _entries) item.second->cancelled->store(true);
    _entries.clear();
    for (auto& bucket : _slots) bucket.clear();
    if (_started)
    {
        itimerspec disarm{};
        timerfd_settime(_timer_fd, 0, &disarm, nullptr);
        _started = false;
    }
}

void TimeWheel::ProcessSlot(std::size_t index)
{
    Bucket ready;
    ready.splice(ready.end(), _slots[index]);
    for (const auto& entry : ready) entry->in_slot = false;
    while (!ready.empty())
    {
        auto entry = ready.front();
        ready.pop_front();
        if (entry->cancelled->load()) continue;
        if (entry->due_tick > _current_tick)
        {
            Place(entry);
            continue;
        }
        if (entry->interval.count() == 0) _entries.erase(entry->id);
        entry->callback();
        if (entry->interval.count() > 0 && !entry->cancelled->load())
        {
            entry->due_tick = DeadlineTick(Clock::now() + entry->interval);
            Place(entry);
        }
    }
}

void TimeWheel::HandleTick()
{
    _loop->AssertInLoop();
    uint64_t expirations = 0;
    ssize_t n;
    do { n = read(_timer_fd, &expirations, sizeof(expirations)); }
    while (n < 0 && errno == EINTR);
    if (n < 0 && errno == EAGAIN) return;
    if (n != sizeof(expirations))
        throw std::system_error(n < 0 ? errno : EIO, std::generic_category(), "timerfd read failed");

    if (expirations >= _slots.size())
    {
        _current_tick += expirations;
        for (std::size_t i = 0; i < _slots.size(); ++i) ProcessSlot(i);
        return;
    }
    while (expirations-- > 0)
    {
        ++_current_tick;
        ProcessSlot(_current_tick % _slots.size());
    }
}
