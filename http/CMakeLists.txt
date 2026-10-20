add_library(reactor_http STATIC http_codec.cpp http_server.cpp)
add_library(reactor::http ALIAS reactor_http)
target_include_directories(reactor_http PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>"
)
target_compile_features(reactor_http PUBLIC cxx_std_17)
set_target_properties(reactor_http PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(reactor_http PUBLIC reactor::net)
