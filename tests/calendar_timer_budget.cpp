// The high-water mark includes reclaimable Lua objects. Run with less than
// Spark's normal 32 KiB VM limit to check actual headroom during startup.
#include <algorithm>
#include <flint/runtime.h>
#include <iostream>

using namespace flint;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __LINE__ << ": " #condition "\n";                                         \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

static bool exercise(const char *path, std::string_view language) {
    File file;
    Package package;
    Manifest manifest;
    CHECK(file.open(path));
    CHECK(package.open(file.source()) == Error::ok);
    CHECK(loadManifest(package, manifest) == Error::ok && manifest.components.size() == 1);
    const auto &component = manifest.components.front();
    const auto read = [&](uint32_t id, Bytes &data) {
        Package::View view;
        CHECK(package.view(id, view) == Error::ok);
        data.resize(view.info().size);
        return view.read(0, data) == Error::ok;
    };
    Bytes source, ui;
    CHECK(read(component.logicSection, source) && read(component.section, ui));
    FlintRender::Scene scene;
    CHECK(FlintRender::decode(ui.data(), ui.size(), scene));

    AppHost host;
    host.enabled = true;
    host.context = &language;
    host.call = [](void *context, AppService service, std::string_view key, std::string_view,
                    AppReply &out) {
        if (service == AppService::locale && key == "language_code")
            return out.assign(*static_cast<std::string_view *>(context));
        if (service == AppService::timer)
            return Error::ok;
        if (service == AppService::time)
            out.number = 1735689600; // January 1, 2025 UTC
        else if (service == AppService::settings && key == "utc_offset_minutes")
            out.number = 0;
        else if (service == AppService::monotonic)
            out.number = 1000;
        else
            return Error::not_supported;
        out.numeric = true;
        return Error::ok;
    };
    LuaApp app;
    const auto error = app.load({reinterpret_cast<const char *>(source.data()), source.size()},
        31 * 1024, component.budget.instructions, scene, host);
    if (error != Error::ok)
        std::cerr << manifest.id << " " << language << " " << app.diagnostic().message.data()
                  << " peak " << app.diagnostic().peak << '\n';
    CHECK(error == Error::ok);
    const bool ru = language == "ru";
    std::string_view title;
    if (manifest.id == "flint.calendar") {
        CHECK(app.event("rotate", 8) == Error::ok && app.tick(1) == Error::ok);
        title = ru ? "Сентябрь 2025" : "September 2025";
    } else {
        CHECK(manifest.id == "flint.timer");
        CHECK(app.event("press", 1) == Error::ok && app.event("release", 1) == Error::ok);
        title = ru ? "Отсчёт" : "Running";
    }
    const auto values = app.values();
    CHECK(std::any_of(values.begin(), values.end(), [&](const LuaValue &value) {
        return std::string_view(value.text.data(), value.length) == title;
    }));
    std::cout << manifest.id << ' ' << language << " Lua peak " << app.peak() << '\n';
    return true;
}

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    for (int i = 1; i < argc; ++i)
        for (auto language : {"en", "ru"})
            if (!exercise(argv[i], language))
                return 1;
}
