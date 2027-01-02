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

static bool exercise(const char *path, std::string_view language, bool month = false) {
    File file;
    Package package;
    Manifest manifest;
    CHECK(file.open(path));
    CHECK(package.open(file.source()) == Error::ok);
    CHECK(loadManifest(package, manifest) == Error::ok);
    const bool calendar = manifest.id == "system.calendar";
    CHECK(!month || calendar);
    const bool editor = calendar && !month;
    CHECK(manifest.components.size() == (calendar ? 4 : 1));
    const auto target = std::find_if(manifest.components.begin(), manifest.components.end(),
        [&](const auto &item) { return item.id == (editor ? "edit" : "main"); });
    CHECK(target != manifest.components.end());
    const auto &component = *target;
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

    struct Preferences {
        std::string_view language;
        bool twelve;
        unsigned remaining{3601};
        unsigned today{20250101}, delay{86400000};
    } preferences{language, true};
    AppHost host;
    host.enabled = true;
    host.context = &preferences;
    host.call = [](void *context, AppService service, std::string_view key, std::string_view,
                    AppReply &out) {
        const auto &settings = *static_cast<Preferences *>(context);
        if (service == AppService::locale && key == "language_code")
            return out.assign(settings.language);
        if (service == AppService::settings && key == "hour_format")
            return out.assign(settings.twelve ? "12" : "24");
        if (service == AppService::settings && key == "date_format")
            return out.assign("ymd");
        if (service == AppService::system_action && key == "system")
            return Error::invalid_state;
        if (service == AppService::timer)
            return Error::ok;
        if (service == AppService::time)
            out.number = 1735689600; // January 1, 2025 UTC
        else if (service == AppService::settings && key == "timer.state")
            out.number = 1; // Reopen a running countdown.
        else if (service == AppService::settings && key == "timer.duration")
            out.number = 3601;
        else if (service == AppService::settings && key == "timer.left")
            out.number = 1000 * settings.remaining;
        else if (service == AppService::settings && key == "calendar.today")
            out.number = settings.today;
        else if (service == AppService::settings && key == "calendar.day_delay")
            out.number = settings.delay;
        else if (service == AppService::settings && key == "calendar.selection")
            out.number = 20250101;
        else if (service == AppService::settings && key == "calendar.slot")
            out.number = 1;
        else if (service == AppService::settings && key == "calendar.when.1")
            out.number = 202501010900;
        else if (service == AppService::settings && key.starts_with("calendar.when."))
            return Error::source_unavailable;
        else if (service == AppService::settings && key == "calendar.name.1")
            return out.assign("Workshop");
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
    const auto shows = [&](std::string_view expected) {
        const auto values = app.values();
        return std::any_of(values.begin(), values.end(), [&](const LuaValue &value) {
            return std::string_view(value.text.data(), value.length) == expected;
        });
    };
    std::string_view title;
    if (month) {
        CHECK(app.nextWake() == 86400000);
        CHECK(shows(ru ? "Янв 2025" : "Jan 2025"));
        // A deadline sampled during a long load can fire just before the day changes.
        preferences.delay = 1;
        CHECK(app.tick(86400000) == Error::ok);
        CHECK(app.nextWake() == 86400001);
        CHECK(shows(ru ? "Янв 2025" : "Jan 2025"));
        preferences.today = 20250201;
        preferences.delay = 86400000;
        CHECK(app.tick(86400001) == Error::ok);
        CHECK(app.nextWake() == 172800001);
        title = ru ? "Фев 2025" : "Feb 2025";
    } else if (editor) {
        InputEvent input{};
        input.x = 245;
        input.y = 111;
        CHECK(app.event("touch_down", 0, &input) == Error::ok);
        CHECK(app.tick(449) == Error::ok);
        preferences.twelve = false;
        CHECK(app.update(0, false) == Error::ok);
        CHECK(app.nextWake() == 450);
        CHECK(app.tick(450) == Error::ok);
        CHECK(app.event("touch_up", 0, &input) == Error::ok);
        CHECK(app.nextWake() == UINT64_MAX);
        input.x = 60;
        input.y = 200;
        CHECK(app.event("touch_down", 0, &input) == Error::ok);
        CHECK(app.event("touch_up", 0, &input) == Error::ok);
        title = ru ? "Отмена" : "Cancel";
    } else if (manifest.id == "system.timer") {
        for (unsigned second = 1; second <= 3601; ++second) {
            preferences.remaining = 3601 - second;
            CHECK(app.nextWake() == second * 1000);
            CHECK(app.tick(second * 1000) == Error::ok);
        }
        CHECK(app.nextWake() == UINT64_MAX);
        CHECK(shows(ru ? "Осталось" : "Remaining"));
        // Expiry can race a Pause tap. The host rejects the action.
        InputEvent pause{};
        pause.x = 200;
        pause.y = 195;
        CHECK(app.event("touch_down", 0, &pause) == Error::ok);
        CHECK(app.event("touch_up", 0, &pause) == Error::ok);
        title = ru ? "Недоступно" : "Unavailable";
    } else if (manifest.id == "flint.calendar") {
        CHECK(app.event("rotate", 8) == Error::ok && app.tick(1) == Error::ok);
        title = ru ? "Сентябрь 2025" : "September 2025";
    } else {
        CHECK(manifest.id == "flint.timer");
        CHECK(app.event("press", 1) == Error::ok && app.event("release", 1) == Error::ok);
        title = ru ? "Отсчёт" : "Running";
    }
    CHECK(shows(title));
    std::cout << manifest.id << "/" << component.id << ' ' << language << " Lua peak " << app.peak()
              << '\n';
    return true;
}

int main(int argc, char **argv) {
    if (argc != 5)
        return 2;
    for (auto language : {"en", "ru"}) {
        for (int i = 1; i < argc; ++i)
            if (!exercise(argv[i], language))
                return 1;
        // The third package is system.calendar. Check its month view as well as its editor.
        if (!exercise(argv[3], language, true))
            return 1;
    }
}
