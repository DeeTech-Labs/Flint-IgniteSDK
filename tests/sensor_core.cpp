#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <flint/sensor_simulation.h>
#include <fstream>
#include <iostream>
#include <memory>

using namespace flint;
namespace fs = std::filesystem;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
static std::string value(Runtime &runtime, std::string_view key) {
    FlintRender::Scene scene;
    CHECK(runtime.render({}, scene) == Error::ok);
    const std::string text(reinterpret_cast<const char *>(scene.data), scene.used);
    const auto found = text.find(std::string(key) + "=");
    CHECK(found != std::string::npos);
    const auto begin = found + key.size() + 1;
    return text.substr(begin, text.find(';', begin) - begin);
}
static std::string bytes(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
static void panelSleep(const fs::path &root, const char *factory) {
    uint64_t now = 1000;
    sensors::Simulation backend;
    sensors::Source light;
    light.id = 2;
    light.channels = sensors::bit(sensors::Channel::ambient_light);
    CHECK(backend.add(light) == Error::ok);
    Platform platform;
    platform.monotonic = [&] { return now; };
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
    } gate(backend);
    platform.sensors = &gate;
    platform.rtc_read = [](uint64_t &) { return Error::source_unavailable; };
    platform.rtc_set = [](uint64_t, uint64_t &token) {
        token = 1;
        return Error::ok;
    };
    platform.rtc_result = [](uint64_t, bool &complete) {
        complete = false;
        return Error::ok;
    };
    unsigned level = 0, writes = 0;
    platform.brightness_apply = [&](unsigned value) {
        level = value;
        ++writes;
        return Error::ok;
    };
    Core core((root / "panel").string(), factory, platform);
    CHECK(core.begin() == Error::ok);
    Session owner{true, true, 1};
    const auto request = [&](Method method, Writer &data) {
        const auto reply = core.handle({method, 1, false, data.data}, owner);
        CHECK(Reader{reply.payload}.n(2) == unsigned(Error::ok));
    };
    const auto set = [&](const char *key, const char *value) {
        Writer data;
        data.text(key);
        data.text(value);
        request(Method::settings_set, data);
        core.tick();
    };
    set("brightness_mode", "automatic");
    for (unsigned i = 0; i < 22; ++i) {
        now += 1000;
        core.tick();
    }
    CHECK(level == 10 && backend.nextWake() == now + 1000);
    const auto samples = backend.sampleCount();
    const auto applied = writes;
    core.notifyDisplayOff();
    const auto end = now + 3600000;
    unsigned wakes = 0;
    while (core.nextWake(DisplayState::off) <= end) {
        const auto next = core.nextWake(DisplayState::off);
        CHECK(next > now && ++wakes <= 3600);
        now = next;
        core.tick();
    }
    std::cout << "ALS off for one hour: " << wakes << " wakes, "
              << backend.sampleCount() - samples << " samples\n";
    CHECK(wakes == 0 && backend.sampleCount() == samples && writes == applied);
    CHECK(backend.nextWake() == UINT64_MAX);
    now = end;
    core.tick();
    CHECK(level == 10 && backend.nextWake() == UINT64_MAX);
    // A separate diagnostic lease still owns ALS. Its bright cached sample must
    // not raise the first post-wake frame, even at the same monotonic timestamp.
    CHECK(backend.setValue(2, sensors::Channel::ambient_light, {1000, 0, 0}) == Error::ok);
    Writer start;
    start.n(1, 1);
    start.n(2, 2);
    start.n(light.channels, 1);
    start.n(200);
    start.n(5000);
    request(Method::sensor_diagnostic, start);
    core.tick();
    CHECK(backend.sampleCount() == samples + 1 && backend.nextWake() == now + 200);
    core.notifyDisplayOff();
    now += 200;
    core.tick();
    CHECK(level == 10 && backend.sampleCount() == samples + 2);
    core.notifyDisplayWake();
    core.notifyDisplayWake();
    CHECK(level == 10 && writes == applied);
    core.tick();
    CHECK(level == 10 && backend.nextWake() == now + 200);
    now += 200;
    core.tick();
    core.tick();
    CHECK(level == 15);
    Writer stop;
    stop.n(0, 1);
    request(Method::sensor_diagnostic, stop);
    core.tick();
    CHECK(backend.nextWake() != UINT64_MAX);
    Writer utc;
    utc.n(1800000000, 8);
    request(Method::time_set, utc);
    core.tick();
    core.notifyDisplayOff();
    CHECK(backend.nextWake() == UINT64_MAX);
    CHECK(core.nextWake(DisplayState::off) == now + 50);
    set("power_profile", "night");
    CHECK(level == 10 && backend.nextWake() == UINT64_MAX);
    set("brightness_mode", "manual");
    set("brightness_manual", "70");
    set("power_profile", "balanced");
    now += 1000;
    core.tick();
    CHECK(level == 70 && backend.nextWake() == UINT64_MAX);
    core.notifyDisplayWake();
    CHECK(level == 70 && backend.nextWake() == UINT64_MAX);

    now += light.staleAfterMs;
    set("brightness_fallback", "35");
    CHECK(backend.setValue(2, sensors::Channel::ambient_light, {}) == Error::ok);
    set("brightness_mode", "automatic");
    const auto advance = [&](unsigned ms) {
        now += ms;
        core.tick();
        core.tick();
    };
    for (bool frozen : {false, true}) {
        for (unsigned i = 0; i < 14; ++i)
            advance(1000);
        CHECK(level == 10);
        core.notifyDisplayOff();
        gate.frozen = frozen;
        backend.available(2, frozen);
        for (unsigned i = 0; i < 3; ++i) {
            core.notifyDisplayWake();
            advance(10);
            CHECK(level == 10);
            core.notifyDisplayOff();
            CHECK(core.nextWake(DisplayState::off) == UINT64_MAX);
        }
        core.notifyDisplayWake();
        const auto wake = now;
        CHECK(core.nextWake() <= wake + 1000);
        advance(999);
        CHECK(level == 10 && core.nextWake() == wake + 1000);
        core.notifyDisplayWake(); // A duplicate notification cannot extend the grace period.
        advance(1);
        std::cout << (frozen ? "Frozen" : "Failed") << " ALS after one second: " << level << "%\n";
        CHECK(level == 15);
        for (unsigned expected : {20, 25, 30, 35, 35}) {
            advance(1000);
            CHECK(level == expected);
        }
        gate.frozen = false;
        backend.available(2, true);
        advance(1000);
        CHECK(level == 30);
    }

    // The cached dark sample is still within its 5 s lifetime. Switching modes
    // must neither accept it after wake nor restart the 1 s grace period.
    set("brightness_manual", "30");
    core.notifyDisplayOff();
    gate.frozen = true;
    const auto count = backend.sampleCount();
    const auto wake = now;
    core.notifyDisplayWake();
    advance(250);
    set("brightness_mode", "manual");
    CHECK(level == 30 && backend.nextWake() == UINT64_MAX);
    advance(500);
    set("brightness_mode", "automatic");
    advance(249);
    CHECK(level == 30);
    const auto deadline = core.nextWake();
    advance(1);
    std::cout << "Frozen ALS after mode switch at +1 s: " << level << "%\n";
    CHECK(level == 35); // Fallback, not a step toward the cached 10%.
    CHECK(deadline == wake + 1000);

    // Manual output still works after the deadline. Back in automatic mode
    // only a fresh reading can move the level toward the dark target.
    set("brightness_manual", "20");
    set("brightness_mode", "manual");
    advance(1000);
    CHECK(level == 20 && backend.nextWake() == UINT64_MAX);
    set("brightness_mode", "automatic");
    advance(1000);
    CHECK(level == 25 && backend.sampleCount() == count);
    gate.frozen = false;
    advance(100);
    advance(900);
    CHECK(level == 20 && backend.sampleCount() > count);
}

