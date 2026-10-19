//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_CONNECTION_H
#define SOCKET_CONNECTION_H

#include <any>
#include <cerrno>
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "buffer.h"
#include "channel.h"
#include "eventloop.h"
#include "socket.h"

enum ConnStatu
{
    DISCONNECTED,
    CONNECTING,
    CONNECTED,
    DISCONNECTING
};

class Connection;
using PtrConnection = std::shared_ptr<Connection>;

class Connection : public std::enable_shared_from_this<Connection>
{
public:
    using ConnectedCallback = std::function<void(const PtrConnection&)>;
    using MessageCallback = std::function<void(const PtrConnection&, Buffer*)>;
    using ClosedCallback = std::function<void(const PtrConnection&)>;
    using AnyEventCallback = std::function<void(const PtrConnection&)>;
    using WriteCompleteCallback = std::function<void(const PtrConnection&)>;

    Connection(EventLoop* loop, uint64_t conn_id, int sockfd);

    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    uint64_t Id() const;

    // 在 Established 之前设置回调；之后只能在所属 EventLoop 线程中修改。(业务回调)
    void SetConnectedCallback(const ConnectedCallback& cb);
    void SetMessageCallback(const MessageCallback& cb);
    void SetClosedCallback(const ClosedCallback& cb);
    void SetEventCallback(const AnyEventCallback& cb);
    void SetAnyEventCallback(const AnyEventCallback& cb);
    void SetSrvClosedCallback(const ClosedCallback& cb);
    void SetWriteCompleteCallback(const WriteCompleteCallback& cb);


    void RunInLoop(EventLoop::Functor task) const;

    void PauseRead();

    void ResumeRead();

    void Established();

    void Send(const char* data, size_t len);

    void Shutdown();

    // 延后释放，避免本轮 epoll 事件仍引用当前连接。
    void Release();

    // 协议升级必须在所属线程立即生效，避免下一事件仍使用旧回调。
    void Upgrade(const std::any& context, const ConnectedCallback& connected,
                 const MessageCallback& message, const ClosedCallback& closed,
                 const AnyEventCallback& event);

private:
    enum class RegistrationState
    {
        Unregistered,
        Registered
    };

    enum class ReadControl
    {
        Allowed,
        Paused
    };

    void UpgradeInLoop(const std::any& context, const ConnectedCallback& connected, const MessageCallback& message,
                       const ClosedCallback& closed, const AnyEventCallback& event);

    void HandlerRead();

    void HandlerWrite();

    void HandlerClose();

    void HandlerError();

    void HandlerEvent();

    void EstablishedInLoop();

    void SendInLoop(const std::string& data);

    void ShutdownInLoop();

    void ReleaseInLoop();

    uint64_t _conn_id;
    EventLoop* _loop; // Connection 记住所属 EventLoop
    ConnStatu _statu = CONNECTING;
    Socket _socket;
    Channel _channel; // Channel 也记住同一个 EventLoop
    RegistrationState _registration = RegistrationState::Unregistered;
    ReadControl _read_control = ReadControl::Allowed;
    std::atomic<bool> _release_requested{false};
    Buffer _in_buffer;
    Buffer _out_buffer;

    std::any _context;
    ConnectedCallback _connected_callback;
    MessageCallback _message_callback;
    ClosedCallback _closed_callback;
    AnyEventCallback _event_callback;
    ClosedCallback _server_closed_callback;
    WriteCompleteCallback _write_complete_callback;
};

#endif //SOCKET_CONNECTION_H
