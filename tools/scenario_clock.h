#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <time.h>

namespace ignite {
using MicrosecondClock = uint64_t (*)();

inline uint64_t steadyMicroseconds() {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

inline MicrosecondClock simulatorClock(bool scenario) {
#if defined(CLOCK_THREAD_CPUTIME_ID) && !defined(_WIN32)
    // Require microsecond resolution for the 1 ms native-call limit. Select the
    // time base once: changing epochs during a dispatch would corrupt deadlines.
    timespec resolution{}, probe{};
    if (scenario && clock_getres(CLOCK_THREAD_CPUTIME_ID, &resolution) == 0 &&
        resolution.tv_sec == 0 && resolution.tv_nsec > 0 && resolution.tv_nsec <= 1000 &&
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &probe) == 0) {
        return []() -> uint64_t {
            timespec now{};
            if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0) {
                // This callback also runs inside Lua and in timing destructors.
                std::perror("Scenario thread CPU clock failed");
                std::exit(EXIT_FAILURE);
            }
            return uint64_t(now.tv_sec) * 1000000 + uint64_t(now.tv_nsec) / 1000;
        };
    }
#else
    // Windows thread accounting can be coarser than a dispatch even though
    // GetThreadTimes reports 100 ns units. Keep enforcing elapsed time there.
    (void)scenario;
#endif
    return steadyMicroseconds;
}
} // namespace ignite
