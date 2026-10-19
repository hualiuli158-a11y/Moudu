#include "connection.h"

Connection::Connection(EventLoop* loop, uint64_t conn_id, int sockfd) : _conn_id(conn_id), _loop(loop), _socket(sockfd),_channel(loop, sockfd)
{
    if (!loop || sockfd < 0) throw std::invalid_argument("invalid connection loop or fd");
    // Channel 把可读、可写、关闭等底层事件转给 Connection 处理。
    _channel.SetReadCallback([this] { HandlerRead(); });
    _channel.SetWriteCallback([this] { HandlerWrite(); });
    _channel.SetCloseCallback([this] { HandlerClose(); });
    _channel.SetErrorCallback([this] { HandlerError(); });
    _channel.SetEventCallback([this] { HandlerEvent(); });
}

Connection::~Connection() { LOG_INFO("release connection"); }

uint64_t Connection::Id() const { return _conn_id; }

void Connection::SetConnectedCallback(const ConnectedCallback& cb) { _connected_callback = cb; }

void Connection::SetMessageCallback(const MessageCallback& cb) { _message_callback = cb; }

void Connection::SetClosedCallback(const ClosedCallback& cb) { _closed_callback = cb; }

void Connection::SetEventCallback(const AnyEventCallback& cb) { _event_callback = cb; }

void Connection::SetAnyEventCallback(const AnyEventCallback& cb) { _event_callback = cb; }

void Connection::SetSrvClosedCallback(const ClosedCallback& cb) { _server_closed_callback = cb; }

void Connection::SetWriteCompleteCallback(const WriteCompleteCallback& cb) { _write_complete_callback = cb; }

void Connection::RunInLoop(EventLoop::Functor task)const{ _loop->RunInLoop(std::move(task)); }

void Connection::PauseRead()
{
    // 文件任务尚未处理完上传数据时暂停读事件，避免输入无限积压。
    auto self = shared_from_this();
    _loop->RunInLoop([self]
    {
        if (self->_statu != CONNECTED || self->_registration == RegistrationState::Unregistered || self->_read_control == ReadControl::Paused) return;
        self->_read_control = ReadControl::Paused;
        self->_channel.DisableRead();
    });
}

void Connection::ResumeRead()
{
    auto self = shared_from_this();
    _loop->RunInLoop([self]
    {
        if (self->_statu != CONNECTED || self->_registration == RegistrationState::Unregistered || self->_read_control == ReadControl::Allowed) return;
        self->_read_control = ReadControl::Allowed;
        self->_channel.EnableRead();
    });
}

void Connection::Established()
{
    auto self = shared_from_this();
    _loop->RunInLoop([self] { self->EstablishedInLoop(); }); //这里 _loop 就是刚才 NextLoop() 选中的那个
}

void Connection::Send(const char* data, size_t len)
{
    if (len == 0) return;
    if (!data) throw std::invalid_argument("send data must not be null");
    std::string copy(data, len);
    auto self = shared_from_this();
    _loop->RunInLoop([self, copy = std::move(copy)]
    {
        self->SendInLoop(copy);
    });
}

void Connection::Shutdown()
{
    auto self = shared_from_this();
    _loop->RunInLoop([self] { self->ShutdownInLoop(); });
}

void Connection::Release()
{
    auto self = shared_from_this();
    if (_release_requested.exchange(true)) return;
    _loop->QueueInLoop([self] { self->ReleaseInLoop(); });
}

void Connection::Upgrade(const std::any& context, const ConnectedCallback& connected,
             const MessageCallback& message, const ClosedCallback& closed,
             const AnyEventCallback& event)
{
    _loop->AssertInLoop();
    UpgradeInLoop(context, connected, message, closed, event);
}

void Connection::UpgradeInLoop(const std::any& context, const ConnectedCallback& connected, const MessageCallback& message,
    const ClosedCallback& closed, const AnyEventCallback& event)
{
    _context = context;
    _connected_callback = connected;
    _message_callback = message;
    _closed_callback = closed;
    _event_callback = event;
}

