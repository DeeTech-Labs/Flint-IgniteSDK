#include "clock_rig.h"

using namespace clock_tests;

int main(int argc, char **argv) {
    CHECK(argc == 3 || (argc == 4 && std::string_view(argv[3]) == "--safe-mode") ||
        (argc == 5 && std::string_view(argv[3]) == "--foreground-role"));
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
#ifdef FLINT_ENABLE_LUA
    const auto back = [&] {
        input(InputKind::touch_down, 30, 110);
        input(InputKind::touch_up, 160, 110);
        core->tick();
    };
#endif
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
    if (argc == 5) {
        const std::string_view name(argv[4]);
        CHECK(name == "launcher" || name == "settings");
        const auto slot = name == "launcher" ? Role::launcher : Role::settings;
        const auto key = "role" + std::to_string(unsigned(slot));
        const auto target = name == "launcher" ? "test.roles/shell" : "test.roles/prefs";
        const auto settingsFile = (store / "settings.bin").string();
        CHECK(role(Role::clock, "test.roles/face") == Error::ok);
        CHECK(core->launch("test.roles", "app") == Error::ok);
        Writer grant;
        grant.text("test.roles");
        grant.text("ui.brightness");
        grant.text("");
        grant.n(1, 1);
        CHECK(request(Method::permission_set, grant) == Error::ok);
        now += 4000;
        core->tick();
        Writer package;
        package.text("test.roles");
        const auto permissions = [&] {
            return core->handle({Method::permissions_get, 1, false, package.data}, session).payload;
        };
        const auto grants = permissions();
        CHECK(Reader{grants}.n(2) == unsigned(Error::ok));
        const auto before = settings();
        const auto saved = readText(settingsFile, 8192);
        const auto frame = screen();
        CHECK(!saved.empty() && !before.contains(key) && frame.find("app") != std::string::npos);
        const auto unchanged = [&] {
            CHECK(readText(settingsFile, 8192) == saved && settings() == before);
            CHECK(permissions() == grants);
            CHECK(core->runtime().manifest().id == "test.roles");
            CHECK(core->runtime().component().id == "app");
            CHECK(screen() == frame);
        };
        const auto generation = core->runtime().consumerGeneration();
        CHECK(role(slot, "test.missing/main") == Error::source_unavailable);
        CHECK(core->runtime().consumerGeneration() == generation);
        unchanged();
        CHECK(fs::create_directory(blocked));
        CHECK(role(slot, target) == Error::io_error);
        unchanged();
        CHECK(fs::remove(blocked));
        CHECK(role(slot, "test.roles/broken") == Error::execution_limit);
        unchanged();
        CHECK(role(slot, target) == Error::ok);
        CHECK(settings().at(key) == target && readText(settingsFile, 8192) != saved);
        CHECK(core->runtime().manifest().id == "test.roles");
        CHECK(core->runtime().component().id == (name == "launcher" ? "shell" : "prefs"));
        const auto selected = screen();
        CHECK(selected != frame);
        boot();
        CHECK(core->runtime().component().id == "face" && settings().at(key) == target);
        CHECK(role(slot, "") == Error::ok && screen() == selected);
        const auto assigned = readText(settingsFile, 8192);
        CHECK(role(slot, "test.roles/broken") == Error::execution_limit);
        CHECK(settings().at(key) == target && readText(settingsFile, 8192) == assigned);
        CHECK(screen() == selected);

        CHECK(profile("watch_only") == Error::ok);
        for (bool safe : {false, true}) {
            if (safe) {
                CHECK(profile("balanced") == Error::ok);
                platform.safe_mode = true;
                boot();
            }
            const auto current = core->runtime().consumerGeneration();
            const auto policy = settings();
            const auto file = readText(settingsFile, 8192);
            CHECK(role(slot, target) == Error::permission_denied);
            CHECK(core->runtime().consumerGeneration() == current && settings() == policy);
            CHECK(readText(settingsFile, 8192) == file);
        }
        return 0;
    }
    CHECK(role(Role::launcher, "test.roles/shell") == Error::ok);
    CHECK(role(Role::settings, "test.roles/prefs") == Error::ok);
    CHECK(role(Role::clock, "test.roles/face") == Error::ok);
#ifdef FLINT_ENABLE_LUA
    CHECK(core->runtime().scripted());
#endif
    if (argc == 4) {
        CHECK(settings().at("safe_mode") == "0");
        CHECK(role(Role::locale, "test.roles/locale") == Error::ok);
        CHECK(role(Role::theme, "test.roles/theme") == Error::ok);
        const auto stored = [&] { return readText((store / "settings.bin").string(), 8192); };
        const auto saved = stored();
        CHECK(!saved.empty());
        const auto assigned = settings();
        const auto checkAssigned = [&] {
            CHECK(stored() == saved && settings() == assigned && !fs::exists(blocked));
            CHECK(core->runtime().manifest().id == "test.roles");
            CHECK(screen().find("CUSTOM") != std::string::npos);
            FlintRender::Scene scene;
            CHECK(core->scene(scene) == Error::ok && scene.ops[0].color == 0xffff);
        };
        checkAssigned();
        for (const auto *name : {"theme.ignit", "clock.ignit"}) {
            const auto source = fs::path(argv[2]) / name;
            fs::rename(source, root / name);
            CHECK(request(Method::recover) == Error::source_unavailable);
            checkAssigned();
            if (source.filename() == "clock.ignit") {
                fs::copy_file(root / "bad-frame.ignit", source);
                CHECK(request(Method::recover) == Error::execution_limit);
                checkAssigned();
                CHECK(fs::remove(source));
            }
            fs::rename(root / name, source);
        }
        boot();
        checkAssigned();
        CHECK(std::ofstream(store / "epoch") << Monday);
        platform.safe_mode = platform.power_on = platform.read_only_factory = true;
        boot();
        const auto fits = [](std::string_view label, unsigned width) {
            CHECK(FlintRender::textWidth(
                      0, reinterpret_cast<const uint8_t *>(label.data()), label.size()) <= width);
        };
        const auto clock = [&](bool ru) {
            CHECK(core->runtime().manifest().id == "system.clock");
            const auto label = ru ? "Безопасный режим" : "Safe mode";
            CHECK(screen().find(label) != std::string::npos);
            CHECK(screen().find(ru ? "Время неточное" : "Time approximate") != std::string::npos);
            fits(label, 238);
            fits(ru ? "Баланс" : "Balance", 82);
            FlintRender::Scene scene;
            CHECK(core->scene(scene) == Error::ok && scene.ops[0].color == 0x1082);
            std::vector<uint16_t> pixels(280 * 240);
            FlintRender::Canvas canvas(pixels.data(), 280, 240);
            core->paint(scene, canvas);
            CHECK(clearSparkCorners(canvas, scene.ops[0].color));
        };
        clock(false);
        CHECK(settings().at("safe_mode") == "1" && settings().at("role5") == "test.roles/locale");
        Writer policy;
        policy.text("safe_mode");
        policy.text("0");
        CHECK(request(Method::settings_set, policy) == Error::invalid_argument);
        CHECK(role(Role::clock, "test.roles/face") == Error::permission_denied);
        CHECK(role(Role::settings, "test.roles/prefs") == Error::permission_denied);
        CHECK(role(Role::launcher, "") == Error::permission_denied);
        CHECK(role(Role::theme, "test.roles/theme") == Error::permission_denied);
        CHECK(role(Role::locale, "test.roles/locale") == Error::permission_denied);
        CHECK(core->launch("system.watchfaces", "main") == Error::permission_denied);
        CHECK(core->launch("system.launcher", "main") == Error::permission_denied);
        Writer launch;
        launch.text("test.roles");
        launch.text("app");
        CHECK(request(Method::launch, launch) == Error::permission_denied);
        input(InputKind::touch_down, 150, 130);
        now += 650;
        core->tick();
        input(InputKind::touch_up, 150, 130);
        input(InputKind::touch_down, 275, 130);
        input(InputKind::touch_up, 12, 130);
        core->tick();
        CHECK(!core->prewarmLauncherPreview() && !core->prewarmLauncherIcon());
        clock(false);
        CHECK(stored() == saved);
        platform.safe_mode = platform.power_on = false;
        boot();
        CHECK(core->runtime().manifest().id == "test.roles" && settings().at("safe_mode") == "0");
        CHECK(stored() == saved);

        CHECK(profile("watch_only") == Error::ok);
        const auto limited = stored();
        platform.safe_mode = true;
        boot();
        clock(false);
        input(InputKind::touch_down, 130, 10);
        input(InputKind::touch_up, 130, 120);
        core->tick();
        CHECK(screen().find("Balance") != std::string::npos);
#ifdef FLINT_ENABLE_LUA
        const auto safeSettings = [&](bool ru) {
            const auto before = stored();
            tap(205, 195);
            CHECK(core->runtime().manifest().id == "system.settings");
            CHECK(screen().find(ru ? "Экран" : "Display") != std::string::npos);
            tap(120, ru ? 75 : 24);
            CHECK(screen().find(ru ? "Формат" : "Screen timeout") != std::string::npos);
            if (!ru) {
                const auto display = screen();
                CHECK(display.find("Unavailable") != std::string::npos);
                tap(120, 40);
                CHECK(screen() == display);
                input(InputKind::touch_down, 120, 99);
                input(InputKind::touch_move, 120, 71);
                input(InputKind::touch_up, 120, 99);
                core->tick();
                CHECK(screen() == display);
                CHECK(stored() == before);
            }
            back();
            CHECK(screen().find(ru ? "Экран" : "Display") != std::string::npos);
            back();
            CHECK(stored() == before);
        };
        safeSettings(false);
#else
        tap(30, 25);
#endif
        clock(false);
        CHECK(stored() == limited);
        const auto beforeRecover = settings();
        CHECK(fs::create_directory(blocked));
        CHECK(request(Method::recover) == Error::io_error);
        CHECK(fs::remove(blocked));
        CHECK(stored() == limited && settings() == beforeRecover);
        clock(false);
        // Force failure at atomic replacement, after successful preparation and first frame.
        const auto settingsPath = store / "settings.bin";
        fs::rename(settingsPath, root / "saved.bin");
        CHECK(fs::create_directory(settingsPath));
        const auto generation = core->runtime().generation();
        CHECK(request(Method::recover) == Error::io_error);
        CHECK(core->runtime().generation() != generation && !fs::exists(blocked));
        CHECK(fs::remove(settingsPath));
        fs::rename(root / "saved.bin", settingsPath);
        CHECK(stored() == limited && settings() == beforeRecover);
        clock(false);
        CHECK(request(Method::recover) == Error::ok);
        clock(false);
        CHECK(settings().at("safe_mode") == "1" && settings().at("power_profile") == "balanced");
        for (int i = 1; i <= 5; ++i)
            CHECK(!settings().contains("role" + std::to_string(i)));
        CHECK(core->launch("test.roles", "face") == Error::permission_denied);
        boot();
        clock(false);
        CHECK(!settings().contains("role1"));
        core.reset();
        CHECK(std::ofstream(settingsPath, std::ios::binary) << limited);
        boot();
        CHECK(settings() == beforeRecover);
        CHECK(role(Role::locale, "system.locale-ru/ru") == Error::ok);
        clock(true);
        input(InputKind::touch_down, 130, 10);
        input(InputKind::touch_up, 130, 120);
        core->tick();
        CHECK(screen().find("Баланс") != std::string::npos);
#ifdef FLINT_ENABLE_LUA
        safeSettings(true);
        clock(true);
        input(InputKind::touch_down, 130, 10);
        input(InputKind::touch_up, 130, 120);
        core->tick();
#endif
        tap(74, 78);
        CHECK(settings().at("power_profile") == "balanced");
        tap(30, 25);
        clock(true);
        Writer remove;
        remove.text("test.roles");
        session.authenticated = false;
        CHECK(request(Method::remove, remove) == Error::permission_denied);
        session.authenticated = true;
        session.compatible = false;
        CHECK(request(Method::remove, remove) == Error::incompatible_contract);
        session.compatible = true;
        CHECK(request(Method::remove, remove) == Error::ok);
        CHECK(!settings().contains("role1") && settings().at("role5") == "system.locale-ru/ru");
        platform.safe_mode = false;
        boot();
        CHECK(core->runtime().manifest().id == "system.clock");
        CHECK(screen().find("Безопасный режим") == std::string::npos);
        platform.safe_mode = true;
        core.reset();
        CHECK(fs::remove(store / "epoch"));
        boot();
        CHECK(screen().find("Безопасный режим") != std::string::npos);
        CHECK(screen().find("Сверьте с Flare") != std::string::npos);
        fits("Сверьте с Flare", 200);
        CHECK(role(Role::locale, "system.locale/en") == Error::ok);
        CHECK(screen().find("Sync time in Flare") != std::string::npos);
        fits("Sync time in Flare", 200);
        core.reset();
        const auto blockedRoot = root / "file";
        CHECK(std::ofstream(blockedRoot) << "busy");
        Core unavailable(blockedRoot.string(), argv[2], platform);
        CHECK(unavailable.begin() == Error::io_error);
        CHECK(fs::remove(fs::path(argv[2]) / "clock.ignit"));
        Core missing(store.string(), argv[2], platform);
        CHECK(missing.begin() != Error::ok);
        return 0;
    }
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
    back();
    CHECK(core->runtime().manifest().id == "system.clock");
    CHECK(role(Role::settings, "") == Error::ok);
    CHECK(core->runtime().manifest().id == "system.settings");
    CHECK(profile("night") == Error::ok);
    CHECK(core->runtime().manifest().id == "system.settings");
    back();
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
