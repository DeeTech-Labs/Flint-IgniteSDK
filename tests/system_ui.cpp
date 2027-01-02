#include "spark_screen.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <vector>
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
static bool preview(
    Core &core, const FlintRender::Scene &scene, const std::filesystem::path &path) {
    std::vector<uint16_t> pixels(scene.width * scene.height);
    FlintRender::Canvas canvas(pixels.data(), scene.width, scene.height);
    core.paint(scene, canvas);
    if (!clearSparkCorners(canvas, scene.ops[0].color))
        return false;
    if (path.empty())
        return true;
    std::ofstream image(path, std::ios::binary);
    image << "P6\n280 240\n255\n";
    for (auto pixel : pixels) {
        const char rgb[]{char(((pixel >> 11) & 31) * 255 / 31),
            char(((pixel >> 5) & 63) * 255 / 63), char((pixel & 31) * 255 / 31)};
        image.write(rgb, 3);
    }
    return bool(image);
}

static int menuFrame(Core &core, int count, int first, const std::filesystem::path &path) {
    CHECK(core.runtime().manifest().id == "system.launcher");
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok && scene.valid);
    const std::string_view content(reinterpret_cast<const char *>(scene.data), scene.used);
    CHECK(content.find("Dial") == std::string_view::npos);
    int icons = 0, labels = 0, scrollbars = 0;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        CHECK(op.kind != FlintRender::Bitmap);
        if (op.kind == FlintRender::Rounded && op.w == 3)
            ++scrollbars;
        if (op.kind == FlintRender::CatalogIcon) {
            CHECK(op.extra == first + icons + 1);
            CHECK(op.x == 24 && op.y == 12 + 56 * icons && op.w == 48 && op.h == 48);
            ++icons;
        }
        if (op.kind == FlintRender::Text) {
            CHECK(op.length);
            if (count) {
                CHECK(op.x == 84 && op.w == 164 && (op.extra & FlintRender::TextBox));
                CHECK(!(op.extra & FlintRender::TextCentered));
                CHECK(std::abs(2 * op.y + op.h - 2 * (36 + 56 * labels)) <= 2);
            }
            ++labels;
        }
    }
    CHECK(icons == std::min(count - first, 4) && labels == (count ? icons : 2));
    CHECK(scrollbars == (count > 4 ? 2 : 0));
    CHECK(preview(core, scene, path));
    return 0;
}

// Paint every scroll frame, including partial rows crossing both rounded screen edges.
static int scrollFrame(Core &core, int offset = -1) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok && scene.valid);
    int icons = 0;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::CatalogIcon) {
            if (offset >= 0)
                CHECK(op.y == 12 + (op.extra - 1) * 56 - offset);
            ++icons;
        }
    }
    CHECK(icons >= 4 && icons <= 5);
    CHECK(preview(core, scene, {}));
    return 0;
}

