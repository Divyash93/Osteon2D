#include "Test.h"
int main() {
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
