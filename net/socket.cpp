#include "socket.h"
#include "logger.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

Socket::Socket() : _sockfd(-1)
{
}

Socket::Socket(int fd) : _sockfd(fd)
{
}

Socket::~Socket() { Close(); }

int Socket::Fd() const { return _sockfd; }

bool Socket::Create()
{
    _sockfd = socket(AF_INET,SOCK_STREAM, 0);
    if (_sockfd < 0)
    {
        const int error = errno;
        LOG_ERROR("socket failed: " << std::strerror(error)<< " (errno=" << error << ")");
        return false;
    }
    LOG_INFO("Socket created, fd=" << _sockfd);
    return true;
}

bool Socket::Bind(const std::string& ip, const uint16_t& port) const
{
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1)
    {
        LOG_ERROR("invalid bind IPv4 address");
        return false;
    }
    socklen_t addrlen = sizeof(addr);
    int ret = bind(_sockfd, reinterpret_cast<sockaddr*>(&addr), addrlen);
    if (ret < 0)
    {
        LOG_ERROR("socket bind failed");
        return false;
    }
    return true;
}

bool Socket::Listen(int backlog) const
{
    int ret = listen(_sockfd, backlog);
    if (ret < 0)
    {
        LOG_ERROR("socket listen failed");
        return false;
    }
    return true;
}

bool Socket::Connect(const std::string& ip, const uint16_t& port) const
{
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1)
    {
        LOG_ERROR("invalid peer IPv4 address");
        return false;
    }
    socklen_t addrlen = sizeof(addr);
    int ret = connect(_sockfd, reinterpret_cast<struct sockaddr*>(&addr), addrlen);
    if (ret < 0)
    {
        LOG_ERROR("socket connect failed");
        return false;
    }
    return true;
}

int Socket::Accept() const
{
    int newfd;
    do
    {
        newfd = accept(_sockfd, nullptr, nullptr);
    }
    while (newfd < 0 && errno == EINTR);
    if (newfd < 0)
    {
        const int saved_errno = errno;
        if (saved_errno != EAGAIN && saved_errno != EWOULDBLOCK)
            LOG_ERROR("accept failed");
        errno = saved_errno;
        return -1;
    }
    return newfd;
}

ssize_t Socket::Recv(void* buf, const size_t len, const int flag) const
{
    ssize_t ret = recv(_sockfd, buf, len, flag);
    if (ret < 0)
    {
        const int saved_errno = errno;
        //EAGAIN 表示当前socket缓冲区中没有数据了，在非阻塞中出现
        //EINTR 表示当前socket的阻塞等待，被信号打断
        if (saved_errno != EAGAIN && saved_errno != EWOULDBLOCK && saved_errno != EINTR)
        {
            LOG_ERROR("socket recv failed");
        }
        errno = saved_errno;
        return -1;
    }
    return ret;
}

ssize_t Socket::Send(const void* buf, const size_t len, int flag) const
{
    ssize_t ret = send(_sockfd, buf, len, flag);
    if (ret < 0)
    {
        const int saved_errno = errno;
        if (saved_errno != EAGAIN && saved_errno != EWOULDBLOCK && saved_errno != EINTR)
            LOG_ERROR("socket send failed");
        errno = saved_errno;
        return -1;
    }
    return ret;
}

ssize_t Socket::NonBlockSend(const void* buf, const size_t len) const
{
    return Send(buf, len,MSG_DONTWAIT | MSG_NOSIGNAL); //MSG_DONTWAIT表示当前读取为非阻塞
}

void Socket::Close()
{
    if (_sockfd >= 0)
    {
        close(_sockfd);
        _sockfd = -1;
    }
}

ssize_t Socket::NonBlockRecv(void* buf, const size_t len) const
{
    return Recv(buf, len,MSG_DONTWAIT); //MSG_DONTWAIT表示当前读取为非阻塞
}

bool Socket::CreateServer(const uint16_t port, const std::string& ip, bool non_blocking)
{
    if (Create() == false) return false;
    if (!ReuseAddress()) return false;
    if (non_blocking && !NonBlock()) return false;
    if (Bind(ip, port) == false) return false;
    if (Listen() == false) return false;
    return true;
}

bool Socket::CreateClient(const uint16_t port, const std::string& ip)
{
    //1. 创建套接字，2.指向连接服务器
    if (Create() == false) return false;
    if (Connect(ip, port) == false) return false;
    return true;
}

bool Socket::ReuseAddress() const
{
    int val = 1;
    if (setsockopt(_sockfd,SOL_SOCKET,SO_REUSEADDR, &val, sizeof(val)) < 0)
    {
        LOG_ERROR("set SO_REUSEADDR failed");
        return false;
    }
    return true;
}

bool Socket::NonBlock() const
{
    const int flag = fcntl(_sockfd,F_GETFL, 0);
    if (flag < 0 || fcntl(_sockfd,F_SETFL, flag | O_NONBLOCK) < 0)
    {
        LOG_ERROR("set nonblocking failed");
        return false;
    }
    return true;
}