static int checkMenu(Core &core, uint64_t &now, const std::filesystem::path &examples,
    const std::filesystem::path &output, int firstCount, int lastCount) {
    const auto input = [&](InputKind kind, int x = 0, int y = 0, int value = 0) {
        now += 24;
        const auto result = core.postInput(
            {kind, value, core.runtime().generation(), int16_t(x), int16_t(y), 0, now});
        core.tick();
        return result == Error::ok && core.lastLogicError() == Error::ok;
    };
    const auto tap = [&](int x, int y) {
        return input(InputKind::touch_down, x, y) && input(InputKind::touch_up, x, y);
    };
    const auto install = [&](const char *file) {
        std::filesystem::copy_file(examples / file, core.packages().staging());
        std::string id;
        return core.packages().commit(core.packages().staging(), id) == Error::ok;
    };
    CHECK(install("watchface.ignit"));
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    constexpr const char *fixtures[] = {"pc-monitor.ignit", "counter.ignit", "mixed.ignit"};
    for (int count = firstCount; count <= lastCount; ++count) {
        if (count == 4)
            CHECK(input(InputKind::focus_lost));
        if (count > 2 && count <= 5)
            CHECK(install(fixtures[count - 3]));
        // Both factory enumeration and user reference order are filesystem-dependent.
        std::vector<std::string> apps;
        unsigned userFaces = 0;
        for (const auto &installed : core.packages().list()) {
            for (const auto &component : installed.manifest.components) {
                const bool listed = launcherApp(installed, component);
                if (!installed.factory && component.type == Component::watchface) {
                    ++userFaces;
                    CHECK(!listed);
                }
                if (listed) {
                    CHECK(component.type == Component::app);
                    apps.push_back(installed.manifest.id + "/" + component.id);
                }
            }
        }
        CHECK(userFaces == (count == 5 ? 2u : 1u));
        CHECK(int(apps.size()) == count);
        const auto active = [&] {
            return core.runtime().manifest().id + "/" + core.runtime().component().id;
        };
        if (count == 2) {
            // The first down can precede Core's initial catalog notification.
            CHECK(tap(271, 8));
            CHECK(active() == apps.front());
            CHECK(core.launch("system.launcher", "main") == Error::ok);
        }
        now += 24;
        core.tick();
        // An install performed out of focus must appear before the next interaction.
        if (count == 4)
            CHECK(input(InputKind::focus_gained));
        const auto name = "ru-apps-" + std::to_string(count);
        CHECK(menuFrame(core, count, 0, output / (name + ".ppm")) == 0);
        // The top and bottom margins, side gutters and unused rows cannot launch anything.
        CHECK(tap(31, 7) && tap(140, 232) && tap(7, 36) && tap(272, 36));
        if (count < 4)
            CHECK(tap(140, 8 + 56 * count));
        CHECK(active() == "system.launcher/main");
        if (!count)
            continue;
        if (count == 4) {
            // The hidden scrollbar reserves no space.
            CHECK(tap(271, 196) && active() == apps[3]);
            CHECK(core.launch("system.launcher", "main") == Error::ok);
        }
        if (count == 5) {
            CHECK(input(InputKind::touch_down, 270, 92));
            CHECK(menuFrame(core, count, 0, output / (name + "-track-down.ppm")) == 0);
            CHECK(input(InputKind::touch_up, 270, 92) && active() == "system.launcher/main");
            for (int x : {269, 270, 271})
                for (int y : {43, 63, 64, 119, 120, 175, 176, 196})
                    CHECK(tap(x, y) && active() == "system.launcher/main");
            // Crossing the edge by one pixel must not arm or complete a tap.
            for (const auto &[from, to] : {std::pair{268, 269}, {269, 268}}) {
                CHECK(input(InputKind::touch_down, from, 92));
                CHECK(input(InputKind::touch_up, to, 92));
                CHECK(active() == "system.launcher/main");
            }
            for (int y : {42, 63, 64, 119, 120, 175, 176, 197}) {
                const int x = y == 42 || y == 197 ? 271 : 268;
                CHECK(tap(x, y) && active() == apps[(y - 8) / 56]);
                CHECK(core.launch("system.launcher", "main") == Error::ok);
            }
        }
        if (count == 120) {
            CHECK(input(InputKind::rotate, 0, 0, count - 1));
            CHECK(menuFrame(core, count, count - 4, output / (name + "-rotate.ppm")) == 0);
            CHECK(input(InputKind::press) && input(InputKind::release));
            CHECK(active() == apps.back());
            continue;
        }
        if (count == 5) {
            const auto mixed = std::find(apps.begin(), apps.end(), "test.mixed/tool");
            CHECK(mixed != apps.end());
            CHECK(input(InputKind::rotate, 0, 0, int(mixed - apps.begin())));
            CHECK(input(InputKind::press) && input(InputKind::release));
            CHECK(active() == "test.mixed/tool");
            CHECK(core.launch("system.launcher", "main") == Error::ok);
        }
        if (count == 3) {
            CHECK(tap(8, 63) && active() == apps.front());
            CHECK(core.launch("system.launcher", "main") == Error::ok);
            CHECK(tap(8, 64) && active() == apps[1]);
            CHECK(core.launch("system.launcher", "main") == Error::ok);
        }
        // Even the last pixel of row four belongs to the list, not the Home gesture.
        CHECK(input(InputKind::touch_down, 220, 231));
        CHECK(input(InputKind::touch_move, 220, 175));
        CHECK(input(InputKind::touch_up, 220, 175));
        for (int i = 0; i < 40; ++i) {
            now += 24;
            core.tick();
            CHECK(core.lastLogicError() == Error::ok);
        }
        const int first = std::max(0, count - 4);
        CHECK(menuFrame(core, count, first, output / (name + "-swipe.ppm")) == 0);
        const int lastY = 7 + std::min(count, 4) * 56;
        // A slip outside the tap tolerance must stay cancelled even after returning.
        CHECK(input(InputKind::touch_down, 220, lastY));
        CHECK(input(InputKind::touch_move, 200, lastY));
        CHECK(input(InputKind::touch_up, 220, lastY));
        CHECK(active() == "system.launcher/main");
        CHECK(tap(271, lastY));
        CHECK(active() == apps.back());
        CHECK(core.launch("system.launcher", "main") == Error::ok);
        for (int i = 1; i < count; ++i)
            CHECK(input(InputKind::rotate, 0, 0, 1));
        CHECK(menuFrame(core, count, first, output / (name + "-rotate.ppm")) == 0);
        CHECK(input(InputKind::press));
        CHECK(input(InputKind::release));
        CHECK(active() == apps.back());
        CHECK(core.launch("system.launcher", "main") == Error::ok);
    }
    return 0;
}

