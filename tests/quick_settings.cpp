#include "spark_screen.h"
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <flint/sensor_simulation.h>
#include <fstream>
#include <iostream>
#include <vector>

using namespace flint;
namespace fs = std::filesystem;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __LINE__ << ": " #condition "\n";                                         \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

static std::string text(Core &core) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok);
    std::string result;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::Text)
            result.append(reinterpret_cast<const char *>(scene.data + op.offset), op.length);
    }
    return result;
}

static void capture(Core &core, const fs::path &path) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok && scene.width == 280 && scene.height == 240);
    CHECK(scene.count <= FlintRender::MaxOps && scene.used <= FlintRender::MaxData);
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::Text && (op.extra & FlintRender::TextBox))
            CHECK(FlintRender::textWidth(op.font, scene.data + op.offset, op.length) <= op.w);
    }
    std::vector<uint16_t> pixels(280 * 240);
    FlintRender::Canvas canvas(pixels.data(), 280, 240);
    core.paint(scene, canvas);
    CHECK(clearSparkCorners(canvas, scene.ops[0].color));
    std::ofstream out(path, std::ios::binary);
    out << "P6\n280 240\n255\n";
    for (auto pixel : pixels) {
        out.put(char((pixel >> 11) * 255 / 31));
        out.put(char(((pixel >> 5) & 63) * 255 / 63));
        out.put(char((pixel & 31) * 255 / 31));
    }
    out.close();
    CHECK(out);
}

static Values settings(Core &core, Method method = Method::settings_get) {
    Session owner{true, true, 7};
    const auto reply = core.handle({method, 1, false, {}}, owner);
    Reader reader{reply.payload};
    CHECK(reader.n(2) == 0);
    const auto count = reader.n(2);
    Values result;
    for (unsigned i = 0; i < count; ++i) {
        auto key = reader.text();
        result.emplace(key, reader.text());
    }
    CHECK(reader.done());
    return result;
}

static void input(Core &core, InputKind kind, int x, int y, uint8_t pointer = 0) {
    CHECK(core.postInput({kind, 0, core.runtime().generation(), int16_t(x), int16_t(y), pointer}) ==
        Error::ok);
}
static void tap(Core &core, int x, int y) {
    input(core, InputKind::touch_down, x, y);
    input(core, InputKind::touch_up, x, y);
    core.tick();
}
static void swipe(Core &core, int x, int y, int endX, int endY) {
    input(core, InputKind::touch_down, x, y);
    input(core, InputKind::touch_up, endX, endY);
    core.tick();
}
static void openPanel(Core &core) {
    input(core, InputKind::touch_down, 142, 10);
    input(core, InputKind::touch_move, 145, 36);
    input(core, InputKind::touch_up, 150, 90);
    CHECK(core.tick());
    CHECK(text(core).find("Use Economy") != std::string::npos);
}

static void muteBinding(const fs::path &store, const char *factory) {
    Platform p;
    p.monotonic = [] { return 1000; }; // No clock change to invalidate the binding.
    bool fail = false;
    unsigned attempts = 0;
    bool requested = false;
    p.mute_apply = [&](bool muted) {
        ++attempts;
        requested = muted;
        return fail ? Error::io_error : Error::ok;
    };
    {
        Core core(store.string(), factory, p);
        CHECK(core.begin() == Error::ok && attempts == 1 && !requested);
        CHECK(core.launch("test.mute", "main") == Error::ok);
        Session owner{true, true, 7};
        const auto set = [&](const char *value) {
            Writer write;
            write.text("audio_muted");
            write.text(value);
            const auto reply = core.handle({Method::settings_set, 1, false, write.data}, owner);
            return Error(Reader{reply.payload}.n(2));
        };
        CHECK(set("0") == Error::ok);
        core.tick();
        CHECK(text(core) == "0" && !core.tick());
        const auto blocked = store / "settings.bin.tmp";
        CHECK(fs::create_directory(blocked));
        const auto saved = attempts;
        CHECK(set("1") == Error::io_error && attempts == saved);
        CHECK(!core.tick() && text(core) == "0" && settings(core).at("audio_muted") == "0");
        CHECK(fs::remove(blocked));
        fail = true;
        CHECK(set("1") == Error::io_error && requested);
        CHECK(settings(core).at("audio_muted") == "1");
        CHECK(settings(core, Method::diagnostics).at("mute_apply_error") ==
            std::to_string(unsigned(Error::io_error)));
        CHECK(text(core) == "1");
        CHECK(core.tick() && !core.tick());
        const auto before = attempts;
        CHECK(set("1") == Error::io_error && attempts == before + 1);
        CHECK(!core.tick() && text(core) == "1");
    }
    fail = false;
    requested = false;
    const auto before = attempts;
    Core restarted(store.string(), factory, p);
    CHECK(restarted.begin() == Error::ok && requested && attempts == before + 1);
    CHECK(settings(restarted, Method::diagnostics).at("mute_apply_error") == "0");
    CHECK(restarted.launch("test.mute", "main") == Error::ok && text(restarted) == "1");
}

static void bleStartupFailure(const fs::path &store, const char *factory) {
    Platform p;
    p.system_ui = true;
    p.monotonic = [] { return 1000; };
    p.capabilities |= CapBlePolicy;
    auto state = BleLinkState::off;
    auto check = Error::resource_exhausted;
    unsigned applies = 0;
    p.ble_link_state = [&] { return state; };
    p.ble_check = [&](bool) { return check; };
    p.ble_apply = [&](bool enabled) {
        CHECK(enabled);
        ++applies;
        state = BleLinkState::starting;
    };
    Core core(store.string(), factory, p);
    CHECK(core.begin() == Error::ok);
    core.tick();
    CHECK(settings(core).at("ble_enabled") == "1" && applies == 0);
    openPanel(core);
    swipe(core, 220, 190, 80, 190);
    CHECK(text(core).find("BluetoothError") != std::string::npos);
    CHECK(!core.tick());

    const auto request = [&](const char *value) {
        Session session{true, true, 7};
        Writer write;
        write.text("ble_enabled");
        write.text(value);
        const auto reply = core.handle({Method::settings_set, 1, false, write.data}, session);
        CHECK(Reader{reply.payload}.n(2) == unsigned(check));
        core.tick();
    };
    check = Error::ok;
    request("1");
    CHECK(applies == 1 && text(core).find("BluetoothStarting") != std::string::npos);
    state = BleLinkState::connected;
    CHECK(core.tick());
    check = Error::io_error;
    request("0");
    CHECK(applies == 1 && settings(core).at("ble_enabled") == "1");
    CHECK(text(core).find("BluetoothConnected") != std::string::npos);
    state = BleLinkState::advertising;
    CHECK(core.tick());
    CHECK(text(core).find("BluetoothAdvertising") != std::string::npos);
}

