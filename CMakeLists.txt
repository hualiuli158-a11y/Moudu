cmake_minimum_required(VERSION 3.16)

project(Moudu LANGUAGES CXX)

option(REACTOR_BUILD_RPC "Build the Protobuf RPC library" ON)
option(REACTOR_BUILD_EXAMPLES "Build the Echo and RPC codec examples" ON)
include(CTest)

add_subdirectory(net)

if(REACTOR_BUILD_RPC)
    add_subdirectory(rpc)
endif()

if(REACTOR_BUILD_EXAMPLES)
    add_subdirectory(examples/echo)
    if(REACTOR_BUILD_RPC)
        add_subdirectory(examples/rpc_demo)
    endif()
endif()

if(BUILD_TESTING AND REACTOR_BUILD_RPC)
    add_subdirectory(tests)
endif()
