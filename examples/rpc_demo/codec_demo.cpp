#include "rpc/rpc_codec.h"

#include <iostream>

int main()
{
    using namespace moudu::rpc;
    RpcCodec codec;
    wire::Envelope request;
    request.set_version(RpcCodec::kVersion);
    request.set_request_id(101);
    request.set_type(wire::REQUEST);
    request.set_service("EchoService");
    request.set_method("Echo");
    request.set_payload("hello RPC");
    const std::string first = codec.Encode(request);
    request.set_request_id(102);
    const std::string second = codec.Encode(request);

    // 模拟第一次只收到长度头的一部分，第二次收到剩余字节和下一帧。
    Buffer input;
    wire::Envelope decoded;
    input.WriteAndPush(first.data(), 2);
    if (codec.TryDecode(input, decoded).status != DecodeStatus::NeedMore) return 1;
    std::cout << "Partial header: waiting for more bytes\n";

    input.WriteAndPush(first.data() + 2, first.size() - 2);
    input.WriteAndPush(second.data(), second.size());
    size_t messages = 0;
    while (true) {
        const auto result = codec.TryDecode(input, decoded);
        if (result.status == DecodeStatus::NeedMore) break;
        if (result.status == DecodeStatus::InvalidFrame) {
            std::cerr << result.error << '\n';
            return 1;
        }
        ++messages;
        std::cout << "Decoded request " << decoded.request_id() << ": "
                  << decoded.service() << '.' << decoded.method()
                  << " payload=" << decoded.payload() << '\n';
    }
    // 本示例只演示编解码，没有网络调用、服务分发或超时管理。
    return messages == 2 && input.ReadAbleSize() == 0 ? 0 : 1;
}
