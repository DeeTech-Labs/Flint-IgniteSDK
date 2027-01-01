#include "spark_screen.h"
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;
using namespace flint;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __LINE__ << ": " #condition "\n";                                         \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

static void exercise(const fs::path &store, const char *factory, const char *package,
    const fs::path &output, bool ru) {
    // Start above the 32-bit millisecond range, without setting a wall clock.
    uint64_t now = 5000000000ULL;
    unsigned signals = 0;
    Error audio = Error::ok;
    Platform platform;
    platform.monotonic = [&] { return now; };
    platform.beep = [&](unsigned hz, unsigned ms) {
        CHECK(hz == 1600 && ms == 300);
        ++signals;
        return audio;
    };
    Core core(store.string(), factory, platform);
    CHECK(core.begin() == Error::ok);
    fs::copy_file(package, core.packages().staging());
    std::string id;
    CHECK(
        core.packages().commit(core.packages().staging(), id) == Error::ok && id == "flint.timer");
    Writer locale;
    locale.n(unsigned(Role::locale), 1);
    locale.text(ru ? "system.locale-ru/ru" : "system.locale/en");
    Session session{true, true, 1};
    CHECK(u16(core.handle({Method::role_set, 1, false, locale.data}, session).payload.data()) == 0);
    CHECK(core.launch(id, "main") == Error::ok);
    auto &runtime = core.runtime();
    size_t peak = 0;
    uint32_t instructions = 0;
    const auto tick = [&](uint64_t elapsed = 0) {
        now += elapsed;
        core.tick();
        if (core.lastLogicError() != Error::ok)
            std::cerr << "Core error " << unsigned(core.lastLogicError()) << " at " << now << '\n';
        CHECK(core.lastLogicError() == Error::ok && runtime.manifest().id == id);
        CHECK(runtime.logicPeak() + runtime.nativePeakEstimate() <= 49152);
        peak = std::max(peak, runtime.logicPeak());
        instructions = std::max(instructions, runtime.diagnostic().instructions);
    };
    const auto post = [&](InputKind kind, int x = 0, int y = 0, uint8_t pointer = 0) {
        CHECK(core.postInput({kind, 0, runtime.generation(), int16_t(x), int16_t(y), pointer,
                  now}) == Error::ok);
    };
    const auto tap = [&](int x, int y) {
        post(InputKind::touch_down, x, y);
        post(InputKind::touch_up, x, y);
        tick();
    };
    const auto frame = [&](std::string_view expected, std::string name = "") {
        FlintRender::Scene scene;
        CHECK(core.scene(scene) == Error::ok && scene.valid && scene.width == 280 &&
            scene.height == 240);
        bool found = false;
        for (unsigned i = 0; i < scene.count; ++i) {
            const auto &op = scene.ops[i];
            if (op.kind != FlintRender::Text)
                continue;
            const std::string_view text(
                reinterpret_cast<const char *>(scene.data + op.offset), op.length);
            CHECK(!text.empty() && text != "—");
            found |= text == expected;
            const auto b = FlintRender::bounds(scene, op);
            CHECK(b.x >= 5 && b.x + b.w <= 275 && b.y >= 6 && b.y + b.h <= 212);
        }
        if (!found)
            std::cerr << "Missing " << expected << " in " << name << '\n';
        CHECK(found);
        if (name.empty())
            return;
        std::vector<uint16_t> pixels(280 * 240);
        FlintRender::Canvas canvas(pixels.data(), 280, 240);
        core.paint(scene, canvas);
        CHECK(clearSparkCorners(canvas, scene.ops[0].color));
        std::ofstream image(output / ((ru ? "ru-" : "en-") + name + ".ppm"), std::ios::binary);
        image << "P6\n280 240\n255\n";
        for (const auto p : pixels) {
            const char rgb[]{char((p >> 11) * 255 / 31), char(((p >> 5) & 63) * 255 / 63),
                char((p & 31) * 255 / 31)};
            image.write(rgb, 3);
        }
        CHECK(image.good());
    };
    tick();
    frame("05:00", "ready");
    CHECK(runtime.nextWake() == UINT64_MAX);

    // A slip, second contact, cancellation or loss of focus must not start a countdown.
    post(InputKind::touch_down, 190, 190);
    tick();
    frame("05:00", "pressed");
    post(InputKind::touch_move, 60, 190);
    post(InputKind::touch_up, 190, 190);
    post(InputKind::touch_down, 190, 190);
    post(InputKind::touch_up, 190, 190, 1);
    post(InputKind::touch_cancel);
    post(InputKind::touch_down, 190, 190);
    post(InputKind::focus_lost);
    post(InputKind::focus_gained);
    post(InputKind::touch_up, 190, 190);
    tick();
    CHECK(runtime.nextWake() == UINT64_MAX);
    frame(ru ? "Старт" : "Start");
    // A cancellation for another pointer must not erase the primary finger's press.
    post(InputKind::touch_down, 248, 75);
    post(InputKind::touch_cancel, 248, 75, 1);
    post(InputKind::touch_up, 248, 75);
    tick();
    frame("06:00");
    post(InputKind::touch_down, 62, 190);
    tick();
    frame("06:00", "reset-down");
    post(InputKind::touch_up, 62, 190);
    tick();
    // Fill the input queue with complete tap pairs in one dispatch.
    for (int i = 0; i < 8; ++i) {
        post(InputKind::touch_down, 248, 75);
        post(InputKind::touch_up, 248, 75);
    }
    tick();
    frame("13:00");
    tap(62, 190);
    frame("05:00");
    for (int i = 0; i < 8; ++i) {
        int x = i % 2 ? 62 : 190;
        post(InputKind::touch_down, x, 190);
        post(InputKind::touch_up, x, 190);
    }
    tick();
    CHECK(runtime.nextWake() == UINT64_MAX);
    tap(107, 130);
    frame("01:00");
    tap(237, 130);
    frame("15:00");
    tap(172, 130);
    frame("05:00");
    tap(42, 130);
    tap(248, 75);
    frame("01:30");
    tap(180, 75);
    tap(32, 75);
    frame("01:29", "seconds");
    tap(190, 190);
    CHECK(runtime.nextWake() == now + 1000);
    tick(45750);
    frame("00:44", "running");
    CHECK(runtime.nextWake() == now + 250);
    tap(190, 190);
    CHECK(runtime.nextWake() == UINT64_MAX);
    tick(86400000);
    frame(ru ? "Продолжить" : "Resume", "paused");
    tap(190, 190);
    CHECK(runtime.nextWake() == now + 250);
    tick(43249);
    CHECK(signals == 0 && runtime.nextWake() == now + 1);
    frame("00:01");
    // Release arrives at the deadline, before the scheduled Lua update.
    post(InputKind::touch_down, 190, 190);
    post(InputKind::touch_up, 190, 190);
    tick(1);
    frame("00:00", "done");
    CHECK(signals == 1 && runtime.nextWake() == UINT64_MAX);
    tick(90000);
    CHECK(signals == 1);
    tap(190, 190);
    frame("01:29");
    tick(1000);
    tap(62, 190);
    frame("01:29");
    CHECK(runtime.nextWake() == UINT64_MAX);

    tap(42, 130);
    tap(99, 75);
    tap(32, 75);
    tap(180, 75);
    tap(32, 75);
    frame("00:01", "minimum");
    post(InputKind::touch_down, 34, 75);
    tick();
    frame("00:01", "minimum-down");
    post(InputKind::touch_up, 34, 75);
    tick();
    tap(230, 22);
    tap(190, 190);
    tick(7777);
    CHECK(signals == 2 && runtime.nextWake() == now + 223);
    frame("00:01", "repeat");
    CHECK(runtime.suspend() == Error::ok);
    tick(3000);
    CHECK(signals == 2);
    audio = Error::not_supported;
    CHECK(runtime.resume() == Error::ok);
    tick();
    CHECK(signals == 3 && runtime.nextWake() == now + 223);
    tap(230, 22);
    tick(223);
    CHECK(signals == 4 && runtime.nextWake() == UINT64_MAX);
    frame(ru ? "00:01  ·  Без звука" : "00:01  ·  No sound", "silent");

    tap(62, 190);
    tap(99, 75);
    for (int i = 0; i < 101; ++i)
        tap(248, 75);
    frame("99:59", "maximum");
    post(InputKind::touch_down, 246, 75);
    tick();
    frame("99:59", "maximum-down");
    post(InputKind::touch_up, 246, 75);
    tick();
    tap(190, 190);
    for (int i = 0; i < 5999; ++i)
        tick(1000);
    frame("00:00");
    CHECK(signals == 5 && peak > 0 && peak <= 32768);
    CHECK(instructions > 0 && instructions <= 4096);
    std::cout << (ru ? "ru" : "en") << " peak Lua bytes " << peak << " max observed instructions "
              << instructions << '\n';

    // Going home ends the foreground instance. No delayed alert or restored countdown.
    tap(190, 190);
    post(InputKind::touch_down, 130, 235);
    post(InputKind::touch_up, 130, 135);
    core.tick();
    CHECK(runtime.manifest().id == "system.clock");
    now += 6000000;
    core.tick();
    CHECK(signals == 5 && core.launch(id, "main") == Error::ok);
    frame("05:00");
    CHECK(runtime.nextWake() == UINT64_MAX);

    // The monotonic API rejects values that cannot be represented as a Lua integer.
    now = uint64_t(INT64_MAX) + 1;
    post(InputKind::press);
    post(InputKind::release);
    tick();
    frame(ru ? "Ошибка" : "Error", "error");
    CHECK(runtime.nextWake() == UINT64_MAX && signals == 5);
}

int main(int argc, char **argv) {
    CHECK(argc == 5);
    for (bool ru : {false, true})
        exercise(fs::path(argv[1]) / (ru ? "ru" : "en"), argv[2], argv[3], argv[4], ru);
}
