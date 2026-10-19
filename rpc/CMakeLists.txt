# Keep Protobuf discovery and generated sources out of the network-only build.
find_package(Protobuf 3.6 REQUIRED MODULE)
set(PROTOBUF_GENERATE_CPP_APPEND_PATH ON)
protobuf_generate_cpp(RPC_PROTO_SOURCES RPC_PROTO_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/../proto/rpc_envelope.proto"
)

add_library(reactor_rpc STATIC
    rpc_codec.cpp
    ${RPC_PROTO_SOURCES}
    ${RPC_PROTO_HEADERS}
)
add_library(reactor::rpc ALIAS reactor_rpc)
target_include_directories(reactor_rpc PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
)
target_link_libraries(reactor_rpc PUBLIC reactor::net protobuf::libprotobuf)
set_target_properties(reactor_rpc PROPERTIES CXX_EXTENSIONS OFF)