// Check both reduced heaps: the compiler and GC can reach different high-water
// marks at different limits. Use the packaged source, including the UI prelude.
static int settingsBudget(Core &core, std::string_view language, bool formats, unsigned kib) {
    Installed installed;
    File file;
    Package package;
    CHECK(core.packages().locate("system.settings", installed, file, package) == Error::ok);
    const auto &component = installed.manifest.components.front();
    const auto section = [&](uint32_t id, Bytes &data) {
        Package::View view;
        if (package.view(id, view) != Error::ok)
            return false;
        data.resize(view.info().size);
        return view.read(0, data) == Error::ok;
    };
    Bytes source, ui;
    CHECK(section(component.logicSection, source) && section(component.section, ui));
    struct State {
        std::string_view language;
        std::string profile;
        std::string action;
    } state{language, "balanced", {}};
    AppHost host;
    host.enabled = true;
    host.context = &state;
    host.call = [](void *context, AppService service, std::string_view key, std::string_view value,
                    AppReply &out) {
        auto &state = *static_cast<State *>(context);
        if (service == AppService::locale) {
            if (key == "language_code")
                return out.assign(state.language);
            if (key == "on")
                return out.assign(state.language == "ru" ? "Вкл" : "On");
            if (key == "off")
                return out.assign(state.language == "ru" ? "Выкл" : "Off");
            if (key == "language")
                return out.assign(state.language == "ru" ? "Язык" : "Language");
            if (key == "locale_label")
                return out.assign(state.language == "ru" ? "Русский" : "English");
            if (key == "bluetooth")
                return out.assign("Bluetooth");
            return Error::source_unavailable;
        }
        if (service == AppService::settings) {
            if (key == "hour_format")
                return out.assign("12");
            if (key == "date_format")
                return out.assign("ymd");
            if (key == "week_start")
                return out.assign("monday");
            if (key == "power_profile")
                return out.assign(state.profile);
            if (key == "ble_available" || key == "utc_offset_minutes") {
                out.numeric = true;
                out.number = key == "ble_available" ? 1 : 180;
                return Error::ok;
            }
            if (key == "ble_enabled" || key == "reduce_motion" || key == "show_seconds" ||
                key == "brightness_supported")
                return out.assign("1");
            return Error::source_unavailable;
        }
        if (service == AppService::system_action && value.starts_with("power:")) {
            state.profile = value.substr(6);
            return Error::ok;
        }
        if (service == AppService::system_action) {
            state.action = value;
            return Error::ok;
        }
        return service == AppService::timer ? Error::ok : Error::not_supported;
    };
    FlintRender::Scene scene;
    CHECK(FlintRender::decode(ui.data(), ui.size(), scene));
    LuaApp app;
    const auto error = app.load({reinterpret_cast<const char *>(source.data()), source.size()},
        kib * 1024, component.budget.instructions, scene, host);
    if (error != Error::ok)
        std::cerr << "Settings " << language << " " << kib
                  << " KiB load: " << app.diagnostic().message.data() << " peak "
                  << app.diagnostic().peak << '\n';
    CHECK(error == Error::ok);
    const auto cold = app.peak();
    uint64_t now = 1000;
    const auto tap = [&](int16_t x, int16_t y, int16_t dx = 0) {
        InputEvent touch{};
        touch.x = x;
        touch.y = y;
        if (app.event("touch_down", 0, &touch) != Error::ok)
            return false;
        touch.x += dx;
        return app.event("touch_up", 0, &touch) == Error::ok && app.tick(++now) == Error::ok;
    };
    if (formats) {
        CHECK(tap(120, 75));
        const std::string_view keys[]{"hour_format", "date_format", "week_start", "manual_time"};
        for (int step = 0; step < 300; ++step) {
            const int row = step % 4;
            state.action.clear();
            CHECK(tap(120, 73 + 38 * row) && state.action == keys[row]);
        }
        // Exercise all sections in one VM, including navigation after a language change.
        for (int step = 0; step < 100; ++step) {
            CHECK(tap(60, 90, 100));
            state.language = step % 2 ? "ru" : "en";
            CHECK(app.event("preferences_changed", 0) == Error::ok);
            CHECK(tap(120, 30));
            CHECK(tap(120, 45) && state.action == "brightness");
            CHECK(tap(120, 99) && state.action == "screen_timeout");
            CHECK(tap(120, 148) && state.action == "seconds");
            CHECK(tap(120, 190) && state.action == "motion");
            CHECK(tap(60, 90, 100) && tap(120, 120));
            CHECK(tap(120, 120) && state.profile == "economy");
            CHECK(tap(60, 90, 100) && tap(120, 75));
            CHECK(tap(230, 31) && state.action == "offset_up");
        }
        std::cout << "Settings formats " << language << " " << kib << " KiB cold " << cold
                  << " peak " << app.peak() << '\n';
        return 0;
    }
    CHECK(tap(112, 120));
    // A live translation and selection change during a drag must repaint the
    // active row without rearming a contact that has left its original target.
    InputEvent finger{};
    finger.x = 14;
    finger.y = 120;
    CHECK(app.event("touch_down", 0, &finger) == Error::ok);
    finger.x = 13;
    CHECK(app.event("touch_move", 0, &finger) == Error::ok);
    state.language = language == "ru" ? "en" : "ru";
    state.profile = "night";
    CHECK(app.event("preferences_changed", 0) == Error::ok);
    finger.x = 14;
    CHECK(app.event("touch_up", 0, &finger) == Error::ok && app.tick(++now) == Error::ok);
    CHECK(state.profile == "night" && app.nextWake() == UINT64_MAX);
    const auto translated = app.values();
    CHECK(std::any_of(translated.begin(), translated.end(), [&](const auto &entry) {
        return std::string_view(entry.key) == "r5" &&
            std::string_view(entry.text.data(), entry.length) ==
            (state.language == "ru" ? "→ Ночной" : "→ Night");
    }));
    state.language = language;
    CHECK(app.event("preferences_changed", 0) == Error::ok);
    constexpr std::string_view profiles[]{
        "balanced", "performance", "economy", "watch_only", "night"};
    for (int step = 0; step < 500; ++step) {
        const int row = (step * 3 + 4) % 5;
        CHECK(tap(120, 30 + 45 * row) && state.profile == profiles[row]);
        const auto values = app.values();
        const auto key = "r" + std::to_string(row + 1);
        CHECK(std::any_of(values.begin(), values.end(), [&](const auto &entry) {
            return entry.key == key &&
                std::string_view(entry.text.data(), entry.length).starts_with("→ ");
        }));
    }
    std::cout << "Settings " << language << " " << kib << " KiB cold " << cold << " peak "
              << app.peak() << '\n';
    return 0;
}

