#include "clock_rig.h"

using namespace clock_tests;

int main(int argc, char **argv) {
    CHECK(argc == 3);
    const fs::path root = argv[1];
    const auto store = root / "store";
    const auto blocked = store / "settings.bin.tmp";
    uint64_t now = 1000;
    Platform platform;
    platform.system_ui = true;
    platform.capabilities |= CapTouchEvents;
    platform.monotonic = [&] { return now; };
    Platform::PairingPrompt prompt;
    platform.pairing_prompt = [&] { return prompt; };
    Session session{true, true, 1};
    std::unique_ptr<Core> core;
    const auto boot = [&] {
        core.reset();
        core = std::make_unique<Core>(store.string(), argv[2], platform);
        CHECK(core->begin() == Error::ok);
        core->tick();
    };
    const auto request = [&](Method method, const Writer &input = {}) {
        const auto reply = core->handle({method, 1, false, input.data}, session);
        return Error(Reader{reply.payload}.n(2));
    };
    const auto profile = [&](std::string_view name) {
        Writer input;
        input.text("power_profile");
        input.text(name);
        return request(Method::settings_set, input);
    };
    const auto role = [&](Role role, std::string_view target) {
        Writer input;
        input.n(unsigned(role), 1);
        input.text(target);
        return request(Method::role_set, input);
    };
    const auto settings = [&] {
        const auto reply = core->handle({Method::settings_get, 1, false, {}}, session);
        Reader reader{reply.payload};
        CHECK(reader.n(2) == 0);
        const auto count = reader.n(2);
        Values result;
        for (size_t i = 0; i < count; ++i) {
            const auto key = reader.text();
            result.emplace(key, reader.text());
        }
        CHECK(reader.done());
        return result;
    };
    const auto screen = [&] {
        FlintRender::Scene scene;
        CHECK(core->scene(scene) == Error::ok);
        return std::string(reinterpret_cast<const char *>(scene.data), scene.used);
    };
    const auto input = [&](InputKind kind, int x, int y) {
        CHECK(core->postInput({kind, 0, core->runtime().generation(), int16_t(x), int16_t(y), 0,
                  now}) == Error::ok);
    };
    const auto tap = [&](int x, int y) {
        input(InputKind::touch_down, x, y);
        input(InputKind::touch_up, x, y);
        core->tick();
    };
    const auto panel = [&] {
        input(InputKind::touch_down, 130, 10);
        input(InputKind::touch_up, 130, 120);
        core->tick();
        CHECK(screen().find("Exit") != std::string::npos);
    };
    const auto install = [&](const std::string &name) {
        const auto package = readText((root / (name + ".ignit")).string(), MaxPackageBytes);
        Writer begin;
        begin.n(package.size());
        begin.text(readText((root / (name + ".sha256")).string(), 64));
        CHECK(request(Method::install_begin, begin) == Error::ok);
        Writer chunk;
        chunk.n(0);
        chunk.raw({reinterpret_cast<const uint8_t *>(package.data()), package.size()});
        CHECK(request(Method::install_chunk, chunk) == Error::ok);
        CHECK(request(Method::install_commit) == Error::ok);
        now += 2000;
        core->tick();
    };
    boot();
    install("v1");
    CHECK(role(Role::launcher, "test.roles/shell") == Error::ok);
    CHECK(role(Role::settings, "test.roles/prefs") == Error::ok);
    CHECK(role(Role::clock, "test.roles/face") == Error::ok);
#ifdef FLINT_ENABLE_LUA
    CHECK(core->runtime().scripted());
#endif
    const auto saved = settings();
    CHECK(core->launch("test.roles", "app") == Error::ok);
    const auto active = core->runtime().generation();
    const auto settingsFile = store / "settings.bin";
    const auto original = readText(settingsFile.string(), 8192);
    for (const auto *name : {"clock.ignit", "status.ignit"}) {
        const auto package = fs::path(argv[2]) / name;
        fs::rename(package, root / name);
        CHECK(profile("watch_only") == Error::source_unavailable);
        CHECK(core->runtime().generation() == active && settings() == saved);
        CHECK(readText(settingsFile.string(), 8192) == original);
        fs::rename(root / name, package);
    }
    CHECK(fs::create_directory(blocked));
    CHECK(profile("watch_only") == Error::io_error && settings() == saved);
    CHECK(core->runtime().generation() == active);
    CHECK(fs::remove(blocked));
    CHECK(profile("watch_only") == Error::ok);
    CHECK(core->runtime().manifest().id == "system.clock");
    const auto stock = screen();
    CHECK(!stock.empty());
    for (const auto *component : {"app", "face", "prefs", "shell"})
        CHECK(core->launch("test.roles", component) == Error::permission_denied);
    CHECK(core->launch("system.watchfaces", "main") == Error::permission_denied);
    CHECK(role(Role::clock, "test.roles/face") == Error::permission_denied);
    CHECK(role(Role::launcher, "") == Error::permission_denied);
    CHECK(role(Role::settings, "test.roles/prefs") == Error::permission_denied);
    Writer launch;
    launch.text("test.roles");
    launch.text("app");
    CHECK(request(Method::launch, launch) == Error::permission_denied);
    input(InputKind::touch_down, 150, 130);
    now += 650;
    core->tick();
    input(InputKind::touch_up, 10, 130);
    core->tick();
    CHECK(screen() == stock && !core->prewarmLauncherPreview());
    install("v2");
    CHECK(core->runtime().manifest().id == "system.clock");
    Writer rollback;
    rollback.text("test.roles");
    CHECK(request(Method::rollback, rollback) == Error::ok);
    CHECK(screen() == stock);
    platform.power_on = true;
    boot();
    CHECK(screen() == stock && settings().at("role1") == saved.at("role1"));
    const auto status = fs::path(argv[2]) / "status.ignit";
    fs::rename(status, root / "status.ignit");
    boot();
    CHECK(screen() == stock && profile("balanced") == Error::ok);
    CHECK(core->runtime().manifest().id == "test.roles");
    fs::rename(root / "status.ignit", status);
    CHECK(profile("watch_only") == Error::ok);
    prompt.code = 123456;
    core->tick();
    CHECK(profile("balanced") == Error::ok);
    CHECK(screen().find("123456") != std::string::npos);
    CHECK(profile("watch_only") == Error::ok);
    CHECK(screen().find("123456") != std::string::npos);
    prompt.code = -1;
    core->tick();
    panel();
    tap(206, 198); // Disabled Settings must neither launch nor exit Watch only.
    tap(140, 78);  // Gutter between Exit and Economy.
    CHECK(screen().find("Exit") != std::string::npos &&
        settings().at("power_profile") == "watch_only");
    tap(144, 56);
    CHECK(settings().at("power_profile") == "economy");
    CHECK(profile("watch_only") == Error::ok);
    panel();
    CHECK(fs::create_directory(blocked));
    tap(74, 78);
    CHECK(settings().at("power_profile") == "watch_only");
    CHECK(screen().find("Exit") != std::string::npos && fs::remove(blocked));
    input(InputKind::touch_down, 74, 78);
    input(InputKind::touch_up, 74, 78);
    prompt.code = 123456;
    core->tick();
    CHECK(screen().find("123456") != std::string::npos);
    CHECK(settings().at("power_profile") == "watch_only");
    prompt.code = -1;
    core->tick();
    panel();
    tap(74, 78);
    CHECK(settings() == saved && core->runtime().manifest().id == "test.roles");
    CHECK(core->runtime().component().id == "face");
#ifdef FLINT_ENABLE_LUA
    CHECK(core->runtime().scripted());
    boot();
    CHECK(core->runtime().manifest().id == "system.boot");
    CHECK(profile("watch_only") == Error::ok);
    now += 800;
    core->tick();
    CHECK(core->runtime().manifest().id == "system.clock");
    CHECK(profile("balanced") == Error::ok);
    CHECK(core->launch("system.timer", "main") == Error::ok);
    tap(40, 140);
    CHECK(profile("watch_only") == Error::ok);
    panel();
    input(InputKind::touch_down, 74, 78);
    input(InputKind::touch_up, 74, 78);
    now += 60000;
    core->tick();
    CHECK(core->alarmRinging() && settings().at("power_profile") == "watch_only");
    tap(64, 190);
    CHECK(!core->alarmRinging());
    CHECK(profile("balanced") == Error::ok);
    CHECK(core->launch("system.settings", "main") == Error::ok);
    CHECK(profile("watch_only") == Error::ok);
    CHECK(core->runtime().manifest().id == "system.settings");
    tap(28, 30);
    CHECK(core->runtime().manifest().id == "system.clock");
    CHECK(role(Role::settings, "") == Error::ok);
    CHECK(core->runtime().manifest().id == "system.settings");
    CHECK(profile("night") == Error::ok);
    CHECK(core->runtime().manifest().id == "system.settings");
    tap(28, 30);
    CHECK(core->runtime().manifest().id == "test.roles");
#endif
    CHECK(role(Role::locale, "system.locale-ru/ru") == Error::ok);
    CHECK(profile("watch_only") == Error::ok);
    input(InputKind::touch_down, 130, 10);
    input(InputKind::touch_up, 130, 120);
    core->tick();
    CHECK(screen().find("Только часы") != std::string::npos);
    CHECK(screen().find("Выйти") != std::string::npos);
    tap(74, 78);
    CHECK(settings().at("power_profile") == "balanced");
    CHECK(profile("watch_only") == Error::ok);
    CHECK(request(Method::recover) == Error::ok);
    CHECK(settings().at("power_profile") == "balanced");
    CHECK(core->runtime().manifest().id == "system.clock");
    // A persisted one-shot alarm must still preempt the panel without Lua.
    Writer alarm;
    alarm.n(0x32414c46);
    alarm.n(420, 2);
    alarm.n(0, 1);
    alarm.n(1, 1);
    alarm.n(Monday / Day);
    alarm.data.resize(148);
    alarm.n(crc32(alarm.data));
    CHECK(writeAtomic((store / "alarms.bin").string(), alarm.data));
    CHECK(profile("watch_only") == Error::ok);
    boot();
    Writer time;
    time.n(Monday - 1, 8);
    CHECK(request(Method::time_set, time) == Error::ok);
    core->tick();
    panel();
    input(InputKind::touch_down, 74, 78);
    input(InputKind::touch_up, 74, 78);
    now += 1000;
    core->tick();
    CHECK(core->alarmRinging() && settings().at("power_profile") == "watch_only");
}
