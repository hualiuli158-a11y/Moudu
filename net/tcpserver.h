//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_TCPSERVER_H
#define SOCKET_TCPSERVER_H

#include <functional>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <unistd.h>

#include "acceptor.h"
#include "connection.h"
#include "loopthread.h"

//tcpserver
//构造函数
//公有成员函数 五个设置回调的函数，启动server，关闭server
//私有成员函数 检查是否在当前线程 管理连接

//当tcpserver创建的时候，构造函数创建一个acceptor实例，这样通过acceptor就可以将具有监听fd通过事件的当时进行注入到epoll实例中
//具体流程如下：构造函数设置Channel回调，start函数中（_acceptor.listen()）将Channel实例注入epoll实例中
//           然后主线程进行循环，此时如果事件活跃了就表示有新连接到来，然后回调到刚才设置的回调，处理新连接，也就是私有成员函数中的NewConnection

//优雅的退出？？
class TcpServer
{
public:
    using ConnectedCallback = Connection::ConnectedCallback;
    using MessageCallback = Connection::MessageCallback;
    using ClosedCallback = Connection::ClosedCallback;
    using AnyEventCallback = Connection::AnyEventCallback;
    using WriteCompleteCallback = Connection::WriteCompleteCallback;

    TcpServer(uint16_t port,const std::string&ip="0.0.0.0");

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    void SetThreadCount(int count);
    // 可选：连接在指定时长内没有实际收发数据时释放；0 表示禁用。
    void SetIdleTimeout(std::chrono::milliseconds timeout);

    void SetConnectedCallback(ConnectedCallback callback);

    void SetMessageCallback(MessageCallback callback);

    void SetClosedCallback(ClosedCallback callback);

    void SetAnyEventCallback(AnyEventCallback callback);

    void SetWriteCompleteCallback(WriteCompleteCallback callback);

    uint16_t Port()const;


    // Start 在创建服务器的线程中运行，并一直阻塞到 Stop 完成。
    void Start();

    // 可从其他线程调用；停止接入并释放现有连接。
    void Stop();

private:
    void CheckConfigurable() const;

    void NewConnection(int fd);

    void RemoveConnection(uint64_t id);

    void StopInLoop();

    EventLoop _base_loop;
    Acceptor _acceptor;
    LoopThreadPool _pool; //持有多个 LoopThread，也就是多个子 Reactor
    unordered_map<uint64_t,PtrConnection>_connections;
    uint64_t _next_id=0;
    bool _started=false;
    bool _stopping=false;
    std::chrono::milliseconds _idle_timeout{0};

    ConnectedCallback _connected_callback;
    MessageCallback _message_callback;
    ClosedCallback _closed_callback;
    AnyEventCallback _event_callback;
    WriteCompleteCallback _write_complete_callback;
};

#endif //SOCKET_TCPSERVER_H
