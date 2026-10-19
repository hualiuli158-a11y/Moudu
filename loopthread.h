//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_LOOPTHREAD_H
#define SOCKET_LOOPTHREAD_H

#include <cstddef>
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>
#include "eventloop.h"

// 每个工作线程创建并运行自己的 EventLoop，析构时唤醒并等待线程退出。
class LoopThread
{
public:
    LoopThread();

    ~LoopThread();

    LoopThread(const LoopThread&) = delete;
    LoopThread& operator=(const LoopThread&) = delete;
    LoopThread(LoopThread&&) = delete;
    LoopThread& operator=(LoopThread&&) = delete;

    EventLoop* GetLoop() const noexcept;
private:
    std::unique_ptr<EventLoop> _loop;
    std::thread _thread;
};

class LoopThreadPool
{
public:
    explicit LoopThreadPool(EventLoop* baseloop);

    ~LoopThreadPool();

    LoopThreadPool(const LoopThreadPool&) = delete;
    LoopThreadPool& operator=(const LoopThreadPool&) = delete;
    LoopThreadPool(LoopThreadPool&&) = delete;
    LoopThreadPool& operator=(LoopThreadPool&&) = delete;

    // 在所属线程中配置、创建并选择事件循环。
    void SetThreadCount(int count);

    void Create();

    EventLoop* NextLoop();
private:
    std::size_t _thread_count = 0;
    std::size_t _next_idx = 0;
    EventLoop* _baseloop; // 借用的指针，其指向的事件循环必须比线程池存活更久。
    std::vector<std::unique_ptr<LoopThread>> _threads;
    bool _created = false;
};

#endif //SOCKET_LOOPTHREAD_H
