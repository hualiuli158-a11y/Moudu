//
// Created by 徐念念 on 2026/10/17.
//

#ifndef SOCKET_CONNECTION_H
#define SOCKET_CONNECTION_H

#include <any>
#include <cerrno>
#include <atomic>
#include <cstddef>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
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

    Connection(EventLoop* loop, uint64_t conn_id, int sockfd,
               std::chrono::milliseconds idle_timeout = std::chrono::milliseconds::zero());

    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    uint64_t Id() const;
    std::size_t PendingOutputBytes() const; // 仅在所属 EventLoop 线程读取。
    // 仅在所属 EventLoop 线程访问连接私有的协议上下文。
    void SetContext(std::any context);
    std::any& Context();

    // 在 Established 之前设置回调；之后只能在所属 EventLoop 线程中修改。(业务回调)
    void SetConnectedCallback(const ConnectedCallback& cb);
    void SetMessageCallback(const MessageCallback& cb);
    void SetClosedCallback(const ClosedCallback& cb);
    void SetEventCallback(const AnyEventCallback& cb);
    void SetAnyEventCallback(const AnyEventCallback& cb);
    void SetSrvClosedCallback(const ClosedCallback& cb);
    void SetWriteCompleteCallback(const WriteCompleteCallback& cb);

    void PauseRead(); //EventLoop::RunInLoop

    void ResumeRead(); //EventLoop::RunInLoop

    void Established(); //EventLoop::RunInLoop

    // 请求发送：在所属线程执行 SendInLoop。
    // 同线程立即执行，跨线程排队；空闲时先尝试直接发送，剩余数据进入输出缓冲区。
    void Send(const char* data, size_t len);

    // 请求结束连接：在所属线程执行 ShutdownInLoop。
    // 对已启用连接停止读取，待输出缓冲区排空后请求释放。
    void Shutdown();

    // 请求最终清理：首次请求总是排队执行 ReleaseInLoop。
    // 避开当前事件处理调用栈，不等待输出缓冲区排空。
    void Release();

    // 协议升级必须在所属线程立即生效，避免下一事件仍使用旧回调。
    void Upgrade(const std::any& context, const ConnectedCallback& connected,
                 const MessageCallback& message, const ClosedCallback& closed,
                 const AnyEventCallback& event);

private:
    template<class Callback>
    void ConfigureCallback(Callback& target, const Callback& callback)
    {
        std::lock_guard<std::mutex> lock(_callback_mutex);
        if (_establishment_submitted && !_loop->IsInLoop())
            throw std::logic_error("modify an established connection in its EventLoop thread");
        target = callback;
    }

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

    void EstablishedInLoop(); //established

    void SendInLoop(const std::string& data); //send

    void ShutdownInLoop(); //shutdown

    void ReleaseInLoop(); //release
    void TouchActivity();
    void ArmIdleCheck(std::chrono::milliseconds delay);
    void HandleIdleCheck();

    uint64_t _conn_id;
    EventLoop* _loop; // Connection 记住所属 EventLoop
    ConnStatu _statu = CONNECTING;
    Socket _socket;
    Channel _channel; // Channel 也记住同一个 EventLoop
    RegistrationState _registration = RegistrationState::Unregistered;
    ReadControl _read_control = ReadControl::Allowed;
    std::atomic<bool> _release_requested{false};
    std::chrono::milliseconds _idle_timeout;
    std::chrono::steady_clock::time_point _last_activity;
    TimerHandle _idle_timer;
    std::mutex _callback_mutex;
    bool _establishment_submitted = false;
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