void Connection::HandlerRead()
{
    if (_statu != CONNECTED || _release_requested.load() || _read_control == ReadControl::Paused) return;

    char data[65536];
    bool peer_closed = false;
    bool failed = false;
    while (true)
    {
        const ssize_t n = _socket.NonBlockRecv(data, sizeof(data));
        if (n > 0)
        {
            _in_buffer.WriteAndPush(data, static_cast<size_t>(n));
            // 每次最多交付一个 64 KiB 的接收块，让协议回调先消费再继续读取。
            // 上传数据因此可以逐块处理，不必在内存中攒齐整个对象。
            if (_message_callback) _message_callback(shared_from_this(), &_in_buffer);
            if (_release_requested.load() || _statu != CONNECTED || _read_control == ReadControl::Paused) return;
            continue;
        }
        if (n == 0)
        {
            peer_closed = true;
            break;
        }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        failed = true;
        break;
    }

    if (_release_requested.load()) return;
    if (failed) Release();
    else if (peer_closed) ShutdownInLoop();
}

void Connection::HandlerWrite()
{
    // 非阻塞发送可能只写出一部分；剩余数据留在输出缓冲区等待下一次可写事件。
    if (_statu == DISCONNECTED || _release_requested.load()) return;
    if (_out_buffer.ReadAbleSize() == 0)
    {
        if (_channel.WriteAble()) _channel.DisableWrite();
        if (_statu == DISCONNECTING) Release();
        return;
    }

    const ssize_t n = _socket.NonBlockSend(_out_buffer.ReadPositon(), _out_buffer.ReadAbleSize());
    if (n < 0)
    {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) return;
        Release();
        return;
    }
    _out_buffer.MoveReadOffset(static_cast<size_t>(n));
    if (_out_buffer.ReadAbleSize() == 0)
    {
        _out_buffer.Clear();
        _channel.DisableWrite();
        if (_write_complete_callback && !_release_requested.load())
            _write_complete_callback(shared_from_this());
        if (_statu == DISCONNECTING && _out_buffer.ReadAbleSize() == 0) Release();
    }
}

void Connection::HandlerClose()
{
    if (_statu == DISCONNECTED || _release_requested.load()) return;
    if (_in_buffer.ReadAbleSize() > 0 && _message_callback) _message_callback(shared_from_this(), &_in_buffer);
    ShutdownInLoop();
}

void Connection::HandlerError() { Release(); }

void Connection::HandlerEvent()
{
    if (_statu != DISCONNECTED && !_release_requested.load() && _event_callback)
        _event_callback(shared_from_this());
}

void Connection::EstablishedInLoop()
{
    _loop->AssertInLoop();
    if (_statu != CONNECTING || _release_requested.load()) return;
    _statu = CONNECTED;
    _registration = RegistrationState::Registered;
    _channel.EnableRead();
    if (_out_buffer.ReadAbleSize() > 0) _channel.EnableWrite();
    if (_connected_callback) _connected_callback(shared_from_this());
}

void Connection::SendInLoop(const std::string& data)
{
    _loop->AssertInLoop();
    if (_statu == DISCONNECTED || _release_requested.load()) return;
    _out_buffer.WriteAndPush(data.data(), data.size());
    if (_registration == RegistrationState::Registered && !_channel.WriteAble()) _channel.EnableWrite();
}

void Connection::ShutdownInLoop()
{
    _loop->AssertInLoop();
    if (_statu == DISCONNECTED || _statu == DISCONNECTING ||
        _release_requested.load())
        return;
    if (_statu == CONNECTING)
    {
        Release();
        return;
    }
    _statu = DISCONNECTING;
    if (_registration == RegistrationState::Registered && _channel.ReadAble()) _channel.DisableRead();
    _read_control = ReadControl::Paused;
    if (_out_buffer.ReadAbleSize() == 0) Release();
    else if (_registration == RegistrationState::Registered && !_channel.WriteAble()) _channel.EnableWrite();
}

void Connection::ReleaseInLoop()
{
    _loop->AssertInLoop();
    if (_statu == DISCONNECTED) return;
    _statu = DISCONNECTED;
    if (_registration == RegistrationState::Registered)
    {
        _channel.Remove();
        _registration = RegistrationState::Unregistered;
    }
    _socket.Close();

    const auto self = shared_from_this();
    if (_closed_callback) _closed_callback(self);
    if (_server_closed_callback) _server_closed_callback(self);
}
