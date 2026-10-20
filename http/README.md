# HTTP 层

`reactor::http` 只依赖 `reactor::net`，不将 HTTP 状态放进网络库。
每条 TCP 连接在 `Connection::Context()` 中保存一个 `RequestParser`，由连接所属的
EventLoop 线程增量解析请求；完成一条后立即重置解析器，继续处理缓冲区内的下一条。

## 使用

```cpp
#include "http/http_server.h"

moudu::http::HttpServer server(8080);
server.SetThreadCount(2);
server.Get("/health", [](const auto&, auto& response) {
    response.SetBody("ok\n");
});
server.Start();
```

`Start()` 在构造服务器的线程中运行并阻塞；`Stop()` 可由其他线程调用。
路由、文档根目录与解析限制都应在 `Start()` 前配置。`SetDocumentRoot()` 启用
GET/HEAD 静态文件服务；查找文件时使用 `openat` 和 `O_NOFOLLOW`，拒绝 `..`
和符号链接，限制读取大小。动态路由优先于静态文件。

## 协议边界

- 支持 HTTP/1.0、HTTP/1.1、固定长度请求体与单层 chunked 请求体。
- HTTP/1.1 默认保持连接，HTTP/1.0 仅在请求显式使用 `Connection: keep-alive` 时保持。
- 要求 HTTP/1.1 请求提供 Host；拒绝重复 Host、重复 Content-Length、
  同时包含 Content-Length 与 Transfer-Encoding 的请求。
- 逐行与总头部、头部数量、请求体、响应体和待发送缓冲区都有可配置上限。
- `Expect: 100-continue` 当前返回 417；不支持其他传输编码、TLS、WebSocket。
- 静态文件和请求体目前在限制范围内整体放入内存；大文件流式传输尚未实现。
- 业务处理函数在连接所属 EventLoop 线程执行，应避免阻塞操作。

`Limits` 默认值：请求行 8 KiB、单行头部 8 KiB、总头部 32 KiB、100 个字段、
请求体 1 MiB、单条响应 1 MiB、待发送输出 2 MiB。可通过
`HttpServer::SetLimits()` 在启动前调整。
