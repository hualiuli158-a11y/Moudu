cmake_minimum_required(VERSION 3.16)

project(Moudu LANGUAGES CXX)

option(REACTOR_BUILD_RPC "Build the Protobuf RPC library" ON)
option(REACTOR_BUILD_HTTP "Build the HTTP/1.1 server library" ON)
option(REACTOR_BUILD_EXAMPLES "Build the Echo, HTTP, and RPC codec examples" ON)
include(CTest)

add_subdirectory(net)

if(REACTOR_BUILD_HTTP)
    add_subdirectory(http)
endif()

if(REACTOR_BUILD_RPC)
    add_subdirectory(rpc)
endif()

if(REACTOR_BUILD_EXAMPLES)
    add_subdirectory(examples/echo)
    if(REACTOR_BUILD_HTTP)
        add_subdirectory(examples/http_demo)
    endif()
    if(REACTOR_BUILD_RPC)
        add_subdirectory(examples/rpc_demo)
    endif()
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
