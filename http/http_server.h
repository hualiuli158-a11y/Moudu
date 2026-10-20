#ifndef MOUDU_HTTP_SERVER_H
#define MOUDU_HTTP_SERVER_H

#include "http_codec.h"
#include "net/tcpserver.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <utility>

namespace moudu::http {

class HttpServer
{
public:
    using Handler = std::function<void(const Request&, Response&)>;

    explicit HttpServer(uint16_t port, const std::string& ip = "0.0.0.0");
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    void SetThreadCount(int count);
    void SetIdleTimeout(std::chrono::milliseconds timeout);
    void SetLimits(Limits limits);
    void SetDocumentRoot(const std::string& directory);
    void Handle(std::string method, std::string path, Handler handler);
    void Get(std::string path, Handler handler);
    void Post(std::string path, Handler handler);
    void Put(std::string path, Handler handler);
    void Delete(std::string path, Handler handler);

    uint16_t Port() const;
    void Start(); // 在构造 HttpServer 的线程调用；阻塞直到 Stop 完成。
    void Stop();  // 可从其他线程调用。

private:
    void CheckConfigurable() const;
    void OnConnected(const PtrConnection& connection);
    void OnMessage(const PtrConnection& connection, Buffer* input);
    void Dispatch(const Request& request, Response& response);
    void ServeStatic(const Request& request, Response& response);

    TcpServer _server;
    Limits _limits;
    std::map<std::pair<std::string, std::string>, Handler> _routes;
    int _root_fd = -1;
    std::thread::id _owner_thread;
    bool _started = false;
};

} // namespace moudu::http

#endif // MOUDU_HTTP_SERVER_H
