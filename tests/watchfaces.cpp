#include "spark_screen.h"
#include <cmath>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <numbers>
#include <vector>

namespace fs = std::filesystem;
using namespace flint;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __LINE__ << ": " #condition "\n";                                         \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

static int capture(Core &core, const fs::path &path, std::string_view time, std::string_view date) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok && scene.valid);
    CHECK(scene.width == 280 && scene.height == 240);
    bool hasTime = false, hasDate = false;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind != FlintRender::Text)
            continue;
        const auto *data = scene.data + op.offset;
        const std::string_view value(reinterpret_cast<const char *>(data), op.length);
        CHECK(!value.empty() && value != "—" && value.find("${") == value.npos);
        hasTime |= value == time;
        hasDate |= value == date;
        const auto bounds = FlintRender::bounds(scene, op);
        CHECK(bounds.x >= 8 && bounds.x + bounds.w <= 272);
        CHECK(bounds.y >= 8 && bounds.y + bounds.h <= 232);
        if (op.extra & FlintRender::TextBox) {
            CHECK(FlintRender::textWidth(op.font, data, op.length) <= op.w);
            const auto *font = FlintRender::fontData(op.font);
            CHECK(FlintRender::be32(font + 16) + FlintRender::be32(font + 20) <= op.h);
        }
    }
    CHECK(hasTime && (hasDate || core.runtime().manifest().id == "flint.face.essential"));
    std::vector<uint16_t> pixels(scene.width * scene.height);
    FlintRender::Canvas canvas(pixels.data(), scene.width, scene.height);
    core.paint(scene, canvas);
    CHECK(clearSparkCorners(canvas, scene.ops[0].color));
    std::ofstream image(path, std::ios::binary);
    image << "P6\n280 240\n255\n";
    for (const auto pixel : pixels) {
        const char rgb[]{char((pixel >> 11) * 255 / 31), char(((pixel >> 5) & 63) * 255 / 63),
            char((pixel & 31) * 255 / 31)};
        image.write(rgb, 3);
    }
    CHECK(image.good());
    return 0;
}

// Compare the actual projected nodes with the mathematical clock, independently
// of the package's fixed-point lookup and the reference pictures.
static int geometry(Core &core, bool classic, unsigned minute, unsigned second) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok && scene.valid);
    CHECK(scene.count == (classic ? 15 : 10));
    const auto at = [&](int index, int r, double turns) {
        const auto &op = scene.ops[index];
        const auto angle = turns * 2 * std::numbers::pi;
        const auto x = op.x + op.w / 2, y = op.y + op.h / 2;
        return op.kind == FlintRender::ResourceImage &&
            std::abs(x - 140 - r * std::sin(angle)) <= 1 &&
            std::abs(y - (classic ? 103 : 120) + r * std::cos(angle)) <= 1;
    };
    if (classic) {
        for (int i = 0; i < 3; ++i) {
            CHECK(at(2 + i, 7 + 16 * i, minute / 720.0));
            CHECK(scene.ops[2 + i].extra == 200 + (minute + 6) / 12 % 30);
        }
        for (int i = 0; i < 5; ++i) {
            CHECK(at(5 + i, 7 + 15 * i, minute / 60.0));
            CHECK(scene.ops[5 + i].extra == 200 + minute % 30);
        }
        CHECK(at(12, 88, second / 60.0));
    } else {
        CHECK(at(3, 89, minute / 720.0));
        CHECK(at(5, 100, minute / 60.0));
        CHECK(at(7, 110, second / 60.0));
    }
    return 0;
}

