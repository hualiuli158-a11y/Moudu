#include "http_server.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <fcntl.h>
#include <stdexcept>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace moudu::http {
namespace {

std::string MimeType(const std::string& path)
{
    const auto dot = path.find_last_of('.');
    const std::string ext = dot == std::string::npos ? "" : path.substr(dot);
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js") return "text/javascript; charset=utf-8";
    if (ext == ".json") return "application/json";
    if (ext == ".txt") return "text/plain; charset=utf-8";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif") return "image/gif";
    if (ext == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

void ErrorResponse(Response& response, int status)
{
    response.status = status;
    response.SetBody(std::to_string(status) + "\n");
}

} // namespace

HttpServer::HttpServer(uint16_t port, const std::string& ip)
    : _server(port, ip), _owner_thread(std::this_thread::get_id())
{
    _server.SetConnectedCallback([this](const PtrConnection& conn) { OnConnected(conn); });
    _server.SetMessageCallback([this](const PtrConnection& conn, Buffer* input) { OnMessage(conn, input); });
}

HttpServer::~HttpServer()
{
    if (_root_fd >= 0) close(_root_fd);
}

void HttpServer::CheckConfigurable() const
{
    if (std::this_thread::get_id() != _owner_thread)
        throw std::logic_error("configure HTTP server in its owner thread");
    if (_started) throw std::logic_error("configure HTTP server before Start");
}

void HttpServer::SetThreadCount(int count)
{
    CheckConfigurable();
    _server.SetThreadCount(count);
}

void HttpServer::SetIdleTimeout(std::chrono::milliseconds timeout)
{
    CheckConfigurable();
    _server.SetIdleTimeout(timeout);
}

void HttpServer::SetLimits(Limits limits)
{
    CheckConfigurable();
    if (!limits.max_start_line || !limits.max_header_line || !limits.max_header_bytes ||
        !limits.max_header_count || !limits.max_body_bytes || !limits.max_response_bytes ||
        limits.max_pending_output_bytes < limits.max_response_bytes)
        throw std::invalid_argument("HTTP limits must be positive");
    _limits = limits;
}

void HttpServer::SetDocumentRoot(const std::string& directory)
{
    CheckConfigurable();
    const int fd = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "open document root failed");
    if (_root_fd >= 0) close(_root_fd);
    _root_fd = fd;
}

void HttpServer::Handle(std::string method, std::string path, Handler handler)
{
    CheckConfigurable();
    if (!handler || path.empty() || path.front() != '/')
        throw std::invalid_argument("route needs an absolute path and a handler");
    for (char& ch : method) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (method.empty()) throw std::invalid_argument("route method must not be empty");
    if (!_routes.emplace(std::make_pair(std::move(method), std::move(path)), std::move(handler)).second)
        throw std::logic_error("duplicate HTTP route");
}

void HttpServer::Get(std::string path, Handler handler)
{
    Handle("GET", std::move(path), std::move(handler));
}

void HttpServer::Post(std::string path, Handler handler)
{
    Handle("POST", std::move(path), std::move(handler));
}

void HttpServer::Put(std::string path, Handler handler)
{
    Handle("PUT", std::move(path), std::move(handler));
}

void HttpServer::Delete(std::string path, Handler handler)
{
    Handle("DELETE", std::move(path), std::move(handler));
}

uint16_t HttpServer::Port() const { return _server.Port(); }

void HttpServer::Start()
{
    CheckConfigurable();
    _started = true;
    _server.Start();
}

void HttpServer::Stop() { _server.Stop(); }

void HttpServer::OnConnected(const PtrConnection& connection)
{
    connection->SetContext(RequestParser(_limits));
}

void HttpServer::OnMessage(const PtrConnection& connection, Buffer* input)
{
    auto* parser = std::any_cast<RequestParser>(&connection->Context());
    if (!parser)
    {
        connection->Release();
        return;
    }
    while (true)
    {
        const ParseResult result = parser->Parse(*input);
        if (result.status == ParseStatus::NeedMore) return;
        if (result.status == ParseStatus::Error)
        {
            Response response;
            ErrorResponse(response, result.error_status);
            const std::string wire = response.Serialize(Request{}, false);
            connection->Send(wire.data(), wire.size());
            connection->Shutdown();
            return;
        }

        Request request = parser->TakeRequest();
        Response response;
        try { Dispatch(request, response); }
        catch (...)
        {
            response = Response{};
            ErrorResponse(response, 500);
            response.close = true;
        }
        if (response.body.size() > _limits.max_response_bytes)
        {
            response = Response{};
            ErrorResponse(response, 500);
            response.close = true;
        }
        const bool keep_alive = request.KeepAlive() && !response.close;
        const std::string wire = response.Serialize(request, keep_alive, request.method == "HEAD");
        connection->Send(wire.data(), wire.size());
        if (connection->PendingOutputBytes() > _limits.max_pending_output_bytes)
        {
            connection->Release(); // 对端不读取响应时限制用户态输出缓冲区增长。
            return;
        }
        if (!keep_alive)
        {
            connection->Shutdown();
            return;
        }
        if (input->ReadAbleSize() == 0) return;
    }
}

void HttpServer::Dispatch(const Request& request, Response& response)
{
    auto route = _routes.find({request.method, request.path});
    if (route == _routes.end() && request.method == "HEAD")
        route = _routes.find({"GET", request.path});
    if (route != _routes.end())
    {
        route->second(request, response);
        return;
    }
    if (_root_fd >= 0 && (request.method == "GET" || request.method == "HEAD"))
    {
        ServeStatic(request, response);
        if (response.status != 404) return;
    }
    std::string allowed;
    for (const auto& item : _routes)
    {
        if (item.first.second != request.path) continue;
        if (!allowed.empty()) allowed += ", ";
        allowed += item.first.first;
    }
    if (!allowed.empty())
    {
        ErrorResponse(response, 405);
        response.SetHeader("allow", allowed);
    }
    else ErrorResponse(response, 404);
}

void HttpServer::ServeStatic(const Request& request, Response& response)
{
    std::vector<std::string> segments;
    std::size_t start = 1;
    while (start < request.path.size())
    {
        const auto slash = request.path.find('/', start);
        const std::string part = request.path.substr(start, slash == std::string::npos ? slash : slash - start);
        if (part == "..") { ErrorResponse(response, 403); return; }
        if (!part.empty() && part != ".") segments.push_back(part);
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    if (segments.empty() || request.path.back() == '/') segments.push_back("index.html");

    int current = _root_fd;
    bool owns_current = false;
    for (std::size_t i = 0; i < segments.size(); ++i)
    {
        const bool last = i + 1 == segments.size();
        const int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | (last ? 0 : O_DIRECTORY);
        const int next = openat(current, segments[i].c_str(), flags);
        const int open_error = errno;
        if (owns_current) close(current);
        if (next < 0)
        {
            ErrorResponse(response, open_error == ELOOP || open_error == EACCES ? 403 : 404);
            return;
        }
        current = next;
        owns_current = true;
    }

    struct stat info{};
    if (fstat(current, &info) < 0 || !S_ISREG(info.st_mode))
    {
        close(current);
        ErrorResponse(response, 404);
        return;
    }
    if (info.st_size < 0 || static_cast<uint64_t>(info.st_size) > _limits.max_response_bytes)
    {
        close(current);
        ErrorResponse(response, 413);
        return;
    }
    std::string body(static_cast<std::size_t>(info.st_size), '\0');
    std::size_t read_bytes = 0;
    while (read_bytes < body.size())
    {
        const ssize_t n = read(current, body.data() + read_bytes, body.size() - read_bytes);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0)
        {
            close(current);
            ErrorResponse(response, 500);
            return;
        }
        read_bytes += static_cast<std::size_t>(n);
    }
    close(current);
    response.SetBody(std::move(body), MimeType(segments.back()));
}

} // namespace moudu::http
