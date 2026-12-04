#include "TestFramework.hpp"

int main() {
    int run = 0;
    for (const auto& t : testing::registry()) {
        const int before = testing::failures();
        t.fn();
        ++run;
        std::printf("%s %s\n", testing::failures() == before ? "[ ok ]" : "[FAIL]", t.name);
    }
    std::printf("\n%d tests, %d failed checks\n", run, testing::failures());
    return testing::failures() == 0 ? 0 : 1;
}
