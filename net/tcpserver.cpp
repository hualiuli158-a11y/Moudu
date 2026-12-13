#include "tcpserver.h"

#include <memory>
#include <stdexcept>
#include <unistd.h>
#include <utility>

TcpServer::TcpServer(uint16_t port,const std::string&ip):_acceptor(&_base_loop,port,ip),_pool(&_base_loop)
{
    _acceptor.SetAcceptCallback([this](int fd){NewConnection(fd);});
}

void TcpServer::SetThreadCount(int count)
{
    CheckConfigurable();
    _pool.SetThreadCount(count);
}

void TcpServer::SetIdleTimeout(std::chrono::milliseconds timeout)
{
    CheckConfigurable();
    if (timeout.count() < 0) throw std::invalid_argument("idle timeout must not be negative");
    _idle_timeout = timeout;
}

void TcpServer::SetConnectedCallback(ConnectedCallback callback)
{
    CheckConfigurable();
    _connected_callback = std::move(callback);
}

void TcpServer::SetMessageCallback(MessageCallback callback)
{
    CheckConfigurable();
    _message_callback = std::move(callback);
}

void TcpServer::SetClosedCallback(ClosedCallback callback)
{
    CheckConfigurable();
    _closed_callback = std::move(callback);
}

void TcpServer::SetAnyEventCallback(AnyEventCallback callback)
{
    CheckConfigurable();
    _event_callback = std::move(callback);
}

void TcpServer::SetWriteCompleteCallback(WriteCompleteCallback callback)
{
    CheckConfigurable();
    _write_complete_callback = std::move(callback);
}

uint16_t TcpServer::Port()const{return _acceptor.Port();}

void TcpServer::Start()
{
    _base_loop.AssertInLoop();
    if (_started) throw std::logic_error("server already started");
    if (!_message_callback) throw std::logic_error("message callback is required");
    _started = true;
    _pool.Create(); // 根据配置创建子线程及其 EventLoop
    if (!_stopping) _acceptor.Listen(); // 将监听 Channel 注册进主 EventLoop，准确来说这里注册是Acceptor实例管理的Channel实例
    _base_loop.Start(); // 主线程开始事件循环
}

void TcpServer::Stop()
{
    _base_loop.RunInLoop([this] { StopInLoop(); });
}

void TcpServer::CheckConfigurable() const
{
    _base_loop.AssertInLoop();
    if (_started) throw std::logic_error("configure server before Start");
}

void TcpServer::NewConnection(int fd)
{
    _base_loop.AssertInLoop();
    if (_stopping)
    {
        close(fd);
        return;
    }

    const uint64_t id = ++_next_id;

    EventLoop* selectedLoop = _pool.NextLoop(); //_pool.NextLoop() 选择一个 EventLoop。
    auto connection = std::make_shared<Connection>(selectedLoop, id, fd, _idle_timeout); //把选中的 EventLoop 指针传给 Connection 的构造函数。
    //此时在Connection构造函数中，就为这个fd对应的Channel实例创建好了各种回调，下面的回调是对Connection本身而言的。
    // 把业务回调装到新连接上；收到数据时由 Connection 在所属线程触发。
    connection->SetConnectedCallback(_connected_callback);
    connection->SetMessageCallback(_message_callback);
    connection->SetClosedCallback(_closed_callback);
    connection->SetAnyEventCallback(_event_callback);
    connection->SetWriteCompleteCallback(_write_complete_callback);
    connection->SetSrvClosedCallback([this](const PtrConnection& closed)
    {
        RemoveConnection(closed->Id());
    });

    // 先保存所有权，再把新连接提交给对应的工作 loop。
    _connections.emplace(id, connection);
    connection->Established();
}

void TcpServer::RemoveConnection(uint64_t id)
{
    _base_loop.RunInLoop([this, id]
    {
        _connections.erase(id);
        if (_stopping && _connections.empty()) _base_loop.Quit();
    });
}

void TcpServer::StopInLoop()
{
    _base_loop.AssertInLoop();
    if (_stopping) return;
    _stopping = true;
    _acceptor.Stop();
    for (const auto& entry : _connections)
        entry.second->Release();
    if (_connections.empty()) _base_loop.Quit();
}
