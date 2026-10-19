//
// Created by 徐念念 on 2026/10/16.
//

#ifndef MOUDU_SOCKET_H
#define MOUDU_SOCKET_H

#include "logger.h"
#include <cerrno>
#include <cstring>
#include<sys/socket.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <fcntl.h>

constexpr int MAX_LISTEN = 1024;


class Socket
{
public:
    Socket();

    Socket(int fd);

    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    int Fd() const;

    bool Create();

    bool Bind(const std::string& ip, const uint16_t& port) const;

    bool Listen(int backlog = MAX_LISTEN) const;

    //向服务器发起连接
    bool Connect(const std::string& ip, const uint16_t& port) const;

    int Accept() const;

    ssize_t Recv(void* buf, const size_t len, const int flag = 0) const;

    ssize_t Send(const void* buf, const size_t len, int flag = 0) const;

    ssize_t NonBlockSend(const void* buf, const size_t len) const;

    void Close();

    ssize_t NonBlockRecv(void* buf, const size_t len) const;

    bool CreateServer(const uint16_t port, const std::string& ip = "0.0.0.0", bool non_blocking = false);

    bool CreateClient(const uint16_t port, const std::string& ip);

    bool ReuseAddress() const;

    bool NonBlock() const;

private:
    int _sockfd;
};

#endif //MOUDU_SOCKET_H
