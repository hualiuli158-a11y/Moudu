# RPC 层边界

本目录生成静态库 `reactor_rpc`（别名 `reactor::rpc`），链接 `reactor::net`
和 Protobuf。目前实现 `RpcCodec`，尚未实现完整远程调用。

计划实现：

- 已实现 `RpcCodec`：消息分帧、长度限制、增量解码与 Protobuf 序列化。
- `RpcServer`：服务注册、请求解析后的方法分发与响应。
- `RpcClient`：请求编号分配、待完成请求表、响应匹配和断连处理。
- 按需增加调用状态对象，协调超时、错误与回调只完成一次。

网络层接收数据后，通过 `TcpServer::SetMessageCallback` 将 `Connection` 和
`Buffer` 交给 RPC 层；RPC 编码响应后使用 `Connection::Send` 返回结果。
RPC 请求表不放进 `Connection`，Protobuf 不进入网络层头文件。

这里的 RPC 调用通道若命名为 `RpcChannel`，与 `net/Channel`（fd 事件分发）
是不同概念。当前自定义协议不兼容 gRPC。

## Codec 使用约定

```cpp
#include "rpc/rpc_codec.h"

moudu::rpc::RpcCodec codec;
moudu::rpc::wire::Envelope message;
auto result = codec.TryDecode(inputBuffer, message);
```

- `Message`：得到一条完整消息，输入消费恰好一帧；可以继续解析下一帧。
- `NeedMore`：半包或空输入，输出与缓冲区不变；返回消息回调，等待下次读取。
- `InvalidFrame`：长度、Protobuf 或字段语义错误，`result.error` 给出原因。
  输出与缓冲区不变；连接层的调用方应记录错误并调用 `conn->Release()` 后返回，
  不要继续循环，也不要在错误字节之后猜测下一帧边界。

远端 EOF 时若仍有未消费的半包，应按截断消息处理；codec 本身不接收 EOF 事件。
消息交给业务处理后，后续 RPC 层还需要尊重关闭/暂停状态，决定是否继续处理缓冲区中的帧。

`Encode(message)` 返回包含长度头的二进制 `std::string`，可传给
`conn->Send(frame.data(), frame.size())`。字段不合法抛 `std::invalid_argument`，
超限抛 `std::length_error`，序列化失败抛 `std::runtime_error`；调用方负责处理。

Codec 不保存半包或连接指针，`TryDecode` 只操作传入的 Buffer。默认消息体上限为
1 MiB，可通过构造函数配置。该限制约束单帧，不能替代连接/全局缓冲上限、
慢请求超时和业务队列容量；这些机制仍待后续实现。

## 阅读顺序

1. `proto/rpc_envelope.proto`：消息有哪些字段。
2. `rpc_codec.h`：调用方如何判断成功、半包和错误。
3. `rpc_codec.cpp`：长度校验 → 等待完整消息 → 解析/校验 → 消费缓冲区。
4. `examples/rpc_demo/codec_demo.cpp`：模拟两次收包。
5. `tests/rpc_codec_test.cpp`：协议边界与不变量。