static void bleSnapshots(const fs::path &store, const char *factory, const fs::path &output) {
    Platform p;
    p.system_ui = true;
    p.monotonic = [] { return 1000; };
    p.capabilities |= CapBlePolicy;
    unsigned reads = 0, checks = 0, applies = 0;
    p.ble_check = [&](bool) {
        ++checks;
        return Error::ok;
    };
    p.ble_apply = [&](bool) { ++applies; };
    auto state = BleLinkState::off;
    p.ble_link_state = [&] {
        ++reads;
        return state;
    };
    Core core(store.string(), factory, p);
    CHECK(core.begin() == Error::ok);
    core.tick();
    openPanel(core);
    CHECK(reads == 0);
    swipe(core, 220, 190, 80, 190);
    CHECK(reads == 1 && text(core).find("BluetoothOff") != std::string::npos);
    CHECK(settings(core).at("ble_enabled") == "1");
    Session session{true, true, 7};
    for (bool ru : {false, true}) {
        if (ru) {
            Writer locale;
            locale.n(unsigned(Role::locale), 1);
            locale.text("system.locale-ru/ru");
            const auto reply = core.handle({Method::role_set, 1, false, locale.data}, session);
            CHECK(Reader{reply.payload}.n(2) == 0);
            core.tick();
        }
        static constexpr struct {
            BleLinkState state;
            const char *en, *ru;
        } labels[] = {{BleLinkState::starting, "Starting", "Запуск"},
            {BleLinkState::advertising, "Advertising", "В эфире"},
            {BleLinkState::connected, "Connected", "Есть связь"},
            {BleLinkState::stopping, "Stopping", "Остановка"},
            {BleLinkState::error, "Error", "Ошибка"},
            {BleLinkState::unavailable, "Unavailable", "Недоступен"},
            {BleLinkState::off, "Off", "Выкл."}};
        for (const auto &label : labels) {
            const auto wake = core.nextWake();
            const auto before = reads;
            state = label.state;
            CHECK(core.tick());
            CHECK(text(core).find(std::string("Bluetooth") + (ru ? label.ru : label.en)) !=
                std::string::npos);
            capture(core, output / (std::string(ru ? "ble-ru-" : "ble-en-") + label.en + ".ppm"));
            CHECK(reads == before + 1);
            CHECK(!core.tick() && core.nextWake() == wake);
        }
    }
    Writer profile;
    profile.text("power_profile");
    profile.text("night");
    const auto reply = core.handle({Method::settings_set, 1, false, profile.data}, session);
    CHECK(Reader{reply.payload}.n(2) == 0);
    core.tick();
    input(core, InputKind::touch_down, 180, 140);
    core.tick();
    state = BleLinkState::connected;
    CHECK(core.tick());
    CHECK(text(core).find("Есть связь") != std::string::npos);
    input(core, InputKind::touch_up, 180, 140);
    core.tick();
    CHECK(text(core).find("Касания заблокированы") != std::string::npos);
    const auto lockedReads = reads;
    state = BleLinkState::stopping;
    core.tick();
    CHECK(reads == lockedReads);
    CHECK(core.consumePowerButton(DisplayState::active));
    core.tick();
    CHECK(text(core).find("Остановка") != std::string::npos);
    swipe(core, 80, 190, 220, 190);
    CHECK(text(core).find("Ночной") != std::string::npos);
    CHECK(checks == 1 && applies == 1);
}

static void tools(const fs::path &store, const char *factory, const fs::path &output) {
    uint64_t now = 1000;
    Platform p;
    p.system_ui = true;
    p.monotonic = [&] { return now; };
    p.capabilities |= CapBlePolicy;
    bool low = false;
    p.available_memory = [&] { return low ? MemoryBudget{} : p.memory; };
    bool fail = false;
    p.ble_check = [&](bool) { return fail ? Error::io_error : Error::ok; };
    p.ble_apply = [](bool) {};
    unsigned level = 0;
    p.brightness_apply = [&](unsigned value) {
        level = value;
        return Error::ok;
    };
    Platform::PairingPrompt prompt;
    p.pairing_prompt = [&] { return prompt; };
    Core c(store.string(), factory, p);
    CHECK(c.begin() == Error::ok);
    c.tick();
    const auto set = [&](std::string_view key, std::string_view value, Error expected = Error::ok) {
        Session session{true, true, 7};
        Writer w;
        w.text(key);
        w.text(value);
        const auto reply = c.handle({Method::settings_set, 1, false, w.data}, session);
        CHECK(Reader{reply.payload}.n(2) == unsigned(expected));
        c.tick();
    };
    openPanel(c);
    swipe(c, 200, 149, 10, 90);
    swipe(c, 100, 149, 100, 60);
    swipe(c, 220, 195, 173, 195);
    swipe(c, 220, 195, 172, 162);
    CHECK(text(c).find("Use Economy") != std::string::npos);
    swipe(c, 220, 195, 172, 163);
    CHECK(text(c).find("BluetoothOn") != std::string::npos);
    capture(c, output / "tools-en.ppm");
    set("ble_enabled", "0");
    CHECK(text(c).find("BluetoothOff") != std::string::npos);
    fail = true;
    set("ble_enabled", "1", Error::io_error);
    CHECK(text(c).find("BluetoothError") != std::string::npos);
    fail = false;
    set("ble_enabled", "1");
    set("power_profile", "night");
    now += 1000;
    c.tick();
    const auto before = settings(c);
    const auto timeout = c.screenTimeoutSeconds();
    CHECK(level == 10);
    for (auto [x, y] : {std::pair{136, 56}, {143, 215}, {267, 216}, {11, 70}, {268, 70}, {180, 27}})
        tap(c, x, y);
    CHECK(text(c).find("BluetoothOn") != std::string::npos);
    input(c, InputKind::touch_down, 12, 56);
    capture(c, output / "light-pressed.ppm");
    input(c, InputKind::touch_up, 12, 56);
    c.tick();
    swipe(c, 30, 190, 30, 60);
    now += 3000;
    c.tick();
    capture(c, output / "white.ppm");
    CHECK(level == 10 && settings(c) == before && timeout == c.screenTimeoutSeconds());
    tap(c, 140, 239);
    CHECK(text(c).find("Bluetooth") != std::string::npos);
    input(c, InputKind::touch_down, 267, 215);
    capture(c, output / "lock-pressed.ppm");
    input(c, InputKind::touch_up, 267, 215);
    c.tick();
    capture(c, output / "lock-en.ppm");
    const auto locked = text(c);
    CHECK(locked.find("Touch locked") != std::string::npos);
    c.notifyDisplayOff();
    CHECK(text(c) == locked && !c.brightnessRestorePending());
    tap(c, 30, 30);
    swipe(c, 20, 200, 20, 20);
    swipe(c, 20, 100, 240, 100);
    input(c, InputKind::press, 0, 0);
    input(c, InputKind::release, 0, 0);
    CHECK(!c.consumePowerButton(DisplayState::off));
    CHECK(text(c) == locked);
    for (auto kind : {InputKind::touch_cancel, InputKind::focus_lost, InputKind::touch_move}) {
        input(c, InputKind::touch_down, 140, 180);
        now += 2100;
        c.tick();
        input(c, kind, 149, 180);
        input(c, InputKind::touch_up, 140, 180);
        c.tick();
        CHECK(text(c) == locked);
    }
    input(c, InputKind::touch_down, 140, 180);
    now += 3000;
    input(c, InputKind::touch_down, 140, 180);
    now += 1999;
    input(c, InputKind::touch_up, 140, 180);
    c.tick();
    CHECK(text(c) == locked);
    input(c, InputKind::touch_down, 24, 148);
    c.tick();
    capture(c, output / "holding.ppm");
    now += 1999;
    c.tick();
    CHECK(c.nextWake() == now + 1);
    now++;
    CHECK(c.tick());
    CHECK(text(c).find("Release") != std::string::npos);
    capture(c, output / "release.ppm");
    input(c, InputKind::touch_up, 24, 148, 1);
    c.tick();
    CHECK(text(c).find("Release") != std::string::npos);
    input(c, InputKind::touch_up, 24, 148);
    c.tick();
    CHECK(text(c).find("Bluetooth") != std::string::npos && settings(c) == before);
    tap(c, 144, 56);
    input(c, InputKind::touch_down, 140, 180);
    CHECK(!c.consumePowerButton(DisplayState::off));
    now += 2500;
    input(c, InputKind::touch_up, 140, 180);
    c.tick();
    CHECK(text(c) == locked);
    // The adapter can flush a contact before the next tick after accepting PWR.
    for (auto kind : {InputKind::touch_cancel, InputKind::focus_lost}) {
        input(c, InputKind::touch_down, 140, 180);
        CHECK(c.consumePowerButton(DisplayState::active));
        input(c, kind, 140, 180);
        input(c, InputKind::touch_up, 140, 180);
        c.tick();
        CHECK(text(c).find("Bluetooth") != std::string::npos);
        tap(c, 188, 130);
        CHECK(text(c) == locked);
    }
    low = true; // The panel already owns the presentation runtime.
    CHECK(c.consumePowerButton(DisplayState::active));
    c.tick();
    low = false;
    CHECK(text(c).find("Bluetooth") != std::string::npos);
    CHECK(!c.consumePowerButton(DisplayState::active));
    swipe(c, 100, 180, 148, 180);
    CHECK(text(c).find("Night") != std::string::npos);
    swipe(c, 190, 70, 100, 70);
    tap(c, 188, 130);
    CHECK(text(c) == locked);
    CHECK(c.consumePowerButton(DisplayState::active));
    prompt.code = 123456;
    c.tick();
    CHECK(text(c).find("123456") != std::string::npos);
    CHECK(!c.consumePowerButton(DisplayState::active));
    prompt.code = -1;
    c.tick();
    openPanel(c);
    swipe(c, 210, 80, 60, 80);
    tap(c, 188, 130);
    CHECK(text(c) == locked);
    CHECK(c.consumePowerButton(DisplayState::active));
    CHECK(c.launch("system.clock", "main") == Error::ok);
    c.tick();
    CHECK(!c.consumePowerButton(DisplayState::active));
    CHECK(text(c).find("Bluetooth") == std::string::npos);
    openPanel(c);
    swipe(c, 210, 80, 60, 80);
    tap(c, 188, 130);
    CHECK(text(c) == locked);
    // Companion can replace the clock before the same loop dispatches PWR.
    const auto owner = c.runtime().consumerGeneration();
    Writer selection;
    selection.n(unsigned(Role::clock), 1);
    selection.text("system.clock/main");
    Session session{true, true, 7};
    const auto reply = c.handle({Method::role_set, 1, false, selection.data}, session);
    CHECK(Reader{reply.payload}.n(2) == 0);
    CHECK(c.runtime().consumerGeneration() != owner);
    CHECK(!c.consumePowerButton(DisplayState::active));
    c.tick();
    CHECK(text(c).find("Touch locked") == std::string::npos);
    CHECK(text(c).find("Bluetooth") == std::string::npos);
    Core reboot(store.string(), factory, p);
    CHECK(reboot.begin() == Error::ok);
    reboot.tick();
    CHECK(!reboot.consumePowerButton(DisplayState::active));
    openPanel(reboot);
}

