# 网络层与 RPC 编解码测试

配置时默认启用 `BUILD_TESTING`，不需要额外测试框架。运行：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

`net_core_test` 链接 `reactor::net`，注册 11 组场景：行解析、工作线程就绪、
epoll 注册失败恢复、事件分发、直接发送、回调线程约束、fd 耗尽后恢复接入、
时间轮一次性定时、取消、周期定时与连接空闲超时。
关闭 `REACTOR_BUILD_RPC` 后，这些测试仍可独立构建和运行。

`http_test` 链接 `reactor::http`，注册 6 组场景：半包与流水线请求、chunked、
错误及限制、真实 TCP 路由、chunked 端到端处理和静态文件路径约束。
设置 `REACTOR_BUILD_HTTP=OFF` 可关闭 HTTP 模块及其测试。

`rpc_codec_test` 链接 `reactor::rpc`，在 CTest 中注册 9 组场景：

| 场景 | 验证内容 |
| --- | --- |
| golden | 独立构造的已知字节帧、大端长度、二进制参数、未对齐头部 |
| fragmentation | 所有单次切分位置、逐字节输入、64 位请求编号 |
| coalesced | 连续两帧加半帧，消费顺序与剩余数据保留 |
| invalid_lengths | 零长度、超过上限、UINT32_MAX，仅收到头部就拒绝；不跳过坏帧 |
| malformed | 非法 wire type、截断 varint、错误字符串长度 |
| validation | 版本、编号、类型与请求/响应字段约束，收发两侧均校验 |
| size_limits | 恰好达到上限、超限、配置范围 |
| responses | 空参数、空结果、二进制结果、错误响应 |
| unknown_fields | 未知字段兼容与保留 |

测试显式检查半包/错误时缓冲区和输出不变，检查不依赖 `assert`，Release 构建仍有效。
关闭 `REACTOR_BUILD_RPC` 不查找 Protobuf、不注册 RPC 测试。

请求匹配、超时竞争、断连清理和过载测试将在对应机制实现后添加。
