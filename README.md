# Moudu：Reactor 网络库、HTTP 服务器与 RPC 学习项目

项目使用 C++17，运行环境为 Linux（依赖 epoll、eventfd）。Windows 下请使用
WSL 或 CLion 的 Linux 远程工具链。

当前已完成网络库分层、HTTP/1.1 服务器、RPC 消息协议与增量编解码，保留原有 Echo 示例。
RPC 尚未实现客户端请求管理、服务分发与超时，因此还不能完成远程调用。

## 目录与依赖

| 目录 | 职责 | 当前状态 |
| --- | --- | --- |
| `net/` | 连接、事件循环、时间轮、事件分发、缓冲区、Socket | 生成 `reactor_net` |
| `http/` | HTTP/1.1 增量解析、响应、路由、静态文件 | 生成 `reactor_http` |
| `rpc/` | RPC 编解码、请求管理、服务分发 | 静态库 `reactor_rpc`，目前实现 `RpcCodec` |
| `proto/` | RPC 协议与业务消息定义 | 已定义 `rpc_envelope.proto` |
| `examples/echo/` | 仅依赖网络库的回显服务与客户端 | 可构建，目标名仍为 `server`、`client` |
| `examples/http_demo/` | HTTP 路由与静态页面示例 | 生成 `http_server` |
| `examples/rpc_demo/` | RPC 示例 | `rpc_codec_demo` 演示内存中的半包与连续多帧解析 |
| `tests/` | 协议与网络层回归测试 | 9 组 RPC codec、11 组网络层、6 组 HTTP 测试 |

依赖方向为：HTTP/RPC 层 → 网络层。Echo 直接依赖网络层，HTTP 不依赖 Protobuf。
`Connection` 通过消息回调交付字节，通过 `Send()` 发送字节，不解析 RPC 方法名或请求编号。

## 构建与运行 Echo

完整构建需要 CMake、C++17 编译器、Protobuf 编译器及 C++ 开发库。
Ubuntu/Debian 可安装 `build-essential cmake protobuf-compiler libprotobuf-dev`。
本次验证使用 GCC 13.3、CMake 3.28.3、Protobuf 3.21.12。

在 Linux/WSL 终端执行：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
```

终端一启动服务器（端口 8888）：

```sh
./build/server
```

终端二验证回显：

```sh
printf 'hello reactor\n' | ./build/client
```

服务器当前使用主 EventLoop。完成演示后在服务器终端按 Ctrl+C 结束进程。
已有 CLion 项目需要重新加载 CMake；`server`、`client` 目标名称和构建目录下的
可执行文件位置保持不变。

## RPC 编解码示例与测试

```sh
./build/rpc_codec_demo
ctest --test-dir build --output-on-failure
```

示例先输入不完整长度头，再补齐请求 101 并追加请求 102，最终解析出两条消息。
它演示的是 codec，不会启动 RPC 服务或访问网络。

`RpcCodec::Encode()` 返回完整帧字节；`TryDecode()` 每次消费一帧，返回
`Message`、`NeedMore` 或 `InvalidFrame`。错误或半包不修改输出、不消费输入。
详见 [协议说明](proto/README.md) 和 [RPC 层接入方式](rpc/README.md)。

Protobuf 生成文件写入构建目录中的 `rpc/`，不放进源码目录。
配置 `-DBUILD_TESTING=OFF` 可以关闭测试目标。

## 运行 HTTP 示例

```sh
./build/http_server examples/http_demo/wwwroot
curl -i http://127.0.0.1:8080/
curl -i http://127.0.0.1:8080/health
curl -i -X POST --data 'hello' http://127.0.0.1:8080/echo
```

HTTP 层支持 GET、HEAD、POST、PUT、DELETE 的精确路径路由、静态文件、
`Content-Length` 与 chunked 请求体、HTTP/1.0 和 HTTP/1.1 连接复用。
请求解析为增量状态机，可处理半包和同一连接上的连续请求。默认请求体与单条响应
上限均为 1 MiB，待发送缓冲区上限为 2 MiB；畸形请求和请求体超限会得到错误响应，
输出积压过大则直接释放连接。
当前静态文件按上限整体读入内存，大文件流式传输留待后续实现。
详见 [HTTP 层说明](http/README.md)。关闭 HTTP 构建可配置 `-DREACTOR_BUILD_HTTP=OFF`。

## 时间轮与空闲连接

每个 `EventLoop` 持有自己的时间轮，由 Linux `timerfd` 推进。默认刻度为 100 ms、
256 个槽；长于一圈的定时器会保留到目标刻度。第一次添加定时器时才启动周期唤醒。
定时回调在所属 EventLoop 线程执行，跨线程添加和取消均可使用：

```cpp
using namespace std::chrono_literals;
auto once = loop.RunAfter(1500ms, [] { /* 执行一次 */ });
auto repeat = loop.RunEvery(1s, [] { /* 周期执行 */ });
loop.CancelTimer(repeat);
```

延时向上取整到下一刻度；取消只阻止尚未开始的回调。可以通过
`EventLoop(10ms, 64)` 调整刻度与槽数。
`TcpServer::SetIdleTimeout(30s)` 可在 `Start()` 前启用连接空闲超时；
只按实际收发数据刷新活动时间，超时后释放连接，默认关闭。

## 验证网络层独立性

关闭 RPC 后仍然可以构建和运行 Echo，不需要 Protobuf：

```sh
cmake -S . -B build-net-only -DREACTOR_BUILD_RPC=OFF
cmake --build build-net-only -j
```

只编译网络库（不读取根目录的 RPC 构建配置）：

```sh
cmake -S net -B build-net
cmake --build build-net -j
```

也可以从另一个 CMake 项目通过 `add_subdirectory` 引入 `net`，链接
`reactor::net`，并使用 `#include "net/tcpserver.h"`。C++17 和线程库依赖
会随目标传播给使用方。当前只提供源码树内使用方式，尚未提供安装包。

## 下一步

1. 为 HTTP 静态文件和请求体增加流式传输与更细的背压控制。
2. 实现 RPC 服务分发、客户端请求匹配与异步完成回调。
3. 验证超时、断连、过载与对象生命周期；再运行端到端 RPC 示例。

Protobuf 依赖查找与代码生成只在 RPC 构建分支中执行，
关闭 RPC 后网络库和 Echo 仍可独立构建。
