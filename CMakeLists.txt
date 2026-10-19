cmake_minimum_required(VERSION 3.16)

project(socket LANGUAGES CXX)

find_package(Threads REQUIRED)

add_executable(client
        client.cpp
        logger.cpp
        socket.cpp
        logger.h
        socket.h
)

add_executable(server
        server.cpp
        acceptor.cpp
        buffer.cpp
        channel.cpp
        connection.cpp
        eventloop.cpp
        logger.cpp
        loopthread.cpp
        poller.cpp
        socket.cpp
        tcpserver.cpp
        logger.h
        socket.h
        channel.h
)

target_compile_features(client PRIVATE cxx_std_17)
target_compile_features(server PRIVATE cxx_std_17)

target_link_libraries(client PRIVATE Threads::Threads)
target_link_libraries(server PRIVATE Threads::Threads)
