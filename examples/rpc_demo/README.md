# RPC 编解码示例

当前目标为 `rpc_codec_demo`，链接 `reactor::rpc`。构建后运行：

```sh
./build/rpc_codec_demo
```

示例将请求 101、102 编码为两帧，模拟先收到半个长度头，再收到其余内容和下一帧。
输出：

```text
Partial header: waiting for more bytes
Decoded request 101: EchoService.Echo payload=hello RPC
Decoded request 102: EchoService.Echo payload=hello RPC
```

这是内存中的编解码演示，不会监听端口，也没有执行远程业务方法。
客户端、服务分发和请求管理完成后，再在此增加端到端网络示例。
Echo 示例继续只链接 `reactor::net`。
