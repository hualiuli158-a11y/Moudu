#include "acceptor.h"

Acceptor::Acceptor(EventLoop* loop, uint16_t port, const std::string& ip) : _loop(loop)
{
    if (!_loop)throw std::invalid_argument("acceptor loop must be not null");
    if (!_socket.CreateServer(port, ip, true))throw std::runtime_error("create listening socket failed");

    _channel = std::make_unique<Channel>(_loop, _socket.Fd());
    _channel->SetReadCallback([this] { HandleRead(); });
}

Acceptor::~Acceptor()
{
    if (_state != State::Stopped)Stop();
}

void Acceptor::SetAcceptCallback(AcceptCallback callback)
{
    _loop->AssertInLoop();
    if (_state == State::Listening)throw std::logic_error("set callback before listen");
    _accept_callback = std::move(callback);
}

void Acceptor::Listen()
{
    _loop->AssertInLoop();
    if (_state == State::Stopped)throw std::logic_error("accept has stopped");
    if (_state == State::Listening)return;
    //如果已经处于listening状态了，就返回（作用：防止重复调用开启。listening状态的意思是指 当前Channel实例是否已经挂载到了epoll实例上，true表示已经挂载）
    if (!_accept_callback)throw std::logic_error("accept callback is null");
    _channel->EnableRead();
    _state = State::Listening;
}

void Acceptor::Stop()
{
    _loop->AssertInLoop();
    if (_state == State::Stopped) return;
    if (_state == State::Listening)
    {
        _channel->Remove();
    }
    _socket.Close();
    _state = State::Stopped;
}

uint16_t Acceptor::Port() const
{
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    if (getsockname(_socket.Fd(), reinterpret_cast<sockaddr*>(&address), &length) < 0)
        throw std::runtime_error("getsockname failed");
    return ntohs(address.sin_port);
}

void Acceptor::HandleRead()
{
    _loop->AssertInLoop();
    while (true)
    {
        const int fd = _socket.Accept(); // 获取到可以进行数据传输的fd
        if (fd < 0)
        {
            if (errno == EINTR || errno == ECONNABORTED) continue;
            return;
        }

        // 新连接交给子 Reactor 前设为非阻塞，并避免继承到其他进程。
        const int status = fcntl(fd, F_GETFL, 0);
        const int descriptor = fcntl(fd, F_GETFD, 0);
        if (status < 0 || descriptor < 0 || fcntl(fd, F_SETFL, status | O_NONBLOCK) < 0 || fcntl(
            fd, F_SETFD, descriptor | FD_CLOEXEC) < 0)
        {
            LOG_ERROR("configure accepted socket failed");
            close(fd);
            continue;
        }

        _accept_callback(fd);
    }
}