static void flashlight(const fs::path &store, const char *factory, const fs::path &output) {
    Platform p;
    p.system_ui = true;
    uint64_t now = 1000;
    p.monotonic = [&] { return now; };
    Platform::PairingPrompt prompt;
    p.pairing_prompt = [&] { return prompt; };
    unsigned level = 0, writes = 0;
    bool fail = false;
    p.brightness_apply = [&](unsigned value) {
        ++writes;
        CHECK(value >= 5 && value <= 100);
        if (fail)
            return Error::io_error;
        level = value;
        return Error::ok;
    };
    Core c(store.string(), factory, p);
    CHECK(c.begin() == Error::ok);
    c.tick();
    const auto enter = [&] {
        openPanel(c);
        swipe(c, 220, 190, 80, 190);
        tap(c, 74, 120);
        CHECK(text(c).empty());
    };
    Session session{true, true, 7};
    const auto set = [&](std::string_view key, std::string_view value) {
        Writer w;
        w.text(key);
        w.text(value);
        const auto reply = c.handle({Method::settings_set, 1, false, w.data}, session);
        CHECK(Reader{reply.payload}.n(2) == 0);
        c.tick();
    };
    enter();
    const auto before = settings(c);
    const auto idle = c.nextWake(DisplayState::off);
    const auto timeout = c.screenTimeoutSeconds();
    CHECK(level == 100 && idle > now + 1000);
    swipe(c, 140, 120, 149, 120);
    swipe(c, 140, 120, 147, 129); // Too diagonal.
    CHECK(text(c).empty() && level == 100);
    input(c, InputKind::touch_down, 0, 0);
    input(c, InputKind::touch_move, 2, 8); // Tap cancelled before axis capture.
    input(c, InputKind::touch_move, 6, 9); // First vertical pixel at 3:2.
    CHECK(text(c).find("Target") != std::string::npos && level == 100);
    c.tick();
    CHECK(level == 94 && text(c) == "94%Max 100%");
    input(c, InputKind::touch_move, 0, 152);
    c.tick();
    CHECK(level == 5);
    capture(c, output / "flash-en.ppm");
    input(c, InputKind::touch_cancel, 0, 152);
    c.tick();
    CHECK(level == 100 && text(c).empty());
    input(c, InputKind::touch_down, 279, 30);
    input(c, InputKind::touch_move, 279, 182);
    input(c, InputKind::touch_up, 279, 30);
    c.tick();
    CHECK(level == 100 && text(c).empty());
    swipe(c, 279, 87, 279, 239);
    CHECK(level == 5 && text(c).empty() && settings(c) == before);
    const auto count = writes;
    for (unsigned i = 0; i < 4; ++i) {
        now += 1000;
        c.tick();
        CHECK(writes == count && c.nextWake(DisplayState::off) == idle);
    }
    CHECK(timeout == c.screenTimeoutSeconds());
    input(c, InputKind::touch_down, 130, 200);
    input(c, InputKind::touch_move, 130, 48);
    c.tick();
    CHECK(level == 100);
    capture(c, output / "flash-max.ppm");
    set("power_profile", "economy");
    CHECK(level == 40 && text(c) == "40%Max 40%");
    input(c, InputKind::touch_cancel, 130, 48);
    c.tick();
    CHECK(level == 5);
    set("brightness_manual", "32");
    CHECK(level == 5);
    swipe(c, 140, 120, 140, 128);
    CHECK(level == 32 && text(c).find("Bluetooth") != std::string::npos);
    tap(c, 74, 120);
    fail = true;
    input(c, InputKind::touch_down, 120, 30);
    input(c, InputKind::touch_move, 120, 200);
    c.tick();
    CHECK(level == 32 && text(c) == "Brightness error");
    capture(c, output / "flash-error.ppm");
    const auto attempts = writes;
    input(c, InputKind::touch_up, 120, 200);
    now += 999;
    c.tick();
    CHECK(writes == attempts && c.nextWake() == now + 1);
    fail = false;
    ++now;
    c.tick();
    CHECK(level == 5 && text(c).empty());
    CHECK(!c.consumePowerButton(DisplayState::active));
    CHECK(level == 32 && !c.brightnessRestorePending());
    c.tick();
    CHECK(level == 32 && text(c).find("Bluetooth") == std::string::npos);
    set("power_profile", "balanced");
    enter();
    swipe(c, 150, 200, 150, 48);
    CHECK(level == 100);
    input(c, InputKind::touch_down, 120, 30);
    input(c, InputKind::touch_move, 120, 200);
    prompt.code = 123456;
    const auto prior = writes;
    c.tick();
    CHECK(level == 32 && writes == prior + 1 && text(c).find("123456") != std::string::npos);
    prompt.code = -1;
    c.tick();
    enter();
    swipe(c, 120, 30, 120, 200);
    input(c, InputKind::focus_lost, 0, 0);
    c.tick();
    CHECK(level == 32);
    enter();
    swipe(c, 120, 30, 120, 200);
    CHECK(!c.consumePowerButton(DisplayState::off));
    CHECK(level == 32 && !c.brightnessRestorePending());
    c.tick();
    CHECK(level == 32);
    // A confirmed display shutdown cancels a pending flashlight launch only.
    openPanel(c);
    swipe(c, 220, 190, 80, 190);
    input(c, InputKind::touch_down, 74, 120);
    input(c, InputKind::touch_up, 74, 120);
    c.notifyDisplayOff();
    c.tick();
    CHECK(text(c).find("Bluetooth") != std::string::npos);
    c.notifyDisplayWake();
    tap(c, 74, 120);
    input(c, InputKind::touch_down, 120, 200);
    input(c, InputKind::touch_move, 120, 48);
    c.tick();
    CHECK(level == 100 && !c.brightnessRestorePending());
    const auto saved = settings(c);
    fail = true;
    c.notifyDisplayOff();
    CHECK(c.brightnessRestorePending() && level == 100);
    const auto failedWrites = writes;
    c.notifyDisplayOff();
    CHECK(!text(c).empty() && c.brightnessRestorePending());
    c.tick();
    CHECK(writes == failedWrites && c.nextWake(DisplayState::off) == now + 1000);
    now += 999;
    c.tick();
    CHECK(writes == failedWrites && c.brightnessRestorePending());
    ++now;
    c.tick();
    CHECK(writes == failedWrites + 1 && c.brightnessRestorePending());
    CHECK(c.nextWake(DisplayState::off) > now + 1000 && c.nextWake() == now + 1000);
    CHECK(settings(c) == saved);
    set("brightness_manual", "62");
    set("power_profile", "economy");
    CHECK(c.brightnessRestorePending() && writes == failedWrites + 1);
    fail = false;
    now += 1000;
    CHECK(c.tick() && !c.brightnessRestorePending() && level == 40);
    c.notifyDisplayWake();
    CHECK(settings(c).at("brightness_manual") == "62");
    set("power_profile", "balanced");
    now += 1000;
    c.tick();
    CHECK(level == 62);
    // Companion and direct runtime replacement can both precede the next tick.
    enter();
    swipe(c, 120, 30, 120, 200);
    Writer clock;
    clock.n(unsigned(Role::clock), 1);
    clock.text("system.clock/main");
    const auto switched = c.handle({Method::role_set, 1, false, clock.data}, session);
    CHECK(Reader{switched.payload}.n(2) == 0);
    CHECK(level == 62 && !c.brightnessRestorePending() && !text(c).empty());
    c.tick();
    enter();
    swipe(c, 120, 30, 120, 200);
    CHECK(c.runtime().suspend() == Error::ok && c.runtime().resume() == Error::ok);
    CHECK(c.brightnessRestorePending() && c.nextWake() == now);
    fail = true;
    CHECK(!text(c).empty()); // scene() retires the stale owner before tick().
    CHECK(c.brightnessRestorePending() && level == 5);
    c.tick();
    CHECK(c.nextWake() == now + 1000);
    fail = false;
    now += 1000;
    CHECK(c.tick() && !c.brightnessRestorePending() && level == 62);
    enter();
    swipe(c, 120, 30, 120, 200);
    CHECK(c.launch("system.clock", "main") == Error::ok);
    CHECK(!c.brightnessRestorePending() && level == 62);
    p.brightness_apply = {};
    Core unsupported(store.string() + "-unsupported", factory, p);
    CHECK(unsupported.begin() == Error::ok);
    unsupported.tick();
    openPanel(unsupported);
    swipe(unsupported, 220, 190, 80, 190);
    tap(unsupported, 74, 120);
    swipe(unsupported, 120, 30, 120, 200);
    CHECK(text(unsupported).empty());
    tap(unsupported, 100, 140);
    CHECK(text(unsupported).find("Bluetooth") != std::string::npos);
}