int main(int argc, char **argv) {
    CHECK(argc == 6);
    const fs::path output(argv[4]);
    const std::string id(argv[5]);
    Platform platform;
    uint64_t now = 1000;
    platform.monotonic = [&] { return now; };
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    fs::copy_file(argv[3], core.packages().staging());
    std::string installed;
    CHECK(core.packages().commit(core.packages().staging(), installed) == Error::ok);
    CHECK(installed == id);
    Session session{true, true, 1};
    const auto request = [&](Method method, const Writer &writer) {
        const auto reply = core.handle({method, 1, false, writer.data}, session);
        Reader reader{reply.payload};
        return Error(reader.n(2));
    };
    const auto select = [&](Role role, std::string_view target) {
        Writer writer;
        writer.n(unsigned(role), 1);
        writer.text(target);
        return request(Method::role_set, writer);
    };
    const auto setting = [&](std::string_view name, std::string_view value) {
        Writer writer;
        writer.text(name);
        writer.text(value);
        return request(Method::settings_set, writer);
    };
    CHECK(select(Role::clock, id + "/main") == Error::ok);
    CHECK(core.runtime().manifest().id == id && core.runtime().component().role == Role::clock);
    const bool classic = id == "flint.face.classic";
    const bool scripted = classic || id == "flint.face.orbit";
    CHECK(core.runtime().scripted() == scripted);
    CHECK(setting("show_seconds", "1") == Error::ok);
    CHECK(select(Role::locale, "system.locale/en") == Error::ok);
    CHECK(capture(core, output / "unset-en.ppm", "--:--", "Sync time in Flare") == 0);
    CHECK(select(Role::locale, "system.locale-ru/ru") == Error::ok);
    CHECK(capture(core, output / "unset-ru.ppm", "--:--", "Задайте время во Flare") == 0);

    // UTC+01:00 crosses local midnight two seconds after synchronization.
    CHECK(setting("utc_offset", "60") == Error::ok);
    Writer epoch;
    epoch.n(1709247598 - scripted, 8);
    CHECK(request(Method::time_set, epoch) == Error::ok);
    if (scripted)
        now += 1000;
    core.tick();
    CHECK(capture(core, output / "before.ppm", "23:59", "29.02.2024") == 0);
    CHECK(core.nextWake() == now + (scripted ? 1000 : 2000));
    // Lua keeps its scheduled update. Without an RTC the independent epoch save remains due.
    CHECK(core.nextWake(DisplayState::off) == (scripted ? core.nextWake() : now + 60000));
    if (scripted)
        CHECK(geometry(core, classic, 719, 58) == 0);
    now += 2000;
    CHECK(core.tick());
    CHECK(capture(core, output / "after.ppm", "00:00", "01.03.2024") == 0);
    if (scripted)
        CHECK(geometry(core, classic, 0, 0) == 0);
    if (!scripted)
        core.notifyDisplayOff();
    CHECK(setting("utc_offset", "-285") == Error::ok);
    if (!scripted) {
        core.notifyDisplayWake();
        CHECK(capture(core, output / "offset-wake.ppm", "18:15", "29.02.2024") == 0);
    }
    now += 1000;
    core.tick();
    if (scripted)
        CHECK(geometry(core, classic, 375, 1) == 0);
    CHECK(capture(core, output / "offset.ppm", "18:15", "29.02.2024") == 0);

    CHECK(setting("utc_offset", "60") == Error::ok);
    Writer daytime;
    daytime.n(1709164800 + 9 * 3600 + 8 * 60 + 37, 8);
    CHECK(request(Method::time_set, daytime) == Error::ok);
    now += 1000;
    core.tick();
    CHECK(capture(core, output / "gallery.ppm", "10:08", "29.02.2024") == 0);
    if (scripted) {
        for (unsigned i = 0; i < 720; ++i) {
            CHECK(core.lastLogicError() == Error::ok);
            CHECK(geometry(core, classic, (608 + i) % 720, 38) == 0);
            now += 60000;
            core.tick();
        }
        for (unsigned i = 0; i < 60; ++i) {
            CHECK(geometry(core, classic, 608 + (i + 38) / 60, (i + 38) % 60) == 0);
            now += 1000;
            core.tick();
        }
        CHECK(core.lastLogicError() == Error::ok);
    }

    if (id == "flint.face.dusk") {
        // A working RTC removes the independent epoch checkpoint from the measurement.
        platform.rtc_read = [](uint64_t &utc) {
            utc = 1709247598 - 3600;
            return Error::ok;
        };
        Core idle(argv[1], argv[2], platform);
        CHECK(idle.begin() == Error::ok && idle.runtime().manifest().id == id);
        idle.tick();
        for (auto display : {DisplayState::active, DisplayState::off}) {
            if (display == DisplayState::off) {
                CHECK(capture(idle, output / "sleep.ppm", "23:59", "29.02.2024") == 0);
                idle.notifyDisplayOff();
            }
            const auto end = now + 3600000;
            unsigned wakes = 0;
            for (auto due = idle.nextWake(display); due <= end; due = idle.nextWake(display)) {
                CHECK(due > now);
                now = due;
                idle.tick();
                ++wakes;
            }
            now = end;
            std::cout << "Dusk deadlines/hour " << (display == DisplayState::off ? "off " : "on ")
                      << wakes << std::endl;
            CHECK(wakes == (display == DisplayState::off ? 0u : 60u));
        }
        idle.notifyDisplayWake();
        CHECK(capture(idle, output / "wake.ppm", "00:59", "01.03.2024") == 0);
        CHECK(idle.nextWake() == now + 2000);
        now += 2000;
        CHECK(idle.tick());
        CHECK(capture(idle, output / "minute.ppm", "01:00", "01.03.2024") == 0);
        CHECK(idle.nextWake() == now + 60000);
    }

    // A saved epoch cannot establish how long a powered-off watch spent without an RTC.
    platform.rtc_read = [](uint64_t &) { return Error::source_unavailable; };
    Core reboot(argv[1], argv[2], platform);
    CHECK(reboot.begin() == Error::ok && reboot.runtime().manifest().id == id);
    CHECK(capture(reboot, output / "rtc-unavailable.ppm", "--:--", "Задайте время во Flare") == 0);
    return 0;
}
