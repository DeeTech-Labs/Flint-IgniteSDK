#include "spark_screen.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <string_view>
#include <vector>
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
// A peak may include garbage that Lua can reclaim. Exercise the real text compiler,
// first draw and input with 2 KiB less than the normal Spark VM allowance.
static int checkLauncherBudget(Core &core, const std::vector<std::string> &catalog) {
    Installed launcher;
    File file;
    Package package;
    CHECK(core.packages().locate("system.launcher", launcher, file, package) == Error::ok);
    const auto &component = core.runtime().component();
    const auto read = [&](uint32_t section, Bytes &bytes) {
        Package::View view;
        CHECK(package.view(section, view) == Error::ok);
        bytes.resize(view.info().size);
        CHECK(view.read(0, bytes) == Error::ok);
        return 0;
    };
    Bytes source, ui;
    CHECK(read(component.logicSection, source) == 0 && read(component.section, ui) == 0);
    struct Context {
        const std::vector<std::string> &catalog;
        std::string launched;
    } context{catalog, {}};
    AppHost host;
    host.enabled = true;
    host.context = &context;
    host.call = [](void *context, AppService service, std::string_view key, std::string_view value,
                    AppReply &out) {
        auto &ctx = *static_cast<Context *>(context);
        if (service == AppService::timer)
            return Error::ok;
        if (service == AppService::navigate && (key == "launch" || key == "about")) {
            ctx.launched = (key == "about" ? "about:" : "") + std::string(value);
            return Error::ok;
        }
        if (service != AppService::packages)
            return Error::not_supported;
        if (key == "count" || key == "revision") {
            out.numeric = true;
            out.number = key == "count" ? ctx.catalog.size() : 1;
            return Error::ok;
        }
        if (!key.starts_with("row"))
            return Error::invalid_argument;
        size_t index{};
        const auto end = key.data() + key.size();
        const auto parsed = std::from_chars(key.data() + 3, end, index);
        if (parsed.ec != std::errc{} || parsed.ptr != end || index >= ctx.catalog.size())
            return Error::invalid_argument;
        // 62 label bytes plus a separator and a maximum-length 129-byte target.
        return out.assign(std::string(62, 'i') + "\n" + ctx.catalog[index]);
    };
    for (const int rotate : {0, 90}) {
        FlintRender::Scene scene;
        CHECK(FlintRender::decode(ui.data(), ui.size(), scene));
        LuaApp app;
        const auto result = app.load({reinterpret_cast<const char *>(source.data()), source.size()},
            30 * 1024, component.budget.instructions, scene, host);
        if (result != Error::ok)
            std::cerr << "Launcher load: " << app.diagnostic().message.data() << '\n';
        CHECK(result == Error::ok);
        context.launched.clear();
        CHECK(app.event("rotate", rotate) == Error::ok);
        CHECK(app.event("press", 0) == Error::ok && app.event("release", 0) == Error::ok);
        CHECK(context.launched == catalog[rotate]);
        InputEvent finger{InputKind::touch_down, 0, 1, 100, 36, 0, 1000};
        const auto first = rotate ? rotate - 3 : 0;
        for (const auto ms : {599, 600, 2000}) {
            CHECK(app.event("touch_down", 0, &finger) == Error::ok);
            auto up = finger;
            up.kind = InputKind::touch_up;
            up.at += ms;
            CHECK(app.event("touch_up", 0, &up) == Error::ok);
            CHECK(context.launched == (ms >= 600 ? "about:" : "") + catalog[first]);
        }
        std::cout << "Launcher rotate=" << rotate << " Lua peak " << app.peak() << '\n';
    }
    return 0;
}