#ifdef FLINT_ENABLE_LUA
static void brightnessEditor(
    const fs::path &store, const char *factory, const fs::path &output, bool ru) {
    uint64_t now = 2000;
    unsigned applied = 0, writes = 0;
    bool reject = false;
    Platform p;
    p.system_ui = true;
    p.monotonic = [&] { return now; };
    p.mute_apply = [](bool) { return Error::ok; };
    p.brightness_apply = [&](unsigned percent) {
        ++writes;
        if (reject)
            return Error::io_error;
        applied = percent;
        return Error::ok;
    };
    Platform::PairingPrompt prompt;
    p.pairing_prompt = [&] { return prompt; };
    sensors::Simulation light;
    sensors::Source source;
    source.id = 1;
    source.channels = sensors::bit(sensors::Channel::ambient_light);
    CHECK(light.add(source) == Error::ok);
    struct Gate final : sensors::Backend {
        sensors::Simulation &source;
        bool frozen{};
        explicit Gate(sensors::Simulation &backend) : source(backend) {}
        size_t catalog(std::span<sensors::Source> out) override {
            return source.catalog(out);
        }
        void demand(std::span<const sensors::Demand> requests) override {
            source.demand(requests);
        }
        size_t poll(uint64_t at, std::span<sensors::Sample> out) override {
            return frozen ? 0 : source.poll(at, out);
        }
        uint64_t nextWake() const override {
            return frozen ? UINT64_MAX : source.nextWake();
        }
    } gate(light);
    p.sensors = &gate;
    Session owner{true, true, 7};
    const auto change = [&](Core &c, std::string_view key, std::string_view value) {
        Writer w;
        w.text(key);
        w.text(value);
        const auto reply = c.handle({Method::settings_set, 1, false, w.data}, owner);
        CHECK(Reader{reply.payload}.n(2) == 0);
    };
    const auto open = [](Core &c) {
        CHECK(c.launch("system.settings", "main") == Error::ok);
        tap(c, 100, 30);
        tap(c, 100, 40);
        CHECK(c.lastLogicError() == Error::ok);
    };
    {
        Platform timed = p;
        timed.rtc_read = [](uint64_t &utc) {
            utc = 1735689659; // 00:00:59 UTC, 03:00:59 local.
            return Error::ok;
        };
        Core c(store.string() + "-timed", factory, timed);
        CHECK(c.begin() == Error::ok);
        c.tick();
        CHECK(text(c).find("03:00") != std::string::npos);
        open(c);
        CHECK(!c.tick());
        CHECK(c.nextWake() > now + 1000);
        now += 1000;
        CHECK(!c.tick());
        input(c, InputKind::touch_down, 220, 212);
        input(c, InputKind::touch_up, 220, 164);
        CHECK(c.tick() && c.runtime().manifest().id == "system.clock");
        CHECK(text(c).find("03:01") != std::string::npos);
        CHECK(!c.tick() && c.nextWake() == now + 60000);
        now += 60000;
        CHECK(c.tick() && text(c).find("03:02") != std::string::npos);
    }
    const auto save = [&](Core &c, const std::string &name) {
        capture(c, output / ((ru ? "brightness-ru-" : "brightness-en-") + name + ".ppm"));
    };
    {
        Core c(store.string(), factory, p);
        CHECK(c.begin() == Error::ok);
        if (ru) {
            Writer w;
            w.n(unsigned(Role::locale), 1);
            w.text("system.locale-ru/ru");
            const auto reply = c.handle({Method::role_set, 1, false, w.data}, owner);
            CHECK(Reader{reply.payload}.n(2) == 0);
        }
        c.tick();
        open(c);
        const auto gen = c.runtime().generation();
        const auto contains = [&](std::string_view v) {
            return text(c).find(v) != std::string::npos;
        };
        CHECK(contains(ru ? "Сейчас 100%" : "Current 100%"));
        save(c, "maximum");
        CHECK(c.runtime().nextWake() == UINT64_MAX);
        const auto before = settings(c);
        const auto wake = c.nextWake();
        const auto initial = writes;
        for (int i = 0; i < 10; i++)
            CHECK(!c.tick() && c.nextWake() == wake && writes == initial);
        tap(c, 220, 195);
        for (const auto x : {14, 83}) {
            input(c, InputKind::touch_down, x, 185);
            input(c, InputKind::touch_move, x == 14 ? 13 : 84, 185);
            input(c, InputKind::touch_up, x, 185);
            c.tick();
        }
        swipe(c, 30, 195, 39, 195);
        tap(c, 84, 195);
        tap(c, 195, 195);
        CHECK(settings(c) == before);
        tap(c, 14, 166);
        CHECK(settings(c).at("brightness_manual") == "95");
        CHECK(contains(ru ? "Сейчас 100%" : "Current 100%") && contains("95%"));
        now += 1000;
        c.tick();
        CHECK(applied == 95);
        change(c, "brightness_manual", "80");
        change(c, "power_profile", "economy");
        now += 1000;
        c.tick();
        CHECK(applied == 40 && contains("80%") &&
            contains(ru ? "Профиль до 40%" : "Profile max 40%"));
        save(c, "limit");
        input(c, InputKind::touch_down, 196, 166);
        save(c, "pressed");
        input(c, InputKind::touch_up, 196, 166);
        c.tick();
        CHECK(settings(c).at("brightness_manual") == "85" && applied == 40);
        // Remote updates outrank held and released button actions.
        const auto plusColor = [&] {
            FlintRender::Scene scene;
            CHECK(c.scene(scene) == Error::ok && scene.count == 13);
            return scene.ops[11].color;
        };
        const auto idle = plusColor();
        input(c, InputKind::touch_down, 210, 190);
        CHECK(plusColor() != idle);
        change(c, "brightness_manual", "75");
        CHECK(c.tick() && plusColor() == idle && contains("75%"));
        input(c, InputKind::touch_up, 210, 190);
        c.tick();
        CHECK(settings(c).at("brightness_manual") == "75");
        input(c, InputKind::touch_down, 210, 190);
        input(c, InputKind::touch_up, 210, 190);
        change(c, "brightness_manual", "7");
        c.tick();
        CHECK(settings(c).at("brightness_manual") == "7");
        tap(c, 83, 225);
        CHECK(settings(c).at("brightness_manual") == "5");
        tap(c, 83, 225);
        CHECK(settings(c).at("brightness_manual") == "5");
        const auto blocked = store / "settings.bin.tmp";
        CHECK(fs::create_directory(blocked));
        tap(c, 265, 225);
        CHECK(settings(c).at("brightness_manual") == "5" &&
            contains(ru ? "Ошибка записи" : "Save failed"));
        save(c, "storage");
        CHECK(fs::remove(blocked));
        change(c, "audio_muted", "1");
        c.tick();
        CHECK(settings(c).at("audio_muted") == "1");
        CHECK(contains(ru ? "Ошибка записи" : "Save failed"));
        tap(c, 265, 225);
        CHECK(settings(c).at("brightness_manual") == "10");
        reject = true;
        now += 1000;
        CHECK(c.tick());
        CHECK(contains(ru ? "Сейчас —" : "Current —") && contains("10%"));
        save(c, "error");
        const auto failed = text(c);
        for (int i = 0; i < 2; ++i) {
            const auto attempts = writes;
            CHECK(c.nextWake() == now + 1000);
            now += 999;
            CHECK(!c.tick() && writes == attempts);
            ++now;
            CHECK(!c.tick());
            CHECK(writes == attempts + 1 && text(c) == failed);
        }
        reject = false;
        now += 1000;
        CHECK(c.tick());
        CHECK(applied == 10 && contains(ru ? "Сейчас 10%" : "Current 10%"));
        swipe(c, 60, 120, 108, 120);
        CHECK(c.runtime().generation() == gen && contains(ru ? "Тайм-аут" : "Screen timeout"));
        save(c, "display");
        tap(c, 100, 40);
        tap(c, 14, 67);
        CHECK(settings(c).at("brightness_mode") == "automatic");
        now += 1000;
        c.tick();
        c.tick();
        const auto reserve = [&](unsigned expected) {
            const auto current = settings(c);
            CHECK(current.at("brightness_mode") == "automatic");
            CHECK(current.at("brightness_fallback") == std::to_string(expected));
            CHECK(current.at("brightness_manual") == "10");
            CHECK(contains(ru ? "Если нет показаний" : "Without sensor data"));
            FlintRender::Scene scene;
            CHECK(c.scene(scene) == Error::ok && scene.count == 13);
            const auto &op = scene.ops[8];
            CHECK(std::string(reinterpret_cast<const char *>(scene.data + op.offset), op.length) ==
                std::to_string(expected) + "%");
        };
        reserve(50);
        save(c, "automatic");
        const auto sampleWake = c.nextWake();
        const auto sampleWrites = writes;
        input(c, InputKind::touch_down, 196, 166);
        save(c, "reserve-pressed");
        input(c, InputKind::touch_up, 196, 166);
        c.tick();
        reserve(55);
        CHECK(contains(ru ? "Профиль до 40%" : "Profile max 40%"));
        for (int i = 0; i < 10; ++i)
            CHECK(!c.tick() && c.nextWake() == sampleWake && writes == sampleWrites);
        CHECK(fs::create_directory(blocked));
        tap(c, 14, 166);
        reserve(55);
        CHECK(contains(ru ? "Ошибка записи" : "Save failed"));
        save(c, "reserve-storage");
        CHECK(fs::remove(blocked));
        tap(c, 83, 225);
        reserve(50);
        CHECK(!contains(ru ? "Ошибка записи" : "Save failed"));

        // Remote edits supersede a hold and a queued release, even at a mode switch.
        input(c, InputKind::touch_down, 210, 195);
        change(c, "brightness_fallback", "7");
        CHECK(c.tick() && plusColor() == idle);
        input(c, InputKind::touch_up, 210, 195);
        c.tick();
        reserve(7);
        tap(c, 14, 166);
        reserve(5);
        save(c, "reserve-min");
        tap(c, 83, 225);
        reserve(5);
        input(c, InputKind::touch_down, 210, 195);
        input(c, InputKind::touch_up, 210, 195);
        change(c, "brightness_fallback", "98");
        c.tick();
        reserve(98);
        tap(c, 265, 225);
        reserve(100);
        save(c, "reserve-max");
        tap(c, 196, 166);
        reserve(100);
        input(c, InputKind::touch_down, 44, 195);
        change(c, "brightness_mode", "manual");
        input(c, InputKind::touch_up, 44, 195);
        c.tick();
        CHECK(settings(c).at("brightness_manual") == "10");
        input(c, InputKind::touch_down, 210, 195);
        input(c, InputKind::touch_up, 210, 195);
        change(c, "brightness_mode", "automatic");
        c.tick();
        reserve(100);
        change(c, "brightness_fallback", "50");
        c.tick();
        // Keep the last sample frozen across wake. The profile can make the
        // fallback and the fresh level identical, so ink must refresh without PWM.
        change(c, "power_profile", "night");
        now += 1000;
        c.tick();
        CHECK(applied == 10);
        enum class Recovery { inEditor, inList, afterExit };
        for (const auto recovery : {Recovery::inEditor, Recovery::inList, Recovery::afterExit}) {
            const bool editor = recovery != Recovery::inList;
            if (!editor)
                swipe(c, 60, 120, 130, 120);
            c.notifyDisplayOff();
            gate.frozen = true;
            c.notifyDisplayWake();
            const auto ack = writes;
            now += 999;
            c.tick();
            CHECK(contains(ru ? "Ждём датчик" : "Waiting") && c.nextWake() == now + 1);
            save(c, editor ? "waiting" : "waiting-list");
            ++now;
            CHECK(c.tick());
            CHECK(contains(ru ? "Резерв" : "Fallback") && writes == ack);
            save(c, editor ? "fallback" : "fallback-list");
            if (recovery == Recovery::afterExit) {
                tap(c, 210, 195);
                reserve(55);
                CHECK(applied == 10 && contains(ru ? "Сейчас 10%" : "Current 10%"));
                CHECK(contains(ru ? "Резерв · до 10%" : "Fallback · max 10%"));
                save(c, "reserve-limited");
                // Leave while frozen. The list must observe the first new reading
                // even though the profile cap keeps the acknowledged level at 10%.
                swipe(c, 60, 120, 108, 120);
                CHECK(contains(ru ? "Тайм-аут" : "Screen timeout"));
                CHECK(contains(ru ? "Резерв" : "Fallback"));
            }
            gate.frozen = false;
            now += 1000;
            c.tick();
            c.tick();
            CHECK(contains(ru ? "Профиль до 10%" : "Profile max 10%") && writes == ack);
            if (recovery != Recovery::inEditor)
                tap(c, 100, 40);
            reserve(recovery == Recovery::afterExit ? 55 : 50);
        }
        // With headroom the same deadline also advances PWM by one step.
        change(c, "power_profile", "economy");
        c.tick();
        c.notifyDisplayOff();
        gate.frozen = true;
        c.notifyDisplayWake();
        now += 999;
        c.tick();
        CHECK(applied == 10 && contains(ru ? "Ждём датчик" : "Waiting"));
        ++now;
        CHECK(c.tick());
        CHECK(applied == 15 && contains(ru ? "Резерв" : "Fallback"));
        tap(c, 44, 195);
        reserve(50);
        CHECK(applied == 15 && contains(ru ? "Сейчас 15%" : "Current 15%"));
        gate.frozen = false;
        ++now;
        c.tick();
        c.tick();
        CHECK(contains(ru ? "Профиль до 40%" : "Profile max 40%"));
        CHECK(applied == 15); // Fresh hint before the next permitted PWM write.
        now += 999;
        c.tick();
        CHECK(applied == 10);
        tap(c, 210, 195);
        reserve(55);
        CHECK(settings(c).at("brightness_manual") == "10");
        tap(c, 265, 125);
        CHECK(settings(c).at("brightness_mode") == "manual");
        input(c, InputKind::touch_down, 210, 195);
        input(c, InputKind::focus_lost, 0, 0);
        input(c, InputKind::focus_gained, 0, 0);
        input(c, InputKind::touch_up, 210, 195);
        c.tick();
        CHECK(contains(ru ? "Тайм-аут" : "Screen timeout"));
        CHECK(settings(c).at("brightness_manual") == "10");
        tap(c, 100, 40);
        input(c, InputKind::touch_down, 210, 195);
        input(c, InputKind::touch_up, 210, 195);
        prompt.code = 123456;
        c.tick();
        CHECK(settings(c).at("brightness_manual") == "10" && contains("123456"));
        prompt.code = -1;
        c.tick();
        CHECK(contains(ru ? "Тайм-аут" : "Screen timeout"));
        tap(c, 100, 40);
        swipe(c, 220, 212, 220, 164);
        CHECK(c.runtime().manifest().id == "system.clock");
        open(c);
        tap(c, 100, 95);
        CHECK(settings(c).at("brightness_mode") == "automatic");
    }
    // Reboot without an ALS. An existing automatic mode still has a way out.
    p.sensors = nullptr;
    p.safe_mode = true;
    Core safe(store.string(), factory, p);
    CHECK(safe.begin() == Error::ok);
    safe.tick();
    open(safe);
    CHECK(settings(safe).at("brightness_mode") == "automatic");
    CHECK(settings(safe).at("brightness_fallback") == "55");
    CHECK(text(safe).find("55%") != std::string::npos);
    CHECK(applied == 40 && text(safe).find(ru ? "Сейчас 40%" : "Current 40%") != std::string::npos);
    tap(safe, 44, 195);
    CHECK(settings(safe).at("brightness_fallback") == "50");
    CHECK(settings(safe).at("brightness_mode") == "automatic");
    tap(safe, 100, 95);
    CHECK(settings(safe).at("brightness_mode") == "manual");
    tap(safe, 100, 95);
    CHECK(settings(safe).at("brightness_mode") == "manual");
    CHECK(text(safe).find("10%") != std::string::npos);
    save(safe, "no-als");
    swipe(safe, 50, 120, 180, 120);
    swipe(safe, 50, 120, 180, 120);
    CHECK(text(safe).find("Bluetooth") != std::string::npos);
}

