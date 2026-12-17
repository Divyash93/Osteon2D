// Minimal test framework: TEST(name) { CHECK(...); CHECK_NEAR(a, b, eps); }
#pragma once
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace test {
struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }
struct Reg { Reg(const char* n, std::function<void()> f) { cases().push_back({n, f}); } };
// A file in the repository, found from this header's own location, so the tests work from any current folder.
inline std::string repoPath(const std::string& rel) {
    std::string p = (std::filesystem::path(__FILE__).lexically_normal().parent_path().parent_path() / rel).lexically_normal().string();
    for (char& c : p) if (c == '\\') c = '/';
    return p;
}
// A scratch file in the system temp folder, so the tests never write into the current folder.
inline std::string tempPath(const std::string& name) {
    std::string p = (std::filesystem::temp_directory_path() / name).string();
    for (char& c : p) if (c == '\\') c = '/';
    return p;
}
inline void fail(const char* file, int line, const std::string& msg) {
    std::printf("    FAIL %s:%d: %s\n", file, line, msg.c_str());
    failures()++;
}
} // namespace test

#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST(name) \
    static void name(); \
    static test::Reg TEST_CAT(reg_, name)(#name, name); \
    static void name()
#define CHECK(cond) do { if (!(cond)) test::fail(__FILE__, __LINE__, #cond); } while (0)
#define CHECK_NEAR(a, b, eps) do { double _a = (a), _b = (b); if (!(std::fabs(_a - _b) <= (eps))) \
    test::fail(__FILE__, __LINE__, std::string(#a " = ") + std::to_string(_a) + " expected " + std::to_string(_b)); } while (0)
