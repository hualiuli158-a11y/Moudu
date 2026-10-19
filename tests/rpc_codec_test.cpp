#include "rpc/rpc_codec.h"

#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace moudu::rpc;

void Check(bool condition, const std::string& reason)
{
    // Unlike assert(), these checks also execute in Release builds.
    if (!condition) throw std::runtime_error(reason);
}

template<class Exception, class Action>
void ExpectThrow(Action action)
{
    try {
        action();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error("expected exception was not thrown");
}

wire::Envelope Request(uint64_t id = 101)
{
    wire::Envelope message;
    message.set_version(1);
    message.set_request_id(id);
    message.set_type(wire::REQUEST);
    message.set_service("S");
    message.set_method("M");
    message.set_payload(std::string("\0\xff", 2));
    return message;
}

std::string RawFrame(const std::string& body)
{
    const auto size = static_cast<uint32_t>(body.size());
    std::string result;
    result.push_back(static_cast<char>((size >> 24) & 255));
    result.push_back(static_cast<char>((size >> 16) & 255));
    result.push_back(static_cast<char>((size >> 8) & 255));
    result.push_back(static_cast<char>(size & 255));
    return result + body;
}

void CheckUnchanged(const RpcCodec& codec, Buffer& input, DecodeStatus expected)
{
    const std::string before(input.ReadPositon(), input.ReadAbleSize());
    auto output = Request(999);
    const auto previous = output.SerializeAsString();
    const auto result = codec.TryDecode(input, output);
    Check(result.status == expected, "unexpected incomplete/invalid result");
    Check(output.SerializeAsString() == previous, "non-message decode changed output");
    Check(std::string(input.ReadPositon(), input.ReadAbleSize()) == before,
          "non-message decode consumed or changed input");
    Check((expected == DecodeStatus::InvalidFrame) == !result.error.empty(),
          "invalid frame must include an error; NeedMore must not");
}

void Golden()
{
    // Independent wire fixture: 16-byte body, fields 1..6, binary payload 00 ff.
    const char bytes[] = "\x00\x00\x00\x10"
                         "\x08\x01\x10\x65\x18\x01"
                         "\x22\x01\x53\x2a\x01\x4d\x32\x02\x00\xff";
    const std::string frame(bytes, sizeof(bytes) - 1);
    RpcCodec codec;
    Check(codec.Encode(Request()) == frame, "wire format differs from golden fixture");

    Buffer input;
    // Exercise a header that is not aligned to a uint32_t boundary.
    input.WriteStringAndPush("x");
    input.WriteStringAndPush(frame);
    input.MoveReadOffset(1);
    wire::Envelope output;
    Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "golden decode failed");
    Check(output.request_id() == 101 && output.version() == 1 && output.type() == wire::REQUEST,
          "wrong envelope metadata");
    Check(output.service() == "S" && output.method() == "M" &&
          output.payload() == std::string("\0\xff", 2), "wrong request contents");
    Check(input.ReadAbleSize() == 0 && input.HeadIdleSize() == 0, "empty buffer not reset");
}

void Fragmentation()
{
    RpcCodec codec;
    auto request = Request(std::numeric_limits<uint64_t>::max());
    request.set_payload(std::string(1024, 'x'));
    const auto frame = codec.Encode(request);
    // Try every split, including empty input, partial header and partial body.
    for (size_t split = 0; split < frame.size(); ++split) {
        Buffer input;
        input.WriteAndPush(frame.data(), split);
        CheckUnchanged(codec, input, DecodeStatus::NeedMore);
        input.WriteAndPush(frame.data() + split, frame.size() - split);
        wire::Envelope output;
        Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "split decode failed");
        Check(output.SerializeAsString() == request.SerializeAsString(), "split changed message");
    }
    Buffer input;
    for (size_t i = 0; i < frame.size(); ++i) {
        input.WriteAndPush(frame.data() + i, 1);
        if (i + 1 != frame.size()) CheckUnchanged(codec, input, DecodeStatus::NeedMore);
    }
    wire::Envelope output;
    Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "bytewise decode failed");
}

void Coalesced()
{
    RpcCodec codec;
    const auto first = codec.Encode(Request(101));
    const auto second = codec.Encode(Request(102));
    const auto third = codec.Encode(Request(103));
    Buffer input;
    input.WriteStringAndPush(first + second + third.substr(0, 5));
    wire::Envelope output;
    for (uint64_t id : {101, 102}) {
        Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "coalesced decode failed");
        Check(output.request_id() == id, "coalesced messages reordered");
    }
    Check(input.ReadAbleSize() == 5, "partial trailing frame lost");
    CheckUnchanged(codec, input, DecodeStatus::NeedMore);
    input.WriteStringAndPush(third.substr(5));
    Check(codec.TryDecode(input, output).status == DecodeStatus::Message && output.request_id() == 103,
          "trailing frame did not resume");
    CheckUnchanged(codec, input, DecodeStatus::NeedMore);
}

void InvalidLengths()
{
    RpcCodec codec(64);
    const std::vector<std::string> headers = {
        std::string("\x00\x00\x00\x00", 4),
        std::string("\x00\x00\x00\x41", 4),
        std::string("\xff\xff\xff\xff", 4)
    };
    for (const auto& header : headers) {
        Buffer input;
        input.WriteStringAndPush(header);
        CheckUnchanged(codec, input, DecodeStatus::InvalidFrame);
    }
    Buffer input;
    input.WriteStringAndPush(codec.Encode(Request()));
    input.WriteStringAndPush(headers.back());
    input.WriteStringAndPush(codec.Encode(Request(102)));
    wire::Envelope output;
    Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "valid prefix frame lost");
    CheckUnchanged(codec, input, DecodeStatus::InvalidFrame); // No resync past corrupt bytes.
}

