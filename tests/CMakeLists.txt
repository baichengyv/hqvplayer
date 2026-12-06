# 目标环境测试构建：纯逻辑单测链接 xc_core，边界模块由桩替换。
enable_testing()

set(XC_CORE_TESTS
    test_media_profile
    test_profile_rules
    test_file_fingerprint
    test_lru_proxy_cache
    test_progress_mapper
    test_repair_policy
)

foreach(test_name IN LISTS XC_CORE_TESTS)
    add_executable(${test_name} "${CMAKE_CURRENT_SOURCE_DIR}/${test_name}.cpp")
    target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${test_name} PRIVATE xc_core)
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()
