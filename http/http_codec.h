#ifndef MOUDU_HTTP_CODEC_H
#define MOUDU_HTTP_CODEC_H

#include "net/buffer.h"

#include <cstddef>
#include <string>
#include <unordered_map>

namespace moudu::http {

struct Limits
{
    std::size_t max_start_line = 8192;
    std::size_t max_header_line = 8192;
    std::size_t max_header_bytes = 32768;
    std::size_t max_header_count = 100;
    std::size_t max_body_bytes = 1024 * 1024;
    std::size_t max_response_bytes = 1024 * 1024;
    std::size_t max_pending_output_bytes = 2 * 1024 * 1024;
};

struct Request
{
    std::string method;
    std::string target;
    std::string path;
    std::string query;
    std::string version = "HTTP/1.1";
    std::unordered_map<std::string, std::string> headers; // 小写字段名
    std::string body;

    std::string Header(const std::string& name) const;
    bool KeepAlive() const;
};

enum class ParseStatus { NeedMore, Complete, Error };

struct ParseResult
{
    ParseStatus status;
    int error_status = 0;
};

class RequestParser
{
public:
    explicit RequestParser(Limits limits = {});
    ParseResult Parse(Buffer& input);
    Request TakeRequest(); // 仅在 Complete 后调用；重置状态以解析下一条请求。

private:
    enum class Stage { StartLine, Headers, FixedBody, ChunkSize, ChunkData, ChunkEnd,
                       Trailers, Complete, Error };
    enum class LineResult { NeedMore, Complete, Malformed, TooLong };

    LineResult ReadLine(Buffer& input, std::size_t limit, std::string& line);
    bool ParseStartLine(const std::string& line);
    bool ParseHeader(const std::string& line, bool trailer);
    bool FinishHeaders();
    ParseResult Fail(int status);
    void Reset();

    Limits _limits;
    Request _request;
    Stage _stage = Stage::StartLine;
    std::size_t _header_bytes = 0;
    std::size_t _header_count = 0;
    std::size_t _trailer_bytes = 0;
    std::size_t _remaining = 0;
    int _error_status = 0;
};

struct Response
{
    int status = 200;
    bool close = false;
    std::string body;
    std::unordered_map<std::string, std::string> headers; // 小写字段名

    void SetHeader(std::string name, std::string value);
    void SetBody(std::string content, std::string content_type = "text/plain; charset=utf-8");
    std::string Serialize(const Request& request, bool keep_alive, bool head_only = false) const;
};

} // namespace moudu::http

#endif // MOUDU_HTTP_CODEC_H