void Malformed()
{
    RpcCodec codec;
    const std::vector<std::string> bodies = {
        std::string("\x80", 1),           // Incomplete varint in a complete frame.
        std::string("\x0f", 1),           // Invalid Protobuf wire type.
        std::string("\x22\x05\x41", 3)  // String claims five bytes, only one present.
    };
    for (const auto& body : bodies) {
        Buffer input;
        input.WriteStringAndPush(RawFrame(body));
        CheckUnchanged(codec, input, DecodeStatus::InvalidFrame);
    }
}

void Validation()
{
    RpcCodec codec;
    std::vector<wire::Envelope> messages;
    auto add = [&](auto modify) {
        auto message = Request();
        modify(message);
        messages.push_back(std::move(message));
    };
    add([](auto& m) { m.set_version(0); });
    add([](auto& m) { m.set_version(2); });
    add([](auto& m) { m.set_request_id(0); });
    add([](auto& m) { m.set_type(wire::MESSAGE_TYPE_UNSPECIFIED); });
    add([](auto& m) { m.set_type(static_cast<wire::MessageType>(123)); });
    add([](auto& m) { m.clear_service(); });
    add([](auto& m) { m.clear_method(); });
    add([](auto& m) { m.set_error_code(1); });
    add([](auto& m) { m.set_error_message("bad request"); });
    add([](auto& m) { m.set_type(wire::RESPONSE); }); // Request-only routing fields.
    add([](auto& m) {
        m.set_type(wire::RESPONSE); m.clear_service(); m.clear_method();
        m.set_error_message("success with error text");
    });
    add([](auto& m) {
        m.set_type(wire::RESPONSE); m.clear_service(); m.clear_method();
        m.set_error_code(1); // Error with a success payload.
    });
    for (const auto& message : messages) {
        ExpectThrow<std::invalid_argument>([&] { codec.Encode(message); });
        Buffer input;
        // Bypass Encode's validation to exercise untrusted network input.
        input.WriteStringAndPush(RawFrame(message.SerializeAsString()));
        CheckUnchanged(codec, input, DecodeStatus::InvalidFrame);
    }
    // A syntactically valid Protobuf with no recognized envelope fields.
    Buffer empty;
    empty.WriteStringAndPush(RawFrame(std::string("\xa0\x06\x07", 3)));
    CheckUnchanged(codec, empty, DecodeStatus::InvalidFrame);
}

void SizeLimits()
{
    auto message = Request();
    message.set_payload(std::string(100, 'p'));
    const auto size = message.ByteSizeLong();
    RpcCodec exact(size);
    const auto frame = exact.Encode(message);
    Buffer input;
    input.WriteStringAndPush(frame);
    wire::Envelope output;
    Check(exact.TryDecode(input, output).status == DecodeStatus::Message, "exact limit rejected");

    RpcCodec smaller(size - 1);
    ExpectThrow<std::length_error>([&] { smaller.Encode(message); });
    input.WriteAndPush(frame.data(), RpcCodec::kHeaderSize);
    CheckUnchanged(smaller, input, DecodeStatus::InvalidFrame);
    ExpectThrow<std::invalid_argument>([] { RpcCodec invalid(0); });
    ExpectThrow<std::invalid_argument>([] {
        RpcCodec invalid(static_cast<size_t>(std::numeric_limits<int>::max()) + 1);
    });
}

void Responses()
{
    RpcCodec codec;
    wire::Envelope message;
    message.set_version(1);
    message.set_request_id(101);
    message.set_type(wire::RESPONSE);
    auto roundtrip = [&] {
        Buffer input;
        input.WriteStringAndPush(codec.Encode(message));
        wire::Envelope output;
        Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "response decode failed");
        Check(output.SerializeAsString() == message.SerializeAsString(), "response changed");
    };
    roundtrip(); // Empty result is allowed.
    message.set_payload(std::string("\0\xff", 2));
    roundtrip();
    message.clear_payload();
    message.set_error_code(404);
    message.set_error_message("method not found");
    roundtrip();
    message.clear_error_message();
    roundtrip(); // Numeric error alone is allowed.
    message = Request();
    message.clear_payload();
    roundtrip(); // Empty request arguments are allowed too.
}

void UnknownFields()
{
    RpcCodec codec;
    const auto request = Request();
    // Unknown field 100, varint value 7: retained for forward-compatible additions.
    const auto body = request.SerializeAsString() + std::string("\xa0\x06\x07", 3);
    Buffer input;
    input.WriteStringAndPush(RawFrame(body));
    wire::Envelope output;
    Check(codec.TryDecode(input, output).status == DecodeStatus::Message, "unknown field rejected");
    Check(output.request_id() == request.request_id() && output.payload() == request.payload(),
          "unknown field altered known fields");
    Check(codec.Encode(output) == RawFrame(body), "unknown field was discarded");
}

} // namespace

int main(int argc, char** argv)
{
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"golden", Golden}, {"fragmentation", Fragmentation}, {"coalesced", Coalesced},
        {"invalid_lengths", InvalidLengths}, {"malformed", Malformed},
        {"validation", Validation}, {"size_limits", SizeLimits},
        {"responses", Responses}, {"unknown_fields", UnknownFields}
    };
    try {
        for (const auto& [name, test] : tests) {
            if (argc == 2 && name == argv[1]) {
                test();
                std::cout << "PASS " << name << '\n';
                return 0;
            }
        }
        std::cerr << "Specify one registered codec test scenario\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
