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
namespace {
constexpr uint64_t Monday = 1793592000; // 2026-11-02 04:00 UTC, 07:00 UTC+3.
constexpr uint64_t Day = 86400;
constexpr size_t AlarmBytes = 152;
struct Rig {
    fs::path root, factory, output;
    std::unique_ptr<Core> core;
    uint64_t at{}, rtc{};
    unsigned beeps{}, lastDuration{};
    bool muted{}, rtcWakesCore{};
    Platform::PairingPrompt pairing;
    void boot(uint64_t time, bool hasRtc = true, bool audio = true) {
        core.reset();
        rtc = time;
        at = 1000;
        Platform p;
        p.system_ui = true;
        if (rtcWakesCore)
            p.rtc_wakes_core = true;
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
        CHECK(core->lastLogicError() == Error::ok);
    }
    void launch(std::string_view id = "system.alarms") {
        CHECK(core->launch(id, "main") == Error::ok);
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
        CHECK(clearSparkCorners(canvas, scene.ops[0].color));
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

void lifecycle(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.boot(0);
    if (ru)
        r.russian();
    r.launch();
    r.frame(ru ? "Задайте время" : "Set time first", prefix + "unset");
    r.tap(80, 80);
    r.tap(193, 201);
    r.frame(ru ? "Задайте время" : "Set time first");
    CHECK(!fs::exists(r.root / "alarms.bin"));
    r.tap(30, 26);
    r.sync(Monday - 10);
    r.tick(1000);
    r.tap(80, 80);
    r.frame("07:00", prefix + "once");
    r.tap(247, 110);
    r.frame("07:59");
    r.tap(246, 69);
    r.tap(35, 68);
    r.frame("08:00");
    r.tap(35, 105);
    r.tap(195, 203);
    r.frame("07:00");
    CHECK(fs::file_size(r.root / "alarms.bin") == AlarmBytes);
    r.tap(232, 78);
    r.frame(ru ? "Выкл" : "Off");
    r.tap(232, 78);
    r.tap(80, 138);
    r.tap(29, 156);
    r.tap(103, 156);
    r.frame(ru ? "Повтор" : "Repeat", prefix + "edit");
    r.tap(195, 201);
    r.frame(ru ? "Пн Ср" : "Mo We", prefix + "list");
    r.launch("system.settings");
    const auto generation = r.core->runtime().generation();
    r.tick(8999);
    CHECK(!r.core->alarmRinging() && r.core->nextWake() == r.at + 1);
    r.tick(1);
    CHECK(r.core->alarmRinging() && r.beeps == 1);
    r.frame(ru ? "Ещё 5 мин" : "Snooze 5m", prefix + "ring");
    r.input(InputKind::touch_down, 70, 190);
    r.input(InputKind::touch_cancel, 70, 190);
    r.input(InputKind::touch_up, 70, 190);
    r.input(InputKind::touch_down, 70, 190);
    r.input(InputKind::touch_up, 210, 190);
    CHECK(r.core->alarmRinging() && r.core->nextWake() == r.at + 1500);
    r.tick(1500);
    CHECK(r.beeps == 2);
    const auto blocker = r.root / "alarms.bin.tmp";
    fs::create_directory(blocker);
    r.tap(70, 190, Error::io_error);
    CHECK(r.core->alarmRinging());
    r.frame(ru ? "Не удалось отложить" : "Snooze failed", prefix + "failed");
    fs::remove(blocker);
    r.tap(70, 190);
    CHECK(!r.core->alarmRinging() && r.core->runtime().generation() == generation);
    r.boot(Monday + 2);
    CHECK(!r.core->alarmRinging());
    r.launch();
    r.frame(ru ? "Отложен" : "Snoozed", prefix + "snoozed");
    r.launch("system.clock");
    r.tick(298999);
    CHECK(!r.core->alarmRinging());
    r.tick(1);
    CHECK(r.core->alarmRinging() && r.beeps == 3);
    r.tap(210, 190);
    CHECK(!r.core->alarmRinging());
    r.boot(Monday + 301);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday - 1);
    r.tick(1000);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + Day);
    CHECK(!r.core->alarmRinging());
    r.setting("audio_muted", "1");
    r.sync(Monday + 2 * Day + 3);
    CHECK(r.core->alarmRinging() && r.beeps == 3);
    r.frame(ru ? "Без звука" : "Silent", prefix + "muted");
    r.tick(30000);
    CHECK(!r.core->alarmRinging() && r.beeps == 3);
    r.setting("audio_muted", "0");
    r.sync(Monday + 7 * Day + 60); // No replay outside the due minute.
    r.sync(Monday + 7 * Day);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + 9 * Day);
    CHECK(r.core->alarmRinging() && r.beeps == 4);
    r.tick(29950);
    CHECK(r.beeps == 5 && r.lastDuration == 50);
    r.tick(50);
    CHECK(!r.core->alarmRinging() && r.beeps == 5);
    r.boot(Monday + 9 * Day + 1);
    CHECK(!r.core->alarmRinging());
    r.launch();
    r.frame(ru ? "Выкл" : "Off");
    r.tap(95, 138);
    r.tap(55, 204);
    r.sync(Monday + 14 * Day);
    CHECK(!r.core->alarmRinging());
}

