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
    int cards = 0, icons = 0, labels = 0, scrollbars = 0;
    const int columns = count <= 2 ? 1 : 2;
    const auto wide = [&](int i) { return columns == 1 || (count % 2 && first + i == count - 1); };
    bool countShown = false, headerShown = false, backShown = false;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::Rounded && op.w == 3)
            ++scrollbars;
        if (op.kind == FlintRender::Rounded && op.h == 38)
            backShown = op.x == 14 && op.y == 10 && op.w == 38;
        if (op.kind == FlintRender::Text && op.y < 56 && op.length) {
            const auto bounds = FlintRender::bounds(scene, op);
            CHECK(bounds.y >= 0 && bounds.y + bounds.h <= 56);
            const std::string_view text(
                reinterpret_cast<const char *>(scene.data + op.offset), op.length);
            if (text == std::to_string(count))
                countShown = bounds.x >= 210 && bounds.x + bounds.w <= 260;
            else
                headerShown = bounds.x >= 56 && bounds.x + bounds.w <= 210;
        }
        if (op.kind == FlintRender::Rounded && op.h == 80) {
            CHECK(op.x == 12 + 132 * (cards % columns) && op.y == 56 + 86 * (cards / columns));
            CHECK(op.w == (wide(cards) ? 256 : 124));
            ++cards;
        }
        if (op.kind == FlintRender::CatalogIcon) {
            CHECK(op.extra == first + icons + 1);
            CHECK(op.x == (wide(icons) ? 116 : 50 + 132 * (icons % columns)));
            CHECK(op.y == 61 + 86 * (icons / columns) && op.w == 48 && op.h == 48);
            ++icons;
        }
        if (count && op.kind == FlintRender::Text && op.y >= 56) {
            const auto bounds = FlintRender::bounds(scene, op);
            const int x = 12 + 132 * (labels % columns), y = 56 + 86 * (labels / columns);
            const int width = wide(labels) ? 256 : 124;
            CHECK(op.length && bounds.x >= x && bounds.x + bounds.w <= x + width);
            CHECK(std::abs(bounds.x * 2 + bounds.w - (x * 2 + width)) <= 2);
            CHECK(bounds.y >= y + 53 && bounds.y + bounds.h <= y + 80);
            ++labels;
        }
    }
    CHECK(backShown && headerShown && countShown);
    CHECK(cards == std::min(count - first, 4) && icons == cards && labels == cards);
    CHECK(scrollbars == (count > 4 ? 2 : 0));
    CHECK(preview(core, scene, path));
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
        if (count == 1) {
            CHECK(input(InputKind::touch_down, 220, 185));
            CHECK(input(InputKind::touch_up, 220, 185));
            CHECK(core.runtime().manifest().id == "system.launcher");
        } else if (count == 2) {
            // The first down can precede Core's initial catalog notification.
            CHECK(input(InputKind::touch_down, 220, 92));
            CHECK(input(InputKind::touch_up, 220, 92));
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
        if (count == 0) {
            CHECK(input(InputKind::touch_down, 100, 92));
            CHECK(input(InputKind::touch_up, 100, 92));
            CHECK(core.runtime().manifest().id == "system.launcher");
            continue;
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
            // The right half of the first row now opens the second tile.
            CHECK(input(InputKind::touch_down, 220, 92));
            CHECK(input(InputKind::touch_up, 220, 92));
            CHECK(active() == apps[1]);
            CHECK(core.launch("system.launcher", "main") == Error::ok);
        }
        CHECK(input(InputKind::touch_down, 220, 185));
        CHECK(input(InputKind::touch_move, 220, 97));
        CHECK(input(InputKind::touch_up, 220, 97));
        for (int i = 0; i < 40; ++i) {
            now += 24;
            core.tick();
            CHECK(core.lastLogicError() == Error::ok);
        }
        const int first = count == 5 ? 2 : 0;
        CHECK(menuFrame(core, count, first, output / (name + "-swipe.ppm")) == 0);
        const int lastY = count == 1 ? 97 : 185;
        // A slip outside the tap tolerance must stay cancelled even after returning.
        CHECK(input(InputKind::touch_down, 220, lastY));
        CHECK(input(InputKind::touch_move, 200, lastY));
        CHECK(input(InputKind::touch_up, 220, lastY));
        CHECK(core.runtime().manifest().id == "system.launcher");
        // The last card covers both columns for small menus and odd counts.
        CHECK(input(InputKind::touch_down, 220, lastY));
        CHECK(input(InputKind::touch_up, 220, lastY));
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

int main(int argc, char **argv) {
    CHECK(argc == 4 || argc == 5);
    Platform platform;
    uint64_t now = 1000;
    platform.monotonic = [&] { return now; };
    const auto output = std::filesystem::path(argv[3]);
    const auto fixture = output.filename();
    const bool iconGrid = argc == 5 && fixture == "catalog";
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
    if (iconGrid) {
        // Four actual user apps and eight watchfaces join the stock factory.
        for (const auto &file : std::filesystem::directory_iterator(argv[4])) {
            std::filesystem::copy_file(file.path(), core.packages().staging());
            std::string id;
            CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
        }
    }
    if (fixture == "large")
        return checkMenu(core, now, fixtures, output.parent_path(), 120, 120);
    for (const auto locale : {"en", "ru"}) {
        Writer selection;
        selection.n(unsigned(Role::locale), 1);
        selection.text(std::string(locale) == "ru" ? "system.locale-ru/ru" : "system.locale/en");
        CHECK(request(Method::role_set, selection) == Error::ok);
        if (iconGrid) {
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
            CHECK(menuFrame(core, 8, 0, path("sections")) == 0);
            FlintRender::Scene grid;
            CHECK(core.scene(grid) == Error::ok);
            const std::string_view title =
                std::string_view(locale) == "ru" ? "Циферблаты" : "Watch faces";
            bool found = false;
            for (unsigned i = 0; i < grid.count; ++i) {
                const auto &op = grid.ops[i];
                if (op.kind != FlintRender::Text || op.y < 56)
                    continue;
                const std::string_view text(
                    reinterpret_cast<const char *>(grid.data + op.offset), op.length);
                if (text != title)
                    continue;
                CHECK(!found &&
                    FlintRender::textWidth(op.font, grid.data + op.offset, op.length) <= op.w);
                found = true;
                CHECK(input(InputKind::touch_down, op.x + op.w / 2, op.y - 20) == 0);
                CHECK(menuFrame(core, 8, 0, path("pressed")) == 0);
                CHECK(input(InputKind::touch_cancel, op.x + op.w / 2, op.y - 20) == 0);
            }
            CHECK(found);
            CHECK(input(InputKind::touch_down, 94, 192) == 0);
            CHECK(input(InputKind::touch_move, 94, 104) == 0);
            CHECK(input(InputKind::touch_up, 94, 104) == 0);
            for (int i = 0; i < 48; ++i) {
                now += 24;
                core.tick();
                CHECK(core.lastLogicError() == Error::ok);
            }
            CHECK(menuFrame(core, 8, 4, path("apps")) == 0);
            continue;
        }
        for (const auto app : {"clock", "launcher", "settings", "boot", "services"}) {
            if (!spark && std::string_view(app) == "services")
                continue;
            if (fixture == "empty" && std::string_view(app) == "settings")
                continue;
            CHECK(core.launch(std::string("system.") + app, "main") == Error::ok);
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
                    const auto bounds = FlintRender::bounds(scene, op);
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
                    const auto expected =
                        suffix.empty() ? (russian ? "15 с" : "15 s") : (russian ? "60 с" : "60 s");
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
                    const std::string suffix = offset < 0 ? "-west" : "-east";
                    CHECK(render(suffix));
                    const int16_t x = offset < 0 ? 178 : 228;
                    for (auto kind : {InputKind::touch_down, InputKind::touch_up}) {
                        now += 24;
                        CHECK(core.postInput({kind, 0, core.runtime().generation(), x, 107, 0,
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
    if (argc == 5 && !iconGrid)
        CHECK(checkMenu(core, now, argv[4], output, 2, 5) == 0);
    else if (fixture == "single" || fixture == "empty") {
        const int count = fixture == "single" ? 1 : 0;
        CHECK(checkMenu(core, now, fixtures, output.parent_path(), count, count) == 0);
    }
    std::cout << "System UI: safe geometry, localized bindings and raster previews passed\n";
}
