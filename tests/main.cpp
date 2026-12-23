#include "Test.h"
#include <cstdlib>
#include <filesystem>
int main() {
#ifdef _WIN32
    // The tests open and save projects: their settings and recent files go to a folder of their own, never to the real ones.
    const std::filesystem::path data = std::filesystem::temp_directory_path() / "osteon_test_data";
    std::error_code ec;
    std::filesystem::create_directories(data, ec);
    _wputenv_s(L"OSTEON_DATA_DIR", data.c_str());
#endif
    int failedCases = 0;
    setvbuf(stdout, nullptr, _IONBF, 0); // unbuffered: if a test crashes, everything before it is still on screen
    for (auto& c : test::cases()) {
        std::printf("[ .. ] %s\r", c.name); // the name is visible while the test runs, so a crash shows which one
        int before = test::failures();
        c.fn();
        bool ok = test::failures() == before;
        if (!ok) failedCases++;
        std::printf("%s %s\n", ok ? "[ OK ]" : "[FAIL]", c.name);
    }
    std::printf("\n%zu tests, %d failed\n", test::cases().size(), failedCases);
    return failedCases ? 1 : 0;
}