static void fallbackRestart(const fs::path &root, const char *factory) {
    const auto store = root / "fallback";
    const auto settings = store / "settings.bin";
    const auto temporary = store / "settings.bin.tmp";
    sensors::Simulation backend;
    sensors::Source light;
    light.id = 1;
    light.channels = sensors::bit(sensors::Channel::ambient_light);
    CHECK(backend.add(light) == Error::ok);
    backend.available(light.id, false);
    uint64_t now = 1000;
    unsigned acknowledged = 0, attempted = 0, calls = 0;
    bool reject = false;
    Platform platform;
    platform.monotonic = [&] { return now; };
    platform.sensors = &backend;
    platform.system_ui = true;
    platform.brightness_apply = [&](unsigned level) {
        ++calls;
        attempted = level;
        if (reject)
            return Error::io_error;
        acknowledged = level;
        return Error::ok;
    };
    std::unique_ptr<Core> core;
    Session session{true, true, 1};
    const auto boot = [&] {
        core.reset();
        core = std::make_unique<Core>(store.string(), factory, platform);
        CHECK(core->begin() == Error::ok);
        core->tick();
    };
    const auto set = [&](const char *key, const char *value, Error expected = Error::ok) {
        Writer data;
        data.text(key);
        data.text(value);
        const auto frame = core->handle({Method::settings_set, 1, false, data.data}, session);
        Reader in{frame.payload};
        CHECK(in.n(2) == unsigned(expected) && in.done());
    };
    const auto read = [&](Method method, std::string_view wanted) {
        const auto frame = core->handle({method, 2, false, {}}, session);
        Reader in{frame.payload};
        CHECK(in.n(2) == unsigned(Error::ok));
        std::string result;
        for (auto count = in.n(2); count; --count) {
            const auto key = in.text(80);
            const auto value = in.text(192);
            if (key == wanted)
                result = value;
        }
        CHECK(in.done() && !result.empty());
        return result;
    };
    const auto check = [&](const char *fallback, const char *profile, Error error) {
        CHECK(read(Method::settings_get, "brightness_mode") == "automatic");
        CHECK(read(Method::settings_get, "brightness_fallback") == fallback);
        CHECK(read(Method::settings_get, "power_profile") == profile);
        CHECK(read(Method::diagnostics, "brightness_apply_error") == std::to_string(unsigned(error)));
    };
    const auto panel = [&](std::string_view text) {
        FlintRender::Scene scene;
        CHECK(core->scene(scene) == Error::ok);
        const std::string_view labels(reinterpret_cast<const char *>(scene.data), scene.used);
        CHECK(labels.find(text) != std::string_view::npos);
    };
    const auto advance = [&](unsigned ms) {
        now += ms;
        core->tick();
    };

    boot();
    set("brightness_fallback", "35");
    set("brightness_mode", "automatic");
    boot();
    check("35", "balanced", Error::ok);
    CHECK(acknowledged == 35);
    const auto generation = core->runtime().generation();
    CHECK(core->postInput({InputKind::touch_down, 0, generation, 140, 10}) == Error::ok);
    CHECK(core->postInput({InputKind::touch_up, 0, generation, 140, 90}) == Error::ok);
    core->tick();
    panel("35%");
    const auto original = bytes(settings);
    CHECK(!original.empty() && fs::create_directory(temporary));
    const auto before = calls;
    set("brightness_fallback", "65", Error::io_error);
    advance(1000);
    check("35", "balanced", Error::ok);
    CHECK(bytes(settings) == original && acknowledged == 35 && calls == before);
    CHECK(fs::remove(temporary));

    // The acknowledgement covers persistence. The next policy tick can still fail.
    reject = true;
    set("brightness_fallback", "65");
    check("65", "balanced", Error::ok);
    const auto saved = bytes(settings);
    CHECK(saved != original && calls == before);
    advance(1000);
    check("65", "balanced", Error::io_error);
    CHECK(attempted == 40 && acknowledged == 35 && bytes(settings) == saved);
    panel("—");
    reject = false;
    advance(999);
    CHECK(calls == before + 1 && acknowledged == 35);
    advance(1);
    check("65", "balanced", Error::ok);
    CHECK(calls == before + 2 && acknowledged == 40);
    panel("40%");

    // The same saved target is capped on boot and on a retry after another refusal.
    set("power_profile", "economy");
    reject = true;
    boot();
    check("65", "economy", Error::io_error);
    CHECK(attempted == 40 && acknowledged == 40);
    reject = false;
    advance(1000);
    check("65", "economy", Error::ok);
    CHECK(acknowledged == 40);
    set("power_profile", "balanced");
    const auto balanced = bytes(settings);
    boot();
    check("65", "balanced", Error::ok);
    CHECK(acknowledged == 65);
    CHECK(bytes(settings) == balanced);
}