// Render the widgets directly. They have no launch role or authority to remove a package.
static int checkActionFrames(Core &core, const std::filesystem::path &output) {
    Installed launcher, theme;
    CHECK(core.packages().locate("system.launcher", launcher) == Error::ok);
    CHECK(core.packages().locate("system.theme", theme) == Error::ok);
    Values palette;
    CHECK(loadValues(theme, theme.manifest.components.front(), palette) == Error::ok);
    constexpr const char *colors[]{"muted", "pressed", "surface", "text", "background", "accent"};
    std::filesystem::create_directories(output);
    Platform platform;
    Runtime widget;
    for (const std::string id : {"removable", "remove-confirm", "remove-result"}) {
        CHECK(widget.launch(launcher, id, platform.memory, platform.capabilities) == Error::ok);
        CHECK(widget.component().type == Component::widget && !widget.scripted());
        CHECK(!launcherApp(launcher, widget.component()));
        for (const bool ru : {true, false}) {
            const auto tr = [ru](const char *a, const char *b) { return ru ? a : b; };
            for (const std::string suffix : {"", "-limit", "-success", "-error"}) {
                if (id != "remove-result" && (suffix == "-success" || suffix == "-error"))
                    continue;
                const bool limit = suffix == "-limit";
                const std::string name = limit ? std::string(96, ru ? 'i' : 'W') : "World Clock";
                Values fields{{"details.name", name},
                    {"details.id", limit ? std::string(64, 'w') : "flint.world-clock"},
                    {"details.origin", tr("Пользовательское", "User installed")},
                    {"details.component", limit ? "/" + std::string(64, 'm') : "/main"},
                    {"details.publisherLabel", tr("Издатель", "Publisher")},
                    {"details.publisher", limit ? std::string(64, 'w') : "deetech"},
                    {"details.version",
                        std::string(tr("Версия ", "Version ")) + (limit ? "4294967295" : "3")},
                    {"details.request", tr("Удалить пакет", "Remove package")},
                    {"details.question", tr("Удалить пакет?", "Remove package?")},
                    {"details.warning", tr("Все компоненты", "All components and")},
                    {"details.consequence",
                        tr("и данные будут удалены.", "their data will be lost.")},
                    {"details.remove", tr("Удалить", "Remove")},
                    {"details.cancel", tr("Отмена", "Cancel")},
                    {"details.result", tr("Пакет удалён", "Package removed")},
                    {"details.message", tr("Очистка продолжится", "Cleanup will resume")},
                    {"details.detail", tr("при перезапуске.", "on restart.")},
                    {"details.close", tr("Закрыть", "Close")}};
                if (id == "remove-confirm")
                    for (auto key : {"details.ask", "details.id1", "details.id2", "details.id34",
                             "details.loss"})
                        fields[key] = "";
                if (suffix == "-success") {
                    fields["details.message"] = tr("Данные удалены.", "Data deleted.");
                    fields["details.detail"].clear();
                } else if (suffix == "-error") {
                    fields["details.result"] = tr("Ошибка удаления", "Removal failed");
                    fields["details.message"] = tr("Ошибка записи.", "Storage error.");
                    fields["details.detail"] =
                        tr("Пакет остался на часах.", "Package still installed.");
                }
                FlintRender::Scene scene;
                CHECK(widget.render(fields, scene) == Error::ok);
                CHECK(scene.width == 280 && scene.height == 240 && scene.valid);
                for (unsigned i = 0; i < scene.count; ++i) {
                    auto &op = scene.ops[i];
                    CHECK(op.color >= 0xfff9 && op.color <= 0xfffe);
                    op.color =
                        uint16_t(std::stoul(palette.at(colors[op.color - 0xfff9]), nullptr, 16));
                    if (op.kind != FlintRender::Text)
                        continue;
                    const auto *bytes = scene.data + op.offset;
                    std::string_view value(reinterpret_cast<const char *>(bytes), op.length);
                    CHECK(value != "—");
                    CHECK(!value.empty() || id == "remove-confirm" ||
                        (suffix == "-success" && i == 5));
                    if (FlintRender::textWidth(op.font, bytes, op.length) > op.w) {
                        CHECK(limit && (op.extra & FlintRender::TextEllipsis));
                        CHECK(value == name || value == fields.at("details.id") ||
                            value == fields.at("details.component") ||
                            value == fields.at("details.publisher"));
                    }
                }
                std::vector<uint16_t> pixels(280 * 240);
                FlintRender::Canvas canvas(pixels.data(), 280, 240);
                FlintRender::render(scene, canvas);
                CHECK(clearSparkCorners(canvas, scene.ops[0].color));
                std::ofstream file(
                    output / (id + tr("-ru", "-en") + suffix + ".ppm"), std::ios::binary);
                file << "P6\n280 240\n255\n";
                for (auto pixel : pixels) {
                    file.put(char((pixel >> 11) * 255 / 31));
                    file.put(char(((pixel >> 5) & 63) * 255 / 63));
                    file.put(char((pixel & 31) * 255 / 31));
                }
                file.close();
                CHECK(file);
                std::cout << id << " ops " << unsigned(scene.count) << " bytes " << scene.used
                          << " native peak " << widget.nativePeakEstimate() << '\n';
            }
        }
    }
    return 0;
}

struct LauncherChecks {
    std::string store, factory, output;
    Platform::PairingPrompt prompt;
    uint64_t now = 1000;
    bool reject = false;
    unsigned writes = 0, applied = 0;
    Core core{store, factory, makePlatform()};
    FlintRender::Scene before, after;
    std::vector<std::string> catalog;
    std::vector<uint16_t> full = std::vector<uint16_t>(280 * 240);
    FlintRender::Canvas canvas{full.data(), 280, 240};

