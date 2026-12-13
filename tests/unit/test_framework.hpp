#pragma once

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace ichnos::test {

struct TestCase {
    std::string name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

inline int& failure_count() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) {
        registry().push_back({name, fn});
    }
};

inline void report_failure(const char* file, int line, const char* expr) {
    ++failure_count();
    std::cerr << file << ":" << line << ": FAILED: " << expr << '\n';
}

inline bool approx_equal(double a, double b, double eps = 1e-4) {
    return std::abs(a - b) <= eps;
}

inline int run_all() {
    int passed = 0;
    int failed = 0;
    for (const auto& tc : registry()) {
        const int before = failure_count();
        tc.fn();
        if (failure_count() == before) {
            ++passed;
        } else {
            ++failed;
            std::cerr << "  [FAIL] " << tc.name << '\n';
        }
    }
    std::cout << "Ichnos tests: " << passed << " passed, " << failed << " failed ("
              << registry().size() << " total)\n";
    return failed == 0 ? 0 : 1;
}

}  // namespace ichnos::test

#define ICHNOS_CONCAT_IMPL(a, b) a##b
#define ICHNOS_CONCAT(a, b) ICHNOS_CONCAT_IMPL(a, b)

#define TEST_CASE(name)                                                               \
    static void ICHNOS_CONCAT(ichnos_test_fn_, __LINE__)();                           \
    static ::ichnos::test::Registrar ICHNOS_CONCAT(ichnos_test_reg_, __LINE__)(       \
        name, &ICHNOS_CONCAT(ichnos_test_fn_, __LINE__));                             \
    static void ICHNOS_CONCAT(ichnos_test_fn_, __LINE__)()

#define CHECK(expr)                                                                   \
    do {                                                                              \
        if (!(expr)) {                                                                \
            ::ichnos::test::report_failure(__FILE__, __LINE__, #expr);                \
        }                                                                             \
    } while (false)

#define REQUIRE(expr)                                                                 \
    do {                                                                              \
        if (!(expr)) {                                                                \
            ::ichnos::test::report_failure(__FILE__, __LINE__, #expr);                \
            return;                                                                   \
        }                                                                             \
    } while (false)
