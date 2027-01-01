#include "../tools/scenario_clock.h"
#include <flint/service_runtime.h>
#include <iostream>
#include <thread>

using namespace flint;

namespace {
struct Probe {
    ignite::MicrosecondClock clock;
    bool busy{};
    unsigned calls{};
};

bool dispatch(Probe &probe, Error expected) {
    AppHost host;
    host.context = &probe;
    host.enabled = true;
    host.kind = ExecutionKind::service;
    host.microseconds = [](void *p) { return static_cast<Probe *>(p)->clock(); };
    host.ipc = [](void *p, const IpcRequest &, IpcReply &) {
        auto &probe = *static_cast<Probe *>(p);
        ++probe.calls;
        if (probe.busy) {
            const auto start = probe.clock();
            while (probe.clock() - start < 3000) {
            }
        } else {
            // Suspend only this thread, well beyond both service limits.
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return Error::ok;
    };

    LuaApp app;
    constexpr auto script = "return {event=function() ignite.ipc.send('main','test',1) end}";
    if (app.loadService(script, 48 * 1024, 4096, host) != Error::ok)
        return false;
    const BackgroundPolicy limits;
    if (app.beginTick(0,
            {limits.quantumInstructions, limits.quantumNativeCalls,
                probe.clock() + limits.callbackWallUs, limits.nativeWallUs}) != Error::ok)
        return false;
    const auto result = app.event("start", 0);
    const auto nativeUs = app.usage().maxNativeUs;
    app.endTick();
    return result == expected && probe.calls == 1 &&
        (nativeUs > limits.nativeWallUs) == (expected == Error::execution_limit);
}
} // namespace

int main() {
    const auto clock = ignite::simulatorClock(true);
    if (ignite::simulatorClock(false) != ignite::steadyMicroseconds)
        return 1;
    const bool cpu = clock != ignite::steadyMicroseconds;
#if defined(CLOCK_THREAD_CPUTIME_ID) && !defined(_WIN32)
    timespec resolution{}, sample{};
    if (clock_getres(CLOCK_THREAD_CPUTIME_ID, &resolution) == 0 && resolution.tv_sec == 0 &&
        resolution.tv_nsec > 0 && resolution.tv_nsec <= 1000 &&
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &sample) == 0 && !cpu)
        return 1;
#endif
    if (!cpu) {
        // A fallback host may preempt us even before the native call starts.
        const auto start = clock();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return clock() - start > BackgroundPolicy{}.callbackWallUs ? 0 : 1;
    }
    Probe paused{clock}, busy{clock, true};
    if (!dispatch(paused, Error::ok) || !dispatch(busy, Error::execution_limit)) {
        std::cerr << "Service budget mismatch using thread CPU time\n";
        return 1;
    }
}
