#include "http/http_server.h"

#include <chrono>
#include <iostream>

int main(int argc, char** argv)
{
    try
    {
        using namespace std::chrono_literals;
        moudu::http::HttpServer server(8080);
        server.SetThreadCount(2);
        server.SetIdleTimeout(30s);
        server.Get("/health", [](const moudu::http::Request&, moudu::http::Response& response)
        {
            response.SetBody("ok\n");
        });
        server.Post("/echo", [](const moudu::http::Request& request, moudu::http::Response& response)
        {
            response.SetBody(request.body);
        });
        if (argc > 1) server.SetDocumentRoot(argv[1]);
        std::cout << "HTTP server listening on port 8080\n";
        server.Start();
    }
    catch (const std::exception& error)
    {
        std::cerr << "HTTP server failed: " << error.what() << '\n';
        return 1;
    }
}
