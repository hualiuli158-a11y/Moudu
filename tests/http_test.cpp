#include "http/http_codec.h"
#include "http/http_server.h"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
using namespace moudu::http;

void Check(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

void ParserFragments()
{
    RequestParser parser;
    Buffer input;
    input.WriteStringAndPush("POST /echo?x=1 HTTP/1.1\r\nHost: local\r\nContent-Length: 5\r\n\r\nhe");
    Check(parser.Parse(input).status == ParseStatus::NeedMore, "partial body was accepted");
    input.WriteStringAndPush("lloGET /health HTTP/1.1\r\nHost: local\r\n\r\n");
    Check(parser.Parse(input).status == ParseStatus::Complete, "fragmented request was not completed");
    const Request first = parser.TakeRequest();
    Check(first.method == "POST" && first.path == "/echo" && first.query == "x=1" &&
          first.body == "hello" && first.KeepAlive(), "fragmented request parsed incorrectly");
    Check(parser.Parse(input).status == ParseStatus::Complete, "pipelined request was lost");
    const Request second = parser.TakeRequest();
    Check(second.method == "GET" && second.path == "/health" && second.body.empty(),
          "pipelined request parsed incorrectly");
    Check(input.ReadAbleSize() == 0, "parser consumed too much or too little input");

    Response response;
    response.SetBody("hello");
    const std::string head = response.Serialize(second, true, true);
    Check(head.find("content-length: 5\r\n") != std::string::npos &&
          head.find("\r\n\r\nhello") == std::string::npos, "HEAD response framing is wrong");
}

void ParserChunked()
{
    RequestParser parser;
    Buffer input;
    input.WriteStringAndPush("POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWi");
    Check(parser.Parse(input).status == ParseStatus::NeedMore, "partial chunk was accepted");
    input.WriteStringAndPush("ki\r\n5;ext=value\r\npedia\r\n0\r\nX-Trace: yes\r\n\r\n");
    Check(parser.Parse(input).status == ParseStatus::Complete, "chunked body was not completed");
    Check(parser.TakeRequest().body == "Wikipedia", "chunked body was decoded incorrectly");
}

int ErrorFor(const std::string& request, Limits limits = {})
{
    RequestParser parser(limits);
    Buffer input;
    input.WriteStringAndPush(request);
    const ParseResult result = parser.Parse(input);
    Check(result.status == ParseStatus::Error, "expected HTTP parse error");
    return result.error_status;
}

void ParserRejects()
{
    Check(ErrorFor("GET / HTTP/1.1\r\n\r\n") == 400, "missing Host was accepted");
    Check(ErrorFor("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n") == 400,
          "negative Content-Length was accepted");
    Check(ErrorFor("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\nTransfer-Encoding: chunked\r\n\r\n") == 400,
          "conflicting message framing was accepted");
    Check(ErrorFor("GET / HTTP/1.1\nHost: x\n\n") == 400, "LF-only request was accepted");
    Check(ErrorFor("GET / HTTP/1.1\r\nHost: x\r\nHost: y\r\n\r\n") == 400,
          "duplicate Host was accepted");
    Response response;
    bool rejected_header = false;
    try { response.SetHeader("x-demo", "bad\r\nheader"); }
    catch (const std::invalid_argument&) { rejected_header = true; }
    Check(rejected_header, "response header injection was accepted");
    Check(ErrorFor("POST / HTTP/1.1\r\nHost: x\r\nExpect: 100-continue\r\n\r\n") == 417,
          "unsupported Expect was accepted");
    Check(ErrorFor("GET /%2fetc HTTP/1.1\r\nHost: x\r\n\r\n") == 400,
          "encoded slash was accepted");
    Limits limits;
    limits.max_body_bytes = 3;
    Check(ErrorFor("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\n", limits) == 413,
          "oversized body was accepted");
    limits = Limits{};
    limits.max_header_bytes = 12;
    Check(ErrorFor("GET / HTTP/1.1\r\nHost: long-host\r\n\r\n", limits) == 431,
          "oversized headers were accepted");
}

void SendAll(int fd, const std::string& data)
{
    std::size_t sent = 0;
    while (sent < data.size())
    {
        const ssize_t n = send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        Check(n > 0, "client send failed");
        sent += static_cast<std::size_t>(n);
    }
}

int Connect(uint16_t port)
{
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    Check(fd >= 0, "client socket failed");
    timeval timeout{};
    timeout.tv_sec = 2;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
    {
        close(fd);
        throw std::runtime_error("client connect failed");
    }
    return fd;
}

struct WireResponse
{
    int status = 0;
    std::string headers;
    std::string body;
};

WireResponse ReadResponse(int fd, std::string& pending, bool head_only = false)
{
    char chunk[4096];
    std::size_t boundary;
    while ((boundary = pending.find("\r\n\r\n")) == std::string::npos)
    {
        const ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
        Check(n > 0, "response headers were incomplete");
        pending.append(chunk, static_cast<std::size_t>(n));
    }
    const std::string headers = pending.substr(0, boundary + 4);
    const auto space = headers.find(' ');
    Check(space != std::string::npos, "response status line missing");
    const int status = std::stoi(headers.substr(space + 1, 3));
    const auto length_pos = headers.find("content-length: ");
    Check(length_pos != std::string::npos, "response Content-Length missing");
    const std::size_t content_length = std::stoul(headers.substr(length_pos + 16));
    const std::size_t total = boundary + 4 + (head_only ? 0 : content_length);
    while (pending.size() < total)
    {
        const ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
        Check(n > 0, "response body was incomplete");
        pending.append(chunk, static_cast<std::size_t>(n));
    }
    WireResponse response{status, headers, pending.substr(boundary + 4, head_only ? 0 : content_length)};
    pending.erase(0, total);
    return response;
}

template<class Configure, class Client>
void WithServer(Configure configure, Client client)
{
    HttpServer server(0, "127.0.0.1");
    configure(server);
    const uint16_t port = server.Port();
    std::exception_ptr client_error;
    std::thread worker([&]
    {
        try { client(port); }
        catch (...) { client_error = std::current_exception(); }
        server.Stop();
    });
    server.Start();
    worker.join();
    if (client_error) std::rethrow_exception(client_error);
}

void ServerRoutes()
{
    WithServer([](HttpServer& server)
    {
        server.SetThreadCount(2);
        server.Get("/health", [](const Request&, Response& response) { response.SetBody("ok\n"); });
        server.Post("/echo", [](const Request& request, Response& response)
        {
            response.SetBody(request.body);
        });
    }, [](uint16_t port)
    {
        const int fd = Connect(port);
        std::string pending;
        SendAll(fd, "POST /echo HTTP/1.1\r\nHost: local\r\nContent-Length: 5\r\n\r\nhe");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        SendAll(fd, "lloGET /health HTTP/1.1\r\nHost: local\r\n\r\n");
        const auto first = ReadResponse(fd, pending);
        const auto second = ReadResponse(fd, pending);
        Check(first.status == 200 && first.body == "hello", "POST route response is wrong");
        Check(second.status == 200 && second.body == "ok\n", "pipelined GET response is wrong");
        SendAll(fd, "HEAD /health HTTP/1.1\r\nHost: local\r\nConnection: close\r\n\r\n");
        const auto head = ReadResponse(fd, pending, true);
        Check(head.status == 200 && head.headers.find("content-length: 3") != std::string::npos &&
              head.body.empty(), "HEAD route response is wrong");
        char byte;
        Check(recv(fd, &byte, 1, 0) == 0, "connection did not close after Connection: close");
        close(fd);

        const int old = Connect(port);
        pending.clear();
        SendAll(old, "GET /health HTTP/1.0\r\n\r\n");
        const auto old_response = ReadResponse(old, pending);
        Check(old_response.status == 200 &&
              old_response.headers.find("connection: close") != std::string::npos,
              "HTTP/1.0 connection was kept alive by default");
        Check(recv(old, &byte, 1, 0) == 0, "HTTP/1.0 connection did not close");
        close(old);

        const int wrong_method = Connect(port);
        pending.clear();
        SendAll(wrong_method, "PUT /health HTTP/1.1\r\nHost: local\r\nConnection: close\r\n\r\n");
        const auto method_response = ReadResponse(wrong_method, pending);
        Check(method_response.status == 405 && method_response.headers.find("allow: GET") != std::string::npos,
              "route method mismatch did not return 405");
        close(wrong_method);

        std::atomic<bool> concurrent_ok{true};
        std::vector<std::thread> clients;
        for (int i = 0; i < 8; ++i)
        {
            clients.emplace_back([&]
            {
                try
                {
                    const int peer = Connect(port);
                    std::string queued;
                    for (int n = 0; n < 5; ++n)
                        SendAll(peer, "GET /health HTTP/1.1\r\nHost: local\r\n\r\n");
                    for (int n = 0; n < 5; ++n)
                        Check(ReadResponse(peer, queued).body == "ok\n", "concurrent response was wrong");
                    close(peer);
                }
                catch (...) { concurrent_ok.store(false); }
            });
        }
        for (auto& peer : clients) peer.join();
        Check(concurrent_ok.load(), "concurrent clients failed");
    });
}

void ServerChunkedAndErrors()
{
    WithServer([](HttpServer& server)
    {
        server.Post("/echo", [](const Request& request, Response& response)
        {
            response.SetBody(request.body);
        });
    }, [](uint16_t port)
    {
        int fd = Connect(port);
        std::string pending;
        SendAll(fd, "POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n"
                    "5\r\nhello\r\n0\r\n\r\n");
        Check(ReadResponse(fd, pending).body == "hello", "chunked request failed end to end");
        close(fd);

        fd = Connect(port);
        pending.clear();
        SendAll(fd, "POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n");
        Check(ReadResponse(fd, pending).status == 400, "malformed request did not receive 400");
        close(fd);
    });
}

void ServerStatic()
{
    const auto root = std::filesystem::temp_directory_path() /
                      ("moudu-http-test-" + std::to_string(getpid()));
    std::filesystem::create_directories(root);
    {
        std::ofstream file(root / "index.html", std::ios::binary);
        file << "<h1>home</h1>";
    }
    std::filesystem::create_symlink("/etc/passwd", root / "escape");
    try
    {
        WithServer([&](HttpServer& server) { server.SetDocumentRoot(root.string()); }, [](uint16_t port)
        {
            const int fd = Connect(port);
            std::string pending;
            SendAll(fd, "GET / HTTP/1.1\r\nHost: x\r\n\r\n");
            const auto page = ReadResponse(fd, pending);
            Check(page.status == 200 && page.body == "<h1>home</h1>" &&
                  page.headers.find("text/html") != std::string::npos, "static index response is wrong");
            SendAll(fd, "GET /escape HTTP/1.1\r\nHost: x\r\n\r\n");
            Check(ReadResponse(fd, pending).status == 403, "static symlink escaped the root");
            SendAll(fd, "GET /%2e%2e/etc/passwd HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
            Check(ReadResponse(fd, pending).status == 403, "static traversal escaped the root");
            close(fd);
        });
    }
    catch (...)
    {
        std::filesystem::remove_all(root);
        throw;
    }
    std::filesystem::remove_all(root);
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2, "expected one test scenario");
        const std::string scenario = argv[1];
        if (scenario == "fragments") ParserFragments();
        else if (scenario == "chunked") ParserChunked();
        else if (scenario == "rejects") ParserRejects();
        else if (scenario == "server_routes") ServerRoutes();
        else if (scenario == "server_chunked_errors") ServerChunkedAndErrors();
        else if (scenario == "server_static") ServerStatic();
        else throw std::runtime_error("unknown test scenario");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
