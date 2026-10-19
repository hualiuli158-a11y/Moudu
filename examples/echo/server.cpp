//
// Created by 徐念念 on 2026/10/16.
//

#include "net/tcpserver.h"

void func(const PtrConnection& conn,Buffer* buffer)
{
    // TCP 每次回调收到的长度不固定；回显当前全部有效数据。
    const auto length = buffer->ReadAbleSize();
    conn->Send(buffer->ReadPositon(), length);
    buffer->Clear();
}

int main()
{
    TcpServer t(8888);
    t.SetMessageCallback(func);
    t.Start();
}
