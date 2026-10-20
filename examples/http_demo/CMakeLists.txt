add_executable(http_server server.cpp)
target_link_libraries(http_server PRIVATE reactor::http)
set_target_properties(http_server PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
