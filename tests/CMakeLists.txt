add_executable(rpc_codec_test rpc_codec_test.cpp)
target_link_libraries(rpc_codec_test PRIVATE reactor::rpc)
foreach(scenario IN ITEMS golden fragmentation coalesced invalid_lengths malformed
        validation size_limits responses unknown_fields)
    add_test(NAME rpc_codec.${scenario} COMMAND rpc_codec_test ${scenario})
endforeach()
