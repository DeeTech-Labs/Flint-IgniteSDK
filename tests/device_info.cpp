#include "clock_rig.h"
using namespace clock_tests;

namespace {
// Watch only replaces a running user app. Exercise its label and missing values
// directly against the shipped Lua chunk with a smaller heap than the normal VM.
void bounded(const char *path, bool ru) {
    File file;
    Package package;
    Manifest manifest;
    CHECK(file.open(path) && package.open(file.source()) == Error::ok);
    CHECK(loadManifest(package, manifest) == Error::ok && manifest.components.size() == 1);
    const auto &component = manifest.components.front();
    const auto section = [&](unsigned id) {
        Package::View view;
        CHECK(package.view(id, view) == Error::ok);
        Bytes data(view.info().size);
        CHECK(view.read(0, data) == Error::ok);
        return data;
    };
    const auto source = section(component.logicSection), ui = section(component.section);
    struct Data {
        bool ru;
        std::string_view profile, build, power;
        unsigned infoReads{}, powerReads{}, returns{};
    };
    for (bool missing : {false, true}) {
        Data data{
            ru, missing ? "" : "other_device", missing ? "" : "desktop-simulator-v1", "unknown"};
        AppHost host;
        host.enabled = true;
        host.context = &data;
        host.call = [](void *context, AppService service, std::string_view key, std::string_view,
                        AppReply &out) {
            auto &d = *static_cast<Data *>(context);
            if (service == AppService::locale && key == "language_code")
                return out.assign(d.ru ? "ru" : "en");
            if (service == AppService::info) {
                ++d.infoReads;
                if (key == "profile")
                    return d.profile.empty() ? Error::source_unavailable : out.assign(d.profile);
                if (key == "build_id")
                    return out.assign(d.build);
            }
            if (service == AppService::settings && key == "power_profile") {
                ++d.powerReads;
                return d.power.empty() ? Error::source_unavailable : out.assign(d.power);
            }
            if (service == AppService::navigate) {
                ++d.returns;
                return Error::ok;
            }
            if (service == AppService::timer)
                return Error::ok;
            return Error::not_supported;
        };
        FlintRender::Scene scene;
        CHECK(FlintRender::decode(ui.data(), ui.size(), scene));
        LuaApp app;
        CHECK(app.load({reinterpret_cast<const char *>(source.data()), source.size()}, 31 * 1024,
                  component.budget.instructions, scene, host) == Error::ok);
        const auto value = [&](std::string_view key) -> std::string_view {
            for (const auto &v : app.values())
                if (key == v.key)
                    return {v.text.data(), v.length};
            return {};
        };
        const auto labels = [&] {
            const auto unknown = data.ru ? "Нет данных" : "Unavailable";
            CHECK(value("model") == (missing ? unknown : data.profile));
            CHECK(value("build") == (missing ? unknown : data.build));
            CHECK(value("title") ==
                (missing ? (data.ru ? "Об устройстве" : "Device info")
                         : (data.ru ? "Симулятор" : "Simulator")));
            CHECK(value("label") == (data.ru ? "Сборка" : "Build"));
            CHECK(value("mode") == (data.ru ? "Питание" : "Power mode"));
            CHECK(app.nextWake() == UINT64_MAX);
        };
        labels();
        CHECK(value("power") == (ru ? "Нет данных" : "Unavailable"));
        CHECK(app.tick(3600000) == Error::ok && data.powerReads == 1 && !app.visualChanged());
        data.power = "watch_only";
        data.ru = !ru;
        CHECK(app.event("preferences_changed", 0) == Error::ok);
        labels();
        CHECK(value("power") == (data.ru ? "Только часы" : "Watch only"));
        CHECK(app.event("suspend", 0) == Error::ok);
        data.power = "";
        data.ru = ru;
        CHECK(app.event("resume", 0) == Error::ok);
        labels();
        CHECK(value("power") == (ru ? "Нет данных" : "Unavailable"));
        CHECK(app.event("focus_lost", 0) == Error::ok);
        data.ru = !ru;
        CHECK(app.event("focus_gained", 0) == Error::ok);
        labels();
        for (unsigned i = 1; i <= 600; ++i) {
            data.power = i % 2 ? "night" : "balanced";
            data.ru = !data.ru;
            CHECK(app.event("preferences_changed", 0) == Error::ok);
            labels();
            CHECK(value("power") ==
                (i % 2 ? (data.ru ? "Ночной" : "Night")
                       : (data.ru ? "Сбалансированный" : "Balanced")));
        }
        // A release can itself carry samples outside the button.
        InputEvent point{InputKind::touch_down, 0, 0, 57, 28};
        MoveBounds outside{57, 28};
        outside.include({58, 28});
        CHECK(app.event("touch_down", 0, &point) == Error::ok);
        CHECK(app.event("touch_up", 0, &point, &outside) == Error::ok && !data.returns);
        CHECK(app.event("touch_down", 0, &point) == Error::ok);
        CHECK(app.event("touch_up", 0, &point) == Error::ok && data.returns == 1);
        CHECK(data.infoReads == 2 && data.powerReads == 604 && app.peak() <= 31 * 1024);
        std::cout << "Device Info Lua peak " << app.peak() << " bytes\n";
    }
}

void installed(const fs::path &root, const char *factory, const char *sample, const char *output,
    bool ru, bool flare) {
    const std::string lang = ru ? "ru" : "en";
    Rig r{root / (flare ? lang + "-flare" : lang), factory, output};
    r.at = 1000;
    Platform p;
    p.monotonic = [&] { return r.at; };
    p.system_ui = true;
    p.build_id = flare ? "desktop-simulator-v1" : std::string(64, 'a');
    r.core = std::make_unique<Core>(r.root.string(), r.factory.string(), p);
    CHECK(r.core->begin() == Error::ok);
    r.tick();
    auto &packages = r.core->packages();
    fs::copy_file(sample, packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "flint.device-info");
    if (ru)
        r.russian();
    if (flare) {
        r.launch(id);
        r.frame(ru ? "Симулятор" : "Simulator", lang + "-flare");
        r.frame(p.build_id);
        CHECK(r.core->runtime().nextWake() == UINT64_MAX);
        // This fixture has no RTC, time, alarm or sensor deadlines.
        CHECK(r.core->nextWake(DisplayState::off) == UINT64_MAX);
        r.tick(3600000);
        CHECK(r.core->nextWake(DisplayState::off) == UINT64_MAX);
        CHECK(r.core->runtime().nextWake() == UINT64_MAX);
        return;
    }
    const auto first = r.openRow(id, "Device Info", lang + "-launcher");
    r.frame("FlinT Spark", lang + "-long");
    r.frame(p.build_id);
    r.frame(ru ? "Об устройстве" : "Device info");
    r.frame(ru ? "Сбалансированный" : "Balanced");
    const auto generation = r.core->runtime().generation();
    for (const auto &[key, en, label] :
        {std::array{"performance", "Performance", "Производительный"},
            std::array{"economy", "Economy", "Экономичный"},
            std::array{"night", "Night", "Ночной"}}) {
        r.setting("power_profile", key);
        CHECK(r.core->runtime().nextWake() == UINT64_MAX);
        r.frame(ru ? label : en, lang + "-" + key);
        CHECK(r.core->runtime().generation() == generation);
    }
    const auto locale = [&](bool russian) {
        Writer selection;
        selection.n(unsigned(Role::locale), 1);
        selection.text(russian ? "system.locale-ru/ru" : "system.locale/en");
        r.send(Method::role_set, selection);
    };
    const auto backColor = [&] {
        FlintRender::Scene scene;
        CHECK(r.core->scene(scene) == Error::ok && scene.count > 1);
        return scene.ops[1].color;
    };
    const auto idle = backColor();
    r.input(InputKind::touch_down, 30, 25);
    const auto pressed = backColor();
    CHECK(pressed != idle);
    locale(!ru);
    r.frame(ru ? "Device info" : "Об устройстве", lang + "-changed");
    r.frame(ru ? "Build" : "Сборка");
    r.frame(ru ? "Power mode" : "Питание");
    r.frame(ru ? "Night" : "Ночной");
    CHECK(backColor() == pressed);
    r.input(InputKind::touch_cancel, 30, 25);
    r.input(InputKind::touch_up, 30, 25);
    CHECK(backColor() == idle && r.core->runtime().generation() == generation);
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    CHECK(r.core->runtime().suspend() == Error::ok);
    locale(ru);
    r.setting("power_profile", "balanced");
    CHECK(r.core->runtime().resume() == Error::ok);
    r.tick();
    r.frame(ru ? "Об устройстве" : "Device info", lang + "-resumed");
    r.frame(ru ? "Сборка" : "Build");
    r.frame(ru ? "Питание" : "Power mode");
    r.frame(ru ? "Сбалансированный" : "Balanced");
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    r.input(InputKind::focus_lost, 0, 0);
    r.input(InputKind::focus_gained, 0, 0);
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    r.input(InputKind::touch_down, 30, 25);
    r.frame("FlinT Spark", lang + "-pressed");
    r.input(InputKind::touch_move, 39, 25);
    r.input(InputKind::touch_up, 30, 25);
    r.input(InputKind::touch_down, 30, 25);
    r.input(InputKind::touch_cancel, 30, 25);
    r.input(InputKind::touch_up, 30, 25);
    r.tap(58, 55);
    r.tap(57, 56);
    CHECK(r.core->runtime().generation() == generation);
    // A batch reports only the last move position plus the bounds of the whole path.
    const auto post = [&](InputKind kind, int16_t x, int16_t y) {
        CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), x, y, 3, r.at}) ==
            Error::ok);
    };
    for (bool separate : {false, true}) {
        const auto excursion = [&](int x, int y, int outX, int outY) {
            post(InputKind::touch_down, x, y);
            post(InputKind::touch_move, outX, outY);
            if (separate)
                r.tick();
            post(InputKind::touch_move, x, y);
            post(InputKind::touch_up, x, y);
            r.tick();
            CHECK(r.core->runtime().manifest().id == id);
            CHECK(r.core->runtime().generation() == generation && backColor() == idle);
        };
        excursion(57, 28, 58, 28);
        excursion(29, 55, 29, 56);
        excursion(0, 28, -1, 28);
        excursion(29, 0, 29, -1);
        // A single sample beyond the threshold cancels in all four directions.
        for (int dx : {-5, 5})
            for (int dy : {-4, 4})
                excursion(30, 25, 30 + dx, 25 + dy);
    }
    post(InputKind::touch_down, 57, 28);
    post(InputKind::touch_up, 58, 28);
    r.tick();
    CHECK(r.core->runtime().generation() == generation && backColor() == idle);

    // Resume must restore both subscriptions. Neither update interrupts Back.
    r.input(InputKind::touch_down, 57, 55);
    locale(!ru);
    r.setting("power_profile", "performance");
    r.frame(ru ? "Performance" : "Производительный", lang + "-held");
    CHECK(backColor() == pressed && r.core->runtime().nextWake() == UINT64_MAX);
    r.input(InputKind::touch_up, 57, 55);
    CHECK(r.firstLauncherRow() == first);
    CHECK(r.openRow(id, "Device Info", {}) == first);
    // The farthest horizontal and vertical samples need not occur together.
    // Taps on either diagonal must agree with and without move coalescing.
    for (bool separate : {false, true})
        for (int dx : {-5, 5})
            for (int dy : {-5, 5}) {
                post(InputKind::touch_down, 30, 25);
                post(InputKind::touch_move, 30 + dx, 25);
                if (separate)
                    r.tick();
                post(InputKind::touch_move, 30, 25 + dy);
                post(InputKind::touch_up, 30, 25);
                r.tick();
                CHECK(r.core->runtime().manifest().id == "system.launcher");
                CHECK(r.firstLauncherRow() == first);
                CHECK(r.openRow(id, "Device Info", {}) == first);
            }
    // A directed tap with eight pixels of drift still returns to the original list.
    post(InputKind::touch_down, 49, 28);
    post(InputKind::touch_move, 52, 28);
    post(InputKind::touch_move, 56, 28);
    post(InputKind::touch_up, 57, 28);
    r.tick();
    CHECK(r.firstLauncherRow() == first);
    r.launch(id);
    r.setting("power_profile", "watch_only");
    CHECK(r.core->runtime().manifest().id == "system.clock");
    CHECK(r.core->launch(id, "main") == Error::permission_denied);
}
} // namespace
int main(int argc, char **argv) {
    CHECK(argc == 5);
    for (auto capability : {CapTouchBounds, CapPreferenceEvents}) {
        Platform p;
        CHECK((p.capabilities & capability) != 0);
        p.capabilities &= ~capability;
        PackageManager manager((fs::path(argv[1]) / std::to_string(capability)).string(), argv[2],
            p.memory, p.capabilities);
        CHECK(manager.begin() == Error::ok);
        fs::copy_file(argv[3], manager.staging());
        std::string id;
        CHECK(manager.commit(manager.staging(), id) == Error::not_supported);
        Installed absent;
        CHECK(manager.locate("flint.device-info", absent) != Error::ok);
    }
    for (bool ru : {false, true}) {
        bounded(argv[3], ru);
        installed(argv[1], argv[2], argv[3], argv[4], ru, true);
    }
    for (bool ru : {false, true}) {
        installed(argv[1], argv[2], argv[3], argv[4], ru, false);
    }
}
