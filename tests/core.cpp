#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <new>
#include <utility>
static bool trackAllocations = false;
static size_t allocations = 0;
void *operator new(std::size_t size) {
    if (trackAllocations)
        ++allocations;
    if (auto *p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void *operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void *p) noexcept {
    std::free(p);
}
void operator delete[](void *p) noexcept {
    std::free(p);
}
void operator delete(void *p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void *p, std::size_t) noexcept {
    std::free(p);
}
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
static Bytes file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static std::string text(const FlintRender::Scene &scene) {
    return {reinterpret_cast<const char *>(scene.data), scene.used};
}
static void checkHiddenClockDeadlines(const std::string &root) {
    uint64_t at = 1000;
    Platform platform;
    platform.monotonic = [&] { return at; };
    platform.rtc_read = [](uint64_t &epoch) {
        epoch = 1793592000; // 07:00:00 at the default UTC+03:00 offset.
        return Error::ok;
    };
    Core core(root + "/hidden-clock", root + "/factory", platform);
    CHECK(core.begin() == Error::ok);
    Session owner{true, true, 1};
    const auto hour = [&](DisplayState display) {
        const auto end = at + 3600000;
        unsigned wakes = 0;
        for (auto due = core.nextWake(display); due <= end; due = core.nextWake(display)) {
            CHECK(due > at);
            at = due;
            core.tick();
            ++wakes;
        }
        at = end;
        return wakes;
    };
    FlintRender::Scene scene;
    for (bool seconds : {false, true}) {
        Writer w;
        w.text("show_seconds");
        w.text(seconds ? "1" : "0");
        const auto reply = core.handle({Method::settings_set, 1, false, w.data}, owner);
        CHECK(Reader{reply.payload}.n(2) == unsigned(Error::ok));
        core.tick();
        CHECK(core.scene(scene) == Error::ok);
        const auto visible = hour(DisplayState::active);
        const auto hidden = hour(DisplayState::off);
        std::cout << (seconds ? "Second" : "Minute") << " clock deadlines/hour: " << visible
                  << " visible, " << hidden << " hidden\n";
        CHECK(visible == (seconds ? 3600u : 60u) && hidden == 0);
        CHECK(core.scene(scene) == Error::ok);
        CHECK(text(scene).find(seconds ? "11:00:00" : "09:00") != std::string::npos);
    }
}
static void checkScreenTimeout(const std::string &root, const Platform &platform) {
    namespace fs = std::filesystem;
    const auto store = root + "/timeout-store", factory = root + "/factory";
    const auto path = store + "/settings.bin";
    Core core(store, factory, platform);
    CHECK(core.begin() == Error::ok);
    Session owner{true, true, 123};
    auto set = [&](std::string_view key, std::string_view value, Session &session) {
        Writer w;
        w.text(key);
        w.text(value);
        const auto reply = core.handle({Method::settings_set, 1, false, w.data}, session);
        return Error(Reader{reply.payload}.n(2));
    };
    auto get = [&](Core &target) {
        const auto reply = target.handle({Method::settings_get, 2, false, {}}, owner);
        Reader reader{reply.payload};
        CHECK(reader.n(2) == unsigned(Error::ok));
        const auto count = reader.n(2);
        Values values;
        for (unsigned i = 0; i < count; ++i) {
            auto key = reader.text(64);
            CHECK(values.emplace(key, reader.text()).second);
        }
        CHECK(reader.done());
        return values;
    };
    constexpr auto key = "screen_timeout_s";
    constexpr auto profile = "power_profile";
    CHECK(get(core).at(profile) == "balanced");
    CHECK(core.screenTimeoutSeconds() == 15 && get(core).at(key) == "15");
    CHECK(!core.reducedMotion() && get(core).at("reduce_motion") == "0");
    for (auto session : {Session{false, true, 124}, Session{true, false, 125}}) {
        const auto expected =
            session.authenticated ? Error::incompatible_contract : Error::permission_denied;
        const auto reply = core.handle({Method::settings_get, 1, false, {}}, session);
        CHECK(reply.payload.size() == 2 && Error(Reader{reply.payload}.n(2)) == expected);
        CHECK(set(key, "60", session) == expected && core.screenTimeoutSeconds() == 15);
        CHECK(set(profile, "night", session) == expected && get(core).at(profile) == "balanced");
    }
    CHECK(set("utc_offset", "-345", owner) == Error::ok);
    const auto initial = file(path);
    struct Preference {
        const char *key, *initial, *other;
    };
    for (const Preference pref :
        {Preference{"hour_format", "24", "12"}, Preference{"date_format", "dmy", "ymd"},
            Preference{"week_start", "monday", "sunday"}}) {
        CHECK(get(core).at(pref.key) == pref.initial);
        CHECK(set(pref.key, "unknown", owner) == Error::invalid_argument);
        CHECK(set(pref.key, "", owner) == Error::invalid_argument);
        CHECK(fs::create_directory(path + ".tmp"));
        CHECK(set(pref.key, pref.other, owner) == Error::io_error);
        CHECK(file(path) == initial && get(core).at(pref.key) == pref.initial);
        CHECK(fs::remove(path + ".tmp"));
    }
    for (auto name : {"", "Night", "economic", "disabled", " balanced", "watch_only "})
        CHECK(set(profile, name, owner) == Error::invalid_argument);
    CHECK(set(profile, std::string_view("night\0", 6), owner) == Error::invalid_argument);
    CHECK(fs::create_directory(path + ".tmp"));
    CHECK(set(profile, "night", owner) == Error::io_error);
    CHECK(file(path) == initial && get(core).at(profile) == "balanced");
    CHECK(fs::remove(path + ".tmp"));
    for (auto name : {"performance", "economy", "watch_only", "night", "balanced"}) {
        CHECK(set(profile, name, owner) == Error::ok && get(core).at(profile) == name);
        const bool saving = std::string_view(name) != "performance" &&
            std::string_view(name) != "balanced";
        CHECK(core.reducedMotion() == saving && get(core).at("reduce_motion") == "0");
        Core restarted(store, factory, platform);
        CHECK(restarted.begin() == Error::ok && get(restarted).at(profile) == name);
        CHECK(restarted.reducedMotion() == saving);
        CHECK(get(restarted).at("utc_offset") == "-345");
    }
    for (unsigned seconds : {5, 10, 15, 30, 60}) {
        const auto value = std::to_string(seconds);
        CHECK(set(key, value, owner) == Error::ok);
        CHECK(core.screenTimeoutSeconds() == seconds && get(core).at(key) == value);
    }
    CHECK(set("reduce_motion", "1", owner) == Error::ok);
    CHECK(set(profile, "performance", owner) == Error::ok && core.reducedMotion());
    CHECK(set(profile, "balanced", owner) == Error::ok);
    CHECK(set("motion_reduced", "0", owner) == Error::invalid_argument);
    CHECK(set("reduce_motion", "2", owner) == Error::invalid_argument);
    allocations = 0;
    trackAllocations = true;
    const auto seconds = core.screenTimeoutSeconds();
    const bool reduced = core.reducedMotion();
    trackAllocations = false;
    CHECK(seconds == 60 && reduced && allocations == 0);

    const auto saved = file(path);
    CHECK(!saved.empty());
    for (const auto value :
        {"", "0", "4", "6", "20", "61", "05", "+5", "-5", " 5", "5 ", "15s", "5.0", "4294967301"})
        CHECK(set(key, value, owner) == Error::invalid_argument);
    CHECK(set(key, std::string_view("5\0", 2), owner) == Error::invalid_argument);
    CHECK(core.screenTimeoutSeconds() == 60 && file(path) == saved);
    CHECK(fs::create_directory(path + ".tmp"));
    CHECK(set(key, "10", owner) == Error::io_error);
    CHECK(set(profile, "economy", owner) == Error::io_error);
    CHECK(get(core).at(profile) == "balanced");
    CHECK(set("reduce_motion", "0", owner) == Error::io_error);
    CHECK(core.reducedMotion());
    CHECK(fs::remove(path + ".tmp"));
    CHECK(core.screenTimeoutSeconds() == 60 && get(core).at(key) == "60");
    CHECK(file(path) == saved);
    Core restored(store, factory, platform);
    CHECK(restored.begin() == Error::ok && restored.screenTimeoutSeconds() == 60);
    CHECK(get(restored).at("utc_offset") == "-345");
    CHECK(restored.reducedMotion() && get(restored).at("reduce_motion") == "1");
    CHECK(set("reduce_motion", "0", owner) == Error::ok);
    CHECK(!core.reducedMotion());
    Core disabled(store, factory, platform);
    CHECK(disabled.begin() == Error::ok && !disabled.reducedMotion());

    // Reject a noncanonical stored value independently of the other settings.
    Writer malformed;
    malformed.n(3, 2);
    malformed.text(profile);
    malformed.text("NIGHT");
    malformed.text(key);
    malformed.text("030");
    malformed.text("utc_offset");
    malformed.text("-345");
    CHECK(writeAtomic(path, malformed.data));
    Core repaired(store, factory, platform);
    CHECK(repaired.begin() == Error::ok && repaired.screenTimeoutSeconds() == 15);
    const auto values = get(repaired);
    CHECK(values.at(key) == "15" && values.at("utc_offset") == "-345");
    CHECK(values.at(profile) == "balanced");
    CHECK(file(path) == malformed.data); // Reading defaults does not cause a flash write.
}
static void checkBlePolicy(const std::string &root, Platform platform) {
    namespace fs = std::filesystem;
    const auto store = root + "/radio-store", factory = root + "/factory";
    const auto path = store + "/settings.bin";
    auto state = BleLinkState::off;
    bool reject = false, failStart = false;
    unsigned checks = 0, applies = 0;
    const auto values = [](Reader reader) {
        Values result;
        const auto count = reader.n(2);
        for (unsigned i = 0; i < count; ++i) {
            auto key = reader.text(80);
            CHECK(result.emplace(key, reader.text(192)).second);
        }
        CHECK(reader.done());
        return result;
    };
    platform.capabilities |= CapBlePolicy;
    platform.ble_check = [&](bool enabled) {
        ++checks;
        return enabled && reject ? Error::resource_exhausted : Error::ok;
    };
    platform.ble_apply = [&](bool enabled) {
        // The first boot uses the default. Every later intent must already be durable.
        if (++applies > 1)
            CHECK(values(Reader{file(path)}).at("ble_enabled") == (enabled ? "1" : "0"));
        state = !enabled ? BleLinkState::off
            : failStart  ? BleLinkState::error
                         : BleLinkState::advertising;
    };
    platform.ble_link_state = [&] { return state; };
    platform.diagnostics = [&] {
        return Values{{"ble_state",
            state == BleLinkState::error             ? "initialization_failed"
                : state == BleLinkState::advertising ? "advertising"
                                                     : "disabled"}};
    };
    const auto set = [](Core &core, Session &session, std::string_view value) {
        Writer setting;
        setting.text("ble_enabled");
        setting.text(value);
        const auto reply = core.handle({Method::settings_set, 1, false, setting.data}, session);
        return Error(Reader{reply.payload}.n(2));
    };
    const auto verify = [&](Core &core, Session &session, const char *policy, const char *link,
                            Error expected = Error::ok) {
        const auto read = [&](Method method) {
            const auto reply = core.handle({method, 2, false, {}}, session);
            Reader reader{reply.payload};
            CHECK(reader.n(2) == unsigned(Error::ok));
            return values(reader);
        };
        CHECK(read(Method::settings_get).at("ble_enabled") == policy);
        const auto diag = read(Method::diagnostics);
        CHECK(diag.at("last_ble_policy_error") == std::to_string(unsigned(expected)));
        CHECK(diag.at("ble_state") == link);
    };
    {
        Core core(store, factory, platform);
        Session session{true, true, 1001};
        CHECK(core.begin() == Error::ok && checks == 1 && applies == 1);
        CHECK(
            set(core, session, "false") == Error::invalid_argument && checks == 1 && applies == 1);
        CHECK(fs::create_directory(path + ".tmp"));
        CHECK(set(core, session, "0") == Error::io_error && applies == 1);
        verify(core, session, "1", "advertising");
        CHECK(fs::remove(path + ".tmp"));
        CHECK(set(core, session, "0") == Error::ok && applies == 2);
        reject = true;
        CHECK(set(core, session, "1") == Error::resource_exhausted && applies == 2);
        verify(core, session, "0", "disabled", Error::resource_exhausted);
    }
    {
        Core core(store, factory, platform);
        Session session{true, true, 1002};
        CHECK(core.begin() == Error::ok && applies == 3);
        CHECK(core.runtime().manifest().id == "system.clock");
        reject = false;
        failStart = true;
        const auto disabled = file(path);
        const auto before = checks;
        CHECK(fs::create_directory(path + ".tmp"));
        CHECK(set(core, session, "1") == Error::io_error && applies == 3);
        CHECK(checks == before + 1 && file(path) == disabled);
        verify(core, session, "0", "disabled");
        CHECK(fs::remove(path + ".tmp"));
        // A void apply callback cannot revoke the accepted policy after a startup failure.
        CHECK(set(core, session, "1") == Error::ok);
        CHECK(checks == before + 2 && applies == 4);
        verify(core, session, "1", "initialization_failed");
    }
    failStart = false;
    state = BleLinkState::off;
    const auto before = checks;
    Core restarted(store, factory, platform);
    Session session{true, true, 1003};
    CHECK(restarted.begin() == Error::ok && checks == before + 1 && applies == 5);
    verify(restarted, session, "1", "advertising");
}
static void checkFactoryLookup(const std::string &root, Platform platform) {
    namespace fs = std::filesystem;
    const auto factory = root + "/providers", store = root + "/provider-store";
    const auto clock = root + "/factory/clock.ignit";
    fs::create_directory(factory);
    fs::copy_file(clock, factory + "/one.ignit");
    fs::copy_file(clock, factory + "/two.ignit");
    PackageManager packages(
        store, factory, platform.memory, platform.capabilities, true, true, true);
    CHECK(packages.begin() == Error::ok);
    Installed result;
    auto known = [&](PackageManager &manager, std::string_view id = {}) {
        File file;
        Package package;
        return manager.openKnownFactory(
            id, id.empty() ? Role::clock : Role::none, result, file, package);
    };
    packages.visit([](const Installed &) { return false; });
    CHECK(!known(packages)); // A cancelled visit cannot establish the ordered index.
    const auto providers = packages.list();
    CHECK(providers.size() == 2);
    CHECK(known(packages) && result.factory && result.path == providers.front().path);
    CHECK(known(packages, "system.clock") && result.path == providers.front().path);
    PackageManager dynamic(store, factory, platform.memory, platform.capabilities);
    CHECK(dynamic.list().size() == 2 && !known(dynamic)); // Mutable host factory.

    {
        // The first provider fails live admission. Keep trying alternatives in directory order.
        auto constrained = platform;
        constrained.read_only_factory = true;
        bool reject = true;
        constrained.available_memory = [&] {
            return std::exchange(reject, false) ? MemoryBudget{} : platform.memory;
        };
        Core fallback(root + "/fallback", factory, constrained);
        CHECK(fallback.begin() == Error::ok && !reject);
        CHECK(fallback.runtime().manifest().id == "system.clock");
    }

    // Even the read-only fast path must validate the current role, ID and contents.
    const auto &first = providers.front().path;
    fs::copy_file(root + "/spoof.ignit", first, fs::copy_options::overwrite_existing);
    CHECK(!known(packages)); // Same ID, no clock role.
    fs::copy_file(clock, first, fs::copy_options::overwrite_existing);
    CHECK(packages.list().size() == 2 && known(packages));
    fs::copy_file(root + "/factory/boot.ignit", first, fs::copy_options::overwrite_existing);
    CHECK(packages.locate("system.clock", result) == Error::ok && result.path != first);
    fs::copy_file(clock, first, fs::copy_options::overwrite_existing);
    CHECK(packages.list().size() == 2 && known(packages));
    CHECK(writeAtomic(first, Bytes{0, 1, 2}));
    CHECK(packages.locate("system.clock", result) == Error::ok && result.path != first);
    CHECK(packages.list().size() == 1 && !known(packages));

    // A user package declaring a default role cannot supply the factory provider.
    fs::remove(providers.back().path);
    fs::copy_file(root + "/factory/boot.ignit", first, fs::copy_options::overwrite_existing);
    CHECK(packages.begin() == Error::ok);
    fs::copy_file(clock, packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok);
    CHECK(packages.list().size() == 2 && !known(packages) && !known(packages, id));
    CHECK(packages.locate(id, result) == Error::ok && !result.factory);
    platform.read_only_factory = true;
    Core core(store, factory, platform);
    CHECK(core.begin() == Error::source_unavailable);
}
static void checkLauncherPrewarm(const std::string &root, Platform platform) {
    namespace fs = std::filesystem;
    // Three tiles, two without icons: even a miss consumes one of the two attempts.
    // Omit Operations so a pending install tests its own guard, without a modal.
    const auto factory = root + "/warm-factory";
    fs::create_directory(factory);
    for (const auto name : {"clock", "launcher", "services", "status", "theme", "locale"})
        fs::copy_file(root + "/factory/" + name + ".ignit", factory + "/" + name + ".ignit");
    for (const auto name : {"v1", "resources"})
        fs::copy_file(root + "/" + name + ".ignit", factory + "/" + name + ".ignit");
    platform.power_on = false;
    auto available = platform.memory;
    platform.available_memory = [&] { return available; };
    Platform::PairingPrompt prompt;
    platform.pairing_prompt = [&] { return prompt; };
    FlintRender::Scene scene;
    const auto attempt = [](Core &core, bool expected) {
        const auto wake = core.nextWake();
        CHECK(core.prewarmLauncherIcon() == expected);
        CHECK(core.nextWake() == wake);
    };
    for (const auto &[readOnly, systemUi] : {std::pair{false, true}, std::pair{true, false}}) {
        auto host = platform;
        host.read_only_factory = readOnly;
        host.system_ui = systemUi;
        Core disabled(root + (readOnly ? "/warm-headless" : "/warm-mutable"), factory, host);
        CHECK(disabled.begin() == Error::ok);
        CHECK(disabled.launch("system.launcher", "main") == Error::ok);
        CHECK(disabled.launch("system.clock", "main") == Error::ok);
        disabled.tick();
        CHECK(disabled.scene(scene) == Error::ok);
        attempt(disabled, false);
    }
    {
        const auto incomplete = root + "/warm-incomplete";
        fs::copy(factory, incomplete, fs::copy_options::recursive);
        CHECK(writeAtomic(incomplete + "/broken.ignit", Bytes{0, 1, 2}));
        Core partial(root + "/warm-partial", incomplete, platform);
        CHECK(partial.begin() == Error::ok);
        partial.tick();
        CHECK(!partial.packages().catalogIndexed() && partial.scene(scene) == Error::ok);
        attempt(partial, false);
    }
    Core core(root + "/warm-store", factory, platform);
    CHECK(core.begin() == Error::ok && core.packages().catalogIndexed());
    core.tick();
    attempt(core, false); // The clock has not produced a scene yet.
    CHECK(core.scene(scene) == Error::ok);
    --available.internal_bytes;
    attempt(core, false);
    ++available.internal_bytes;
    CHECK(core.runtime().suspend() == Error::ok);
    attempt(core, false);
    CHECK(core.runtime().resume() == Error::ok);

    const auto touch = [&](InputKind kind, int16_t x) {
        CHECK(core.postInput({kind, 0, core.runtime().generation(), x, 120}) == Error::ok);
        core.tick();
        attempt(core, false);
    };
    touch(InputKind::touch_down, 200); // Pending navigation contact, no preview yet.
    touch(InputKind::touch_move, 100); // An active edge gesture owns the preview.
    touch(InputKind::touch_cancel, 100);
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    core.tick();
    CHECK(core.scene(scene) == Error::ok);
    attempt(core, false);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    attempt(core, false); // A queued launch event still needs a tick.
    core.tick();
    prompt.code = 123456;
    core.tick();
    CHECK(core.scene(scene) == Error::ok && text(scene).find("123456") != std::string::npos);
    attempt(core, false);
    prompt.code = -1;
    core.tick();
    CHECK(core.scene(scene) == Error::ok);
    attempt(core, true);

    Session owner{true, true, 42};
    const auto package = file(root + "/user-clock.ignit");
    Writer begin;
    begin.n(package.size());
    begin.text(std::string(64, '0')); // Cancel before the deferred digest check.
    const auto reply = core.handle({Method::install_begin, 1, false, begin.data}, owner);
    CHECK(u16(reply.payload.data()) == 0 && writeAtomic(core.packages().staging(), package));
    CHECK(!core.process({Method::install_commit, 2, false, {}}, owner));
    attempt(core, false);
    core.disconnect(owner);
    attempt(core, true);
    attempt(core, false);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    core.tick();
    CHECK(core.scene(scene) == Error::ok);
    attempt(core, false); // A new runtime does not restart the lifetime budget.
}
static void checkLauncherCode(const std::string &root, Platform platform) {
    namespace fs = std::filesystem;
    const auto factory = root + "/code-factory", path = factory + "/launcher.ignit";
    fs::create_directory(factory);
    for (const auto name : {"clock", "theme", "locale"})
        fs::copy_file(root + "/factory/" + name + ".ignit", factory + "/" + name + ".ignit");
    const auto replace = [&](const std::string &name) {
        fs::copy_file(
            root + "/launcher-" + name + ".ignit", path, fs::copy_options::overwrite_existing);
    };
    uint64_t now = 1000;
    bool pressure = false;
    platform.power_on = false;
    platform.monotonic = [&] { return now; };
    platform.available_memory = [&] {
        return std::exchange(pressure, false) ? MemoryBudget{} : platform.memory;
    };
    enum class Case { reopen, reclaim, oversized };
    for (auto scenario : {Case::reopen, Case::reclaim, Case::oversized}) {
        const std::string name = scenario == Case::oversized ? "large" : "A";
        replace(name);
        Core core(root + "/code-store", factory, platform);
        CHECK(core.begin() == Error::ok);
        core.tick();
        FlintRender::Scene scene;
        CHECK(core.scene(scene) == Error::ok && core.prewarmLauncherPreview());
        const auto open = [&](const std::string &expected) {
            const auto clock = core.runtime().generation();
            CHECK(core.postInput({InputKind::touch_down, 0, clock, 240, 120}) == Error::ok);
            CHECK(core.postInput({InputKind::touch_move, 0, clock, 40, 120}) == Error::ok);
            CHECK(core.scene(scene) == Error::ok);
            CHECK(text(scene).find(name + "1:0") != std::string::npos);
            CHECK(core.postInput({InputKind::touch_up, 0, clock, 40, 120}) == Error::ok);
            pressure = scenario == Case::reclaim;
            now += 1000;
            core.tick();
            CHECK(!pressure && core.runtime().manifest().id == "system.launcher");
            CHECK(core.scene(scene) == Error::ok);
            CHECK(text(scene).find(expected + "1:0") != std::string::npos);
        };
        // Under pressure the prepared chunk can be released and the text launch retried.
        open(name);
        if (scenario != Case::reopen)
            continue;
        CHECK(core.postInput({InputKind::press, 0, core.runtime().generation()}) == Error::ok);
        core.tick();
        CHECK(core.scene(scene) == Error::ok && text(scene).find("A1:1") != std::string::npos);
        CHECK(core.launch("system.clock", "main") == Error::ok);
        open("A"); // Neither the VM nor the counter survives a second activation.
        CHECK(core.launch("system.clock", "main") == Error::ok);
        replace("B"); // Same ID, version and size, different digest. Preview is still A.
        open("B");
        CHECK(core.launch("system.clock", "main") == Error::ok);
        replace("binary");
        Manifest manifest;
        CHECK(core.packages().inspect(path, manifest) == Error::invalid_package);
    }
}
int main(int argc, char **argv) {
    CHECK(argc == 2);
    std::string root = argv[1];
    uint64_t tick = 1000;
    bool lowMemory = false;
    Platform platform;
    platform.available_memory = [&] { return lowMemory ? MemoryBudget{} : platform.memory; };
    platform.build_id = "host-tests";
    platform.monotonic = [&] { return tick; };
    uint64_t profileClock = 0;
    platform.microseconds = [&] { return profileClock += 10; };
    platform.diagnostics = [] {
        Values values;
        for (unsigned i = 0; i < 128; ++i)
            values["zz_adapter_" + std::to_string(i)] = std::string(192, 'x');
        return values;
    };
    constexpr uint64_t storageCapacity = 2 * 1024 * 1024;
    uint64_t freeStorage = storageCapacity;
    platform.free_storage = [&] { return freeStorage; };
    platform.capabilities |= CapResources;
    checkHiddenClockDeadlines(root);
    checkScreenTimeout(root, platform);
    checkFactoryLookup(root, platform);
    {
        auto startupPlatform = platform;
        startupPlatform.power_on = true;
        startupPlatform.read_only_factory = true;
        startupPlatform.system_ui = true;
        startupPlatform.background.maxServices = 2;
        startupPlatform.background.memoryBytes = 131072;
        checkLauncherPrewarm(root, startupPlatform);
        checkLauncherCode(root, startupPlatform);
        {
            namespace fs = std::filesystem;
            const auto dir = root + "/partial-factory";
            fs::copy(root + "/factory", dir, fs::copy_options::recursive);
            std::ofstream(dir + "/settings.ignit", std::ios::trunc).close();
            Core retry(root + "/partial-store", dir, startupPlatform);
            CHECK(retry.begin() == Error::ok);
            CHECK(!retry.packages().catalogIndexed());
            fs::copy_file(root + "/factory/settings.ignit", dir + "/settings.ignit",
                fs::copy_options::overwrite_existing);
            retry.tick();
            CHECK(retry.packages().catalogIndexed());
            CHECK(retry.launch("system.launcher", "main") == Error::ok);
            FlintRender::Scene menu;
            // The repaired entry can be outside the initial four rows. Locate it in the
            // recovered catalog and check the real launcher label after bringing it into view.
            int32_t index = 0;
            bool found = false;
            retry.packages().visit([&](const Installed &app) {
                for (const auto &component : app.manifest.components) {
                    if (!launcherApp(app, component))
                        continue;
                    if (app.factory && app.manifest.id == "system.settings") {
                        found = true;
                        return false;
                    }
                    ++index;
                }
                return true;
            });
            CHECK(found);
            CHECK(retry.postInput({InputKind::rotate, index, retry.runtime().generation()}) ==
                Error::ok);
            retry.tick();
            CHECK(retry.scene(menu) == Error::ok);
            CHECK(text(menu).find("Settings") != std::string::npos);
        }
        Core startup(root + "/startup", root + "/factory", startupPlatform);
        CHECK(startup.begin() == Error::ok);
        CHECK(startup.runtime().manifest().id == "system.boot");
        {
            Installed clock;
            File file;
            Package package;
            CHECK(startup.packages().openKnownFactory({}, Role::clock, clock, file, package));
            CHECK(clock.factory && clock.manifest.id == "system.clock");
            Session session{true, true, 1};
            Writer role;
            role.n(unsigned(Role::clock), 1);
            role.text("");
            lowMemory = true;
            const auto reply = startup.handle({Method::role_set, 1, false, role.data}, session);
            lowMemory = false;
            CHECK(Error(u16(reply.payload.data())) == Error::resource_exhausted);
            CHECK(startup.runtime().manifest().id == "system.boot");
        }
        // Initialization time does not consume the presentation interval.
        tick += 5000;
        startup.tick();
        CHECK(startup.runtime().manifest().id == "system.boot");
        FlintRender::Scene splash;
        CHECK(startup.scene(splash) == Error::ok);
        CHECK(startup.nextWake() <= tick + 33); // Animation frames precede the handoff deadline.
        tick += 699;
        startup.tick();
        CHECK(startup.runtime().manifest().id == "system.boot");
        ++tick;
        CHECK(startup.tick());
        CHECK(startup.runtime().manifest().id == "system.clock");
        CHECK(startup.scene(splash) == Error::ok);
        CHECK(startup.lastLogicError() == Error::ok);

        Core interrupted(root + "/interrupted", root + "/factory", startupPlatform);
        CHECK(interrupted.begin() == Error::ok);
        CHECK(interrupted.scene(splash) == Error::ok);
        CHECK(interrupted.launch("system.settings", "main") == Error::ok);
        tick += 1000;
        interrupted.tick();
        CHECK(interrupted.runtime().manifest().id == "system.settings");

        // A missing optional splash must not block the selected clock or recovery.
        std::filesystem::copy(
            root + "/factory", root + "/without-boot", std::filesystem::copy_options::recursive);
        std::filesystem::remove(root + "/without-boot/boot.ignit");
        Core missing(root + "/missing", root + "/without-boot", startupPlatform);
        CHECK(missing.begin() == Error::ok);
        CHECK(missing.runtime().manifest().id == "system.clock");
        tick = 1000;
    }
    Core core(root + "/store", root + "/factory", platform);
    CHECK(core.begin() == Error::ok);
    CHECK(core.runtime().manifest().id == "system.clock");
    const auto factoryCount = core.packages().list().size();
    CHECK(factoryCount == 13);
    Session session{true, false, 7};
    uint32_t sequence = 0;
    auto request = [&](Method method, Bytes data = Bytes{}, Bytes *result = nullptr) {
        auto reply = core.handle({method, ++sequence, false, std::move(data)}, session);
        Reader r{reply.payload};
        auto error = Error(r.n(2));
        CHECK(r.valid);
        if (result)
            result->assign(reply.payload.begin() + 2, reply.payload.end());
        return error;
    };
    CHECK(request(Method::info) == Error::incompatible_contract);
    auto hello = [&](uint32_t revision, Bytes *result = nullptr) {
        Writer w;
        w.n(1, 2);
        w.n(revision);
        w.text("tests");
        w.n(CapPackages, 8);
        return request(Method::hello, w.data, result);
    };
    CHECK(hello(0) == Error::incompatible_contract);
    // Flare checks the public model ID during the handshake and displays it from info.
    constexpr std::string_view expectedProfile = "flint_spark";
    Bytes handshake;
    CHECK(hello(ContractRevision, &handshake) == Error::ok);
    Reader greeting{handshake};
    CHECK(greeting.n(2) == ProtocolVersion && greeting.n() == ContractRevision);
    CHECK(greeting.text(96) == platform.build_id && greeting.text(96) == expectedProfile);
    CHECK(greeting.n(8) == platform.capabilities && greeting.done());
    session.authenticated = false;
    CHECK(request(Method::info) == Error::permission_denied);
    CHECK(request(Method::diagnostics) == Error::permission_denied);
    CHECK(request(Method::companion_subscribe) == Error::permission_denied);
    CHECK(request(Method::session_close) == Error::permission_denied);
    session.authenticated = true;
    Bytes info;
    CHECK(request(Method::info, {}, &info) == Error::ok);
    Reader device{info};
    CHECK(device.text(96) == expectedProfile && device.text(96) == platform.build_id);
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("--:--") != std::string::npos);
    Writer epoch;
    epoch.n(1793740000, 8);
    CHECK(request(Method::time_set, epoch.data) == Error::ok);
    CHECK(core.now() == 1793740000);
    const auto offer = [](const Bytes &bytes) {
        Sha256 sha;
        sha.update(bytes);
        std::string digest;
        const char *hex = "0123456789abcdef";
        for (auto b : sha.finish()) {
            digest += hex[b >> 4];
            digest += hex[b & 15];
        }
        Writer w;
        w.n(bytes.size());
        w.text(digest);
        return w.data;
    };
    auto beginTransfer = [&](const Bytes &bytes, Bytes *reply = nullptr) {
        return request(Method::install_begin, offer(bytes), reply);
    };
    auto begin = [&](const Bytes &bytes) {
        Bytes reply;
        CHECK(beginTransfer(bytes, &reply) == Error::ok);
        Reader r{reply};
        return uint32_t(r.n());
    };
    auto chunk = [&](const Bytes &data, uint32_t offset, uint32_t count) {
        Writer w;
        w.n(offset);
        w.raw(std::span(data).subspan(offset, count));
        return request(Method::install_chunk, w.data);
    };
    auto v1 = file(root + "/v1.ignit");
    const auto staging = core.packages().staging();
    const auto metadata = staging + ".meta";
    auto invalidTransfer = v1;
    invalidTransfer.back() ^= 1;
    CHECK(begin(v1) == 0);
    CHECK(chunk(invalidTransfer, 0, invalidTransfer.size()) == Error::ok);
    CHECK(request(Method::install_commit) == Error::integrity_failed);
    CHECK(!std::filesystem::exists(staging));

    freeStorage = v1.size() + 8191;
    CHECK(beginTransfer(v1) == Error::quota_exceeded);
    CHECK(!std::filesystem::exists(staging) && !std::filesystem::exists(metadata));
    freeStorage = storageCapacity;
    CHECK(std::filesystem::create_directory(metadata + ".tmp"));
    CHECK(beginTransfer(v1) == Error::io_error);
    CHECK(!std::filesystem::exists(metadata));
    CHECK(chunk(v1, 0, 100) == Error::invalid_state);
    CHECK(request(Method::install_commit) == Error::invalid_state);
    CHECK(!std::filesystem::exists(staging) || std::filesystem::file_size(staging) == 0);
    CHECK(std::filesystem::remove(metadata + ".tmp"));
    // The metadata temporary can be created, but cannot replace a directory.
    CHECK(std::filesystem::create_directory(metadata));
    CHECK(beginTransfer(v1) == Error::io_error);
    CHECK(!std::filesystem::exists(metadata + ".tmp"));
    CHECK(std::filesystem::remove(metadata));
    CHECK(begin(v1) == 0);
    CHECK(chunk(v1, 0, 100) == Error::ok);
    CHECK(chunk(v1, 0, 100) == Error::ok);
    // A rejected replacement and an early commit must leave the original upload resumable.
    const auto savedMetadata = file(metadata);
    CHECK(!savedMetadata.empty());
    const auto replacementBytes = file(root + "/v2.ignit");
    const Bytes prefix(v1.begin(), v1.begin() + 100);
    namespace fs = std::filesystem;
    for (const auto &blocked : {metadata + ".tmp", staging + ".tmp", staging + ".old"}) {
        CHECK(fs::create_directory(blocked));
        CHECK(beginTransfer(replacementBytes) == Error::io_error);
        CHECK(fs::remove(blocked));
        CHECK(file(metadata) == savedMetadata && file(staging) == prefix);
        CHECK(begin(v1) == 100);
    }
    // An inaccessible metadata destination must not be moved as if it were a file.
    fs::rename(metadata, metadata + ".held");
    CHECK(fs::create_directory(metadata));
    CHECK(beginTransfer(v1) == Error::io_error);
    CHECK(chunk(v1, 100, 1) == Error::io_error);
    CHECK(request(Method::install_commit) == Error::io_error);
    CHECK(beginTransfer(replacementBytes) == Error::io_error);
    CHECK(fs::remove(metadata));
    fs::rename(metadata + ".held", metadata);
    CHECK(file(metadata) == savedMetadata && file(staging) == prefix && begin(v1) == 100);
    const std::string identity(savedMetadata.begin(), savedMetadata.end());
    const auto length = std::to_string(v1.size());
    const auto hash = identity.substr(length.size() + 1);
    // Neither an empty digest nor a partially parsed size can authorize a chunk or commit.
    for (const auto &bad :
        {length + ":", length + "x:" + hash, "0" + identity, length + ":" + hash.substr(1),
            identity + "0", length + ":Z" + hash.substr(1), std::string(90, '9')}) {
        CHECK(writeAtomic(metadata, Bytes(bad.begin(), bad.end())));
        CHECK(chunk(v1, 100, 1) == Error::invalid_state);
        // Even a complete, valid package must not bypass transfer verification.
        CHECK(writeAtomic(staging, v1));
        CHECK(request(Method::install_commit) == Error::invalid_state);
        CHECK(fs::create_directory(metadata + ".tmp"));
        CHECK(beginTransfer(v1) == Error::io_error);
        CHECK(fs::remove(metadata + ".tmp"));
        CHECK(file(staging) == v1 && readText(metadata, 100) == bad);
        CHECK(begin(v1) == 0 && fs::file_size(staging) == 0 && file(metadata) == savedMetadata);
        if (bad == length + ":") {
            Core recovered(root + "/store", root + "/factory", platform);
            CHECK(recovered.begin() == Error::ok);
            Session owner{true, true, 1};
            const auto response =
                recovered.handle({Method::install_begin, 1, false, offer(v1)}, owner);
            Reader offset{response.payload};
            CHECK(offset.n(2) == 0 && offset.n() == 0 && offset.done());
            CHECK(fs::file_size(staging) == 0 && file(metadata) == savedMetadata);
        }
        CHECK(chunk(v1, 0, 100) == Error::ok);
    }
    CHECK(begin(replacementBytes) == 0);
    const auto newMetadata = file(metadata);
    CHECK(!newMetadata.empty() && newMetadata != savedMetadata);
    CHECK(fs::file_size(staging) == 0 && begin(replacementBytes) == 0);
    CHECK(!fs::exists(staging + ".old") && !fs::exists(metadata + ".old"));

    // Reopen independent stores at each durable boundary. An interrupted rollback
    // after restoring only the bytes looks just like the first metadata rename.
    enum class Cut { prepared, savedMeta, savedPart, emptyPart, published, cleanedMeta };
    for (auto cut : {Cut::prepared, Cut::savedMeta, Cut::savedPart, Cut::emptyPart, Cut::published,
             Cut::cleanedMeta}) {
        const auto store = root + "/transfer-" + std::to_string(int(cut));
        CHECK(fs::create_directory(store));
        const auto part = store + "/incoming.part", meta = part + ".meta";
        const bool published = cut >= Cut::published;
        if (cut < Cut::cleanedMeta)
            CHECK(writeAtomic(cut == Cut::prepared ? meta : meta + ".old", savedMetadata));
        CHECK(writeAtomic(cut < Cut::savedPart ? part : part + ".old", prefix));
        CHECK(writeAtomic(cut < Cut::emptyPart ? part + ".tmp" : part, std::span(prefix).first(0)));
        CHECK(writeAtomic(published ? meta : meta + ".tmp", newMetadata));
        Core restarted(store, root + "/factory", platform);
        CHECK(restarted.begin() == Error::ok);
        CHECK(file(meta) == (published ? newMetadata : savedMetadata));
        CHECK(fs::file_size(part) == (published ? 0 : prefix.size()));
        CHECK(published || file(part) == prefix);
        CHECK(!fs::exists(part + ".old") && !fs::exists(meta + ".old"));
        CHECK(!fs::exists(part + ".tmp") && !fs::exists(meta + ".tmp"));
        Session owner{true, true, 1};
        const auto response = restarted.handle(
            {Method::install_begin, 1, false, offer(published ? replacementBytes : v1)}, owner);
        Reader offset{response.payload};
        CHECK(offset.n(2) == 0 && offset.n() == (published ? 0 : 100) && offset.done());
    }
    // Cancel must not turn a committed replacement with pending cleanup back
    // into a rollback on the next boot, even when removing old data fails.
    {
        const auto store = root + "/cancel-replacement";
        auto host = platform;
        host.system_ui = true;
        Core receiving(store, root + "/factory", host);
        CHECK(receiving.begin() == Error::ok);
        Session owner{true, true, 1};
        const auto response =
            receiving.handle({Method::install_begin, 1, false, offer(replacementBytes)}, owner);
        CHECK(Reader{response.payload}.n(2) == 0);
        const auto part = receiving.packages().staging();
        Writer block;
        block.n(0);
        block.raw(std::span(replacementBytes).first(75));
        const auto received =
            receiving.handle({Method::install_chunk, 2, false, block.data}, owner);
        CHECK(Reader{received.payload}.n(2) == 0 && fs::file_size(part) == 75);
        CHECK(writeAtomic(part + ".meta.old", savedMetadata));
        CHECK(fs::create_directory(part + ".old"));
        for (auto kind : {InputKind::touch_down, InputKind::touch_up})
            CHECK(receiving.postInput({kind, 0, receiving.runtime().generation(), 140, 212}) ==
                Error::ok);
        CHECK(!fs::exists(part) && !fs::exists(part + ".meta"));
        CHECK(!fs::exists(part + ".meta.old"));
        CHECK(fs::remove(part + ".old"));
        CHECK(writeAtomic(part + ".old", prefix));
        Core rebooted(store, root + "/factory", host);
        CHECK(rebooted.begin() == Error::ok);
        CHECK(!fs::exists(part) && !fs::exists(part + ".meta") && !fs::exists(part + ".old"));
    }
    CHECK(begin(v1) == 0 && fs::file_size(staging) == 0);
    CHECK(chunk(v1, 0, 100) == Error::ok);
    freeStorage = 0;
    CHECK(beginTransfer(replacementBytes) == Error::quota_exceeded);
    CHECK(request(Method::install_commit) == Error::invalid_state);
    CHECK(file(metadata) == savedMetadata && file(staging) == prefix);
    CHECK(begin(v1) == 100);
    freeStorage = storageCapacity;
    CHECK(core.tick());
    CHECK(!core.tick());
    core.disconnect(session);
    CHECK(!core.tick()); // A control-only disconnect does not dirty the local runtime.
    session = {true, false, 8};
    CHECK(hello(ContractRevision) == Error::ok);
    CHECK(begin(v1) == 100);
    CHECK(chunk(v1, 101, 10) == Error::invalid_argument);
    CHECK(chunk(v1, 100, v1.size() - 100) == Error::ok);
    CHECK(request(Method::install_commit) == Error::ok);
    CHECK(core.packages().list().size() == factoryCount + 1);
    lowMemory = true;
    CHECK(core.launch("test.monitor", "main") == Error::resource_exhausted);
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(core.packages().list().size() == factoryCount + 1);
    CHECK(core.packages().begin() == Error::ok);
    CHECK(core.packages().list().size() == factoryCount + 1);
    lowMemory = false;
    CHECK(core.launch("test.monitor", "main") == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    Writer metrics;
    metrics.n(1234);
    metrics.n(5600);
    CHECK(request(Method::metrics, metrics.data) == Error::permission_denied);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    auto grant = [&](bool enabled) {
        Writer w;
        w.text("test.monitor");
        w.text("companion.pc.metrics");
        w.text("cpu,ram");
        w.n(enabled, 1);
        return request(Method::permission_set, w.data);
    };
    CHECK(grant(true) == Error::ok);
    Writer rollback;
    rollback.text("test.monitor");
    const auto running = core.runtime().generation();
    CHECK(request(Method::rollback, rollback.data) == Error::source_unavailable);
    CHECK(core.runtime().generation() == running);
    CHECK(request(Method::metrics, metrics.data) == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU 12.3%") != std::string::npos);
    // Demand snapshots are unsolicited, bounded and coalesced across lifecycle changes.
    Writer subscribe;
    subscribe.n(CompanionDemandVersion, 2);
    subscribe.n(1, 1);
    CHECK(request(Method::companion_subscribe, subscribe.data) == Error::ok);
    CHECK(request(Method::companion_subscribe, subscribe.data) == Error::ok);
    Frame event;
    CHECK(core.takeCompanionEvent(session, event));
    CHECK(isCompanionEvent(event) && event.payload.size() <= 64);
    Reader demandReader{event.payload};
    CHECK(demandReader.n(2) == CompanionDemandVersion && demandReader.n(1) == 1);
    const auto demandGeneration = demandReader.n(8);
    CHECK(demandReader.n(1) == uint8_t(CompanionDemand::active));
    CHECK(!core.takeCompanionEvent(session, event));
    Writer binding;
    binding.n(CompanionDemandVersion, 2);
    binding.n(1, 1);
    binding.n(demandGeneration, 8);
    CHECK(request(Method::companion_bind, binding.data) == Error::ok);
    Writer sample;
    sample.raw(binding.data);
    sample.raw(metrics.data);
    tick += 1000;
    CHECK(request(Method::companion_sample, sample.data) == Error::ok);
    CHECK(request(Method::companion_sample, sample.data) == Error::quota_exceeded);
    Session outsider{true, true, 111};
    auto denied = core.handle({Method::companion_sample, 1, false, sample.data}, outsider);
    CHECK(u16(denied.payload.data()) == uint16_t(Error::permission_denied));
    for (uint64_t id = 20; id < 24; ++id) {
        Session peer{true, true, id};
        auto result = core.handle({Method::companion_subscribe, 1, false, subscribe.data}, peer);
        CHECK(u16(result.payload.data()) == uint16_t(id == 23 ? Error::quota_exceeded : Error::ok));
    }
    for (uint64_t id = 20; id < 24; ++id) {
        Session peer{true, true, id};
        core.disconnect(peer);
    }
    // Device Control sessions do not own another session's provider data/events.
    Session control{true, true, 99};
    core.disconnect(control);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU 12.3%") != std::string::npos);
    CHECK(core.runtime().suspend() == Error::ok);
    CHECK(core.runtime().resume() == Error::ok);
    auto stale = request(Method::companion_sample, sample.data);
    CHECK(stale == Error::stale_handle);
    tick += 100;
    CHECK(core.takeCompanionEvent(session, event));
    CHECK(!core.takeCompanionEvent(session, event));
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    CHECK(request(Method::metrics, metrics.data) == Error::ok);
    tick += 10000;
    core.tick();
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    // A silent provider loses its lease even if it never submitted a sample.
    Session replacement{true, true, 223};
    auto subscribed =
        core.handle({Method::companion_subscribe, 1, false, subscribe.data}, replacement);
    CHECK(u16(subscribed.payload.data()) == 0);
    CHECK(core.takeCompanionEvent(replacement, event));
    Reader state{event.payload};
    state.n(2);
    state.n(1);
    Writer takeover;
    takeover.n(CompanionDemandVersion, 2);
    takeover.n(1, 1);
    takeover.n(state.n(8), 8);
    auto boundReply = core.handle({Method::companion_bind, 2, false, takeover.data}, replacement);
    CHECK(u16(boundReply.payload.data()) == 0);
    CHECK(request(Method::metrics, metrics.data) == Error::invalid_state);
    tick += CompanionTtlMs;
    core.tick();
    CHECK(request(Method::metrics, metrics.data) == Error::ok);
    const auto closed = core.handle({Method::session_close, 3, false, {}}, replacement);
    CHECK(u16(closed.payload.data()) == 0 && !replacement.compatible);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU 12.3%") != std::string::npos);
    core.disconnect(session);
    CHECK(core.runtime().state() == State::active);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    CHECK(hello(ContractRevision) == Error::ok);
    CHECK(request(Method::metrics, metrics.data) == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    allocations = 0;
    trackAllocations = true;
    for (unsigned frame = 0; frame < 10; ++frame)
        CHECK(core.scene(scene) == Error::ok);
    trackAllocations = false;
    CHECK(allocations == 0); // No catalog scan, bindings copy or temporary strings per frame.
    CHECK(grant(false) == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    CHECK(grant(true) == Error::ok);
    auto install = [&](const std::string &path) {
        auto bytes = file(path);
        auto offset = begin(bytes);
        CHECK(chunk(bytes, offset, bytes.size() - offset) == Error::ok);
        return request(Method::install_commit);
    };
    CHECK(install(root + "/bad-canvas.ignit") == Error::invalid_package);
    CHECK(install(root + "/v2.ignit") == Error::ok);
    Installed current;
    CHECK(core.packages().locate("test.monitor", current) == Error::ok);
    CHECK(current.manifest.version == 2);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("CPU") == std::string::npos);
    CHECK(core.packages().locate("system.clock", current) == Error::ok && current.factory);
    const auto factoryClock = file(current.path);
    CHECK(install(root + "/spoof.ignit") == Error::permission_denied);
    CHECK(core.packages().locate("system.clock", current) == Error::ok);
    CHECK(current.factory && !factoryClock.empty() && file(current.path) == factoryClock);
    CHECK(grant(true) == Error::ok);
    const auto v2Generation = core.runtime().generation();
    const auto grantsPath = root + "/store/grants.bin";
    const auto savedGrants = readText(grantsPath, 16384);
    CHECK(savedGrants.size() > 2);
    for (const auto &blocked : {root + "/store/test.monitor.ref.tmp", grantsPath + ".tmp"}) {
        CHECK(std::filesystem::create_directory(blocked));
        CHECK(request(Method::rollback, rollback.data) == Error::io_error);
        CHECK(core.runtime().generation() == v2Generation);
        CHECK(readText(grantsPath, 16384) == savedGrants);
        CHECK(std::filesystem::remove(blocked));
    }
    CHECK(request(Method::rollback, rollback.data) == Error::ok);
    CHECK(readText(grantsPath, 16384) == std::string(2, '\0'));
    CHECK(core.runtime().manifest().version == 1);
    CHECK(install(root + "/v2.ignit") == Error::ok);
    // Simulate power-loss/corruption with a valid previous reference and orphaned temporary files.
    core.runtime().stop();
    CHECK(core.packages().locate("test.monitor", current) == Error::ok);
    const auto damaged = current.path;
    const Bytes broken{0, 1, 2, 3};
    CHECK(writeAtomic(damaged, broken));
    {
        std::ofstream temporary(root + "/store/interrupted.ref.tmp");
        temporary << "uncommitted";
    }
    {
        Core rebooted(root + "/store", root + "/factory", platform);
        CHECK(rebooted.begin() == Error::ok);
        Installed restored;
        CHECK(rebooted.packages().locate("test.monitor", restored) == Error::ok);
        CHECK(restored.manifest.version == 1);
        CHECK(readText(root + "/store/interrupted.ref.tmp").empty());
        CHECK(rebooted.runtime().manifest().id == "system.clock");
    }
    CHECK(request(Method::rollback, rollback.data) == Error::source_unavailable);
    CHECK(core.packages().locate("test.monitor", current) == Error::ok);
    CHECK(current.manifest.version == 1);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(install(root + "/theme1.ignit") == Error::ok);
    Writer selectTheme, themeId;
    selectTheme.n(unsigned(Role::theme), 1);
    selectTheme.text("demo.theme/midnight");
    themeId.text("demo.theme");
    CHECK(request(Method::role_set, selectTheme.data) == Error::ok);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x1111);
    CHECK(install(root + "/theme2.ignit") == Error::ok);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x2222);
    CHECK(request(Method::rollback, themeId.data) == Error::ok);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x1111);
    // An existing directory forces .ref -> .removing to fail on every host.
    const auto marker = root + "/store/demo.theme.removing";
    const auto settingsPath = root + "/store/settings.bin";
    const auto selectedSettings = readText(settingsPath, 8192);
    CHECK(selectedSettings.find("demo.theme/midnight") != std::string::npos);
    CHECK(std::filesystem::create_directory(marker));
    CHECK(request(Method::remove, themeId.data) == Error::io_error);
    CHECK(core.packages().locate("demo.theme", current) == Error::ok);
    CHECK(readText(settingsPath, 8192) == selectedSettings);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x1111);
    CHECK(std::filesystem::remove(marker));
    {
        Core reopened(root + "/store", root + "/factory", platform);
        CHECK(reopened.begin() == Error::ok);
        CHECK(reopened.scene(scene) == Error::ok && scene.ops[0].color == 0x1111);
    }
    const auto blockedSettings = root + "/store/settings.bin.tmp";
    std::filesystem::create_directory(blockedSettings);
    CHECK(request(Method::remove, themeId.data) == Error::io_error);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x1111);
    CHECK(std::filesystem::remove(blockedSettings));
    CHECK(request(Method::remove, themeId.data) == Error::ok);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x1082);
    CHECK(readText(root + "/store/settings.bin", 8192).find("demo.theme/") == std::string::npos);
    // A late private-data error cannot restore an already removed theme.
    CHECK(install(root + "/theme1.ignit") == Error::ok);
    CHECK(request(Method::role_set, selectTheme.data) == Error::ok);
    const auto blockedData = root + "/store/app-demo.theme.kv";
    CHECK(std::filesystem::create_directory(blockedData));
    CHECK(request(Method::remove, themeId.data) == Error::io_error);
    CHECK(core.packages().locate("demo.theme", current) == Error::source_unavailable);
    CHECK(core.scene(scene) == Error::ok && scene.ops[0].color == 0x1082);
    CHECK(readText(settingsPath, 8192).find("demo.theme/") == std::string::npos);
    CHECK(std::filesystem::is_regular_file(marker));
    CHECK(std::filesystem::remove(blockedData));
    // Recreate power loss immediately after the rename, before settings publication.
    std::ofstream(settingsPath, std::ios::binary) << selectedSettings;
    CHECK(std::filesystem::create_directory(blockedSettings));
    {
        Core restart(root + "/store", root + "/factory", platform);
        CHECK(restart.begin() == Error::io_error);
        CHECK(std::filesystem::is_regular_file(marker));
        CHECK(readText(settingsPath, 8192) == selectedSettings);
        CHECK(std::filesystem::remove(blockedSettings));
        CHECK(restart.begin() == Error::ok);
        CHECK(!std::filesystem::exists(marker));
        CHECK(readText(settingsPath, 8192).find("demo.theme/") == std::string::npos);
        CHECK(restart.scene(scene) == Error::ok && scene.ops[0].color == 0x1082);
    }
    CHECK(install(root + "/theme1.ignit") == Error::ok);
    {
        Core restart(root + "/store", root + "/factory", platform);
        CHECK(restart.begin() == Error::ok);
        CHECK(restart.scene(scene) == Error::ok && scene.ops[0].color == 0x1082);
    }
    CHECK(request(Method::remove, themeId.data) == Error::ok);
    CHECK(install(root + "/resources.ignit") == Error::ok);
    CHECK(core.launch("test.resources", "main") == Error::ok);
    // This component declares resource/UI permissions, not platform text bindings.
    // Invalidating the cache must not allocate bindings it cannot use.
    allocations = 0;
    trackAllocations = true;
    const auto firstResourceScene = core.scene(scene);
    trackAllocations = false;
    CHECK(firstResourceScene == Error::ok);
    if (allocations)
        std::cerr << "Unused platform binding allocations: " << allocations << '\n';
    CHECK(allocations == 0);
    auto handle = core.runtime().resources().handle(5);
    std::array<uint8_t, 8> header{};
    CHECK(core.runtime().resources().read(handle, 0, header) == Error::ok);
    std::vector<uint16_t> pixels(280 * 240);
    FlintRender::Canvas canvas(pixels.data(), 280, 240);
    core.paint(scene, canvas);
    CHECK(pixels[4 * 280 + 4] == FlintRender::rgb(240, 40, 20));
    CHECK(FlintRender::pixelHash(canvas) != 0);
    const auto red = scene;
    CHECK(install(root + "/resources2.ignit") == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    const auto changed = FlintRender::dirty(red, scene);
    CHECK(changed.w == scene.width && changed.h == scene.height);
    core.paint(scene, canvas);
    CHECK(pixels[4 * 280 + 4] == FlintRender::rgb(10, 80, 220));
    const auto blue = scene;
    CHECK(core.scene(scene) == Error::ok && !FlintRender::dirty(blue, scene).w);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(core.runtime().resources().read(handle, 0, header) == Error::stale_handle);
    for (int i = 0; i < 200; ++i) {
        CHECK(core.launch(i % 2 ? "system.clock" : "test.monitor", "main") == Error::ok);
        CHECK(core.scene(scene) == Error::ok);
    }
    Writer remove;
    remove.text("test.monitor");
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(core.scene(scene) == Error::ok);
    // Installed apps can be beyond the first two rows of the factory catalog.
    unsigned monitorIndex{};
    core.packages().visit([&](const Installed &entry) {
        if (entry.manifest.id == "test.monitor")
            return false;
        for (const auto &component : entry.manifest.components)
            monitorIndex += launcherApp(entry, component);
        return true;
    });
    CHECK(core.postInput({InputKind::rotate, int32_t(monitorIndex), core.runtime().generation()}) ==
        Error::ok);
    core.tick();
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("PC Mon") != std::string::npos);
    CHECK(request(Method::remove, remove.data) == Error::ok);
    core.tick(); // Deliver catalogue invalidation to the reactive Launcher.
    CHECK(core.scene(scene) == Error::ok);
    CHECK(text(scene).find("PC Mon") == std::string::npos);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(core.packages().locate("test.monitor", current) == Error::source_unavailable);
    CHECK(request(Method::recover) == Error::ok);
    CHECK(core.runtime().manifest().id == "system.clock");
    {
        const auto empty = root + "/empty-factory";
        std::filesystem::create_directory(empty);
        Core damagedCore(root + "/recovery", empty, platform);
        CHECK(damagedCore.begin() == Error::source_unavailable);
        const auto result = damagedCore.handle({Method::recover, 1, false, {}}, session);
        CHECK(Error(u16(result.payload.data())) == Error::source_unavailable);
    }
    {
        const auto path = root + "/interrupted-remove";
        std::filesystem::create_directory(path);
        for (const auto *name : {"demo.pkg.removing", "demo.pkg.ref.previous", "app-demo.pkg.kv",
                 "shared-demo.pkg.bin", "shared-demo.pkg2.bin"})
            std::ofstream(path + "/" + name) << "data";
        Core restart(path, root + "/factory", platform);
        CHECK(restart.begin() == Error::ok);
        CHECK(readText(path + "/shared-demo.pkg2.bin") == "data");
        for (const auto *name : {"demo.pkg.removing", "demo.pkg.ref.previous", "app-demo.pkg.kv",
                 "shared-demo.pkg.bin"})
            CHECK(!std::filesystem::exists(path + "/" + name));
    }
    // Bounded substitutions preserve literal values, missing-key fallback and output on failure.
    Runtime bound;
    CHECK(bound.launch({{}, root + "/bindings.ignit", false}, "main", platform.memory,
              platform.capabilities) == Error::ok);
    Values values{{"input", "${not-recursive}"}};
    CHECK(bound.render(values, scene) == Error::ok);
    CHECK(text(scene) == "X${not-recursive}Y:resource:—");
    allocations = 0;
    trackAllocations = true;
    CHECK(bound.render(values, scene) == Error::ok);
    trackAllocations = false;
    CHECK(allocations == 0);
    const auto unchanged = text(scene);
    values["input"] = std::string(192, 'x');
    CHECK(bound.render(values, scene) == Error::quota_exceeded && text(scene) == unchanged);
    values["input"] = std::string("a\0b", 3);
    CHECK(bound.render(values, scene) == Error::quota_exceeded && text(scene) == unchanged);
    values["input"] = "";
    CHECK(bound.render(values, scene) == Error::ok && text(scene) == "XY:resource:—");
    // The first value may make the provisional template exceed 192 bytes, but
    // the following placeholders shrink. Only the completed binding should count.
    const std::string suffix = "Y:resource:—";
    values["input"] = std::string(191 - suffix.size(), 'x');
    const auto atLimit = "X" + values["input"] + suffix;
    CHECK(atLimit.size() == 192);
    CHECK(bound.render(values, scene) == Error::ok && text(scene) == atLimit);
    values["input"].push_back('x');
    CHECK(bound.render(values, scene) == Error::quota_exceeded && text(scene) == atLimit);
    // Framing: fragmentation, noise, invalid CRC and concatenated frames.
    Frame original{Method::info, 42, false, {1, 2, 3}};
    auto wire = encodeFrame(original);
    FrameParser parser;
    unsigned frames = 0;
    auto receive = [&](Frame f) {
        CHECK(f.id == 42 && f.payload == original.payload);
        ++frames;
    };
    Bytes noisy{0, 1, 2, 3};
    noisy.insert(noisy.end(), wire.begin(), wire.end());
    for (auto byte : noisy)
        parser.feed({&byte, 1}, receive);
    CHECK(frames == 1);
    auto corrupt = wire;
    corrupt.back() ^= 128;
    parser.feed(corrupt, receive);
    parser.feed(wire, receive);
    CHECK(frames == 2);
    Frame maximum{Method::info, 42, false, Bytes(MaxPayload, 0)};
    const auto maximumWire = encodeFrame(maximum);
    FrameParser maximumParser;
    unsigned maximumFrames = 0;
    for (unsigned cycle = 0; cycle < 10; ++cycle)
        for (const auto byte : maximumWire)
            maximumParser.feed({&byte, 1}, [&](Frame f) {
                CHECK(f.payload.size() == MaxPayload);
                ++maximumFrames;
            });
    CHECK(maximumFrames == 10 && maximumParser.bufferCapacity() <= MaxPayload + 20);
    maximumParser.reset();
    CHECK(maximumParser.bufferCapacity() <= MaxPayload + 20);
    EventBus bus;
    for (int i = 0; i < 32; ++i)
        CHECK(bus.post({uint32_t(i)}) == Error::ok);
    CHECK(bus.post({}) == Error::quota_exceeded);
    Event e;
    for (int i = 0; i < 32; ++i) {
        CHECK(bus.poll(e));
        CHECK(e.type == unsigned(i));
    }
    CHECK(!bus.poll(e));
    CHECK(bus.peak() == 32 && bus.overflows() == 1);
    bus.clear();
    CHECK(bus.empty() && bus.peak() == 32 && bus.overflows() == 1);
    Bytes diagnosticBytes;
    CHECK(request(Method::diagnostics, {}, &diagnosticBytes) == Error::ok);
    Reader diagnosticReader{diagnosticBytes};
    Values counters;
    const auto diagnosticCount = diagnosticReader.n(2);
    for (unsigned i = 0; i < diagnosticCount; ++i) {
        const auto key = diagnosticReader.text(80);
        counters[key] = diagnosticReader.text(192);
    }
    CHECK(diagnosticReader.done());
    CHECK(diagnosticBytes.size() + 2 <= MaxPayload);
    CHECK(counters.at("diagnostics_truncated") == "1");
    CHECK(std::stoull(counters.at("request_count")) > 0);
    CHECK(std::stoull(counters.at("request_max_us")) >= 10);
    CHECK(std::stoull(counters.at("resource_read_bytes")) >= header.size());
    CHECK(std::stoull(counters.at("resource_read_errors")) > 0);
    // Scene preparation never writes epoch; retries are bounded and explicitly recoverable.
    Platform clockPlatform = platform;
    uint64_t clock = 0;
    clockPlatform.monotonic = [&] { return clock; };
    clockPlatform.diagnostics = {};
    Core checkpoint(root + "/checkpoint-store", root + "/factory", clockPlatform);
    CHECK(checkpoint.begin() == Error::ok);
    Session clockSession{true, true, 1000};
    CHECK(u16(checkpoint.handle({Method::time_set, 1, false, epoch.data}, clockSession)
                  .payload.data()) == 0);
    const auto epochPath = root + "/checkpoint-store/epoch";
    const auto persisted = readText(epochPath);
    {
        Platform hardware = clockPlatform;
        bool available = false;
        hardware.rtc_read = [&](uint64_t &value) {
            value = 1800000000;
            return available ? Error::ok : Error::source_unavailable;
        };
        unsigned brightness = 0;
        hardware.brightness_apply = [&](unsigned value) {
            brightness = value;
            return Error::ok;
        };
        Core device(root + "/checkpoint-store", root + "/factory", hardware);
        CHECK(device.begin() == Error::ok && !device.now());
        CHECK(device.scene(scene) == Error::ok && text(scene).find("--:--") != std::string::npos);
        CHECK(brightness == 100);
        Writer level;
        level.text("brightness_manual");
        level.text("99");
        const auto set = device.handle({Method::settings_set, 1, false, level.data}, clockSession);
        CHECK(Error(u16(set.payload.data())) == Error::ok);
        available = true;
        clock += 1000;
        device.tick();
        CHECK(device.now() == 1800000000 && brightness == 99);
        clock = 0;
    }
    std::filesystem::create_directory(epochPath + ".tmp");
    const auto snapshot = [&] {
        const auto reply = checkpoint.handle({Method::diagnostics, 2, false, {}}, clockSession);
        Reader fields{reply.payload};
        fields.n(2);
        Values result;
        const auto count = fields.n(2);
        for (unsigned i = 0; i < count; ++i) {
            auto key = fields.text(80);
            result[key] = fields.text(192);
        }
        CHECK(fields.done());
        return result;
    };
    clock = 60000;
    for (unsigned i = 0; i < 10; ++i)
        CHECK(checkpoint.scene(scene) == Error::ok);
    CHECK(readText(epochPath) == persisted);
    CHECK(snapshot().at("epoch_write_errors") == "0");
    for (const auto at : {60000, 120000, 240000}) {
        clock = at;
        checkpoint.tick();
    }
    CHECK(snapshot().at("epoch_write_errors") == "3");
    CHECK(snapshot().at("epoch_checkpoint_disabled") == "1");
    clock += 3600000;
    checkpoint.tick();
    CHECK(snapshot().at("epoch_write_errors") == "3");
    std::filesystem::remove(epochPath + ".tmp");
    CHECK(u16(checkpoint.handle({Method::time_set, 3, false, epoch.data}, clockSession)
                  .payload.data()) == 0);
    checkpoint.tick();
    CHECK(snapshot().at("epoch_durable_writes") == "2");
    clock += 60000;
    checkpoint.tick();
    CHECK(snapshot().at("epoch_durable_writes") == "3");
    CHECK(readText(epochPath) == std::to_string(1793740060));
    checkBlePolicy(root, platform);
    // Fixed numeric formatting preserves UTC offsets and calendar transitions.
    Core calendar(root + "/calendar-store", root + "/factory", platform);
    CHECK(calendar.begin() == Error::ok);
    Session calendarSession{true, true, 1002};
    const auto setSeconds = [&](Core &target, const char *value) {
        Writer setting;
        setting.text("show_seconds");
        setting.text(value);
        const auto response =
            target.handle({Method::settings_set, 1, false, setting.data}, calendarSession);
        return Error(u16(response.payload.data()));
    };
    CHECK(setSeconds(calendar, "true") == Error::invalid_argument);
    CHECK(setSeconds(calendar, "1") == Error::ok);
    CHECK(calendar.scene(scene) == Error::ok && text(scene).find("--:--:--") != std::string::npos);
    calendar.tick();
    CHECK(calendar.nextWake() == UINT64_MAX); // No running clock before time synchronization.
    CHECK(setSeconds(calendar, "0") == Error::ok);
    struct CalendarCase {
        uint64_t epoch;
        const char *offset, *time, *date;
    };
    for (const auto &test : {CalendarCase{1700000000, "0", "22:13", "14.11.2023"},
             CalendarCase{1700000000, "840", "12:13", "15.11.2023"},
             CalendarCase{1700000000, "-720", "10:13", "14.11.2023"},
             CalendarCase{1709251140, "0", "23:59", "29.02.2024"},
             CalendarCase{1709251140, "60", "00:59", "01.03.2024"},
             CalendarCase{1735689540, "60", "00:59", "01.01.2025"}}) {
        Writer offset;
        offset.text("utc_offset");
        offset.text(test.offset);
        CHECK(u16(calendar.handle({Method::settings_set, 1, false, offset.data}, calendarSession)
                      .payload.data()) == 0);
        Writer value;
        value.n(test.epoch, 8);
        CHECK(u16(calendar.handle({Method::time_set, 2, false, value.data}, calendarSession)
                      .payload.data()) == 0);
        CHECK(calendar.scene(scene) == Error::ok);
        CHECK(text(scene).find(test.time) != std::string::npos &&
            text(scene).find(test.date) != std::string::npos);
    }
    // At UTC+01:00 the next two seconds cross midnight on leap day.
    Writer midnight;
    midnight.n(1709247598, 8);
    CHECK(u16(calendar.handle({Method::time_set, 2, false, midnight.data}, calendarSession)
                  .payload.data()) == 0);
    calendar.tick();
    CHECK(calendar.nextWake() == tick + 2000);
    CHECK(setSeconds(calendar, "1") == Error::ok);
    CHECK(calendar.tick() && calendar.nextWake() == tick + 1000);
    CHECK(calendar.scene(scene) == Error::ok && text(scene).find("23:59:58") != std::string::npos);
    const auto changeProfile = [&](const char *value) {
        Writer setting;
        setting.text("power_profile");
        setting.text(value);
        const auto reply =
            calendar.handle({Method::settings_set, 1, false, setting.data}, calendarSession);
        CHECK(u16(reply.payload.data()) == 0);
        CHECK(calendar.tick() && calendar.scene(scene) == Error::ok);
    };
    for (auto name : {"economy", "night"}) {
        changeProfile(name);
        CHECK(calendar.nextWake() == tick + 2000);
        CHECK(text(scene).find("23:59") != std::string::npos &&
            text(scene).find("23:59:58") == std::string::npos);
        CHECK(!calendar.tick());
    }
    changeProfile("balanced");
    CHECK(calendar.nextWake() == tick + 1000 && text(scene).find("23:59:58") != std::string::npos);
    tick += 999;
    CHECK(!calendar.tick() && calendar.nextWake() == tick + 1);
    ++tick;
    CHECK(calendar.tick());
    allocations = 0;
    trackAllocations = true;
    const auto secondsFrame = calendar.scene(scene);
    trackAllocations = false;
    CHECK(secondsFrame == Error::ok && allocations == 0);
    CHECK(text(scene).find("23:59:59") != std::string::npos);
    tick += 1000;
    CHECK(calendar.tick() && calendar.scene(scene) == Error::ok);
    CHECK(text(scene).find("00:00:00") != std::string::npos &&
        text(scene).find("01.03.2024") != std::string::npos);
    CHECK(readText(root + "/calendar-store/epoch") == "1709247598");
    const auto blocked = root + "/calendar-store/settings.bin.tmp";
    CHECK(std::filesystem::create_directory(blocked));
    CHECK(setSeconds(calendar, "0") == Error::io_error);
    CHECK(std::filesystem::remove(blocked));
    CHECK(calendar.nextWake() == tick + 1000);
    Core restored(root + "/calendar-store", root + "/factory", platform);
    CHECK(restored.begin() == Error::ok);
    restored.tick();
    CHECK(restored.nextWake() == tick + 1000);
    CHECK(restored.nextWake(DisplayState::off) == tick + 60000);
    std::filesystem::copy_file(root + "/user-clock.ignit", restored.packages().staging());
    std::string userClock;
    CHECK(restored.packages().commit(restored.packages().staging(), userClock) == Error::ok);
    const auto format = [&](const char *key, const char *choice) {
        Writer w;
        w.text(key);
        w.text(choice);
        const auto reply =
            restored.handle({Method::settings_set, 4, false, w.data}, calendarSession);
        CHECK(Error(u16(reply.payload.data())) == Error::ok);
    };
    format("hour_format", "12");
    format("date_format", "mdy");
    Writer english;
    english.n(uint8_t(Role::locale), 1);
    english.text("system.locale/en");
    CHECK(u16(restored.handle({Method::role_set, 5, false, english.data}, calendarSession)
                  .payload.data()) == 0);
    CHECK(restored.scene(scene) == Error::ok);
    CHECK(text(scene) == "02/29/202411:59:58PMTime approximate");
    // A sync at the very same instant must clear the checkpoint warning.
    CHECK(u16(restored.handle({Method::time_set, 6, false, midnight.data}, calendarSession)
                  .payload.data()) == 0);
    CHECK(restored.scene(scene) == Error::ok);
    CHECK(text(scene) == "02/29/202411:59:58PM");
    CHECK(restored.launch(userClock, "main") == Error::ok);
    restored.tick();
    CHECK(restored.nextWake() == tick + 2000);
    CHECK(restored.scene(scene) == Error::ok && text(scene) == "23:59|29.02.2024|—|—");
    CHECK(restored.launch("system.clock", "main") == Error::ok);
    CHECK(setSeconds(restored, "0") == Error::ok);
    restored.tick();
    CHECK(restored.nextWake() == tick + 2000);
    CHECK(restored.scene(scene) == Error::ok && text(scene).find("23:59:58") == std::string::npos);
    std::cout << "Core installation/resume/update/rollback, consent/revocation, factory "
                 "protection, external resources, lifecycle and binary framing: passed\n";
}