void faults(Rig &r) {
    r.boot(Monday - 60);
    r.launch();
    r.tap(80, 80);
    r.tap(200, 200);
    const auto path = (r.root / "alarms.bin").string();
    const auto snapshot = readText(path, AlarmBytes);
    CHECK(snapshot.size() == AlarmBytes);
    fs::create_directory(r.root / "alarms.bin.tmp");
    r.tap(215, 80);
    r.frame("Save failed");
    r.tick(60000);
    CHECK(!r.core->alarmRinging() && !r.beeps && readText(path, AlarmBytes) == snapshot);
    fs::remove(r.root / "alarms.bin.tmp");
    r.tick(5000);
    CHECK(r.core->alarmRinging() && r.beeps == 1);
    r.tap(205, 198);
    r.launch();
    r.tap(220, 80);
    r.sync(Monday + Day - 1);
    r.boot(0, false); // A checkpoint alone must not arm the schedule.
    r.tick(1000);
    CHECK(!r.core->alarmRinging());
    r.boot(0);
    CHECK(r.core->nextWake() == r.at + 1000); // Passive RTC, no external wake.
    r.rtc = Monday + Day;
    r.tick(1000);
    CHECK(r.core->alarmRinging() && r.beeps == 2);
    r.tap(205, 198);
    auto bad = snapshot;
    bad[5] ^= 1;
    CHECK(writeAtomic(path, {reinterpret_cast<const uint8_t *>(bad.data()), bad.size()}));
    r.boot(Monday);
    r.launch();
    r.frame("Read failed", "corrupt");
    r.tap(70, 80);
    CHECK(!r.core->alarmRinging() && readText(path, AlarmBytes) == bad);
    // A correct checksum must not make an invalid time valid.
    Writer invalid;
    invalid.data.assign(snapshot.begin(), snapshot.end() - 4);
    invalid.data[5] = 6; // Minute exceeds 23:59.
    invalid.n(crc32(invalid.data));
    CHECK(writeAtomic(path, invalid.data));
    r.boot(Monday);
    r.launch();
    r.frame("Read failed");
    // Reject a pending date marked as processed, even with a valid CRC.
    invalid.data.assign(snapshot.begin(), snapshot.end() - 4);
    invalid.data[20] = invalid.data[22] = invalid.data[8];
    invalid.data[21] = invalid.data[23] = invalid.data[9];
    invalid.n(crc32(invalid.data));
    CHECK(writeAtomic(path, invalid.data));
    r.boot(Monday);
    r.launch();
    r.frame("Read failed");
    invalid.data.pop_back();
    CHECK(writeAtomic(path, invalid.data));
    r.boot(Monday);
    r.launch();
    r.frame("Read failed");
}

void editor(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.boot(Monday);
    if (ru)
        r.russian();
    r.launch("system.launcher");
    r.frame(ru ? "Будильники" : "Alarms", prefix + "launcher");
    // Factory enumeration order depends on the filesystem.
    int index = -1, count = 0;
    r.core->packages().visit([&](const Installed &installed) {
        for (const auto &component : installed.manifest.components)
            if (launcherApp(installed, component)) {
                if (installed.manifest.id == "system.alarms")
                    index = count;
                ++count;
            }
        return true;
    });
    const int columns = count <= 2 ? 1 : 2;
    CHECK(index >= 0 && index < 2 * columns);
    r.tap(70 + 132 * (index % columns), 90 + 90 * (index / columns));
    CHECK(r.core->runtime().manifest().id == "system.alarms");
    // There is only one Add row. Dragging off it also cancels a press.
    r.tap(78, 137);
    r.input(InputKind::touch_down, 78, 80);
    r.input(InputKind::touch_move, 88, 80);
    r.input(InputKind::touch_up, 78, 80);
    r.frame(ru ? "Будильники" : "Alarms");
    for (int row = 0; row < 3; ++row) {
        r.tap(70, 83 + 58 * row);
        for (int i = 0; i < row; ++i)
            r.tap(249, 65);
        if (row == 2)
            for (int i = 0; i < 6; ++i)
                r.tap(29 + 37 * i, 157);
        r.tap(185, 200);
    }
    r.frame(ru ? "Кроме Вс" : "Except Su", prefix + "full");
    r.tap(70, 80);
    r.tap(40, 202); // Delete first, check row mapping after compaction.
    r.tap(230, 80);
    r.tap(70, 80);
    r.frame("07:01", prefix + "existing");
    r.input(InputKind::touch_down, 57, 55);
    r.frame("07:01", prefix + "back-pressed");
    r.input(InputKind::touch_up, 58, 55);
    r.frame("07:01", prefix + "back-cancelled");
    r.tap(57, 55);
    r.frame(ru ? "Будильники" : "Alarms");
    r.sync(Monday + 60);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + 120);
    CHECK(r.core->alarmRinging() && r.beeps == 1);
    r.setting("audio_muted", "1");
    r.frame(ru ? "Без звука" : "Silent");
    r.tick(1500);
    CHECK(r.beeps == 1);
    r.setting("audio_muted", "0");
    r.tick(1500);
    CHECK(r.beeps == 2);
    r.tap(214, 194);
    r.tick(1000);
    r.frame("07:02");
}

