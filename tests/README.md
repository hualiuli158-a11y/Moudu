# 网络层与 HTTP 测试

配置时默认启用 `BUILD_TESTING`，不需要额外测试框架。运行：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

`net_core_test` 链接 `reactor::net`，注册 11 组场景：行解析、工作线程就绪、
epoll 注册失败恢复、事件分发、直接发送、回调线程约束、fd 耗尽后恢复接入、
时间轮一次性定时、取消、周期定时与连接空闲超时。

`http_test` 链接 `reactor::http`，注册 6 组场景：半包与流水线请求、chunked、
错误及限制、真实 TCP 路由、chunked 端到端处理和静态文件路径约束。
设置 `REACTOR_BUILD_HTTP=OFF` 可关闭 HTTP 模块及其测试。

设置 `BUILD_TESTING=OFF` 可关闭所有测试目标。