    Platform makePlatform();
    Error theme(const char *name);
    bool input(InputKind kind, int value, int16_t x = 0, int16_t y = 0);
    int hold(int16_t y);
    std::string text() const;
    int run(std::string_view scenario);
    int indicator(bool visible);
    int icons();
    int details();
};

Platform LauncherChecks::makePlatform() {
    Platform platform;
    platform.system_ui = true;
    platform.pairing_prompt = [this] { return prompt; };
    platform.monotonic = [this] { return now; };
    platform.brightness_apply = [this](unsigned percent) {
        ++writes;
        if (reject)
            return Error::io_error;
        applied = percent;
        return Error::ok;
    };
    return platform;
}

static int rows(const FlintRender::Scene &scene, unsigned first) {
    unsigned icons = 0, labels = 0;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::CatalogIcon) {
            CHECK(op.extra == first + icons + 1);
            CHECK(op.x == 24 && op.y == 12 + int(icons) * 56 && op.w == 48 && op.h == 48);
            ++icons;
        } else if (op.kind == FlintRender::Text && op.length) {
            CHECK(appText({reinterpret_cast<const char *>(scene.data + op.offset), op.length}));
            const auto bounds = FlintRender::bounds(scene, op);
            const int y = 8 + int(labels) * 56;
            CHECK(bounds.x == 84 && bounds.w == 164 && !(op.extra & FlintRender::TextCentered));
            CHECK(bounds.y >= y && bounds.y + bounds.h <= y + 56);
            ++labels;
        }
    }
    CHECK(icons == 4 && labels == 4);
    return 0;
}

Error LauncherChecks::theme(const char *name) {
    Session session{true, true, 1};
    Writer request;
    request.n(unsigned(Role::theme), 1);
    request.text(std::string("test.theme-") + name + "/main");
    const auto reply = core.handle({Method::role_set, 1, false, request.data}, session);
    Reader reader{reply.payload};
    return Error(reader.n(2));
}

bool LauncherChecks::input(InputKind kind, int value, int16_t x, int16_t y) {
    now += 33;
    const auto error = core.postInput({kind, value, core.runtime().generation(), x, y, 0, now});
    core.tick();
    return error == Error::ok && core.lastLogicError() == Error::ok;
}

int LauncherChecks::hold(int16_t y) {
    CHECK(input(InputKind::touch_down, 0, 100, y));
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    now += 567;
    CHECK(input(InputKind::touch_up, 0, 100, y));
    CHECK(core.scene(after) == Error::ok);
    return 0;
}

std::string LauncherChecks::text() const {
    return std::string(reinterpret_cast<const char *>(after.data), after.used);
}

int LauncherChecks::run(std::string_view scenario) {
    CHECK(core.begin() == Error::ok);
    CHECK(theme("dark") == Error::ok);
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    core.tick();
    CHECK(core.scene(before) == Error::ok);
    core.packages().visit([&](const Installed &entry) {
        for (const auto &component : entry.manifest.components)
            if (launcherApp(entry, component))
                catalog.push_back(entry.manifest.id + "/" + component.id);
        return true;
    });
    CHECK(rows(before, 0) == 0);
    if (scenario == "indicator-4" || scenario == "indicator-5")
        return indicator(scenario == "indicator-5");
    CHECK(catalog.size() >= 120);
    CHECK(scenario == "icons" || scenario == "details");
    return scenario == "details" ? details() : icons();
}