static void hardwareTests(const fs::path &root, const char *factory) {
    uint64_t at = 1000;
    sensors::Simulation backend;
    sensors::Source light;
    light.id = 2;
    light.channels = sensors::bit(sensors::Channel::ambient_light);
    std::array<sensors::Vector3, 6> lux{};
    lux[3].x = 100;
    CHECK(backend.add(light, lux) == Error::ok);
    sensors::Source temperature;
    temperature.id = 1;
    temperature.channels = 1;
    CHECK(backend.add(temperature) == Error::ok);
    backend.available(2, false);
    std::vector<unsigned> brightness;
    bool acknowledged = false;
    Error acknowledgement = Error::ok;
    unsigned rtcWrites{};
    bool failMute{}, muted{};
    Platform platform;
    platform.build_id = "sensor-hardware-test";
    platform.sensors = &backend;
    platform.memory = {144 * 1024, 0, 100000};
    platform.monotonic = [&] { return at; };
    platform.brightness_apply = [&](unsigned percent) {
        brightness.push_back(percent);
        return Error::ok;
    };
    platform.mute_apply = [&](bool value) {
        muted = value; // Fail closed for new beep requests even if stop acknowledgement fails.
        return failMute ? Error::io_error : Error::ok;
    };
    platform.rtc_read = [](uint64_t &) { return Error::source_unavailable; };
    platform.rtc_set = [&](uint64_t, uint64_t &token) {
        token = ++rtcWrites;
        return Error::ok;
    };
    platform.rtc_result = [&](uint64_t, bool &complete) {
        complete = acknowledged;
        return acknowledgement;
    };
    Core core((root / "hardware").string(), factory, platform);
    CHECK(core.begin() == Error::ok);
    Session session{true, true, 701};
    uint32_t sequence{};
    auto request = [&](Method method, Bytes payload = {}) {
        auto frame = core.handle({method, ++sequence, false, std::move(payload)}, session);
        Reader input{frame.payload};
        auto result = Error(input.n(2));
        CHECK(input.valid);
        return result;
    };
    auto setting = [&](std::string_view key, std::string_view value) {
        Writer w;
        w.text(key);
        w.text(value);
        CHECK(request(Method::settings_set, w.data) == Error::ok);
    };
    failMute = true;
    Writer mute;
    mute.text("audio_muted");
    mute.text("1");
    CHECK(request(Method::settings_set, mute.data) == Error::io_error && muted);
    const auto saved = core.handle({Method::settings_get, ++sequence, false, {}}, session);
    Reader settings{saved.payload};
    CHECK(settings.n(2) == 0);
    Values snapshot;
    const auto count = settings.n(2);
    for (unsigned i = 0; i < count; ++i) {
        const auto key = settings.text();
        snapshot[key] = settings.text();
    }
    CHECK(settings.done() && snapshot["audio_muted"] == "1");
    failMute = false;
    setting("audio_muted", "0");
    CHECK(!muted);
    auto step = [&](uint64_t delay = 1000) {
        at += delay;
        core.tick();
        core.tick();
    };
    auto grant = [&](bool enabled) {
        Writer w;
        w.text("test.sensors");
        w.text("ui.brightness");
        w.text("");
        w.n(enabled, 1);
        return request(Method::permission_set, w.data);
    };
    auto overrideBrightness = [&] {
        CHECK(core.postInput({InputKind::press, 5, core.runtime().generation()}) == Error::ok);
        core.tick();
        return value(core.runtime(), "result");
    };
    setting("brightness_manual", "30");
    step();
    CHECK(brightness.back() == 30);
    setting("brightness_fallback", "35");
    setting("brightness_mode", "automatic");
    step();
    CHECK(brightness.back() == 35 && backend.nextWake() != UINT64_MAX);
    // The fallback is also a personal setting. A cap must take effect without
    // waiting for the ALS slew limiter, then let the fallback recover normally.
    setting("power_profile", "watch_only");
    step(0);
    CHECK(brightness.back() == 20);
    setting("power_profile", "balanced");
    for (int i = 0; i < 3; ++i)
        step();
    CHECK(brightness.back() == 35);
    backend.available(2, true);
    step();
    CHECK(brightness.back() == 40); // Slew limited by five percentage points per second.
    const auto calls = brightness.size();
    core.tick();
    CHECK(brightness.size() == calls);
    for (unsigned i = 0; i < 5; ++i)
        step();
    const auto stable = brightness.back();
    const auto stableCalls = brightness.size();
    lux[3].x = 101;
    CHECK(backend.setValues(2, lux) == Error::ok);
    step();
    CHECK(brightness.back() == stable && brightness.size() == stableCalls); // Hysteresis.
    CHECK(stable > 40);
    // A fresh change to 150 lux stays inside the deadband after filtering.
    // Forgetting that filter on a reserve edit would apply the raw sample instead.
    lux[3].x = 150;
    CHECK(backend.setValues(2, lux) == Error::ok);
    step();
    setting("brightness_fallback", "60");
    step(0);
    CHECK(brightness.back() == stable && brightness.size() == stableCalls);
    lux[3].x = 101;
    CHECK(backend.setValues(2, lux) == Error::ok);
    setting("brightness_mode", "manual");
    setting("brightness_manual", "41");
    step();
    CHECK(brightness.back() == 41);
    setting("brightness_mode", "automatic");
    setting("power_profile", "economy");
    step(0);
    CHECK(brightness.back() == 40);
    setting("power_profile", "balanced");
    step();
    CHECK(brightness.back() == 45);
    fs::copy_file(
        root / "sensors.ignit", core.packages().staging(), fs::copy_options::overwrite_existing);
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(overrideBrightness() == "5");
    CHECK(grant(true) == Error::ok);
    CHECK(overrideBrightness() == "0");
    step();
    CHECK(brightness.back() == 90);
    // Neither a reserve edit nor mute may cancel the five-second brightness request.
    setting("brightness_fallback", "35");
    const auto beforeMute = brightness.size();
    setting("audio_muted", "1");
    step();
    CHECK(muted && brightness.size() == beforeMute && brightness.back() == 90);
    setting("audio_muted", "0");
    step();
    CHECK(!muted && brightness.size() == beforeMute && brightness.back() == 90);
    setting("power_profile", "economy");
    step(0);
    CHECK(brightness.back() == 40);
    CHECK(overrideBrightness() == "0");
    step();
    CHECK(brightness.back() == 40);
    setting("power_profile", "performance");
    step();
    CHECK(brightness.back() == 90); // Original temporary request still owns the output.
    CHECK(grant(false) == Error::ok);
    step();
    CHECK(brightness.back() < 90);
    CHECK(grant(true) == Error::ok);
    CHECK(overrideBrightness() == "0");
    step();
    CHECK(brightness.back() == 90);
    core.disconnect(session);
    session = {true, true, 702};
    CHECK(overrideBrightness() == "5");
    step();
    CHECK(brightness.back() < 90);
    setting("brightness_mode", "manual");
    step();
    const auto idleSamples = backend.sampleCount();
    step();
    CHECK(backend.sampleCount() == idleSamples && backend.nextWake() == UINT64_MAX);
    // Durable UTC acknowledgement is distinct from the eventual RTC write acknowledgement.
    Writer utc;
    utc.n(1793740000, 8);
    CHECK(request(Method::time_set, utc.data) == Error::ok && rtcWrites == 1);
    CHECK(core.now() == 1793740000 &&
        bytes(fs::path(core.packages().root()) / "epoch") == "1793740000");
    CHECK(request(Method::time_set, utc.data) == Error::invalid_state);
    const auto deadline = backend.nextWake();
    step(50);
    CHECK(backend.nextWake() == deadline);
    acknowledged = true;
    acknowledgement = Error::io_error;
    step(50);
    CHECK(request(Method::time_set, utc.data) == Error::ok && rtcWrites == 2);
    acknowledgement = Error::ok;
    step(50);
    // Session brightness grants are not durable across restart.
    CHECK(grant(true) == Error::ok);
    CHECK(core.runtime().stop() == Error::ok);
    Core reboot((root / "hardware").string(), factory, platform);
    CHECK(reboot.begin() == Error::ok && reboot.launch(id, "main") == Error::ok);
    CHECK(reboot.postInput({InputKind::press, 5, reboot.runtime().generation()}) == Error::ok);
    reboot.tick();
    CHECK(value(reboot.runtime(), "result") == "5");
}
int main(int argc, char **argv) {
    CHECK(argc == 3);
    const fs::path root = argv[1];
    uint64_t now = 1000;
    sensors::Simulation backend;
    sensors::Source source;
    source.id = 1;
    source.channels = 7;
    source.minIntervalMs = 100;
    std::array<sensors::Vector3, 6> values{};
    values[0].x = 23.5;
    values[1].x = 100000;
    values[2].x = 55;
    CHECK(backend.add(source, values) == Error::ok);
    Platform platform;
    platform.build_id = "sensor-core-tests";
    platform.monotonic = [&] { return now; };
    platform.memory = {144 * 1024, 0, 100000};
    platform.sensors = &backend;
    Core core((root / "store").string(), argv[2], platform);
    CHECK(core.begin() == Error::ok);
    Session session{true, true, 91};
    uint32_t sequence{};
    auto request = [&](Method method, Bytes payload = {}) {
        auto frame = core.handle({method, ++sequence, false, std::move(payload)}, session);
        Reader input{frame.payload};
        const auto result = Error(input.n(2));
        CHECK(input.valid);
        return result;
    };
    auto install = [&](std::string name) {
        fs::copy_file(root / (name + ".ignit"), core.packages().staging(),
            fs::copy_options::overwrite_existing);
        std::string id;
        const auto result = core.packages().commit(core.packages().staging(), id);
        if (result != Error::ok)
            std::cerr << "install " << name << " error " << unsigned(result) << '\n';
        CHECK(result == Error::ok);
        return id;
    };
    auto grant = [&](std::string_view id, bool enabled) {
        Writer w;
        w.text(id);
        w.text("sensors.temperature");
        w.text("");
        w.n(enabled, 1);
        return request(Method::permission_set, w.data);
    };
    auto press = [&](int command) {
        CHECK(
            core.postInput({InputKind::press, command, core.runtime().generation()}) == Error::ok);
        core.tick();
    };
    auto step = [&](uint64_t delay = 100) {
        now += delay;
        core.tick();
    };
    auto idle = [&] {
        const auto count = backend.sampleCount();
        step(1000);
        CHECK(backend.sampleCount() == count && backend.nextWake() == UINT64_MAX);
    };
    const auto id = install("sensors");
    const auto undeclared = install("undeclared");
    const auto crash = install("crash");
    const auto native = install("native");
    const auto instruction = install("instruction");
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(value(core.runtime(), "load") == "13");
    CHECK(value(core.runtime(), "loading_update") == "13");
    CHECK(backend.sampleCount() == 0); // Neither chunk nor update(0) can create hardware demand.
    press(1);
    CHECK(value(core.runtime(), "result") == "5");
    idle();
    CHECK(core.launch(undeclared, "main") == Error::ok);
    CHECK(grant(undeclared, true) == Error::permission_denied);
    press(1);
    CHECK(value(core.runtime(), "result") == "5");
    idle();
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(grant(id, true) == Error::ok);
    press(1);
    CHECK(value(core.runtime(), "result") == "0");
    step();
    CHECK(value(core.runtime(), "events") == "1" && value(core.runtime(), "filtered") == "1");
    // Removing a different installed package must not revoke this Runtime's subscriptions.
    const auto activeGeneration = core.runtime().generation();
    const auto eventsBeforeRemove = std::stoi(value(core.runtime(), "events"));
    Writer removeOther;
    removeOther.text(crash);
    CHECK(request(Method::remove, removeOther.data) == Error::ok);
    CHECK(core.runtime().manifest().id == id && core.runtime().generation() == activeGeneration);
    step();
    CHECK(std::stoi(value(core.runtime(), "events")) > eventsBeforeRemove);
    CHECK(backend.nextWake() != UINT64_MAX);
    CHECK(install("crash") == crash); // Restore the independent crash fixture used below.
    press(2);
    CHECK(value(core.runtime(), "result") == "0");
    press(3);
    CHECK(value(core.runtime(), "result") == "5");
    const auto grantsPath = fs::path(core.packages().root()) / "grants.bin";
    const auto epochPath = fs::path(core.packages().root()) / "epoch";
    const auto grantsBefore = bytes(grantsPath), epochBefore = bytes(epochPath);
    for (int i = 0; i < 10; ++i)
        step();
    CHECK(bytes(grantsPath) == grantsBefore && bytes(epochPath) == epochBefore);
    CHECK(grant(id, false) == Error::ok);
    const auto eventCount = value(core.runtime(), "events");
    press(2);
    CHECK(value(core.runtime(), "result") == "5");
    idle();
    CHECK(value(core.runtime(), "events") == eventCount);
    CHECK(grant(id, true) == Error::ok);
    press(1);
    step();
    fs::create_directory(grantsPath.string() + ".tmp");
    CHECK(grant(id, false) == Error::io_error);
    press(2);
    CHECK(value(core.runtime(), "result") == "5");
    idle();
    fs::remove(grantsPath.string() + ".tmp");
    CHECK(grant(id, true) == Error::ok);
    press(1);
    step();
    CHECK(core.runtime().suspend() == Error::ok);
    idle();
    CHECK(core.runtime().resume() == Error::ok);
    idle();
    press(4);
    CHECK(value(core.runtime(), "result") == "14");
    press(1);
    step();
    const auto oldHandle = std::stoi(value(core.runtime(), "handle"));
    CHECK(core.launch(undeclared, "main") == Error::ok);
    idle();
    press(-oldHandle);
    CHECK(value(core.runtime(), "result") == "14");

    // Diagnostic sampling is an explicit expiring lease, independent of app grants.
    Writer read;
    read.n(2, 1);
    CHECK(request(Method::sensor_diagnostic, read.data) == Error::permission_denied);
    auto diagnostic = [&](uint32_t lease) {
        Writer w;
        w.n(1, 1);
        w.n(1, 2);
        w.n(1, 1);
        w.n(200);
        w.n(lease);
        return request(Method::sensor_diagnostic, w.data);
    };
    CHECK(diagnostic(500) == Error::ok);
    step(200);
    CHECK(request(Method::sensor_diagnostic, read.data) == Error::ok);
    step(300);
    idle();
    CHECK(request(Method::sensor_diagnostic, read.data) == Error::permission_denied);
    CHECK(diagnostic(1000) == Error::ok);
    step(200);
    core.disconnect(session);
    idle();
    session = {true, true, 92};

    CHECK(core.launch(id, "main") == Error::ok);
    press(1);
    step();
    const auto sensorDeadline = backend.nextWake();
    Writer utc;
    utc.n(1793740000, 8);
    CHECK(request(Method::time_set, utc.data) == Error::ok);
    CHECK(backend.nextWake() == sensorDeadline);
    CHECK(core.launch(native, "main") == Error::ok);
    CHECK(grant(native, true) == Error::ok);
    press(1);
    step();
    CHECK(value(core.runtime(), "quota") == "0");
    CHECK(core.launch(native, "main") == Error::ok);
    press(2);
    step();
    CHECK(value(core.runtime(), "quota") == "1");
    CHECK(core.launch(crash, "main") == Error::ok);
    CHECK(grant(crash, true) == Error::ok);
    press(1);
    step();
    CHECK(core.lastLogicError() != Error::ok);
    idle();
    CHECK(core.launch(instruction, "main") == Error::ok);
    CHECK(grant(instruction, true) == Error::ok);
    press(1);
    step();
    CHECK(core.runtime().manifest().id == instruction &&
        value(core.runtime(), "result") == "8002000");
    CHECK(core.launch(instruction, "main") == Error::ok);
    press(2);
    step();
    CHECK(core.lastLogicError() == Error::execution_limit);
    idle();
    Runtime old;
    CHECK(old.launch({{}, (root / "old.ignit").string(), false}, "main", platform.memory,
              platform.capabilities) == Error::incompatible_contract);
    // An incompatible current object must not be silently replaced by its compatible backup
    // or garbage-collected after a firmware upgrade/downgrade.
    const auto preserved = root / "preserved";
    fs::create_directory(preserved);
    const auto oldObject = std::string(64, 'a') + ".ignit";
    const auto backupObject = std::string(64, 'b') + ".ignit";
    fs::copy_file(root / "old.ignit", preserved / oldObject);
    fs::copy_file(root / "sensors.ignit", preserved / backupObject);
    std::ofstream(preserved / "test.sensors.ref") << oldObject;
    std::ofstream(preserved / "test.sensors.ref.previous") << backupObject;
    std::ofstream(preserved / "app-test.sensors.kv") << "private-data";
    std::ofstream(preserved / "grants.bin") << "durable-grants";
    PackageManager retained(preserved.string(), argv[2], platform.memory, platform.capabilities);
    CHECK(retained.begin() == Error::ok);
    Installed incompatible;
    CHECK(retained.locate("test.sensors", incompatible) == Error::incompatible_contract);
    CHECK(bytes(preserved / "test.sensors.ref") == oldObject);
    CHECK(bytes(preserved / oldObject) == bytes(root / "old.ignit"));
    CHECK(fs::exists(preserved / backupObject));
    CHECK(bytes(preserved / "app-test.sensors.kv") == "private-data");
    CHECK(bytes(preserved / "grants.bin") == "durable-grants");
    panelSleep(root, argv[2]);
    fallbackRestart(root, argv[2]);
    hardwareTests(root, argv[2]);
    std::cout << "Sensor Core/Lua permissions, lifecycle, diagnostics and budgets passed\n";
}
