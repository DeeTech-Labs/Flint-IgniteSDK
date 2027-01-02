#include "clock_rig.h"
using namespace clock_tests;

int main(int argc, char **argv) {
    CHECK(argc == 7);
    const Platform platform;
    CHECK((platform.capabilities & CapTouchBounds) != 0);
    const auto missingBounds = platform.capabilities & ~CapTouchBounds;
    {
        PackageManager manager(
            (fs::path(argv[1]) / "no-bounds").string(), argv[2], platform.memory, missingBounds);
        CHECK(manager.begin() == Error::ok);
        fs::copy_file(argv[3], manager.staging());
        std::string id;
        const auto revision = manager.revision();
        CHECK(manager.commit(manager.staging(), id) == Error::not_supported);
        Installed absent;
        CHECK(manager.revision() == revision);
        CHECK(manager.locate("flint.world-clock", absent) != Error::ok);
    }
    const auto bytes = [](const fs::path &path) {
        std::ifstream input(path, std::ios::binary);
        CHECK(input);
        return std::string(std::istreambuf_iterator<char>(input), {});
    };
    for (int i : {5, 6}) {
        Rig r{fs::path(argv[1]) / ("upgrade-" + std::to_string(i)), argv[2], argv[4]};
        r.boot(0, false);
        const auto install = [&](const char *path) {
            auto &packages = r.core->packages();
            fs::copy_file(path, packages.staging(), fs::copy_options::overwrite_existing);
            std::string id;
            CHECK(
                packages.commit(packages.staging(), id) == Error::ok && id == "flint.world-clock");
        };
        install(argv[i]);
        r.launch("flint.world-clock");
        CHECK(r.core->runtime().manifest().version == 2);
        r.tap(60, 100);
        r.tap(100, 130);
        r.tap(235, 130);
        r.tap(200, 190);
        r.frame("UTC+01:01");
        const auto file = r.root / "app-flint.world-clock.kv";
        const auto saved = bytes(file);
        CHECK(!saved.empty());
        r.boot(0, false);
        install(argv[3]);
        r.boot(0, false);
        r.launch("flint.world-clock");
        CHECK(r.core->runtime().manifest().version > 2);
        CHECK(bytes(file) == saved);
        r.frame("UTC+01:01");
    }
    for (bool ru : {false, true}) {
        const std::string lang = ru ? "ru" : "en";
        Rig r{fs::path(argv[1]) / lang, argv[2], argv[4]};
        r.boot(0, false);
        auto &packages = r.core->packages();
        fs::copy_file(argv[3], packages.staging());
        std::string id;
        CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "flint.world-clock");
        Installed installed;
        CHECK(packages.locate(id, installed) == Error::ok);
        Runtime unsupported;
        CHECK(unsupported.launch(installed, "main", platform.memory, missingBounds) ==
            Error::not_supported);
        if (ru)
            r.russian();
        r.setting("utc_offset", "-720");
        r.setting("hour_format", "12");
        r.launch(id);
        r.frame("--:--", lang + "-unset");
        const auto disabled = [&](int x, const char *expected) {
            r.frame(expected, lang + "-idle");
            r.input(InputKind::touch_down, x, 130);
            CHECK(r.core->runtime().nextWake() == UINT64_MAX);
            r.frame(expected, lang + "-disabled");
            CHECK(bytes(r.output / (lang + "-idle.ppm")) ==
                bytes(r.output / (lang + "-disabled.ppm")));
            r.input(InputKind::touch_up, x, 130);
        };
        const auto hold = [&](int x, const char *expected) {
            r.input(InputKind::touch_down, x, 130);
            CHECK(r.core->runtime().nextWake() == r.at + 450);
            r.tick(450);
            CHECK(r.core->runtime().nextWake() == UINT64_MAX);
            r.frame(expected);
            r.input(InputKind::touch_up, x, 130);
            r.frame(expected);
        };
        r.tap(60, 100);
        for (int i = 0; i < 13; ++i)
            r.tap(100, 130);
        hold(100, "UTC+14:00");
        disabled(100, "UTC+14:00");
        disabled(235, "UTC+14:00");
        for (int i = 0; i < 15; ++i)
            r.tap(170, 130);
        disabled(100, "UTC+13:45");
        for (int i = 0; i < 14; ++i)
            r.tap(235, 130);
        hold(235, "UTC+14:00");
        r.frame("UTC+14:00", lang + "-editor");
        r.tap(200, 190);
        r.tap(70, 150);
        for (int i = 0; i < 13; ++i)
            r.tap(40, 130);
        disabled(40, "UTC-12:00");
        disabled(170, "UTC-12:00");
        r.tap(235, 130);
        disabled(40, "UTC-11:59");
        hold(170, "UTC-12:00");
        r.tap(200, 190);
        r.frame(ru ? "Не сохранено" : "Save failed", lang + "-retry");
        r.tick(1000);
        r.tap(200, 190);
        r.tap(70, 200);
        for (int i = 0; i < 5; ++i)
            r.tap(100, 130);
        r.input(InputKind::touch_down, 235, 130);
        r.tick(449);
        r.setting("hour_format", "24");
        r.frame("UTC+05:00");
        ++r.at;
        r.setting("hour_format", "12"); // Delivery and the first repeat share one tick.
        r.frame("UTC+05:01");
        for (int i = 1; i < 45; ++i)
            r.tick(120);
        r.input(InputKind::touch_up, 235, 130);
        r.frame("UTC+05:45");
        r.input(InputKind::touch_down, 200, 190);
        r.input(InputKind::touch_move, 30, 190);
        r.input(InputKind::touch_up, 200, 190);
        r.frame(ru ? "Сохранить" : "Save");
        r.tick(1000);
        r.tap(200, 190);
        r.sync(Monday + 6 * 3600);
        r.frame("+2", lang + "-list");
        r.frame("12:00 AM");
        r.frame("3:45 PM");
        r.tick(1000);
        r.tap(60, 100);
        r.tap(40, 130);
        CHECK(r.core->runtime().suspend() == Error::ok);
        CHECK(r.core->runtime().resume() == Error::ok);
        r.frame("UTC+13:00");
        r.tap(30, 27);
        const auto blocker = r.root / "app-flint.world-clock.kv.tmp";
        CHECK(fs::create_directory(blocker));
        r.tap(60, 100);
        r.tap(40, 130);
        r.tap(200, 190);
        r.frame(ru ? "Не сохранено" : "Save failed");
        CHECK(fs::remove(blocker));
        r.tap(30, 27);
        r.frame("UTC+14:00");
        r.setting("utc_offset", "840");
        r.frame("-2");
        r.tick(60000);
        r.frame("12:01 AM");
        r.boot(0, false);
        r.launch(id);
        r.frame(ru ? "Сверьте время" : "Check time", lang + "-checkpoint");
        r.frame("UTC+05:45");
        r.sync(Monday + 7 * 3600);
        r.frame(ru ? "Мировое время" : "World Clock");
        r.frame("1:00 AM");
        const auto file = r.root / "app-flint.world-clock.kv";
        const auto backup = r.root / "saved.kv";
        fs::rename(file, backup);
        std::ofstream(file, std::ios::binary) << "broken";
        r.launch(id);
        r.frame(ru ? "Сбой чтения" : "Read failed");
        fs::copy_file(backup, file, fs::copy_options::overwrite_existing);
        for (int y : {100, 150, 200}) {
            r.tap(60, y);
            r.frame(ru ? "Сбой чтения" : "Read failed");
        }
        CHECK(bytes(file) == bytes(backup));
        r.launch(id);
        r.frame("UTC+05:45");
        r.tap(50, 200);
        r.tap(40, 130);
        r.tap(30, 27);
        r.frame("UTC+05:45");
        const auto saved = bytes(file);
        const auto post = [&](InputKind kind, int16_t x, int16_t y) {
            CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), x, y, 3, r.at}) ==
                Error::ok);
        };
        for (bool separate : {true, false}) {
            r.tick(1000); // A real delete must be able to write.
            r.tap(70, 200);
            const auto excursion = [&](int x, int y, int startY = 193) {
                post(InputKind::touch_down, 50, startY);
                post(InputKind::touch_move, x, y);
                if (separate)
                    r.tick();
                for (int m = 0; m < 65; ++m)
                    post(InputKind::touch_move, 50 + m % 2, startY);
                post(InputKind::touch_up, 50, startY);
                r.tick();
                CHECK(bytes(file) == saved);
                r.frame(ru ? "Сохранить" : "Save");
            };
            excursion(136, 193);
            excursion(11, 193);
            excursion(50, 171);
            excursion(50, 220);
            excursion(50, 220, 219); // Home delays delivery at the bottom of the button.
            r.launch(id);
            r.frame("UTC+05:45");
        }
        r.tap(70, 200);
        post(InputKind::touch_down, 50, 193);
        post(InputKind::touch_move, 12, 172);
        post(InputKind::touch_move, 135, 219);
        post(InputKind::touch_up, 50, 193);
        r.tick();
        CHECK(bytes(file) != saved);
        r.launch(id);
        r.frame(ru ? "+ Добавить" : "+ Add");
        r.setting("hour_format", "24");
        r.frame("01:00");
        r.boot(Monday + 6 * 3600);
        r.launch(id);
        r.frame("00:00", lang + "-24");
        r.tap(60, 200);
        r.tap(200, 190);
        r.frame("UTC+00:00");
        r.tick(1000);
        r.tap(60, 200);
        r.tap(50, 190);
        r.frame(ru ? "Мировое время" : "World Clock");
        r.frame(ru ? "+ Добавить" : "+ Add");
        r.setting("hour_format", "12");
        r.frame("12:00 AM");
        r.sync(Monday + 18 * 3600);
        r.frame("12:00 PM");
        CHECK(r.core->runtime().suspend() == Error::ok);
        r.at += 120000;
        CHECK(r.core->runtime().resume() == Error::ok);
        r.frame("12:02 PM");
        r.setting("hour_format", "24");
        r.frame("12:02");
        r.sync(Monday + 19 * 3600);
        r.frame("13:00");
        r.tap(30, 27);
        r.tick();
        CHECK(r.core->runtime().manifest().id == "system.launcher");
    }
}