int LauncherChecks::indicator(bool visible) {
    CHECK(catalog.size() == (visible ? 5 : 4));
    bool track = false;
    for (unsigned i = 0; i < before.count; ++i) {
        const auto &op = before.ops[i];
        if (op.kind == FlintRender::Rounded && op.x == 269 && op.y == 43 && op.w == 3 &&
            op.h == 154)
            track = true;
    }
    CHECK(track == visible);
    struct Point {
        int16_t x, y;
    };
    const auto contact = [&](bool grouped, bool held, Point start,
                             std::initializer_list<Point> moves, int expected) {
        const auto generation = core.runtime().generation();
        const auto send = [&](InputKind kind, Point point) {
            if (core.postInput({kind, 0, generation, point.x, point.y, 0, now}) != Error::ok)
                return false;
            if (!grouped || kind == InputKind::touch_up)
                core.tick();
            return core.lastLogicError() == Error::ok;
        };
        now += 33;
        const auto down = now;
        CHECK(send(InputKind::touch_down, start));
        for (const auto point : moves) {
            now += 16;
            CHECK(send(InputKind::touch_move, point));
        }
        now = down + (held ? 700 : 100);
        CHECK(send(InputKind::touch_up, start));
        CHECK(core.scene(after) == Error::ok);
        if (expected < 0) {
            CHECK(core.runtime().generation() == generation && rows(after, 0) == 0);
        } else if (held) {
            CHECK(text().find("Publisher") != std::string::npos);
            CHECK(text().find(catalog[expected]) != std::string::npos);
            CHECK(input(InputKind::touch_down, 0, 30, 26) && input(InputKind::touch_up, 0, 30, 26));
        } else {
            CHECK(core.runtime().manifest().id + "/" + core.runtime().component().id ==
                catalog[expected]);
            CHECK(core.launch("system.launcher", "main") == Error::ok);
            core.tick();
        }
        CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);
        return 0;
    };
    int failures = 0;
    for (bool grouped : {false, true}) {
        for (bool held : {true, false}) {
            std::cout << catalog.size() << " rows, " << (grouped ? "batch" : "individual")
                      << (held ? " hold" : " tap") << '\n';
            CHECK(contact(grouped, held, {268, 63}, {{268, 64}, {268, 63}}, -1) == 0);
            CHECK(contact(grouped, held, {268, 42}, {{270, 43}, {268, 42}}, visible ? -1 : 0) == 0);
            CHECK(contact(grouped, held, {268, 197}, {{270, 196}, {268, 197}}, visible ? -1 : 3) ==
                0);
            // The bounding box touches the track, but no sample actually does (#94).
            failures +=
                contact(grouped, held, {268, 42}, {{270, 42}, {268, 42}, {268, 44}, {268, 42}}, 0);
            failures += contact(
                grouped, held, {268, 197}, {{270, 197}, {268, 197}, {268, 196}, {268, 197}}, 3);
        }
    }
    CHECK(input(InputKind::touch_down, 0, 270, 168));
    CHECK(input(InputKind::touch_move, 0, 270, 112));
    now += 100;
    CHECK(input(InputKind::touch_up, 0, 270, 112));
    for (int i = 0; i < 40; ++i) {
        now += 24;
        core.tick();
    }
    CHECK(core.lastLogicError() == Error::ok);
    CHECK(core.scene(after) == Error::ok && rows(after, visible ? 1 : 0) == 0);
    CHECK(failures == 0);
    return 0;
}