void untrusted(Rig &r, const fs::path &source) {
    // Even the exact same package installed as a user app has no factory authority.
    fs::create_directories(r.factory);
    for (const auto &entry : fs::directory_iterator(source))
        if (entry.path().extension() == ".ignit" && entry.path().filename() != "alarms.ignit")
            fs::copy_file(entry.path(), r.factory / entry.path().filename());
    r.boot(Monday);
    auto &packages = r.core->packages();
    fs::copy_file(source / "alarms.ignit", packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "system.alarms");
    r.launch();
    r.frame("Read failed");
    r.tap(80, 80);
    r.tap(200, 200);
    CHECK(!fs::exists(r.root / "alarms.bin"));
}

void addMorning(Rig &r, bool repeat) {
    r.launch();
    r.tap(80, 80);
    if (repeat)
        for (int i = 0; i < 7; ++i)
            r.tap(29 + i * 37, 155);
    r.tap(190, 202);
    r.launch("system.clock");
}

void rtcWake(Rig &r) {
    r.rtcWakesCore = true;
    r.boot(Monday - 1);
    addMorning(r, true);
    CHECK(r.core->nextWake() == r.at + 1000); // The initial read already succeeded.

    r.boot(0);
    CHECK(!r.core->now() && r.core->nextWake() == UINT64_MAX);
    for (auto invalid : {1699999999ULL, 4102444801ULL}) {
        r.rtc = invalid;
        r.tick(100);
        CHECK(!r.core->now() && r.core->nextWake() == UINT64_MAX);
    }
    r.rtc = Monday;
    r.tick(50); // The owner wakes as soon as the worker publishes a valid sample.
    CHECK(r.core->alarmRinging() && r.beeps == 1);
    r.tick();
    CHECK(r.beeps == 1 && r.core->nextWake() == r.at + 1500);
    r.tap(70, 190); // Snooze, then restart with no clock and no other wake sources.
    r.boot(0);
    CHECK(r.core->nextWake() == UINT64_MAX);
    r.rtc = Monday + 299;
    r.tick(32000);
    CHECK(!r.core->alarmRinging() && r.core->nextWake() == r.at + 1000);
    r.tick(1000);
    CHECK(r.core->alarmRinging() && r.beeps == 2);

    r.boot(0);
    CHECK(r.core->nextWake() == UINT64_MAX);
    r.sync(Monday + Day - 1);
    r.rtc = Monday; // Late cache data must not undo explicit sync.
    r.tick(1000);
    CHECK(r.core->now() == Monday + Day && r.core->alarmRinging() && r.beeps == 3);
    r.boot(Monday + Day);
    CHECK(!r.core->alarmRinging() && r.beeps == 3);
}

void corrections(Rig &r, bool repeat) {
    r.boot(Monday + 3600); // Saved at 08:00 local, so 07:00 initially means tomorrow.
    addMorning(r, repeat);
    r.setting("utc_offset", "60"); // It is now 06:00 on the very same Monday.
    r.tick(3599999);
    CHECK(!r.core->alarmRinging() && r.core->nextWake() == r.at + 1);
    r.tick(1);
    CHECK(r.core->alarmRinging() && r.beeps == 1);
    r.tap(210, 190);
    r.setting("utc_offset", "0");
    r.boot(Monday + 2 * 3600);
    r.tick(3600000);
    CHECK(!r.core->alarmRinging() && r.beeps == 1);
    r.setting("utc_offset", "180");
    r.sync(Monday);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + Day);
    CHECK(r.core->alarmRinging() == repeat);
}

