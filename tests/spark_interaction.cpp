#include "spark_screen.h"
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>

using namespace flint;
namespace fs = std::filesystem;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __LINE__ << ": " #condition "\n";                                         \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

int main(int argc, char **argv) {
    CHECK(argc == 6);
    const fs::path store(argv[1]), output(argv[4]);
    const bool ru = std::string_view(argv[5]) == "ru";
    fs::create_directories(store);
    fs::create_directories(output);
    constexpr size_t alarmBytes = 152;   // FLA2, three records plus header and CRC.
    constexpr uint64_t due = 1793592000; // Monday, 07:00 UTC+3.
#ifndef FLINT_ENABLE_LUA
    // A schedule persisted by the Lua editor must still ring on a declarative-only host.
    Writer data;
    data.n(0x32414c46);
    data.n(420, 2);
    data.n(0, 1);
    data.n(1, 1);
    data.n(due / 86400);
    data.data.resize(alarmBytes - 4);
    data.n(crc32(data.data));
    CHECK(writeAtomic((store / "alarms.bin").string(), data.data));
#endif
    Platform p;
    uint64_t at = 1000;
    unsigned tones = 0, rejects = 0;
    bool muted = false;
    Platform::PairingPrompt prompt;
    p.capabilities |= CapTouchEvents;
    p.background.maxServices = 2;
    p.background.memoryBytes = 131072;
    p.system_ui = p.read_only_factory = true;
    p.monotonic = [&] { return at; };
    p.microseconds = [&] { return at * 1000; };
    p.rtc_read = [](uint64_t &epoch) {
        epoch = due - 10;
        return Error::ok;
    };
    p.beep = [&](unsigned, unsigned) {
        ++tones;
        return Error::ok;
    };
    p.brightness_apply = [](unsigned) { return Error::ok; };
    p.mute_apply = [&](bool value) {
        muted = value;
        return Error::ok;
    };
    p.pairing_prompt = [&] { return prompt; };
    p.pairing = [&](std::string_view command) {
        if (command == "reject")
            ++rejects;
        return Bytes{1};
    };
    Core core(store.string(), argv[2], p);
    CHECK(core.begin() == Error::ok);
    core.tick();
    auto &packages = core.packages();
    fs::copy_file(argv[3], packages.staging());
    std::string dusk;
    CHECK(packages.commit(packages.staging(), dusk) == Error::ok && dusk == "flint.face.dusk");
    auto request = [&](Method method, const Writer &writer) {
        Session session{true, true, 1};
        auto reply = core.handle({method, 1, false, writer.data}, session);
        CHECK(Reader{reply.payload}.n(2) == 0);
        core.tick();
    };
    Writer language;
    language.n(unsigned(Role::locale), 1);
    language.text(ru ? "system.locale-ru/ru" : "system.locale/en");
    request(Method::role_set, language);
    for (const auto &[key, value] : Values{{"screen_timeout_s", "5"}, {"reduce_motion", "1"}}) {
        Writer w;
        w.text(key);
        w.text(value);
        request(Method::settings_set, w);
    }
    const auto tick = [&](unsigned delta = 0) {
        at += delta;
        core.tick();
        CHECK(core.lastLogicError() == Error::ok);
        CHECK(core.screenTimeoutSeconds() == 5 && core.reducedMotion());
    };
    const auto input = [&](InputKind kind, int x, int y) {
        CHECK(core.postInput({kind, 0, core.runtime().generation(), int16_t(x), int16_t(y), 0,
                  at}) == Error::ok);
    };
    constexpr auto down = InputKind::touch_down, up = InputKind::touch_up;
    const auto drag = [&](int x, int y, int tx, int ty) {
        input(down, x, y);
        input(up, tx, ty);
        tick();
    };
    const auto tap = [&](int x, int y) { drag(x, y, x, y); };
    const auto frame = [&](std::string_view expected, std::string name = "") {
        FlintRender::Scene scene;
        CHECK(core.scene(scene) == Error::ok && scene.valid && scene.width == 280 &&
            scene.height == 240);
        const std::string_view text(reinterpret_cast<const char *>(scene.data), scene.used);
        if (text.find(expected) == std::string_view::npos)
            std::cerr << "Expected " << expected << " at " << at << ", got " << text << "\n";
        CHECK(text.find(expected) != std::string_view::npos);
        std::vector<uint16_t> pixels(280 * 240);
        FlintRender::Canvas canvas(pixels.data(), 280, 240);
        core.paint(scene, canvas);
        CHECK(clearSparkCorners(canvas, scene.ops[0].color));
        if (!name.empty()) {
            std::ofstream file(output / (name + ".ppm"), std::ios::binary);
            file << "P6\n280 240\n255\n";
            for (auto c : pixels) {
                const char rgb[]{char((c >> 11) * 255 / 31), char(((c >> 5) & 63) * 255 / 63),
                    char((c & 31) * 255 / 31)};
                file.write(rgb, 3);
            }
            CHECK(file.good());
        }
        return pixels;
    };
#ifdef FLINT_ENABLE_LUA
    CHECK(core.launch("system.alarms", "main") == Error::ok);
    tick();
    tap(70, 80);
    tap(200, 200);
    CHECK(fs::file_size(store / "alarms.bin") == alarmBytes);
    drag(140, 225, 140, 100);
    CHECK(core.runtime().manifest().id == "system.clock");
#endif
    const auto chooser = ru ? "Циферблаты" : "Watch faces",
               quick = ru ? "Включить экономию" : "Use Economy";
    input(down, 140, 10);
    input(InputKind::touch_move, 149, 10);
    tick(610);
    input(up, 140, 10);
    frame("06:59");
    input(down, 130, 10);
    tick(600);
    input(up, 130, 10);
    frame(chooser);
    drag(134, 8, 134, 130); // The top edge belongs to the chooser while it is visible.
    input(InputKind::press, 200, 200);
    input(InputKind::release, 200, 200);
    frame(chooser);
    tap(249, 90);
    frame("Dusk", "chooser");
    tap(140, 150);
    const auto preview = frame("06:59", "dusk");
    tap(200, 200);
    CHECK(core.runtime().manifest().id == "system.clock");
    tap(200, 200);
    CHECK(core.runtime().manifest().id == dusk && frame("06:59") == preview);
    const auto openQuick = [&] {
        drag(140, 27, 140, 75);
        frame(quick);
    };
    openQuick();
    tap(198, 180);
#ifdef FLINT_ENABLE_LUA
    CHECK(core.runtime().manifest().id == "system.settings");
    drag(30, 110, 160, 110);
    CHECK(core.runtime().manifest().id == dusk);
    drag(245, 14, 25, 18);
    tick(100);
    CHECK(core.runtime().manifest().id == "system.launcher");
    // A face contributes a choice, never an app. The one native row uses the
    // same live view and selection as a long press. Package order is not fixed.
    unsigned apps{}, chooserIndex{};
    packages.visit([&](const Installed &installed) {
        for (const auto &component : installed.manifest.components) {
            if (!launcherApp(installed, component))
                continue;
            CHECK(component.type == Component::app && installed.manifest.id != dusk);
            ++apps;
            if (installed.manifest.id == "system.watchfaces") {
                CHECK(!chooserIndex);
                chooserIndex = apps;
            }
        }
        return true;
    });
    CHECK(chooserIndex && apps >= 4);
    const auto openFromApps = [&] {
        FlintRender::Scene scene;
        for (unsigned page = 0; page < apps; ++page) {
            CHECK(core.scene(scene) == Error::ok);
            for (unsigned i = 0; i < scene.count; ++i) {
                const auto &icon = scene.ops[i];
                if (icon.kind == FlintRender::CatalogIcon && icon.extra == chooserIndex &&
                    icon.y >= 8 && icon.y + 48 <= 232) {
                    frame(chooser, "apps");
                    tap(icon.x + 24, icon.y + 24);
                    frame(chooser);
                    frame("Dusk");
                    return;
                }
            }
            drag(120, 195, 120, 92);
            tick(100);
        }
        CHECK(false);
    };
    openFromApps();
    tap(30, 28);
    CHECK(core.runtime().manifest().id == "system.launcher");
    openFromApps();
    tap(140, 150);
    CHECK(frame("06:59") == preview);
    tap(140, 150);
    tap(200, 200);
    CHECK(core.runtime().manifest().id == dusk);
    drag(245, 14, 25, 18);
    tick(100);
    CHECK(core.runtime().manifest().id == "system.launcher");
    drag(48, 116, 190, 118);
    CHECK(core.runtime().manifest().id == dusk);
    drag(245, 14, 25, 18);
    tick(100);
    CHECK(core.runtime().manifest().id == "system.launcher");
    drag(135, 235, 135, 80);
#else
    frame(quick);
    tap(30, 28);
#endif
    CHECK(core.runtime().manifest().id == dusk && frame("06:59") == preview);
    openQuick();
    input(down, 72, 180);
    input(up, 72, 180); // Pending mute must lose to the alarm on the same tick.
    tick(11000 - at);
    CHECK(core.alarmRinging() && tones == 1 && !muted);
    const auto stop = ru ? "Стоп" : "Stop";
    frame(stop);
    Writer window;
    window.text("open");
    request(Method::pairing, window);
    frame(stop);
    input(down, 205, 191);
    prompt.code = 123456;
    tick();
    input(up, 205, 191);
    CHECK(core.alarmRinging() && !rejects);
    frame("123456");
    input(down, 205, 191);
    prompt.code = 765432;
    // No tick between a prompt change and the release of the old reject button.
    input(up, 205, 191);
    tick();
    CHECK(!rejects);
    frame("765432");
    prompt.code = -1;
    tick();
    frame(stop);
    tap(60, 190);
    CHECK(!core.alarmRinging());
    frame("07:00");
    tick(299400);
    input(down, 120, 120);
    tick(600); // The chooser deadline coincides with the snooze.
    input(up, 120, 120);
    CHECK(core.alarmRinging());
    frame(stop);
    input(InputKind::press, 200, 200);
    input(InputKind::release, 200, 200);
    drag(140, 5, 140, 150);
    frame(stop);
    tick(30000);
    CHECK(!core.alarmRinging() && core.runtime().manifest().id == dusk);
    frame("07:05");
    input(down, 130, 120);
    tick(600);
    input(up, 130, 120);
    tap(60, 204);
    input(down, 200, 205);
    prompt.code = 112233;
    input(up, 200, 205);
    tick();
    frame("112233");
    CHECK(!rejects && core.runtime().manifest().id == dusk);
    prompt.code = -1;
    tick();
    frame("07:05");
#ifdef FLINT_ENABLE_LUA
    CHECK(core.launch("system.timer", "main") == Error::ok);
    tick();
    tap(40, 140);
    drag(135, 220, 135, 80);
    CHECK(core.runtime().manifest().id == dusk);
    tick(59400);
    input(down, 140, 10);
    at += 624;
    // The delayed top-edge move completes a hold before tick sees the expired timer.
    input(InputKind::touch_move, 140, 95);
    tick();
    input(up, 140, 95);
    CHECK(core.alarmRinging());
    const auto repeat = ru ? "Повтор" : "Repeat";
    frame(repeat);
    input(down, 64, 190);
    prompt.code = 445566;
    input(up, 64, 190);
    tick();
    frame("445566");
    prompt.code = -1;
    tick();
    frame(repeat);
    tap(205, 190);
    CHECK(!core.alarmRinging() && core.runtime().manifest().id == dusk);
    frame("07:06");
#endif
}