int LauncherChecks::icons() {
    CHECK(checkLauncherBudget(core, catalog) == 0);
    std::vector<uint16_t> partial(280 * 240);
    core.paint(before, canvas);
    // Repainting a clip over real prior pixels must match the complete scene.
    partial = full;
    FlintRender::Canvas clipped(partial.data(), 280, 240, true);
    for (auto &pixel : partial)
        pixel = FlintRender::swap(pixel);
    clipped.clip = {40, 28, 9, 17};
    core.paint(before, clipped);
    for (int y = 0; y < 240; ++y)
        for (int x = 0; x < 280; ++x)
            CHECK(clipped.get(x, y) == canvas.get(x, y));
#ifndef _WIN32
    // POSIX permits modifying metadata while a read handle is open. Windows
    // intentionally denies this through File's sharing policy.
    // Simulate an invalidated warm file during a one-pixel repaint. The next
    // scene must invalidate the whole screen, otherwise old icon pixels remain.
    const auto icon = *std::find_if(before.ops, before.ops + before.count,
        [](const auto &op) { return op.kind == FlintRender::CatalogIcon; });
    unsigned index = 0;
    std::string path;
    core.packages().visit([&](const Installed &installed) {
        for (const auto &component : installed.manifest.components) {
            if (launcherApp(installed, component) && ++index == icon.extra) {
                path = installed.path;
                return false;
            }
        }
        return true;
    });
    CHECK(!path.empty());
    const auto timestamp = std::filesystem::last_write_time(path);
    std::filesystem::last_write_time(path, timestamp + std::chrono::hours(1));
    clipped.clip = {icon.x, icon.y, 1, 1};
    core.paint(before, clipped);
    CHECK(core.tick());
    FlintRender::Scene repaired;
    CHECK(core.scene(repaired) == Error::ok);
    CHECK(repaired.resourceRevision != before.resourceRevision);
    CHECK(FlintRender::dirty(before, repaired).w == 280);
    std::filesystem::last_write_time(path, timestamp);
    core.paint(repaired, canvas);
    CHECK(canvas.get(icon.x + 47, icon.y + 47) == icon.color);
    before = repaired;
#endif
    for (const auto name : {"light", "themed", "dark"}) {
        CHECK(theme(name) == Error::ok);
        core.tick();
        FlintRender::Scene next;
        CHECK(core.scene(next) == Error::ok);
        // All semantic colors and operations are identical; only icon mode changes.
        std::array<uint8_t, FlintRender::MaxEncoded> a{}, b{};
        const auto size = FlintRender::encode(before, a.data(), a.size());
        CHECK(size && FlintRender::encode(next, b.data(), b.size()) == size);
        CHECK(std::equal(a.begin(), a.begin() + size, b.begin()));
        CHECK(next.resourceRevision != before.resourceRevision);
        CHECK(FlintRender::dirty(before, next).w == 280);
        core.paint(next, canvas);
        before = next;
    }
    CHECK(input(InputKind::rotate, 90));
    CHECK(core.scene(after) == Error::ok && FlintRender::dirty(before, after).h > 0);
    // Keep the focused item visible with the smallest possible scroll.
    CHECK(rows(after, 87) == 0);
    CHECK(input(InputKind::rotate, -3));
    CHECK(core.scene(after) == Error::ok && rows(after, 87) == 0);
    CHECK(input(InputKind::rotate, -1));
    CHECK(core.scene(after) == Error::ok && rows(after, 86) == 0);
    CHECK(input(InputKind::rotate, 4));
    CHECK(core.scene(after) == Error::ok && rows(after, 87) == 0);
    core.paint(after, canvas);
    std::ofstream image(output, std::ios::binary);
    image << "P6\n280 240\n255\n";
    for (auto c : full) {
        const char rgb[]{char((c >> 11) * 255 / 31), char(((c >> 5) & 63) * 255 / 63),
            char((c & 31) * 255 / 31)};
        image.write(rgb, 3);
    }
    // Directory order can put Watch faces at any index, including 90. Its chooser
    // overlays the launcher so Back can restore the exact scroll position.
    const auto chooser = std::find(catalog.begin(), catalog.end(), "system.watchfaces/main");
    CHECK(chooser != catalog.end());
    const auto chooserIndex = unsigned(chooser - catalog.begin());
    const auto activate = [&](unsigned index, unsigned first) {
        const auto generation = core.runtime().generation();
        CHECK(input(InputKind::press, 0) && input(InputKind::release, 0));
        const auto target = core.runtime().manifest().id + "/" + core.runtime().component().id;
        if (index != chooserIndex) {
            CHECK(target == catalog[index] && core.runtime().generation() != generation);
            return 0;
        }
        CHECK(target == "system.launcher/main" && core.runtime().generation() == generation);
        CHECK(core.scene(after) == Error::ok);
        const std::string_view text(reinterpret_cast<const char *>(after.data), after.used);
        CHECK(text.find("FlinT Spark") != std::string_view::npos);
        CHECK(text.find("Preview") != std::string_view::npos);
        CHECK(input(InputKind::touch_down, 0, 32, 28) && input(InputKind::touch_up, 0, 32, 28));
        CHECK(core.runtime().generation() == generation && core.scene(after) == Error::ok);
        CHECK(rows(after, first) == 0);
        return 0;
    };
    const auto expected = full;
    CHECK(activate(90, 87) == 0);
    const auto checkPage = [&] {
        CHECK(core.scene(after) == Error::ok && rows(after, 87) == 0);
        core.paint(after, canvas);
        CHECK(full == expected);
        return 0;
    };
    // Fresh foreground and live preview must both restore row 87 and focus on item 90.
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(checkPage() == 0);
    // Restored focus is not a held button.
    CHECK(input(InputKind::release, 0) && checkPage() == 0);
    CHECK(activate(90, 87) == 0);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    core.tick();
    CHECK(core.scene(after) == Error::ok && !core.prewarmLauncherPreview());
    CHECK(input(InputKind::touch_down, 0, 279, 120));
    CHECK(input(InputKind::touch_move, 0, 0, 120));
    CHECK(core.scene(after) == Error::ok);
    CHECK(input(InputKind::touch_up, 0, 0, 120));
    // The combined scene also contains clock operations shifted off screen.
    CHECK(core.runtime().manifest().id == "system.clock" && core.scene(after) == Error::ok);
    core.paint(after, canvas);
    CHECK(full == expected);
    now += 1100;
    core.tick();
    CHECK(core.runtime().manifest().id == "system.launcher" && checkPage() == 0);
    CHECK(input(InputKind::rotate, -1) && activate(89, 87) == 0);

    // A new Core over the same storage must start at the beginning.
    Core restarted(store, factory, core.platform());
    CHECK(restarted.begin() == Error::ok);
    CHECK(restarted.launch("system.launcher", "main") == Error::ok);
    CHECK(restarted.scene(after) == Error::ok && rows(after, 0) == 0);

    // Rebuilding the catalog during a tap must discard the old target and position.
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(core.scene(after) == Error::ok && rows(after, 87) == 0);
    CHECK(input(InputKind::touch_down, 0, 100, 36));
    now += 900;
    CHECK(core.packages().begin() == Error::ok);
    CHECK(input(InputKind::touch_up, 0, 100, 36));
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);

    CHECK(input(InputKind::rotate, 90));
    CHECK(hold(36) == 0);
    CHECK(text().find("Publisher") != std::string::npos);
    const auto showsTarget = [&](std::string_view target) {
        const auto slash = target.find('/');
        const auto id = target.substr(0, slash);
        for (unsigned i = 0; i < after.count; ++i) {
            const auto &op = after.ops[i];
            if (op.kind != FlintRender::Text || op.y != 86)
                continue;
            const auto *data = after.data + op.offset;
            const std::string_view shown(reinterpret_cast<const char *>(data), op.length);
            if (FlintRender::textWidth(op.font, data, op.length) > op.w)
                return false;
            if (shown != id) {
                // The 120 long fixture IDs differ in the first eight characters.
                const auto marker = shown.find("…");
                if (marker == std::string_view::npos || marker < 8 ||
                    !id.starts_with(shown.substr(0, marker)) ||
                    !id.ends_with(shown.substr(marker + std::string_view("…").size())))
                    return false;
            }
            return text().find(std::string(shown) + std::string(target.substr(slash))) !=
                std::string::npos;
        }
        return false;
    };
    CHECK(showsTarget(catalog[87]));
    CHECK(input(InputKind::touch_down, 0, 26, 105) && input(InputKind::touch_up, 0, 180, 105));
    CHECK(core.scene(after) == Error::ok && rows(after, 87) == 0);
    CHECK(hold(36) == 0);
    CHECK(core.packages().begin() == Error::ok);
    core.tick();
    CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);

    // Future and backwards timestamps cannot arm a hold or leave a live press.
    for (const auto invalid : {now - 1, now + 5000}) {
        CHECK(input(InputKind::touch_down, 0, 100, 36));
        CHECK(core.postInput({InputKind::touch_up, 0, core.runtime().generation(), 100, 36, 0,
                  invalid}) == Error::invalid_argument);
        core.tick();
        CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);
    }
    for (const auto cancel : {InputKind::touch_cancel, InputKind::focus_lost}) {
        CHECK(input(InputKind::touch_down, 0, 100, 36));
        now += 700;
        CHECK(input(cancel, 0));
        CHECK(input(InputKind::focus_gained, 0));
        CHECK(input(InputKind::touch_up, 0, 100, 36));
        CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);
    }
    // A queued release must not open a card after focus is lost, even if regained.
    const auto queue = [&](InputKind kind, int16_t y = 36) {
        return core.postInput({kind, 0, core.runtime().generation(), 100, y, 0, now}) == Error::ok;
    };
    for (const bool regain : {false, true}) {
        CHECK(input(InputKind::touch_down, 0, 100, 36));
        now += 600;
        CHECK(queue(InputKind::touch_up));
        CHECK(queue(InputKind::focus_lost));
        if (regain)
            CHECK(queue(InputKind::focus_gained));
        core.tick();
        CHECK(core.lastLogicError() == Error::ok);
        CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);
        if (!regain)
            CHECK(input(InputKind::focus_gained, 0));
        CHECK(hold(36) == 0 && text().find("Publisher") != std::string::npos);
        CHECK(input(InputKind::touch_down, 0, 30, 26) && input(InputKind::touch_up, 0, 30, 26));
    }
    CHECK(queue(InputKind::touch_down));
    now += 600;
    CHECK(queue(InputKind::touch_up));
    CHECK(queue(InputKind::focus_lost) && queue(InputKind::focus_gained));
    CHECK(queue(InputKind::touch_down, 92));
    now += 600;
    CHECK(queue(InputKind::touch_up, 92));
    core.tick();
    CHECK(core.scene(after) == Error::ok && showsTarget(catalog[1]));
    CHECK(input(InputKind::touch_down, 0, 30, 26) && input(InputKind::touch_up, 0, 30, 26));
    // Moving across a row boundary and back by just one pixel cancels a hold.
    for (bool grouped : {false, true}) {
        CHECK(input(InputKind::touch_down, 0, 100, 63));
        for (int16_t y : {64, 63}) {
            CHECK(core.postInput({InputKind::touch_move, 0, core.runtime().generation(), 100, y, 0,
                      now}) == Error::ok);
            if (!grouped)
                core.tick();
        }
        now += 700;
        CHECK(input(InputKind::touch_up, 0, 100, 63));
        CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);
    }
    // Exercise both activation paths on every filesystem.
    const unsigned other = chooserIndex == 90 ? 91 : chooserIndex;
    CHECK(input(InputKind::rotate, int(other)));
    CHECK(activate(other, other > 3 ? other - 3 : 0) == 0);
    std::cout << "120-app launcher: bounded cells, UTF-8 names, focus, return, preview and partial "
                 "repaint passed\n";
    return 0;
}

