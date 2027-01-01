#pragma once
#include "spark_screen.h"
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <vector>
using namespace flint;
namespace fs = std::filesystem;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
namespace clock_tests {
constexpr uint64_t Monday = 1793592000; // 2026-11-02 04:00 UTC, 07:00 UTC+3.
constexpr uint64_t Day = 86400;
struct Rig {
    fs::path root, factory, output;
    std::unique_ptr<Core> core;
    uint64_t at{}, rtc{};
    unsigned beeps{}, lastDuration{};
    bool muted{};
    Platform::PairingPrompt pairing;
    void boot(uint64_t time, bool hasRtc = true, bool audio = true) {
        core.reset();
        rtc = time;
        at = 1000;
        Platform p;
        p.system_ui = true;
        p.monotonic = [&] { return at; };
        if (hasRtc)
            p.rtc_read = [&](uint64_t &epoch) {
                epoch = rtc;
                return rtc ? Error::ok : Error::source_unavailable;
            };
        if (audio)
            p.beep = [&](unsigned hz, unsigned ms) {
                CHECK(!muted && hz >= 100 && hz <= 10000 && ms > 0 && ms <= 180);
                lastDuration = ms;
                ++beeps;
                return Error::ok;
            };
        p.mute_apply = [&](bool on) {
            muted = on;
            return Error::ok;
        };
        p.pairing_prompt = [&] { return pairing; };
        core = std::make_unique<Core>(root.string(), factory.string(), p);
        CHECK(core->begin() == Error::ok);
        tick();
    }
    void tick(uint64_t ms = 0) {
        at += ms;
        core->tick();
        if (core->lastLogicError() != Error::ok)
            std::cerr << "Logic error " << unsigned(core->lastLogicError()) << " at " << at << '\n';
        CHECK(core->lastLogicError() == Error::ok);
    }
    void launch(std::string_view id = "system.alarms") {
        const auto result = core->launch(id, "main");
        if (result != Error::ok)
            std::cerr << "Launch " << id << " error " << unsigned(result) << '\n';
        CHECK(result == Error::ok);
        tick();
    }
    void send(Method method, const Writer &w) {
        Session session{true, true, 1};
        auto response = core->handle({method, 1, false, w.data}, session);
        CHECK(Reader{response.payload}.n(2) == 0);
        tick();
    }
    void sync(uint64_t epoch) {
        Writer w;
        w.n(epoch, 8);
        send(Method::time_set, w);
    }
    void setting(const char *key, const char *value) {
        Writer w;
        w.text(key);
        w.text(value);
        send(Method::settings_set, w);
    }
    void russian() {
        Writer w;
        w.n(unsigned(Role::locale), 1);
        w.text("system.locale-ru/ru");
        send(Method::role_set, w);
    }
    void input(InputKind kind, int16_t x, int16_t y, Error expected = Error::ok) {
        CHECK(core->postInput({kind, 0, core->runtime().generation(), x, y, 0, at}) == expected);
        tick();
    }
    void tap(int x, int y, Error expected = Error::ok) {
        input(InputKind::touch_down, x, y);
        input(InputKind::touch_up, x, y, expected);
    }
    void openTile(std::string_view id, std::string_view label, const std::string &preview) {
        launch("system.launcher");
        // Factory enumeration order depends on the filesystem.
        int index = -1, count = 0;
        core->packages().visit([&](const Installed &installed) {
            for (const auto &component : installed.manifest.components)
                if (launcherApp(installed, component)) {
                    if (installed.manifest.id == id)
                        index = count;
                    ++count;
                }
            return true;
        });
        CHECK(index >= 0);
        const int columns = count <= 2 ? 1 : 2;
        int row = index / columns;
        if (row >= 2) {
            CHECK(core->postInput({InputKind::rotate, index, core->runtime().generation()}) ==
                Error::ok);
            tick();
            row = row == (count - 1) / columns ? 1 : 0;
        }
        frame(label, preview);
        tap(70 + 132 * (index % columns), 90 + 88 * row);
        CHECK(core->runtime().manifest().id == id);
    }
    void launchUserCopy(const fs::path &source, const std::string &name) {
        // An identical package in user storage must not gain factory authority.
        const auto file = name + ".ignit";
        fs::create_directories(factory);
        for (const auto &entry : fs::directory_iterator(source))
            if (entry.path().extension() == ".ignit" && entry.path().filename() != file)
                fs::copy_file(entry.path(), factory / entry.path().filename());
        boot(Monday);
        auto &packages = core->packages();
        fs::copy_file(source / file, packages.staging());
        std::string id;
        CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "system." + name);
        launch(id);
    }
    void frame(std::string_view expected, const std::string &name = {}) {
        FlintRender::Scene scene;
        CHECK(core->scene(scene) == Error::ok && scene.valid);
        CHECK(scene.width == 280 && scene.height == 240);
        std::string_view text(reinterpret_cast<const char *>(scene.data), scene.used);
        if (text.find(expected) == std::string_view::npos)
            std::cerr << "Expected '" << expected << "' in " << text << " at " << core->now()
                      << '\n';
        CHECK(text.find(expected) != std::string_view::npos);
        std::vector<uint16_t> pixels(280 * 240);
        FlintRender::Canvas canvas(pixels.data(), 280, 240);
        core->paint(scene, canvas);
        CHECK(clearSparkCorners(canvas, scene.ops[0].color, 2));
        if (name.empty())
            return;
        fs::create_directories(output);
        std::ofstream file(output / (name + ".ppm"), std::ios::binary);
        file << "P6\n280 240\n255\n";
        for (auto pixel : pixels) {
            const char rgb[]{char(((pixel >> 11) & 31) * 255 / 31),
                char(((pixel >> 5) & 63) * 255 / 63), char((pixel & 31) * 255 / 31)};
            file.write(rgb, 3);
        }
        CHECK(file);
    }
};
} // namespace clock_tests
