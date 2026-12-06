#pragma once

// 自研 header-only 断言框架，零外部依赖。
// 每个测试源文件包含本头，main 中调用 MINI_TEST_REPORT 返回退出码。

#include <cmath>
#include <iostream>
#include <string>

namespace mini_test {

struct TestStats {
    int passed{0};
    int failed{0};
};

inline TestStats& stats() {
    static TestStats instance;
    return instance;
}

inline void check(bool condition, const char* expression, const char* file,
                  int line, const std::string& detail = std::string()) {
    if (condition) {
        stats().passed += 1;
        return;
    }
    stats().failed += 1;
    std::cerr << "[FAIL] " << file << ":" << line << " | " << expression;
    if (!detail.empty()) {
        std::cerr << " | " << detail;
    }
    std::cerr << std::endl;
}

inline int report(const char* suiteName) {
    std::cout << "[" << suiteName << "] 断言通过 " << stats().passed
              << "，失败 " << stats().failed << std::endl;
    return stats().failed == 0 ? 0 : 1;
}

}  // namespace mini_test

#define EXPECT_TRUE(expr) \
    ::mini_test::check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define EXPECT_FALSE(expr) \
    ::mini_test::check(!static_cast<bool>(expr), "!(" #expr ")", __FILE__, __LINE__)
#define EXPECT_EQ(lhs, rhs) \
    ::mini_test::check((lhs) == (rhs), #lhs " == " #rhs, __FILE__, __LINE__)
#define EXPECT_NE(lhs, rhs) \
    ::mini_test::check((lhs) != (rhs), #lhs " != " #rhs, __FILE__, __LINE__)
#define EXPECT_DOUBLE_EQ(lhs, rhs) \
    ::mini_test::check(std::fabs((lhs) - (rhs)) < 1e-9, \
                       #lhs " ~= " #rhs, __FILE__, __LINE__)
#define MINI_TEST_REPORT(name) ::mini_test::report(name)