int main(int argc, char **argv) {
    CHECK(argc == 4 || argc == 5);
    Platform platform;
    uint64_t now = 1000;
    platform.monotonic = [&] { return now; };
    const auto output = std::filesystem::path(argv[3]);
    const auto fixture = output.filename();
    const bool iconList = argc == 5 && fixture == "catalog";
    const bool spark = argc == 5 || fixture == "system-ui-previews";
    if (spark) {
        platform.microseconds = [&] { return now * 1000; };
        platform.background.maxServices = 2;
        platform.background.memoryBytes = 131072;
        platform.system_ui = true;
        platform.read_only_factory = true;
    }
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    Session session{true, true, 1};
    const auto request = [&](Method method, Writer &writer) {
        const auto frame = core.handle({method, 1, false, writer.data}, session);
        Reader reader{frame.payload};
        return Error(reader.n(2));
    };
    const auto fixtures = std::filesystem::path(argv[1]).parent_path();
    std::filesystem::create_directories(output);
    constexpr int stockRows = 6, visibleRows = 4, pitch = 56;
    constexpr int totalRows = stockRows + 4;
    constexpr int lastStock = stockRows - visibleRows;
    constexpr int lastPage = totalRows - visibleRows;
    if (iconList) {
        // Four actual user apps and ten watchfaces join the stock factory.
        for (const auto &file : std::filesystem::directory_iterator(argv[4])) {
            std::filesystem::copy_file(file.path(), core.packages().staging());
            std::string id;
            CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
        }
        int rows = 0, events = 0, calendars = 0;
        core.packages().visit([&](const Installed &pkg) {
            for (const auto &component : pkg.manifest.components) {
                if (!launcherApp(pkg, component))
                    continue;
                ++rows;
                if (pkg.factory && pkg.manifest.id == "system.calendar" && component.id == "main")
                    ++events;
                if (!pkg.factory && pkg.manifest.id == "flint.calendar")
                    ++calendars;
            }
            return true;
        });
        CHECK(rows == totalRows && events == 1 && calendars == 1);
    }
    if (fixture == "large")
        return checkMenu(core, now, fixtures, output.parent_path(), 120, 120);
    for (const auto locale : {"en", "ru"}) {
        if (fixture == "system-ui-previews")
            for (const unsigned kib : {30u, 31u})
                for (const bool formats : {false, true})
                    CHECK(settingsBudget(core, locale, formats, kib) == 0);
        Writer selection;
        selection.n(unsigned(Role::locale), 1);
        selection.text(std::string(locale) == "ru" ? "system.locale-ru/ru" : "system.locale/en");
        CHECK(request(Method::role_set, selection) == Error::ok);
        if (spark && !iconList && std::string_view(locale) == "en") {
            CHECK(core.launch("system.settings", "main") == Error::ok);
            core.tick();
            for (auto kind : {InputKind::touch_down, InputKind::touch_up}) {
                CHECK(core.postInput({kind, 0, core.runtime().generation(), 120, 75}) == Error::ok);
                core.tick();
            }
            FlintRender::Scene empty;
            CHECK(core.scene(empty) == Error::ok);
            CHECK(std::string_view(reinterpret_cast<const char *>(empty.data), empty.used)
                      .find("Last sync  —") != std::string_view::npos);
            CHECK(preview(core, empty, output / "en-formats-unset.ppm"));
        }
        if (iconList || fixture == "labels") {
            CHECK(core.launch("system.launcher", "main") == Error::ok);
            const auto input = [&](InputKind kind, int x, int y) {
                now += 24;
                CHECK(core.postInput({kind, 0, core.runtime().generation(), int16_t(x), int16_t(y),
                          0, now}) == Error::ok);
                core.tick();
                CHECK(core.lastLogicError() == Error::ok);
                return 0;
            };
            const auto path = [&](const char *name) {
                return output / (std::string(locale) + "-" + name + ".ppm");
            };
            if (fixture == "labels") {
                CHECK(menuFrame(core, 4, 0, path("launcher")) == 0);
                FlintRender::Scene list;
                CHECK(core.scene(list) == Error::ok);
                std::vector<Manifest> apps;
                for (const auto &pkg : core.packages().list())
                    for (const auto &component : pkg.manifest.components)
                        if (launcherApp(pkg, component))
                            apps.push_back(pkg.manifest);
                CHECK(apps.size() == 4);
                size_t row = 0;
                for (unsigned i = 0; i < list.count; ++i) {
                    const auto &op = list.ops[i];
                    if (op.kind != FlintRender::Text)
                        continue;
                    const auto &app = apps[row++];
                    const std::string_view text(
                        reinterpret_cast<const char *>(list.data + op.offset), op.length);
                    CHECK(
                        FlintRender::textWidth(op.font, list.data + op.offset, op.length) <= op.w);
                    if (app.id.starts_with("clock.")) {
                        CHECK(text.starts_with("clock.") && text.ends_with("…"));
                        const auto prefix =
                            text.substr(0, text.size() - std::string_view("…").size());
                        CHECK(app.id.starts_with(prefix));
                    } else
                        CHECK(text == (app.id == "blank" ? app.id : app.name));
                    // A shortened label must still open the full package/component target.
                    CHECK(input(InputKind::touch_down, 120, op.y) == 0);
                    CHECK(input(InputKind::touch_up, 120, op.y) == 0);
                    CHECK(core.runtime().manifest().id == app.id);
                    CHECK(core.runtime().component().id == app.components.front().id);
                    CHECK(core.launch("system.launcher", "main") == Error::ok);
                }
                continue;
            }
            const auto motion = [&](const char *reduced) {
                Writer setting;
                setting.text("reduce_motion");
                setting.text(reduced);
                return request(Method::settings_set, setting);
            };
            const auto shiftRow = [&](int dy) {
                // Touching the indicator must still allow dragging the list.
                CHECK(input(InputKind::touch_down, 270, 120) == 0);
                CHECK(input(InputKind::touch_move, 270, 120 + dy) == 0);
                CHECK(input(InputKind::touch_up, 270, 120 + dy) == 0);
                return 0;
            };
            // The chooser may occupy any of the six factory rows.
            CHECK(motion("1") == Error::ok);
            const std::string_view title =
                std::string_view(locale) == "ru" ? "Циферблаты" : "Watch faces";
            bool found = false;
            for (int first : {0, lastStock}) {
                if (first)
                    CHECK(shiftRow(-first * pitch) == 0);
                CHECK(menuFrame(
                          core, totalRows, first, path(first ? "sections-last" : "sections")) == 0);
                if (found)
                    continue;
                FlintRender::Scene list;
                CHECK(core.scene(list) == Error::ok);
                for (unsigned i = 0; i < list.count; ++i) {
                    const auto &op = list.ops[i];
                    if (op.kind != FlintRender::Text)
                        continue;
                    const std::string_view text(
                        reinterpret_cast<const char *>(list.data + op.offset), op.length);
                    if (text != title)
                        continue;
                    CHECK(!found &&
                        FlintRender::textWidth(op.font, list.data + op.offset, op.length) <= op.w);
                    found = true;
                    const int x = op.x + op.w / 2, y = op.y + op.h / 2;
                    CHECK(input(InputKind::touch_down, x, y) == 0);
                    CHECK(menuFrame(core, totalRows, first, path("pressed")) == 0);
                    CHECK(input(InputKind::touch_cancel, x, y) == 0);
                    CHECK(menuFrame(core, totalRows, first, path("cancelled")) == 0);
                }
            }
            CHECK(found);
            CHECK(motion("0") == Error::ok);
            // A flick from the last row advances through the four installed apps.
            CHECK(input(InputKind::touch_down, 94, 208) == 0);
            CHECK(input(InputKind::touch_move, 94, 68) == 0);
            CHECK(scrollFrame(core, lastStock * pitch + 140) == 0);
            CHECK(input(InputKind::touch_up, 94, 68) == 0);
            for (int i = 0; i < 48; ++i) {
                now += 24;
                core.tick();
                CHECK(core.lastLogicError() == Error::ok);
                CHECK(scrollFrame(core) == 0);
            }
            CHECK(menuFrame(core, totalRows, lastPage, path("apps")) == 0);
            CHECK(motion("1") == Error::ok);
            // With reduced motion, release stops exactly at the finger. Exercise every
            // pixel of the 336 px range and wait after release to catch residual inertia.
            for (int start = lastPage * pitch; start > 0; start -= 2 * pitch) {
                const int travel = std::min(start, 2 * pitch);
                CHECK(input(InputKind::touch_down, 132, 48) == 0);
                // Establish the vertical axis outside the 8 px tap tolerance first.
                CHECK(input(InputKind::touch_move, 132, 57) == 0);
                for (int dy = 1; dy <= travel; ++dy) {
                    CHECK(input(InputKind::touch_move, 132, 48 + dy) == 0);
                    CHECK(scrollFrame(core, start - dy) == 0);
                }
                CHECK(input(InputKind::touch_up, 132, 48 + travel) == 0);
                now += 240;
                core.tick();
                CHECK(menuFrame(core, totalRows, (start - travel) / pitch, {}) == 0);
            }
            CHECK(motion("0") == Error::ok);
            // Finish a right swipe on the indicator.
            CHECK(input(InputKind::touch_down, 210, 92) == 0);
            CHECK(input(InputKind::touch_move, 270, 95) == 0);
            CHECK(input(InputKind::touch_up, 270, 95) == 0);
            CHECK(core.runtime().manifest().id == "system.clock");
            CHECK(core.launch("system.launcher", "main") == Error::ok);
            // A host pointer can continue beyond the bezel after starting on the track.
            CHECK(input(InputKind::touch_down, 270, 92) == 0);
            CHECK(input(InputKind::touch_up, 326, 92) == 0);
            CHECK(core.runtime().manifest().id == "system.clock");
            CHECK(core.launch("system.launcher", "main") == Error::ok);
            CHECK(input(InputKind::touch_down, 140, 232) == 0);
            CHECK(input(InputKind::touch_move, 140, 146) == 0);
            CHECK(input(InputKind::touch_up, 140, 146) == 0);
            CHECK(core.runtime().manifest().id == "system.clock");
            continue;
        }
        for (const auto app : {"clock", "launcher", "settings", "boot", "services"}) {
            if (!spark && std::string_view(app) == "services")
                continue;
            if (fixture == "empty" && std::string_view(app) == "settings")
                continue;
            const auto result = core.launch(std::string("system.") + app, "main");
            if (result != Error::ok)
                std::cerr << app << " launch " << int(result) << ": "
                          << core.runtime().diagnostic().message.data() << '\n';
            CHECK(result == Error::ok);
            if (std::string_view(app) == "services" || std::string_view(app) == "boot") {
                now += 240;
                core.tick();
                CHECK(core.lastLogicError() == Error::ok);
            }
            const auto render = [&](std::string suffix) {
                FlintRender::Scene scene;
                if (core.scene(scene) != Error::ok || !scene.valid)
                    return false;
                if (fixture == "empty" && std::string_view(app) == "launcher") {
                    const std::string content(
                        reinterpret_cast<const char *>(scene.data), scene.used);
                    const auto hint =
                        std::string_view(locale) == "ru" ? "Пока пусто" : "No apps yet";
                    if (content.find(hint) == std::string::npos)
                        return false;
                }
                for (unsigned i = 0; i < scene.count; ++i) {
                    const auto &op = scene.ops[i];
                    if (op.kind != FlintRender::Text || !op.length)
                        continue;
                    auto bounds = FlintRender::bounds(scene, op);
                    // Shared Settings columns move between views. Check their actual
                    // aligned text extent and reject any ellipsis on stock labels.
                    if (std::string_view(app) == "settings" && (op.extra & FlintRender::TextBox)) {
                        const int width =
                            FlintRender::textWidth(op.font, scene.data + op.offset, op.length);
                        if (width > op.w)
                            return false;
                        if (op.extra & FlintRender::TextCentered)
                            bounds.x += (op.w - width) / 2;
                        bounds.w = width;
                        if (bounds.x < 20 || bounds.x + width > 260)
                            return false;
                    }
                    const bool scroller = std::string_view(app) == "launcher";
                    if (bounds.x < 8 || bounds.x + bounds.w > 272 ||
                        (!scroller && (bounds.y < 8 || bounds.y + bounds.h > 238))) {
                        std::cerr << locale << '/' << app << suffix << " outside safe content: "
                                  << std::string_view(
                                         reinterpret_cast<const char *>(scene.data + op.offset),
                                         op.length)
                                  << " at " << bounds.x << ',' << bounds.y << " size " << bounds.w
                                  << ',' << bounds.h << '\n';
                        return false;
                    }
                }
                if (std::string_view(app) == "settings") {
                    const std::string_view content(
                        reinterpret_cast<const char *>(scene.data), scene.used);
                    const bool russian = std::string_view(locale) == "ru";
                    const auto expected = suffix.empty() ? (russian ? "Экран" : "Display")
                        : suffix == "-timeout"           ? (russian ? "60 с" : "60 s")
                        : suffix.starts_with("-display") ? (russian ? "15 с" : "15 s")
                                                         : "UTC";
                    if ((suffix.starts_with("-west") &&
                            content.find("-12:00") == std::string_view::npos) ||
                        (suffix.starts_with("-east") &&
                            content.find("+14:00") == std::string_view::npos))
                        return false;
                    if (scene.width != 280 || scene.height != 240 ||
                        content.find(expected) == std::string_view::npos)
                        return false;
                }
                if (spark && std::string_view(app) == "launcher") {
                    const std::string content(
                        reinterpret_cast<const char *>(scene.data), scene.used);
                    const bool russian = std::string_view(locale) == "ru";
                    if (content.find(russian ? "Часы" : "Clock") != std::string::npos ||
                        content.find(russian ? "Настройки" : "Settings") == std::string::npos ||
                        content.find(russian ? "Службы" : "Services") == std::string::npos)
                        return false;
                }
                return preview(core, scene,
                    std::filesystem::path(argv[3]) /
                        (std::string(locale) + '-' + app + suffix + ".ppm"));
            };
            CHECK(render(""));
            if (std::string_view(app) == "settings") {
                const auto contact = [&](InputKind kind, int16_t x, int16_t y) {
                    now += 24;
                    if (core.postInput({kind, 0, core.runtime().generation(), x, y, 0, now}) !=
                        Error::ok)
                        return false;
                    core.tick();
                    now += 16;
                    core.tick();
                    return core.lastLogicError() == Error::ok;
                };
                const auto tap = [&](int16_t x, int16_t y) {
                    return contact(InputKind::touch_down, x, y) &&
                        contact(InputKind::touch_up, x, y);
                };
                const auto back = [&] {
                    return contact(InputKind::touch_down, 40, 120) &&
                        contact(InputKind::touch_up, 168, 120);
                };
                if (spark) {
                    // The same factory Settings page remains available in Watch only.
                    Writer power;
                    power.text("power_profile");
                    power.text("watch_only");
                    CHECK(request(Method::settings_set, power) == Error::ok);
                    core.tick();
                    Writer offset;
                    offset.text("utc_offset");
                    offset.text("180");
                    CHECK(request(Method::settings_set, offset) == Error::ok);
                    CHECK(tap(120, 30) && render("-display-limited") && back());
                    CHECK(tap(120, 75));
                    const bool ru = std::string_view(locale) == "ru";
                    const auto checkFormats = [&](const char *hour, const char *date, bool monday,
                                                  const char *name) {
                        FlintRender::Scene scene;
                        CHECK(core.scene(scene) == Error::ok && scene.valid);
                        const std::string_view content(
                            reinterpret_cast<const char *>(scene.data), scene.used);
                        const std::string_view sample(date);
                        const auto sync = sample == "31.12.2026" ? "04.11.2026"
                            : sample == "12/31/2026"             ? "11/04/2026"
                                                                 : "2026-11-04";
                        CHECK(content.find(std::string(ru ? "Синхр.  " : "Last sync  ") + sync) !=
                            content.npos);
                        CHECK(
                            content.find(std::string(hour) + (ru ? " ч" : " h")) != content.npos &&
                            content.find(date) != content.npos);
                        CHECK(content.find(ru ? (monday ? "понедельника" : "воскресенья")
                                              : (monday ? "Monday" : "Sunday")) != content.npos);
                        for (unsigned i = 0; i < scene.count; ++i) {
                            const auto &op = scene.ops[i];
                            if (op.kind == FlintRender::Text && (op.extra & FlintRender::TextBox))
                                CHECK(FlintRender::textWidth(
                                          op.font, scene.data + op.offset, op.length) <= op.w);
                        }
                        CHECK(preview(core, scene,
                            name ? output / (std::string(locale) + "-formats-" + name + ".ppm")
                                 : std::filesystem::path{}));
                        return 0;
                    };
                    CHECK(tap(135, 214) && tap(135, 92) && tap(135, 130));
                    CHECK(checkFormats("24", "31.12.2026", true, "default") == 0);
                    CHECK(contact(InputKind::touch_down, 100, 111));
                    CHECK(checkFormats("24", "31.12.2026", true, "pressed") == 0);
                    CHECK(contact(InputKind::touch_cancel, 100, 111));
                    CHECK(contact(InputKind::touch_down, 150, 89) &&
                        contact(InputKind::touch_up, 150, 95));
                    CHECK(checkFormats("24", "31.12.2026", true, nullptr) == 0);
                    CHECK(tap(100, 80) && tap(100, 111) && tap(100, 149));
                    CHECK(checkFormats("12", "12/31/2026", false, "us") == 0);
                    CHECK(back() && render("") && tap(120, 75));
                    CHECK(checkFormats("12", "12/31/2026", false, nullptr) == 0);
                    CHECK(tap(100, 111));
                    CHECK(checkFormats("12", "2026-12-31", false, "iso") == 0);
                    const auto generation = core.runtime().generation();
                    for (const auto value : {"dmy", "ymd"}) {
                        Writer selection;
                        selection.text("date_format");
                        selection.text(value);
                        CHECK(request(Method::settings_set, selection) == Error::ok);
                        CHECK(core.tick() && core.runtime().generation() == generation);
                        CHECK(core.runtime().nextWake() == UINT64_MAX);
                        CHECK(checkFormats("12",
                                  std::string_view(value) == "dmy" ? "31.12.2026" : "2026-12-31",
                                  false, nullptr) == 0);
                    }
                    CHECK(tap(100, 80) && tap(100, 111) && tap(100, 149));
                    CHECK(checkFormats("24", "31.12.2026", true, nullptr) == 0);
                    CHECK(back() && render(""));
                    CHECK(tap(112, 120));
                    const std::string_view names[] = {ru ? "Сбалансированный" : "Balanced",
                        ru ? "Производительный" : "Performance", ru ? "Экономичный" : "Economy",
                        ru ? "Только часы" : "Watch only", ru ? "Ночной" : "Night"};
                    // First exercise every touch target, then let Companion enter
                    // and leave Watch only without closing this sleeping page.
                    const auto page = core.runtime().generation();
                    for (auto [row, remote] : {std::pair{0, ""}, {4, ""}, {1, ""}, {3, ""}, {2, ""},
                             {0, ""}, {3, "watch_only"}, {4, "night"}, {0, "balanced"}}) {
                        if (*remote) {
                            Writer selection;
                            selection.text("power_profile");
                            selection.text(remote);
                            CHECK(request(Method::settings_set, selection) == Error::ok);
                            CHECK(core.tick());
                            CHECK(core.runtime().nextWake() == UINT64_MAX);
                        } else {
                            CHECK(tap(120, 30 + row * 45));
                        }
                        CHECK(core.runtime().generation() == page);
                        FlintRender::Scene scene;
                        CHECK(core.scene(scene) == Error::ok);
                        unsigned labels = 0;
                        for (unsigned i = 0; i < scene.count; ++i) {
                            const auto &op = scene.ops[i];
                            if (op.kind != FlintRender::Text || op.x != 28)
                                continue;
                            const std::string_view word(
                                reinterpret_cast<const char *>(scene.data + op.offset), op.length);
                            CHECK(labels < 5);
                            const auto expected =
                                (int(labels) == row ? "→ " : "") + std::string(names[labels]);
                            CHECK(word == expected);
                            ++labels;
                            CHECK(FlintRender::textWidth(
                                      op.font, scene.data + op.offset, op.length) <= 220);
                        }
                        CHECK(labels == 5);
                        CHECK(preview(core, scene,
                            output /
                                (std::string(locale) + "-power-" + std::to_string(row) + ".ppm")));
                        CHECK(core.runtime().logicPeak() + core.runtime().nativePeakEstimate() <=
                            48 * 1024);
                    }
                    CHECK(contact(InputKind::touch_down, 120, 200));
                    FlintRender::Scene held;
                    CHECK(core.scene(held) == Error::ok);
                    CHECK(preview(core, held, output / (std::string(locale) + "-power-down.ppm")));
                    CHECK(contact(InputKind::touch_cancel, 120, 200));
                    CHECK(contact(InputKind::touch_down, 140, 186) &&
                        contact(InputKind::touch_up, 140, 189));
                    CHECK(back() && render(""));
                    CHECK(tap(112, 120));
                    CHECK(core.scene(held) == Error::ok);
                    CHECK(
                        preview(core, held, output / (std::string(locale) + "-power-reopen.ppm")));
                    CHECK(back() && render(""));
                }
                CHECK(tap(120, 30) && render("-display"));
                // A Companion write updates the open scene without reopening Settings.
                Writer timeout;
                timeout.text("screen_timeout_s");
                timeout.text("60");
                CHECK(request(Method::settings_set, timeout) == Error::ok);
                CHECK(core.tick());
                CHECK(render("-timeout"));
                // Inspect each UTC limit in a newly opened app. A disabled control
                // must keep its ink, ignore the contact and stay at the same offset.
                for (int offset : {-720, 840, 180}) {
                    Writer zone;
                    zone.text("utc_offset");
                    zone.text(std::to_string(offset));
                    CHECK(request(Method::settings_set, zone) == Error::ok);
                    if (offset == 180)
                        break;
                    CHECK(core.launch("system.settings", "main") == Error::ok);
                    CHECK(tap(120, 75));
                    const std::string suffix = offset < 0 ? "-west" : "-east";
                    CHECK(render(suffix));
                    const int16_t x = offset < 0 ? 178 : 228;
                    for (auto kind : {InputKind::touch_down, InputKind::touch_up}) {
                        now += 24;
                        CHECK(core.postInput({kind, 0, core.runtime().generation(), x, 31, 0,
                                  now}) == Error::ok);
                        core.tick();
                        CHECK(core.lastLogicError() == Error::ok);
                        CHECK(render(suffix + (kind == InputKind::touch_down ? "-down" : "-up")));
                    }
                }
                Writer reset;
                reset.text("screen_timeout_s");
                reset.text("15");
                CHECK(request(Method::settings_set, reset) == Error::ok);
            }
            if (std::string(app) == "clock") {
                Writer epoch;
                epoch.n(1793740000, 8);
                CHECK(request(Method::time_set, epoch) == Error::ok);
                CHECK(render("-synced"));
                Writer enable, disable;
                enable.text("show_seconds");
                enable.text("1");
                CHECK(request(Method::settings_set, enable) == Error::ok);
                CHECK(render("-seconds"));
                disable.text("show_seconds");
                disable.text("0");
                CHECK(request(Method::settings_set, disable) == Error::ok);
            }
        }
    }
    if (argc == 5 && !iconList)
        CHECK(checkMenu(core, now, argv[4], output, 2, 5) == 0);
    else if (fixture == "single" || fixture == "empty") {
        const int count = fixture == "single" ? 1 : 0;
        CHECK(checkMenu(core, now, fixtures, output.parent_path(), count, count) == 0);
    }
    std::cout << "System UI: safe geometry, localized bindings and raster previews passed\n";
}
