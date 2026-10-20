#include "http_codec.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace moudu::http {
namespace {

std::string Lower(std::string value)
{
    for (char& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

std::string Trim(std::string value)
{
    const auto first = value.find_first_not_of(" \t");
    if (first == std::string::npos) return "";
    const auto last = value.find_last_not_of(" \t");
    return value.substr(first, last - first + 1);
}

bool TokenChar(unsigned char ch)
{
    return std::isalnum(ch) || (ch != 0 && std::strchr("!#$%&'*+-.^_`|~", ch) != nullptr);
}

int HexDigit(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool DecodePath(const std::string& encoded, std::string& decoded)
{
    decoded.clear();
    for (std::size_t i = 0; i < encoded.size(); ++i)
    {
        unsigned char ch = static_cast<unsigned char>(encoded[i]);
        if (ch == '%')
        {
            if (i + 2 >= encoded.size()) return false;
            const int high = HexDigit(encoded[i + 1]);
            const int low = HexDigit(encoded[i + 2]);
            if (high < 0 || low < 0) return false;
            ch = static_cast<unsigned char>((high << 4) | low);
            i += 2;
            // 避免同一路径被不同层解释成不同的目录结构。
            if (ch == '/' || ch == '\\') return false;
        }
        if (ch < 0x20 || ch == 0x7f || ch == '\\') return false;
        decoded.push_back(static_cast<char>(ch));
    }
    return !decoded.empty() && decoded.front() == '/';
}

bool ParseDecimal(const std::string& text, std::size_t& value)
{
    if (text.empty()) return false;
    value = 0;
    for (char ch : text)
    {
        if (ch < '0' || ch > '9') return false;
        const std::size_t digit = static_cast<std::size_t>(ch - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    return true;
}

bool ParseHex(const std::string& text, std::size_t& value)
{
    if (text.empty()) return false;
    value = 0;
    for (char ch : text)
    {
        const int digit = HexDigit(ch);
        if (digit < 0 || value > (std::numeric_limits<std::size_t>::max() - digit) / 16)
            return false;
        value = value * 16 + static_cast<std::size_t>(digit);
    }
    return true;
}

bool HasConnectionToken(const std::string& value, const std::string& wanted)
{
    std::size_t begin = 0;
    while (begin < value.size())
    {
        const auto end = value.find(',', begin);
        const auto token = Lower(Trim(value.substr(begin, end == std::string::npos ? end : end - begin)));
        if (token == wanted) return true;
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return false;
}

const char* Reason(int status)
{
    switch (status)
    {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 413: return "Content Too Large";
    case 414: return "URI Too Long";
    case 417: return "Expectation Failed";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 505: return "HTTP Version Not Supported";
    default: return "Unknown";
    }
}

} // namespace

std::string Request::Header(const std::string& name) const
{
    const auto it = headers.find(Lower(name));
    return it == headers.end() ? "" : it->second;
}

bool Request::KeepAlive() const
{
    const std::string connection = Header("connection");
    if (HasConnectionToken(connection, "close")) return false;
    if (version == "HTTP/1.1") return true;
    return HasConnectionToken(connection, "keep-alive");
}

RequestParser::RequestParser(Limits limits) : _limits(limits)
{
    if (!limits.max_start_line || !limits.max_header_line || !limits.max_header_bytes ||
        !limits.max_header_count || !limits.max_body_bytes || !limits.max_response_bytes ||
        limits.max_pending_output_bytes < limits.max_response_bytes)
        throw std::invalid_argument("HTTP limits must be positive");
}

RequestParser::LineResult RequestParser::ReadLine(Buffer& input, std::size_t limit, std::string& line)
{
    char* const start = input.ReadPositon();
    char* const newline = static_cast<char*>(std::memchr(start, '\n', input.ReadAbleSize()));
    if (!newline)
        return input.ReadAbleSize() > limit + 1 ? LineResult::TooLong : LineResult::NeedMore;
    const std::size_t bytes = static_cast<std::size_t>(newline - start);
    if (bytes == 0 || start[bytes - 1] != '\r') return LineResult::Malformed;
    if (bytes - 1 > limit) return LineResult::TooLong;
    line.assign(start, bytes - 1);
    input.MoveReadOffset(bytes + 1);
    return LineResult::Complete;
}

bool RequestParser::ParseStartLine(const std::string& line)
{
    const auto first = line.find(' ');
    if (first == std::string::npos) return false;
    const auto second = line.find(' ', first + 1);
    if (second == std::string::npos || line.find(' ', second + 1) != std::string::npos)
        return false;
    _request.method = line.substr(0, first);
    _request.target = line.substr(first + 1, second - first - 1);
    _request.version = line.substr(second + 1);
    if (_request.method.empty() ||
        !std::all_of(_request.method.begin(), _request.method.end(),
                     [](unsigned char ch) { return TokenChar(ch); })) return false;
    if (_request.version != "HTTP/1.1" && _request.version != "HTTP/1.0")
    {
        _error_status = 505;
        return false;
    }
    if (_request.target.empty() || _request.target.front() != '/' ||
        _request.target.find('#') != std::string::npos) return false;
    const auto question = _request.target.find('?');
    const auto raw_path = _request.target.substr(0, question);
    if (!DecodePath(raw_path, _request.path)) return false;
    if (question != std::string::npos)
    {
        _request.query = _request.target.substr(question + 1);
        for (unsigned char ch : _request.query)
            if (ch < 0x20 || ch == 0x7f) return false;
    }
    return true;
}

bool RequestParser::ParseHeader(const std::string& line, bool trailer)
{
    if (line.empty() || line.front() == ' ' || line.front() == '\t') return false;
    const auto colon = line.find(':');
    if (colon == std::string::npos || colon == 0) return false;
    const std::string name = Lower(line.substr(0, colon));
    if (!std::all_of(name.begin(), name.end(),
                     [](unsigned char ch) { return TokenChar(ch); })) return false;
    const std::string value = Trim(line.substr(colon + 1));
    for (unsigned char ch : value)
        if ((ch < 0x20 && ch != '\t') || ch == 0x7f) return false;
    if (trailer) return name != "content-length" && name != "transfer-encoding" && name != "host";
    auto [it, inserted] = _request.headers.emplace(name, value);
    if (!inserted)
    {
        if (name == "content-length" || name == "transfer-encoding" || name == "host") return false;
        it->second += "," + value;
    }
    return true;
}

bool RequestParser::FinishHeaders()
{
    if (_request.version == "HTTP/1.1" && _request.Header("host").empty()) return false;
    if (!_request.Header("expect").empty())
    {
        _error_status = 417;
        return false;
    }
    const bool has_transfer = _request.headers.count("transfer-encoding") != 0;
    const bool has_length = _request.headers.count("content-length") != 0;
    const auto transfer = Lower(Trim(_request.Header("transfer-encoding")));
    const auto length = _request.Header("content-length");
    if (has_transfer)
    {
        if (has_length || _request.version == "HTTP/1.0") return false;
        if (transfer != "chunked")
        {
            _error_status = 501;
            return false;
        }
        _stage = Stage::ChunkSize;
        return true;
    }
    if (has_length)
    {
        if (!ParseDecimal(length, _remaining)) return false;
        if (_remaining > _limits.max_body_bytes)
        {
            _error_status = 413;
            return false;
        }
    }
    _stage = _remaining == 0 ? Stage::Complete : Stage::FixedBody;
    return true;
}

ParseResult RequestParser::Fail(int status)
{
    _stage = Stage::Error;
    _error_status = status;
    return {ParseStatus::Error, status};
}

ParseResult RequestParser::Parse(Buffer& input)
{
    if (_stage == Stage::Complete) return {ParseStatus::Complete, 0};
    if (_stage == Stage::Error) return {ParseStatus::Error, _error_status};
    std::string line;
    while (true)
    {
        if (_stage == Stage::StartLine)
        {
            const auto result = ReadLine(input, _limits.max_start_line, line);
            if (result == LineResult::NeedMore) return {ParseStatus::NeedMore, 0};
            if (result == LineResult::Malformed) return Fail(400);
            if (result == LineResult::TooLong) return Fail(414);
            if (!ParseStartLine(line)) return Fail(_error_status ? _error_status : 400);
            _stage = Stage::Headers;
        }
        else if (_stage == Stage::Headers || _stage == Stage::Trailers)
        {
            const bool trailer = _stage == Stage::Trailers;
            const auto result = ReadLine(input, _limits.max_header_line, line);
            if (result == LineResult::NeedMore)
            {
                const auto used = trailer ? _trailer_bytes : _header_bytes;
                if (input.ReadAbleSize() > _limits.max_header_bytes - std::min(used, _limits.max_header_bytes))
                    return Fail(431);
                return {ParseStatus::NeedMore, 0};
            }
            if (result == LineResult::Malformed) return Fail(400);
            if (result == LineResult::TooLong) return Fail(431);
            auto& bytes = trailer ? _trailer_bytes : _header_bytes;
            if (line.size() + 2 > _limits.max_header_bytes - std::min(bytes, _limits.max_header_bytes))
                return Fail(431);
            bytes += line.size() + 2;
            if (line.empty())
            {
                if (trailer) _stage = Stage::Complete;
                else if (!FinishHeaders()) return Fail(_error_status ? _error_status : 400);
            }
            else
            {
                if (++_header_count > _limits.max_header_count) return Fail(431);
                if (!ParseHeader(line, trailer)) return Fail(400);
            }
        }
        else if (_stage == Stage::FixedBody || _stage == Stage::ChunkData)
        {
            const auto available = static_cast<std::size_t>(input.ReadAbleSize());
            const auto take = std::min(available, _remaining);
            if (take == 0) return {ParseStatus::NeedMore, 0};
            _request.body.append(input.ReadPositon(), take);
            input.MoveReadOffset(take);
            _remaining -= take;
            if (_remaining == 0)
                _stage = _stage == Stage::FixedBody ? Stage::Complete : Stage::ChunkEnd;
        }
        else if (_stage == Stage::ChunkSize)
        {
            const auto result = ReadLine(input, _limits.max_header_line, line);
            if (result == LineResult::NeedMore) return {ParseStatus::NeedMore, 0};
            if (result == LineResult::Malformed || result == LineResult::TooLong) return Fail(400);
            const auto semi = line.find(';');
            if (!ParseHex(line.substr(0, semi), _remaining)) return Fail(400);
            if (_remaining > _limits.max_body_bytes - _request.body.size()) return Fail(413);
            _stage = _remaining == 0 ? Stage::Trailers : Stage::ChunkData;
        }
        else if (_stage == Stage::ChunkEnd)
        {
            if (input.ReadAbleSize() < 2) return {ParseStatus::NeedMore, 0};
            if (input.ReadPositon()[0] != '\r' || input.ReadPositon()[1] != '\n') return Fail(400);
            input.MoveReadOffset(2);
            _stage = Stage::ChunkSize;
        }
        if (_stage == Stage::Complete) return {ParseStatus::Complete, 0};
    }
}

void RequestParser::Reset()
{
    _request = Request{};
    _stage = Stage::StartLine;
    _header_bytes = 0;
    _header_count = 0;
    _trailer_bytes = 0;
    _remaining = 0;
    _error_status = 0;
}

Request RequestParser::TakeRequest()
{
    if (_stage != Stage::Complete) throw std::logic_error("HTTP request is incomplete");
    Request result = std::move(_request);
    Reset();
    return result;
}

void Response::SetHeader(std::string name, std::string value)
{
    if (name.empty() || !std::all_of(name.begin(), name.end(),
                                     [](unsigned char ch) { return TokenChar(ch); }))
        throw std::invalid_argument("invalid HTTP response header name");
    for (unsigned char ch : value)
        if ((ch < 0x20 && ch != '\t') || ch == 0x7f)
            throw std::invalid_argument("invalid HTTP response header value");
    headers[Lower(std::move(name))] = std::move(value);
}

void Response::SetBody(std::string content, std::string content_type)
{
    body = std::move(content);
    SetHeader("content-type", std::move(content_type));
}

std::string Response::Serialize(const Request& request, bool keep_alive, bool head_only) const
{
    const bool no_body = status < 200 || status == 204 || status == 304;
    const std::size_t length = no_body ? 0 : body.size();
    std::string result;
    result.reserve(128 + body.size());
    result += request.version == "HTTP/1.0" ? "HTTP/1.0 " : "HTTP/1.1 ";
    result += std::to_string(status) + " " + Reason(status) + "\r\n";
    for (const auto& [name, value] : headers)
    {
        if (name == "content-length" || name == "connection" || name == "transfer-encoding") continue;
        result += name + ": " + value + "\r\n";
    }
    if (!no_body) result += "content-length: " + std::to_string(length) + "\r\n";
    if (!keep_alive) result += "connection: close\r\n";
    else if (request.version == "HTTP/1.0") result += "connection: keep-alive\r\n";
    result += "\r\n";
    if (!no_body && !head_only) result += body;
    return result;
}

} // namespace moudu::http
