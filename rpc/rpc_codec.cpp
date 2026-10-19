#include "rpc_codec.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace moudu::rpc {

RpcCodec::RpcCodec(size_t max_body_size) : max_body_size_(max_body_size)
{
    // Protobuf ParseFromArray/SerializeToArray 使用 int 长度。
    if (max_body_size == 0 || max_body_size > static_cast<size_t>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument("RPC body limit must be in [1, INT_MAX]");
    }
}

std::string RpcCodec::Validate(const wire::Envelope& message)
{
    if (message.version() != kVersion) return "unsupported RPC version";
    if (message.request_id() == 0) return "RPC request_id must be nonzero";

    switch (message.type()) {
    case wire::REQUEST:
        if (message.service().empty() || message.method().empty()) {
            return "RPC request requires service and method";
        }
        if (message.error_code() != 0 || !message.error_message().empty()) {
            return "RPC request cannot contain response errors";
        }
        break;
    case wire::RESPONSE:
        if (!message.service().empty() || !message.method().empty()) {
            return "RPC response cannot contain service or method";
        }
        if (message.error_code() == 0 && !message.error_message().empty()) {
            return "successful RPC response cannot contain an error message";
        }
        if (message.error_code() != 0 && !message.payload().empty()) {
            return "failed RPC response cannot contain a result payload";
        }
        break;
    default:
        // proto3 可以保留未知枚举数值，解析成功不代表类型合法。
        return "unknown RPC message type";
    }
    return {};
}

std::string RpcCodec::Encode(const wire::Envelope& message) const
{
    if (const auto error = Validate(message); !error.empty()) {
        throw std::invalid_argument(error);
    }
    const size_t body_size = message.ByteSizeLong();
    if (body_size > max_body_size_) {
        throw std::length_error("RPC body exceeds configured limit");
    }

    std::string frame(kHeaderSize + body_size, '\0');
    const auto length = static_cast<uint32_t>(body_size);
    // 按字节写入大端长度，不把网络内存强转成 uint32_t*（可能未对齐）。
    for (size_t i = 0; i < kHeaderSize; ++i) {
        frame[i] = static_cast<char>((length >> (24 - 8 * i)) & 0xff);
    }
    if (!message.SerializeToArray(frame.data() + kHeaderSize, static_cast<int>(body_size))) {
        throw std::runtime_error("failed to serialize RPC envelope");
    }
    return frame;
}

DecodeResult RpcCodec::TryDecode(Buffer& input, wire::Envelope& message) const
{
    if (input.ReadAbleSize() < kHeaderSize) return {DecodeStatus::NeedMore, {}};

    const auto* bytes = reinterpret_cast<const unsigned char*>(input.ReadPositon());
    uint32_t body_size = 0;
    for (size_t i = 0; i < kHeaderSize; ++i) {
        body_size = (body_size << 8) | bytes[i];
    }
    // 收齐长度头就拒绝超限帧，无需等对方发送巨大消息体。
    if (body_size == 0 || body_size > max_body_size_) {
        return {DecodeStatus::InvalidFrame, "invalid RPC body length"};
    }
    const size_t frame_size = kHeaderSize + static_cast<size_t>(body_size);
    if (input.ReadAbleSize() < frame_size) return {DecodeStatus::NeedMore, {}};

    wire::Envelope decoded;
    if (!decoded.ParseFromArray(input.ReadPositon() + kHeaderSize, static_cast<int>(body_size))) {
        return {DecodeStatus::InvalidFrame, "malformed Protobuf envelope"};
    }
    if (auto error = Validate(decoded); !error.empty()) {
        return {DecodeStatus::InvalidFrame, std::move(error)};
    }

    message.Swap(&decoded);
    input.MoveReadOffset(frame_size);
    if (input.ReadAbleSize() == 0) input.Clear();
    return {DecodeStatus::Message, {}};
}

} // namespace moudu::rpc