static void localeRollback(const fs::path &store, const char *factory) {
    Platform p;
    p.system_ui = true;
    p.monotonic = [] { return 1000; };
    {
        Core core(store.string(), factory, p);
        CHECK(core.begin() == Error::ok);
        core.tick();
        openPanel(core);
        tap(core, 205, 180);
        CHECK(core.runtime().manifest().id == "system.settings");
        const auto before = settings(core);
        CHECK(!before.contains("role5"));
        const auto blocked = store / "settings.bin.tmp";
        CHECK(fs::create_directory(blocked));
        tap(core, 100, 210);
        CHECK(text(core).find("Storage error") != std::string::npos);
        CHECK(fs::remove(blocked));
        tap(core, 140, 198);
        CHECK(text(core).find("Language") != std::string::npos);
        CHECK(settings(core) == before);
        // Persist an unrelated change before retrying the first language selection.
        tap(core, 100, 30);
        tap(core, 100, 45);
        CHECK(text(core).find("Unavailable") != std::string::npos);
        tap(core, 100, 99);
        CHECK(core.screenTimeoutSeconds() == 30);
    }
    {
        Core core(store.string(), factory, p);
        CHECK(core.begin() == Error::ok);
        CHECK(core.screenTimeoutSeconds() == 30);
        CHECK(!settings(core).contains("role5"));
        CHECK(core.launch("system.settings", "main") == Error::ok);
        tap(core, 100, 210);
        CHECK(settings(core).at("role5") == "system.locale-ru/ru");
        CHECK(text(core).find("Язык") != std::string::npos);
    }
    Core restarted(store.string(), factory, p);
    CHECK(restarted.begin() == Error::ok);
    CHECK(restarted.launch("system.settings", "main") == Error::ok);
    CHECK(text(restarted).find("Язык") != std::string::npos);
}
#endif

