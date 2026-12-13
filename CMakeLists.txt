cmake_minimum_required(VERSION 3.16)

project(Moudu LANGUAGES CXX)

option(REACTOR_BUILD_HTTP "Build the HTTP/1.1 server library" ON)
option(REACTOR_BUILD_EXAMPLES "Build the Echo and HTTP examples" ON)
option(MOUDU_ENABLE_ASAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(MOUDU_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
include(CTest)

if(MOUDU_ENABLE_ASAN AND MOUDU_ENABLE_TSAN)
    message(FATAL_ERROR "MOUDU_ENABLE_ASAN and MOUDU_ENABLE_TSAN cannot be enabled together")
endif()

if(MOUDU_ENABLE_ASAN)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Wpedantic)
    add_link_options(-fsanitize=address,undefined)
elseif(MOUDU_ENABLE_TSAN)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer -Wall -Wextra -Wpedantic)
    add_link_options(-fsanitize=thread)
endif()

add_subdirectory(net)

if(REACTOR_BUILD_HTTP)
    add_subdirectory(http)
endif()

if(REACTOR_BUILD_EXAMPLES)
    add_subdirectory(examples/echo)
    if(REACTOR_BUILD_HTTP)
        add_subdirectory(examples/http_demo)
    endif()
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
