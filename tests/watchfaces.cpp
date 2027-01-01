#include "spark_screen.h"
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
    CHECK(clearSparkCorners(canvas, scene.ops[0].color, 3));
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
    CHECK(!core.runtime().scripted());
    CHECK(setting("show_seconds", "1") == Error::ok);
    CHECK(select(Role::locale, "system.locale/en") == Error::ok);
    CHECK(capture(core, output / "unset-en.ppm", "--:--", "Sync time in Flare") == 0);
    CHECK(select(Role::locale, "system.locale-ru/ru") == Error::ok);
    CHECK(capture(core, output / "unset-ru.ppm", "--:--", "Задайте время во Flare") == 0);

    // UTC+01:00 crosses local midnight two seconds after synchronization.
    CHECK(setting("utc_offset", "60") == Error::ok);
    Writer epoch;
    epoch.n(1709247598, 8);
    CHECK(request(Method::time_set, epoch) == Error::ok);
    core.tick();
    CHECK(capture(core, output / "before.ppm", "23:59", "29.02.2024") == 0);
    CHECK(core.nextWake() == now + 2000);
    now += 2000;
    CHECK(core.tick());
    CHECK(capture(core, output / "after.ppm", "00:00", "01.03.2024") == 0);
    CHECK(setting("utc_offset", "-285") == Error::ok);
    CHECK(capture(core, output / "offset.ppm", "18:15", "29.02.2024") == 0);

    // A saved epoch cannot establish how long a powered-off watch spent without an RTC.
    platform.rtc_read = [](uint64_t &) { return Error::source_unavailable; };
    Core reboot(argv[1], argv[2], platform);
    CHECK(reboot.begin() == Error::ok && reboot.runtime().manifest().id == id);
    CHECK(capture(reboot, output / "rtc-unavailable.ppm", "--:--", "Задайте время во Flare") == 0);
    return 0;
}
