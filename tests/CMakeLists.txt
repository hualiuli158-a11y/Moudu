add_executable(net_core_test net_core_test.cpp)
target_link_libraries(net_core_test PRIVATE reactor::net)
foreach(scenario IN ITEMS buffer_lines loop_thread_ready poller_registration channel_dispatch
        direct_send callback_thread accept_fd_exhaustion timer_one_shot timer_cancel timer_repeat
        timer_connection_idle)
    add_test(NAME net.${scenario} COMMAND net_core_test ${scenario})
endforeach()

if(REACTOR_BUILD_HTTP)
    add_executable(http_test http_test.cpp)
    target_link_libraries(http_test PRIVATE reactor::http)
    foreach(scenario IN ITEMS fragments chunked rejects server_routes server_chunked_errors server_static)
        add_test(NAME http.${scenario} COMMAND http_test ${scenario})
    endforeach()
endif()

if(REACTOR_BUILD_RPC)
    add_executable(rpc_codec_test rpc_codec_test.cpp)
    target_link_libraries(rpc_codec_test PRIVATE reactor::rpc)
    foreach(scenario IN ITEMS golden fragmentation coalesced invalid_lengths malformed
            validation size_limits responses unknown_fields)
        add_test(NAME rpc_codec.${scenario} COMMAND rpc_codec_test ${scenario})
    endforeach()
endif()
