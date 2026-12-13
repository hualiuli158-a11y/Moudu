//
// Created by 徐念念 on 2026/10/16.
//

#include "net/socket.h"
#include "net/logger.h"

#include <cerrno>
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>

int main()
{
    Socket s;
    if (!s.CreateClient(8888,"127.0.0.1"))
    {
        LOG_ERROR("createclient failed");
        return -1;
    }

    char outbuffer[1024];
    char inbuffer[1024];
    while (true)
    {
        // STDIN_FILENO 是标准输入的文件描述符，值为 0
        const ssize_t n = read(STDIN_FILENO, outbuffer, sizeof(outbuffer));
        if (n == 0) break;
        if (n < 0)
        {
            if (errno == EINTR) continue;
            LOG_ERROR("read stdin failed");
            return -1;
        }

        // 只发送实际读到的数据；一次 send 不一定发送全部字节。
        size_t sent = 0;
        while (sent < static_cast<size_t>(n))
        {
            const ssize_t t = s.Send(outbuffer + sent, static_cast<size_t>(n) - sent, MSG_NOSIGNAL);
            if (t < 0 && errno == EINTR) continue;
            if (t <= 0)
            {
                LOG_ERROR("send failed");
                return -1;
            }
            sent += static_cast<size_t>(t);
        }

        // 回显客户端使用阻塞接收，读满本次发送的长度后再处理下一段输入。
        size_t received = 0;
        while (received < sent)
        {
            const ssize_t t = s.Recv(inbuffer, sent - received);
            if (t < 0 && errno == EINTR) continue;
            if (t <= 0)
            {
                LOG_ERROR("connection closed or recv failed before echo completed");
                return -1;
            }
            std::cout.write(inbuffer, static_cast<std::streamsize>(t));
            std::cout.flush();
            received += static_cast<size_t>(t);
        }
    }
}
