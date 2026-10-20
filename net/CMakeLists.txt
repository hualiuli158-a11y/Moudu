cmake_minimum_required(VERSION 3.16)

# This directory can also be configured directly with: cmake -S net -B build-net
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(reactor_net LANGUAGES CXX)
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "reactor_net requires Linux (epoll/eventfd). Use WSL or a Linux toolchain.")
endif()

find_package(Threads REQUIRED)

add_library(reactor_net STATIC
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
    timerwheel.cpp
)
add_library(reactor::net ALIAS reactor_net)

# Consumers use #include "net/tcpserver.h"; headers inside net keep local includes.
target_include_directories(reactor_net PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>"
)
target_compile_features(reactor_net PUBLIC cxx_std_17)
set_target_properties(reactor_net PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(reactor_net PUBLIC Threads::Threads)
