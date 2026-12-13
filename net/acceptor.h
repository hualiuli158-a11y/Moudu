//
// Created by 徐念念 on 2026/10/17.
//

#ifndef MOUDU_ACCEPTOR_H
#define MOUDU_ACCEPTOR_H

#include "socket.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

class Channel;
class EventLoop;

class Acceptor
{
public:
    using AcceptCallback = std::function<void(int)>;

    Acceptor(EventLoop* loop, uint16_t port, const std::string& ip = "0.0.0.0");

    ~Acceptor();

    Acceptor(const Acceptor&) = delete;
    Acceptor& operator=(const Acceptor&) = delete;

    Acceptor(Acceptor&&) = delete;
    Acceptor& operator=(Acceptor&&) = delete;

    void SetAcceptCallback(AcceptCallback callback);

    //当上层调用本函数的时候，调用链如下
    //Listen()->_channel->EnableRead()->channel内部先设置需要监听的事件，然后将channel加入到epoll实例中
    //也就是说Channel::Update()这个函数允许我们通过Channel类实例本身加入epoll实例中
    void Listen();

    void Stop();

    uint16_t Port() const;

private:
    void HandleRead();
    void PauseAccepting();
    void HandleRetry();

    EventLoop* _loop;
    Socket _socket;
    std::unique_ptr<Channel> _channel;
    std::unique_ptr<Channel> _retry_channel;
    int _retry_fd = -1;
    int _idle_fd = -1;
    bool _accept_paused = false;
    bool _retry_active = false;
    AcceptCallback _accept_callback;

    enum class State
    {
        Ready, // 已准备好，尚未开启事件监听
        Listening, // 已开启事件监听
        Stopped // 已停止，socket 已关闭
    };

    State _state = State::Ready;
    //  为什么需要两个变量？ 因为 _listening == false 有两种不同含义：
    // - 还没启动：可以调用 Listen()。
    // - 已经停止：socket 已关闭，这份实现不允许再次调用 Listen()。
    // _stopped 就是用来区分这两种情况的。
    // 当然也可以通过两个bool变量解决
};

#endif // MOUDU_ACCEPTOR_H
