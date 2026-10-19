# Preserve the original target names for existing CLion run configurations.
add_executable(server server.cpp)
add_executable(client client.cpp)
target_link_libraries(server PRIVATE reactor::net)
target_link_libraries(client PRIVATE reactor::net)

# Keep executable paths at build/server and build/client after the directory move.
set_target_properties(server client PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
