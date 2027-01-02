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
        unsigned infoReads{}, powerReads{};
    };
    for (bool missing : {false, true}) {
        Data data{ru, missing ? "" : "other_device", missing ? "" : "host-build", "unknown"};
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
        const auto unknown = ru ? "Нет данных" : "Unavailable";
        CHECK(value("model") == (missing ? unknown : data.profile));
        CHECK(value("build") == (missing ? unknown : data.build));
        CHECK(value("power") == unknown);
        CHECK(app.nextWake() == 2000 && app.tick(1999) == Error::ok && data.powerReads == 1);
        CHECK(app.tick(2000) == Error::ok && !app.visualChanged());
        data.power = "watch_only";
        CHECK(app.tick(4000) == Error::ok && value("power") == (ru ? "Только часы" : "Watch only"));
        CHECK(app.event("focus_lost", 0) == Error::ok && app.nextWake() == UINT64_MAX);
        CHECK(app.tick(60000) == Error::ok && data.powerReads == 3);
        data.power = "";
        CHECK(app.event("focus_gained", 0) == Error::ok && value("power") == unknown);
        for (unsigned i = 1; i <= 600; ++i) {
            data.power = i % 2 ? "night" : "balanced";
            CHECK(app.tick(60000 + i * 2000) == Error::ok);
        }
        CHECK(data.infoReads == 2 && data.powerReads == 604 && app.peak() <= 31 * 1024);
        std::cout << "Device Info Lua peak " << app.peak() << " bytes\n";
    }
}

void installed(
    const fs::path &root, const char *factory, const char *sample, const char *output, bool ru) {
    const std::string lang = ru ? "ru" : "en";
    Rig r{root / lang, factory, output};
    r.at = 1000;
    Platform p;
    p.monotonic = [&] { return r.at; };
    p.system_ui = true;
    p.build_id = std::string(64, 'a');
    r.core = std::make_unique<Core>(r.root.string(), r.factory.string(), p);
    CHECK(r.core->begin() == Error::ok);
    r.tick();
    auto &packages = r.core->packages();
    fs::copy_file(sample, packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "flint.device-info");
    if (ru)
        r.russian();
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
        r.tick(2000);
        r.frame(ru ? label : en, lang + "-" + key);
        CHECK(r.core->runtime().generation() == generation);
    }
    r.input(InputKind::focus_lost, 0, 0);
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    CHECK(r.core->runtime().suspend() == Error::ok);
    CHECK(r.core->runtime().resume() == Error::ok);
    r.tick();
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    r.setting("power_profile", "balanced");
    r.tick(4000);
    r.frame(ru ? "Ночной" : "Night");
    r.input(InputKind::focus_gained, 0, 0);
    r.frame(ru ? "Сбалансированный" : "Balanced");
    CHECK(r.core->runtime().suspend() == Error::ok);
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    CHECK(r.core->runtime().resume() == Error::ok);
    r.tick();
    CHECK(r.core->runtime().nextWake() == r.at + 2000);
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
    r.tap(57, 55);
    CHECK(r.firstLauncherRow() == first);
    r.launch(id);
    r.setting("power_profile", "watch_only");
    CHECK(r.core->runtime().manifest().id == "system.clock");
    CHECK(r.core->launch(id, "main") == Error::permission_denied);
}
} // namespace
int main(int argc, char **argv) {
    CHECK(argc == 5);
    for (bool ru : {false, true}) {
        bounded(argv[3], ru);
        installed(argv[1], argv[2], argv[3], argv[4], ru);
    }
}
