#ifndef MOUDU_RPC_CODEC_H
#define MOUDU_RPC_CODEC_H

#include <cstddef>
#include <cstdint>
#include <string>

#include "net/buffer.h"
#include "rpc_envelope.pb.h"

namespace moudu::rpc {

enum class DecodeStatus {
    Message,       // 已解析并消费恰好一帧。
    NeedMore,      // 半包，等待更多字节；不消费输入。
    InvalidFrame   // 协议错误；不消费输入，调用方应关闭连接。
};

struct DecodeResult {
    DecodeStatus status;
    std::string error;
};

// 无连接状态的编解码器：半包保存在每个 Connection 自己的 Buffer 中。
// 对不同 Buffer/Envelope 的调用可以共享同一个 codec；缓冲区本身仍归所属线程。
class RpcCodec {
public:
    static constexpr uint32_t kVersion = 1;
    static constexpr size_t kHeaderSize = 4;
    static constexpr size_t kDefaultMaxBodySize = 1024 * 1024;

    // 上限只计算序列化消息体，不包括 4 字节长度前缀，范围为 [1, INT_MAX]。
    explicit RpcCodec(size_t max_body_size = kDefaultMaxBodySize);

    // 返回一帧完整字节。字段不合法抛 invalid_argument，超限抛 length_error。
    std::string Encode(const wire::Envelope& message) const;

    // 成功才修改 message 和消费 input；NeedMore/InvalidFrame 保持两者不变。
    // 对连续多帧，调用方循环调用直到 NeedMore 或 InvalidFrame。
    DecodeResult TryDecode(Buffer& input, wire::Envelope& message) const;

private:
    static std::string Validate(const wire::Envelope& message);
    const size_t max_body_size_;
};

} // namespace moudu::rpc

#endif // MOUDU_RPC_CODEC_H
