set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output/tests)
add_executable(easylog_test
        test_easylog.cpp
        main.cpp
        )
add_test(NAME easylog_test COMMAND easylog_test)
add_test(NAME easylog_critical_exit COMMAND easylog_test --critical)
set_tests_properties(easylog_critical_exit PROPERTIES WILL_FAIL TRUE TIMEOUT 10)
target_compile_definitions(easylog_test PRIVATE STRUCT_PACK_ENABLE_UNPORTABLE_TYPE)