void wrongYear(Rig &r, bool repeat) {
    constexpr uint64_t future = Monday + 365 * Day;
    r.boot(future + 3600);
    addMorning(r, repeat);
    r.sync(Monday - 1);
    r.boot(Monday);
    CHECK(r.core->alarmRinging() && r.beeps == 1);
    r.tap(200, 190);
    if (!repeat) {
        r.sync(future + Day);
        CHECK(!r.core->alarmRinging());
        return;
    }
    // A separate real occurrence on a bad calendar cannot suppress the corrected year.
    r.sync(future);
    CHECK(r.core->alarmRinging() && r.beeps == 2);
    r.tap(200, 190);
    r.boot(Monday - 1);
    r.tick(1000);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + Day);
    CHECK(r.core->alarmRinging() && r.beeps == 3);
    r.tap(200, 190);
    r.boot(future);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday);
    CHECK(!r.core->alarmRinging());
}

void minuteBoundary(Rig &r, bool repeat) {
    r.boot(Monday + 17);
    addMorning(r, repeat);
    r.boot(Monday + 59); // Saving in the due minute neither fires now nor after restart.
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + Day + 60);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + Day + 59);
    CHECK(!r.core->alarmRinging());
    r.boot(Monday + 2 * Day + 59);
    CHECK(r.core->alarmRinging() == repeat);
    if (!repeat) {
        r.launch();
        r.frame("Off");
        return;
    }
    r.tap(200, 190);
    // Fill the gap in a run out of order. More than eight adjacent occurrences
    // must still fit in one range, and earlier dates must stay consumed after boot.
    for (int d : {4, 3, 5, 6, 7, 8, 9, 10, 11}) {
        r.sync(Monday + d * Day);
        CHECK(r.core->alarmRinging());
        r.tap(200, 190);
    }
    r.boot(Monday + 2 * Day);
    for (int d = 2; d <= 11; ++d) {
        r.sync(Monday + d * Day);
        CHECK(!r.core->alarmRinging());
    }
    r.sync(Monday + 12 * Day);
    CHECK(r.core->alarmRinging());
}

void weekdayCorrection(Rig &r) {
    // Tuesday 00:00 at UTC+14 becomes Monday 06:00 at UTC-4.
    r.boot(Monday + 6 * 3600);
    r.setting("utc_offset", "840");
    r.launch();
    r.tap(70, 80);
    r.tap(29, 155); // Monday only.
    r.tap(190, 204);
    r.setting("utc_offset", "-240");
    r.tick(3600000);
    CHECK(r.core->alarmRinging());
    r.tap(200, 190);
    r.setting("utc_offset", "180");
    r.boot(Monday - 1);
    r.tick(1000);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + Day);
    CHECK(!r.core->alarmRinging());
    r.sync(Monday + 7 * Day);
    CHECK(r.core->alarmRinging());
}

void offset(Rig &r) {
    r.boot(Monday - 3600, true, false);
    r.launch();
    r.tap(70, 80);
    r.tap(29, 155);
    r.tap(190, 204);
    r.launch("system.clock");
    r.pairing.code = 123456;
    r.tick();
    r.setting("utc_offset", "240");
    CHECK(r.core->alarmRinging());
    r.frame("123456");
    r.pairing.code = -1;
    r.tick();
    r.tick(1500);
    r.frame("Silent", "no-audio");
    r.tap(210, 190);
    r.setting("utc_offset", "180");
    r.tick(3600000);
    CHECK(!r.core->alarmRinging());
    r.setting("utc_offset", "-720");
    r.sync(Monday + 7 * Day + 15 * 3600);
    CHECK(r.core->alarmRinging());
    r.tap(210, 190);
    r.setting("utc_offset", "840");
    r.sync(Monday + 14 * Day - 11 * 3600);
    CHECK(r.core->alarmRinging());
}
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 4);
    const fs::path root = argv[1];
    for (bool ru : {false, true}) {
        Rig rig{root / (ru ? "ru" : "en"), argv[2], argv[3]};
        lifecycle(rig, ru);
        Rig full{root / (ru ? "full-ru" : "full-en"), argv[2], argv[3]};
        editor(full, ru);
    }
    for (bool repeat : {true, false}) {
        Rig zone{root / (repeat ? "zone-repeat" : "zone-once"), argv[2], argv[3]};
        corrections(zone, repeat);
        Rig year{root / (repeat ? "year-repeat" : "year-once"), argv[2], argv[3]};
        wrongYear(year, repeat);
        Rig boundary{root / (repeat ? "minute-repeat" : "minute-once"), argv[2], argv[3]};
        minuteBoundary(boundary, repeat);
    }
    Rig eventDriven{root / "rtc-wake", argv[2], argv[3]};
    rtcWake(eventDriven);
    Rig weekday{root / "weekday", argv[2], argv[3]};
    weekdayCorrection(weekday);
    Rig bad{root / "faults", argv[2], argv[3]};
    faults(bad);
    Rig shifted{root / "offset", argv[2], argv[3]};
    offset(shifted);
    Rig copy{root / "copy", root / "limited", argv[3]};
    untrusted(copy, argv[2]);
}