int main(int argc, char **argv) {
    CHECK(argc == 4);
    const fs::path store = argv[1], output = argv[3];
    fs::create_directories(output);
#ifdef FLINT_ENABLE_LUA
    for (bool ru : {false, true})
        brightnessEditor(store / (ru ? "editor-ru" : "editor-en"), argv[2], output, ru);
    localeRollback(store / "locale", argv[2]);
#endif
    muteBinding(store / "mute", argv[2]);
    bleStartupFailure(store / "ble-startup", argv[2]);
    bleSnapshots(store / "ble", argv[2], output);
    tools(store / "tools", argv[2], output);
    flashlight(store / "flashlight", argv[2], output);
    uint64_t now = 1000;
    Platform p;
    p.system_ui = true;
    p.monotonic = [&] { return now; };
    unsigned brightness = 0, changes = 0;
    bool muted = false, failMute = false, failLevel = false, rejected = false;
    p.brightness_apply = [&](unsigned percent) {
        ++changes;
        if (failLevel)
            return Error::io_error;
        brightness = percent;
        return Error::ok;
    };
    p.mute_apply = [&](bool silent) {
        if (failMute)
            return Error::io_error;
        muted = silent;
        return Error::ok;
    };
    Platform::PairingPrompt prompt;
    p.pairing_prompt = [&] { return prompt; };
    p.pairing = [&](std::string_view command) {
        rejected = command == "reject";
        return Bytes{};
    };
    sensors::Simulation light;
    sensors::Source source;
    source.id = 1;
    source.channels = sensors::bit(sensors::Channel::ambient_light);
    CHECK(light.add(source) == Error::ok);
    p.sensors = &light;
    Core core((store / "live").string(), argv[2], p);
    CHECK(core.begin() == Error::ok);
    core.tick();
    const auto face = text(core);
    const auto generation = core.runtime().generation();
    CHECK(brightness == 100 && !muted && !face.empty());
#ifdef FLINT_ENABLE_LUA
    swipe(core, 140, 28, 140, 180);
    CHECK(text(core) == face);
#endif
    swipe(core, 140, 27, 140, 74); // Short by one pixel.
    swipe(core, 140, 27, 175, 75); // Diagonal.
    input(core, InputKind::touch_down, 130, 8);
    input(core, InputKind::touch_move, 130, 100);
    input(core, InputKind::touch_up, 130, 15);
    for (const auto kind : {InputKind::touch_cancel, InputKind::focus_lost}) {
        input(core, InputKind::touch_down, 100, 5);
        input(core, kind, 100, 60);
        const auto result = core.postInput({InputKind::touch_up, 0, generation, 100, 90});
        CHECK(result == Error::ok || result == Error::not_supported);
        core.tick();
        CHECK(text(core) == face);
    }
    CHECK(core.postInput({InputKind::touch_down, 0, generation - 1, 80, 5}) == Error::stale_handle);
    input(core, InputKind::touch_down, 140, 27, 2);
    input(core, InputKind::touch_up, 140, 90, 1);
    core.tick();
    CHECK(text(core) == face);
    input(core, InputKind::touch_up, 140, 75, 2);
    CHECK(core.nextWake() == now && core.tick());
    CHECK(text(core).find("100%") != std::string::npos);
    CHECK(text(core).find("Auto") != std::string::npos);
    capture(core, output / "en.ppm");
    // The close target ends at x=58, y=56, before the profile action.
    tap(core, 11, 56);
    tap(core, 58, 55);
    tap(core, 196, 55);
    CHECK(text(core).find("Use Economy") != std::string::npos);
    CHECK(settings(core).at("brightness_mode") == "manual");
    swipe(core, 57, 55, 57, 56);
    CHECK(text(core).find("Use Economy") != std::string::npos);
    tap(core, 57, 55);
    CHECK(text(core) == face);
    openPanel(core);
    input(core, InputKind::touch_down, 74, 180, 1);
    capture(core, output / "sound-pressed.ppm");
    input(core, InputKind::touch_up, 74, 180, 2);
    CHECK(core.postInput({InputKind::touch_up, 0, generation, 74, 180, 1, now - 1}) ==
        Error::invalid_argument);
    CHECK(core.postInput({InputKind::touch_up, 0, generation, 74, 180, 1, now + 1}) ==
        Error::invalid_argument);
    input(core, InputKind::touch_cancel, 74, 180, 1);
    core.tick();
    CHECK(!muted);

    // Preview only while dragging, including a cancelled release or a change of target.
    input(core, InputKind::touch_down, 29, 149);
    input(core, InputKind::touch_move, 101, 149);
    CHECK(core.tick() && text(core).find("53%") != std::string::npos);
    CHECK(changes == 1 && settings(core).at("brightness_manual") == "100");
    input(core, InputKind::touch_cancel, 101, 149);
    input(core, InputKind::touch_up, 101, 149);
    core.tick();
    CHECK(text(core).find("100%") != std::string::npos);
    swipe(core, 55, 149, 75, 173);
    CHECK(settings(core).at("brightness_manual") == "100" && !muted);
    tap(core, 12, 149);
    CHECK(settings(core).at("brightness_manual") == "5");
    now += 1000;
    core.tick();
    CHECK(brightness == 5);
    tap(core, 189, 149);
    now += 1000;
    core.tick();
    CHECK(brightness == 100);
    tap(core, 196, 106);
    CHECK(settings(core).at("brightness_mode") == "automatic");
    now += 1000;
    core.tick();
    CHECK(brightness == 95);
    capture(core, output / "automatic.ppm");
    swipe(core, 220, 190, 80, 190);
    tap(core, 74, 120);
    swipe(core, 130, 192, 130, 40);
    CHECK(brightness == 100 && settings(core).at("brightness_mode") == "automatic");
    failLevel = true;
    tap(core, 140, 120);
    CHECK(brightness == 100 && core.brightnessRestorePending());
    failLevel = false;
    now += 1000;
    core.tick();
    // The simulated sensor publishes 0 lux. Restore its target without a 5% slew.
    CHECK(brightness == 10 && settings(core).at("brightness_mode") == "automatic");
    tap(core, 74, 120);
    swipe(core, 130, 192, 130, 40);
    CHECK(brightness == 100);
    failLevel = true;
    core.notifyDisplayOff();
    CHECK(core.brightnessRestorePending() && light.nextWake() == UINT64_MAX);
    core.tick();
    now += 1000;
    core.tick();
    CHECK(core.brightnessRestorePending() && core.nextWake(DisplayState::off) > now + 1000);
    light.available(1, false);
    core.notifyDisplayWake();
    CHECK(core.brightnessRestorePending() && light.nextWake() != UINT64_MAX);
    failLevel = false;
    core.tick();
    now += 1000;
    CHECK(core.tick() && !core.brightnessRestorePending() && brightness == 15);
    light.available(1, true);
    now += source.minIntervalMs;
    core.tick();
    CHECK(brightness == 15);
    now += 1000 - source.minIntervalMs;
    core.tick();
    CHECK(brightness == 10);
    openPanel(core);
    tap(core, 224, 133);
    CHECK(settings(core).at("brightness_mode") == "manual");
    now += 1000;
    core.tick();
    CHECK(brightness == 100);
    tap(core, 224, 133);
    const auto block = store / "live/settings.bin.tmp";
    CHECK(fs::create_directory(block));
    tap(core, 101, 149);
    CHECK(settings(core).at("brightness_mode") == "automatic");
    CHECK(settings(core).at("brightness_manual") == "100");
    CHECK(text(core).find("Action failed") != std::string::npos);
    CHECK(fs::remove(block));
    swipe(core, 169, 146, 101, 149);
    CHECK(settings(core).at("brightness_mode") == "manual");
    failLevel = true;
    now += 1000;
    CHECK(core.tick());
    CHECK(brightness == 100 && text(core).find("Action failed") != std::string::npos);
    failLevel = false;
    now += 1000;
    CHECK(core.tick() && brightness == 53);
    CHECK(text(core).find("53%") != std::string::npos);
    // Returning to the last acknowledged level must clear a later failed attempt too.
    failLevel = true;
    tap(core, 29, 149);
    now += 1000;
    core.tick();
    CHECK(text(core).find("Action failed") != std::string::npos);
    failLevel = false;
    tap(core, 101, 149);
    now += 1000;
    core.tick();
    CHECK(text(core).find("53%") != std::string::npos);

    const auto companionSetting = [&](std::string_view key, std::string_view value) {
        Writer w;
        w.text(key);
        w.text(value);
        Session owner{true, true, 7};
        const auto reply = core.handle({Method::settings_set, 1, false, w.data}, owner);
        CHECK(Reader{reply.payload}.n(2) == 0);
        core.tick();
    };
    const auto profile = [&](std::string_view name) { companionSetting("power_profile", name); };
    input(core, InputKind::touch_down, 74, 198);
    input(core, InputKind::touch_up, 74, 198);
    companionSetting("audio_muted", "1");
    CHECK(muted && settings(core).at("audio_muted") == "1");
    companionSetting("audio_muted", "0");
    input(core, InputKind::touch_down, 29, 149);
    companionSetting("brightness_manual", "53");
    input(core, InputKind::touch_up, 29, 149);
    core.tick();
    CHECK(settings(core).at("brightness_manual") == "53");
    // Profile changes commit once on release. Gaps and cancelled contacts leave it unchanged.
    for (auto [x, y] : {std::pair{11, 78}, {268, 78}, {140, 100}, {140, 105}, {192, 140}, {70, 168},
             {140, 200}, {74, 226}})
        tap(core, x, y);
    input(core, InputKind::touch_down, 12, 56);
    capture(core, output / "economy-pressed.ppm");
    input(core, InputKind::touch_move, 11, 56);
    input(core, InputKind::touch_up, 12, 56);
    CHECK(core.tick() && settings(core).at("power_profile") == "balanced");
    CHECK(fs::create_directory(block));
    tap(core, 267, 99);
    CHECK(settings(core).at("power_profile") == "balanced");
    CHECK(text(core).find("Balanced") != std::string::npos &&
        text(core).find("Action failed") != std::string::npos);
    CHECK(fs::remove(block));
    // A Companion write wins even if the old tap has already been released before tick.
    static constexpr struct {
        const char *initial, *requested, *title;
    } profileCases[] = {{"balanced", "performance", "Performance"},
        {"balanced", "balanced", "Balanced"}, {"economy", "economy", "Economy"}};
    for (const auto &[initial, requested, title] : profileCases) {
        for (bool released : {false, true}) {
            // Reasserting the current profile must also cancel a conflicting local tap.
            profile(initial);
            input(core, InputKind::touch_down, 120, 78);
            if (released)
                input(core, InputKind::touch_up, 120, 78);
            profile(requested);
            if (!released)
                input(core, InputKind::touch_up, 120, 78);
            core.tick();
            CHECK(settings(core).at("power_profile") == requested);
            CHECK(text(core).find(title) != std::string::npos);
        }
    }
    profile("night");
    tap(core, 12, 56);
    CHECK(settings(core).at("power_profile") == "economy");
    tap(core, 267, 99);
    CHECK(settings(core).at("power_profile") == "balanced");
    profile("performance");
    tap(core, 140, 78);
    CHECK(settings(core).at("power_profile") == "economy");
    now += 1000;
    core.tick();
    CHECK(brightness == 40 && text(core).find("40% · max 40%") != std::string::npos);
    capture(core, output / "economy.ppm");
    CHECK(settings(core).at("brightness_manual") == "53");
    input(core, InputKind::touch_down, 173, 149);
    CHECK(text(core).find("100% · max 40%") != std::string::npos);
    input(core, InputKind::touch_cancel, 173, 149);
    failLevel = true;
    profile("night");
    CHECK(brightness == 40 && text(core).find("Action failed") != std::string::npos);
    const auto failedCalls = changes;
    failLevel = false;
    now += 999;
    core.tick();
    CHECK(changes == failedCalls);
    ++now;
    core.tick();
    CHECK(brightness == 10 && text(core).find("10%") != std::string::npos);
    const auto nightSlider = [&](const std::string &language, const std::string &label) {
        const auto checkFrame = [&](int percent, int thumbCenter, const char *state) {
            FlintRender::Scene scene;
            CHECK(core.scene(scene) == Error::ok);
            CHECK(text(core).find(std::to_string(percent) + "% · " + label) != std::string::npos);
            const auto &thumb = scene.ops[16];
            CHECK(thumb.x + thumb.w / 2 == thumbCenter);
            capture(core, output / (language + "-night-" + state + ".ppm"));
            CHECK(brightness == 10);
        };
        input(core, InputKind::touch_down, 173, 149);
        checkFrame(100, 173, "held-100");
        input(core, InputKind::touch_up, 173, 149);
        core.tick();
        CHECK(settings(core).at("brightness_manual") == "100");
        checkFrame(10, 37, "released-100");
        input(core, InputKind::touch_down, 173, 149);
        input(core, InputKind::touch_move, 101, 149);
        checkFrame(53, 102, "held-53");
        input(core, InputKind::touch_up, 101, 149);
        core.tick();
        CHECK(settings(core).at("brightness_manual") == "53");
        checkFrame(10, 37, "released-53");
    };
    nightSlider("en", "max 10%");
    profile("balanced");
    CHECK(text(core).find("10%") != std::string::npos); // Last acknowledged until the next write.
    now += 1000;
    core.tick();
    CHECK(brightness == 53 && text(core).find("53%") != std::string::npos);

    swipe(core, 74, 180, 207, 180);
    CHECK(!muted && core.runtime().generation() == generation);
    input(core, InputKind::touch_down, 74, 180);
    input(core, InputKind::touch_move, 74, 155);
    input(core, InputKind::touch_up, 74, 180);
    core.tick();
    CHECK(!muted);
    failMute = true;
    tap(core, 74, 180);
    CHECK(!muted && settings(core).at("audio_muted") == "1");
    CHECK(text(core).find("Error") != std::string::npos);
    failMute = false;
    tap(core, 74, 180);
    CHECK(muted && text(core).find("Silent") != std::string::npos);
    capture(core, output / "silent.ppm");
    tap(core, 33, 29);
    CHECK(text(core) == face);
    openPanel(core);
    swipe(core, 74, 180, 74, 98);
    CHECK(muted && text(core) == face);

    // If the prompt arrives before dispatch, it takes precedence over a completed tap.
    openPanel(core);
    input(core, InputKind::touch_down, 74, 180);
    input(core, InputKind::touch_up, 74, 180);
    prompt.code = 123456;
    core.tick();
    CHECK(text(core).find("123456") != std::string::npos && muted);
    swipe(core, 140, 5, 140, 110);
    CHECK(text(core).find("123456") != std::string::npos && !rejected);
    tap(core, 140, 200);
    CHECK(rejected);
    prompt.code = -1;
    core.tick();
    CHECK(text(core) == face);

    openPanel(core);
    tap(core, 74, 180);
    CHECK(!muted && text(core).find("Sound on") != std::string::npos);
    tap(core, 74, 180);
    CHECK(muted);
    // Receiving a package cancels the panel's uncommitted gesture.
    input(core, InputKind::touch_down, 74, 180);
    Session installer{true, true, 8};
    Writer transfer;
    transfer.n(1024);
    transfer.text(std::string(64, 'a'));
    const auto reply = core.handle({Method::install_begin, 1, false, transfer.data}, installer);
    CHECK(Reader{reply.payload}.n(2) == 0);
    input(core, InputKind::touch_up, 74, 180);
    core.tick();
    CHECK(muted && text(core).find("Receiving") != std::string::npos);
    tap(core, 140, 200);
    CHECK(text(core) == face);
    openPanel(core);
    tap(core, 205, 180);
#ifdef FLINT_ENABLE_LUA
    CHECK(core.runtime().manifest().id == "system.settings");
    swipe(core, 30, 110, 160, 110);
    CHECK(core.runtime().manifest().id == "system.clock");
    swipe(core, 160, 12, 30, 13);
    now += 1100;
    core.tick();
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(core.launch("system.clock", "main") == Error::ok);
    openPanel(core);
#else
    CHECK(text(core).find("Use Economy") != std::string::npos);
#endif
    Session session{true, true, 5};
    Writer locale;
    locale.n(unsigned(Role::locale), 1);
    locale.text("system.locale-ru/ru");
    auto response = core.handle({Method::role_set, 1, false, locale.data}, session);
    CHECK(Reader{response.payload}.n(2) == 0);
    CHECK(text(core).find("Без звука") != std::string::npos);
    capture(core, output / "ru.ppm");
    swipe(core, 220, 190, 80, 190);
    CHECK(text(core).find("Недоступен") != std::string::npos);
    capture(core, output / "tools-ru.ppm");
    tap(core, 74, 120);
    input(core, InputKind::touch_down, 120, 200);
    input(core, InputKind::touch_move, 120, 48);
    core.tick();
    CHECK(text(core) == "100%До 100%");
    capture(core, output / "flash-ru.ppm");
    input(core, InputKind::touch_up, 120, 48);
    core.tick();
    tap(core, 140, 120);
    tap(core, 180, 140);
    capture(core, output / "lock-ru.ppm");
    CHECK(core.consumePowerButton(DisplayState::active));
    core.tick();
    swipe(core, 80, 190, 220, 190);
    tap(core, 140, 78);
    CHECK(text(core).find("Экономичный") != std::string::npos);
    capture(core, output / "ru-economy.ppm");
    tap(core, 140, 78);
    CHECK(text(core).find("Сбалансированный") != std::string::npos);
    profile("night");
    nightSlider("ru", "до 10%");
    profile("balanced");
    now += 1000;
    core.tick();
    input(core, InputKind::touch_down, 75, 180);
    capture(core, output / "silent-pressed.ppm");
    input(core, InputKind::focus_lost, 75, 180);
    CHECK(muted && text(core).find("Включить экономию") == std::string::npos);

    profile("watch_only");
    swipe(core, 130, 5, 130, 110);
    capture(core, output / "ru-watch-only.ppm");
    tap(core, 206, 198);
    CHECK(text(core).find("Выйти") != std::string::npos);
    tap(core, 74, 78);
    CHECK(settings(core).at("power_profile") == "balanced");

    p.sensors = nullptr;
    brightness = 0;
    muted = false;
    Core restored((store / "live").string(), argv[2], p);
    CHECK(restored.begin() == Error::ok && muted && brightness == 53);
    swipe(restored, 130, 5, 130, 110);
    CHECK(text(restored).find("Авто") == std::string::npos);
    capture(restored, output / "manual.ppm");
    p.mute_apply = {};
    p.brightness_apply = {};
    Core limited((store / "limited").string(), argv[2], p);
    CHECK(limited.begin() == Error::ok);
    openPanel(limited);
    tap(limited, 29, 149);
    tap(limited, 74, 180);
    CHECK(text(limited).find("No audio") != std::string::npos);
    CHECK(text(limited).find('%') == std::string::npos);
    capture(limited, output / "limited.ppm");
    CHECK(limited.launch("system.clock", "main") == Error::ok);
    CHECK(text(limited).find("Use Economy") == std::string::npos);
#ifdef FLINT_ENABLE_LUA
    CHECK(limited.launch("test.face", "main") == Error::ok);
    input(limited, InputKind::touch_down, 100, 14);
    limited.notifyDisplayOff();
    input(limited, InputKind::touch_up, 100, 14);
    limited.tick();
    CHECK(text(limited) == "1/1");
    swipe(limited, 100, 28, 100, 130);
    CHECK(text(limited) == "2/2");
    openPanel(limited);
    swipe(limited, 220, 190, 80, 190);
    tap(limited, 180, 140);
    tap(limited, 70, 80);
    swipe(limited, 130, 5, 130, 200);
    CHECK(limited.consumePowerButton(DisplayState::active));
    limited.tick();
    tap(limited, 30, 30);
    CHECK(text(limited) == "2/2");
    p.system_ui = false;
    Core headless((store / "headless").string(), argv[2], p);
    CHECK(headless.begin() == Error::ok);
    swipe(headless, 140, 5, 140, 120);
    CHECK(text(headless) == face);
#endif
    std::cout << "Quick panel, gestures, persistence, hardware errors and pairing passed\n";
}
