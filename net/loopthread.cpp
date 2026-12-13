#include "loopthread.h"
#include "eventloop.h"

#include <future>
#include <stdexcept>

//LoopThread
LoopThread::LoopThread()
{
    std::promise<void> ready;
    auto started = ready.get_future();
    _thread = std::thread([this,ready=std::move(ready)]()mutable
    {
        try
        {
            _loop = std::make_unique<EventLoop>();
        }
        catch (...)
        {
            ready.set_exception(std::current_exception());
            return;
        }
        ready.set_value();
        _loop->Start();
    });
    try
    {
        started.get();
    }
    catch (...)
    {
        if (_thread.joinable()) _thread.join();
        throw;
    }
}

LoopThread::~LoopThread()
{
    _loop->Quit();
    if (_thread.joinable())
    {
        _thread.join();
    }
}

EventLoop* LoopThread::GetLoop() const noexcept { return _loop.get(); }

//LoopThreadPoll
LoopThreadPool::LoopThreadPool(EventLoop* baseloop) : _baseloop(baseloop)
{
    if (!_baseloop) throw std::invalid_argument("base loop must not be null");
}

LoopThreadPool::~LoopThreadPool()
{
    for (const auto& thread : _threads) thread->GetLoop()->Quit();
    // 销毁 unique_ptr 时会先等待各工作线程退出，再释放对应的事件循环。
}

void LoopThreadPool::SetThreadCount(int count)
{
    if (_created) throw std::logic_error("cannot resize a running loop pool");
    if (count < 0) throw std::invalid_argument("thread count must not be negative");
    _thread_count = static_cast<std::size_t>(count);
}

void LoopThreadPool::Create()
{
    if (_created) return;
    // 局部对象持有工作线程；后续启动失败时也能自动清理。
    std::vector<std::unique_ptr<LoopThread>> threads;
    threads.reserve(_thread_count);
    for (std::size_t i = 0; i < _thread_count; ++i)
    {
        threads.push_back(std::make_unique<LoopThread>());
    }
    _threads = std::move(threads);
    _created = true;
}

EventLoop* LoopThreadPool::NextLoop()
{
    if (!_created) throw std::logic_error("call Create before NextLoop");
    if (_threads.empty())
    {
        return _baseloop; // 没有子线程：返回主 EventLoop
    }
    auto* loop = _threads[_next_idx]->GetLoop();
    _next_idx = (_next_idx + 1) % _threads.size();
    return loop;  // 有子线程：轮询选择一个子 EventLoop
}
