# Moudu：Reactor 网络库与 RPC 学习项目

项目使用 C++17，运行环境为 Linux（依赖 epoll、eventfd）。Windows 下请使用
WSL 或 CLion 的 Linux 远程工具链。

当前已完成网络库分层、RPC 消息协议与增量编解码，保留原有 Echo 示例。
RPC 尚未实现客户端请求管理、服务分发与超时，因此还不能完成远程调用。

## 目录与依赖

| 目录 | 职责 | 当前状态 |
| --- | --- | --- |
| `net/` | 连接、事件循环、事件分发、缓冲区、Socket | 现有实现，生成 `reactor_net` |
| `rpc/` | RPC 编解码、请求管理、服务分发 | 静态库 `reactor_rpc`，目前实现 `RpcCodec` |
| `proto/` | RPC 协议与业务消息定义 | 已定义 `rpc_envelope.proto` |
| `examples/echo/` | 仅依赖网络库的回显服务与客户端 | 可构建，目标名仍为 `server`、`client` |
| `examples/rpc_demo/` | RPC 示例 | `rpc_codec_demo` 演示内存中的半包与连续多帧解析 |
| `tests/` | 协议与生命周期测试 | 当前有 9 组 codec 测试 |

依赖方向为：业务示例 → RPC 层 → 网络层。Echo 直接依赖网络层。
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

1. 补充网络层客户端连接与定时器等通用能力。
2. 实现服务分发、请求编号匹配、异步完成回调。
3. 验证超时、断连、过载与对象生命周期；再运行端到端 RPC 示例。

Protobuf 依赖查找与代码生成只在 RPC 构建分支中执行，
关闭 RPC 后网络库和 Echo 仍可独立构建。
