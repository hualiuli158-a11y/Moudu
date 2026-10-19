add_executable(rpc_codec_demo codec_demo.cpp)
target_link_libraries(rpc_codec_demo PRIVATE reactor::rpc)
set_target_properties(rpc_codec_demo PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