int LauncherChecks::details() {
    CHECK(checkActionFrames(
              core, std::filesystem::path(output).parent_path() / "actions-previews") == 0);
    // A temporary user package contains two list rows and a separate clock role.
    const auto installMixed = [&] {
        std::filesystem::copy_file(std::filesystem::path(store).parent_path() / "mixed.ignit",
            core.packages().staging(), std::filesystem::copy_options::overwrite_existing);
        std::string id;
        CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
        CHECK(core.launch("system.launcher", "main") == Error::ok);
        core.tick();
        int slot = 0;
        core.packages().visit([&](const Installed &app) {
            for (const auto &item : app.manifest.components) {
                if (app.manifest.id == id && item.id == "lists")
                    return false;
                if (launcherApp(app, item))
                    ++slot;
            }
            return true;
        });
        CHECK(input(InputKind::rotate, slot));
        return 0;
    };
    CHECK(installMixed() == 0);
    const auto lastRow = [&] {
        CHECK(core.scene(after) == Error::ok);
        for (unsigned i = 0; i < after.count; ++i) {
            const auto &op = after.ops[i];
            if (op.kind == FlintRender::Rounded && op.w == 246)
                return op.y + 24;
        }
        return -1;
    };
    const int16_t y = lastRow();
    CHECK(y > 8);
    const auto capture = [&](const char *suffix) {
        core.paint(after, canvas);
        core.notifyFramePresented(after);
        std::ofstream file(output + suffix, std::ios::binary);
        file << "P6\n280 240\n255\n";
        for (int i = 0; i < 280 * 240; ++i) {
            const auto c = full[i];
            const int dx = std::max(0, 43 - std::min(i % 280, 279 - i % 280));
            const int dy = std::max(0, 43 - std::min(i / 280, 239 - i / 280));
            if (dx * dx + dy * dy > 1600)
                CHECK(c == full.front());
            const char rgb[]{char((c >> 11) * 255 / 31), char(((c >> 5) & 63) * 255 / 63),
                char((c & 31) * 255 / 31)};
            file.write(rgb, 3);
        }
        return 0;
    };
    CHECK(hold(y) == 0);
    CHECK(
        text().find("NotebookUser installedsample.notes/listsPublisherstudioVersion 2147483649") !=
        std::string::npos);
    CHECK(capture("-en.ppm") == 0);
    Writer ru;
    ru.n(unsigned(Role::locale), 1);
    ru.text("system.locale-ru/ru");
    Session session{true, true, 1};
    const auto reply = core.handle({Method::role_set, 1, false, ru.data}, session);
    CHECK(Reader{reply.payload}.n(2) == 0);
    core.tick();
    CHECK(core.scene(after) == Error::ok && text().find("Пользовательское") != std::string::npos);
    CHECK(capture("-ru.ppm") == 0);
    CHECK(input(InputKind::touch_down, 0, 57, 40));
    CHECK(input(InputKind::touch_move, 0, 58, 40));
    CHECK(input(InputKind::touch_up, 0, 57, 40));
    CHECK(core.scene(after) == Error::ok && text().find("sample.notes/lists") != std::string::npos);
    CHECK(input(InputKind::touch_down, 0, 30, 26) && input(InputKind::touch_up, 0, 30, 26));
    CHECK(hold(y) == 0);
    CHECK(input(InputKind::touch_down, 0, 120, 235));
    prompt.code = 123456;
    CHECK(input(InputKind::touch_up, 0, 120, 100));
    CHECK(core.runtime().manifest().id == "system.launcher");
    core.tick();
    CHECK(core.scene(after) == Error::ok && text().find("123456") != std::string::npos);
    prompt.code = -1;
    core.tick();
    CHECK(hold(y) == 0);
    const auto tap = [&](int16_t atY) {
        return input(InputKind::touch_down, 0, 120, atY) &&
            input(InputKind::touch_up, 0, 120, atY);
    };
    const auto ref = std::filesystem::path(store) / "sample.notes.ref";
    CHECK(core.frameAcknowledgementPending());
    core.notifyFrameFailed();
    CHECK(!core.frameAcknowledgementPending() && core.nextWake() == now);
    core.tick();
    CHECK(input(InputKind::touch_down, 0, 100, y));
    core.notifyFrameFailed();
    core.tick(); // Deliver the cancellation to the launcher once.
    for (int i = 0; i < 3; ++i) {
        core.notifyFrameFailed();
        CHECK(!core.frameAcknowledgementPending() && core.nextWake() > now);
    }
    CHECK(hold(y) == 0 && core.frameAcknowledgementPending());
    CHECK(capture("-request.ppm") == 0 && !core.frameAcknowledgementPending());
    const auto requestScene = after;
    CHECK(tap(202));
    CHECK(core.scene(after) == Error::ok && text().find("Удалить пакет?") != std::string::npos);
    core.paint(after, canvas);
    CHECK(tap(150) && std::filesystem::exists(ref)); // Painting alone cannot authorize removal.
    core.notifyFramePresented(requestScene);
    CHECK(core.frameAcknowledgementPending());
    CHECK(tap(150) && std::filesystem::exists(ref));
    const auto oldConfirmation = after;
    CHECK(capture("-confirm-first.ppm") == 0);
    CHECK(!core.frameAcknowledgementPending());
    CHECK(tap(202)); // Repeating the original tap cancels.
    CHECK(core.scene(after) == Error::ok && text().find("Издатель") != std::string::npos);
    CHECK(capture("-cancel.ppm") == 0);
    CHECK(tap(202) && core.scene(after) == Error::ok);
    core.notifyFramePresented(oldConfirmation);
    CHECK(tap(150) && std::filesystem::exists(ref));
    CHECK(capture("-confirm.ppm") == 0);
    CHECK(input(InputKind::touch_down, 0, 120, 175));
    CHECK(input(InputKind::touch_move, 0, 120, 176));
    CHECK(input(InputKind::touch_up, 0, 120, 175));
    CHECK(std::filesystem::exists(ref));
    // A brightness change is harmless until the driver actually rejects it.
    const auto level = [&](const char *value) {
        Writer setting;
        setting.text("brightness_manual");
        setting.text(value);
        const auto saved = core.handle({Method::settings_set, 1, false, setting.data}, session);
        return Error(Reader{saved.payload}.n(2));
    };
    CHECK(level("80") == Error::ok);
    core.tick();
    CHECK(applied == 80 && core.scene(after) == Error::ok &&
        text().find("Удалить пакет?") != std::string::npos);
    now += 1000;
    CHECK(input(InputKind::touch_down, 0, 120, 150));
    CHECK(level("60") == Error::ok);
    const auto attempts = writes;
    reject = true;
    CHECK(input(InputKind::touch_up, 0, 120, 150));
    CHECK(writes == attempts + 1 && applied == 80);
    CHECK(std::filesystem::exists(ref));
    CHECK(!core.frameAcknowledgementPending() && core.scene(after) == Error::ok);
    CHECK(text().find("Удалить пакет?") == std::string::npos);
    CHECK(core.nextWake() == now + 1000);
    now += 999;
    CHECK(!core.tick() && writes == attempts + 1);
    ++now;
    CHECK(!core.tick() && writes == attempts + 2 && core.nextWake() == now + 1000);
    reject = false;
    now += 1000;
    core.tick();
    CHECK(applied == 60 && writes == attempts + 3 && std::filesystem::exists(ref));
    CHECK(hold(y) == 0 && core.frameAcknowledgementPending());
    core.notifyFramePresented(after);
    CHECK(tap(202) && core.scene(after) == Error::ok && core.frameAcknowledgementPending());
    core.notifyFramePresented(after);
    CHECK(tap(150) && !std::filesystem::exists(ref));
    CHECK(core.scene(after) == Error::ok && text().find("Пакет удалён") != std::string::npos);
    CHECK(capture("-removed.ppm") == 0);
    CHECK(tap(200));
    core.tick();
    CHECK(core.scene(after) == Error::ok && rows(after, 0) == 0);
    CHECK(core.launch("system.launcher", "details") == Error::permission_denied);
    for (const auto id : {"system.calendar", "test.clock", "test.spaces"}) {
        const auto target = std::string(id) + "/main";
        const auto position = std::find(catalog.begin(), catalog.end(), target);
        CHECK(position != catalog.end());
        CHECK(input(InputKind::rotate, -int(catalog.size())));
        CHECK(input(InputKind::rotate, int(position - catalog.begin())));
        const auto row = lastRow();
        CHECK(row > 8 && hold(row) == 0);
        const auto title = std::string_view(id) == "system.calendar" ? "События" : id;
        CHECK(text().find(std::string(title) + "Системное" + target) != std::string::npos);
        CHECK(input(InputKind::touch_down, 0, 30, 26) && input(InputKind::touch_up, 0, 30, 26));
    }
    CHECK(hold(36) == 0);
    CHECK(text().find("Системное") != std::string::npos);
    CHECK(input(InputKind::touch_down, 0, 120, 233) && input(InputKind::touch_up, 0, 120, 145));
    CHECK(core.runtime().component().role == Role::clock);
    return 0;
}

int main(int argc, char **argv) {
    CHECK(argc == 5);
    const std::string_view scenario = argv[4];
    LauncherChecks checks{argv[1], argv[2], argv[3]};
    return checks.run(scenario);
}
