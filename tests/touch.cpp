#include "spark_screen.h"
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
static bool image(Core &core, const std::filesystem::path &path, bool sliding = false) {
    FlintRender::Scene scene;
    const auto err = core.scene(scene);
    if (err != Error::ok) {
        std::cerr << "scene error " << int(err) << '\n';
        return false;
    }
    std::vector<uint16_t> pixels(280 * 240);
    FlintRender::Canvas canvas(pixels.data(), 280, 240);
    core.paint(scene, canvas);
    // The horizontal transition intentionally moves whole screens past the panel edges.
    if (!sliding && !clearSparkCorners(canvas, scene.ops[0].color))
        return false;
    std::ofstream file(path, std::ios::binary);
    file << "P6\n280 240\n255\n";
    for (auto c : pixels) {
        const char rgb[]{char(((c >> 11) & 31) * 255 / 31), char(((c >> 5) & 63) * 255 / 63),
            char((c & 31) * 255 / 31)};
        file.write(rgb, 3);
    }
    return bool(file);
}
static std::string text(Core &core) {
    FlintRender::Scene scene;
    if (core.scene(scene) != Error::ok)
        return {};
    return {reinterpret_cast<const char *>(scene.data), scene.used};
}
static int position(Core &core, int width, int height) {
    FlintRender::Scene scene;
    if (core.scene(scene) != Error::ok)
        return -9999;
    for (unsigned i = 0; i < scene.count; ++i)
        if (scene.ops[i].kind == FlintRender::Rounded && scene.ops[i].w == width &&
            scene.ops[i].h == height)
            return width == 6 ? scene.ops[i].x : scene.ops[i].y;
    return -9999;
}
static int motionProfiles(const std::filesystem::path &root, const std::string &factory) {
    uint64_t now = 1000;
    Platform platform;
    platform.monotonic = [&] { return now; };
    Core core((root / "motion").string(), factory, platform);
    CHECK(core.begin() == Error::ok);
    Session session{true, true, 1};
    const auto set = [&](std::string_view key, std::string_view value) {
        Writer w;
        w.text(key);
        w.text(value);
        const auto reply = core.handle({Method::settings_set, 1, false, w.data}, session);
        return Reader{reply.payload}.n(2) == 0;
    };
    const auto touch = [&](InputKind kind, int16_t x, int16_t y) {
        now += 16;
        const auto error = core.postInput({kind, 0, core.runtime().generation(), x, y, 0, now});
        core.tick();
        return error == Error::ok && core.lastLogicError() == Error::ok;
    };
    struct Motion {
        const char *profile;
        bool reduce;
        unsigned boot, edge, list;
    };
    for (const auto &mode : {Motion{"balanced", false, 33, 18, 24},
             Motion{"performance", false, 20, 16, 16}, Motion{"economy", false, 0, 0, 0},
             Motion{"watch_only", false, 0, 0, 0}, Motion{"night", false, 0, 0, 0},
             Motion{"performance", true, 0, 0, 0}, Motion{"performance", false, 20, 16, 16}}) {
        CHECK(set("power_profile", mode.profile) && set("reduce_motion", mode.reduce ? "1" : "0"));
        if (std::string_view(mode.profile) == "watch_only") {
            CHECK(core.reducedMotion());
            CHECK(core.launch("system.boot", "main") == Error::permission_denied);
            CHECK(touch(InputKind::touch_down, 268, 120));
            CHECK(touch(InputKind::touch_move, 80, 120));
            CHECK(touch(InputKind::touch_up, 80, 120));
            CHECK(core.runtime().manifest().id == "system.clock");
            CHECK(core.runtime().nextWake() == UINT64_MAX);
            continue;
        }
        CHECK(core.launch("system.boot", "main") == Error::ok);
        CHECK(core.runtime().nextWake() == (mode.boot ? now + mode.boot : UINT64_MAX));
        const auto mark = position(core, 6, 45);
        CHECK(mode.boot ? mark > 0 && mark < 126 : mark == 126);
        for (unsigned frame = 0; frame < 12 && core.runtime().nextWake() != UINT64_MAX; ++frame) {
            now += mode.boot;
            core.tick();
            CHECK(core.lastLogicError() == Error::ok);
        }
        CHECK(core.runtime().nextWake() == UINT64_MAX && position(core, 6, 45) == 126);
        CHECK(core.launch("system.clock", "main") == Error::ok);
        CHECK(touch(InputKind::touch_down, 268, 120));
        CHECK(touch(InputKind::touch_move, 80, 120));
        CHECK(touch(InputKind::touch_up, 80, 120));
        if (mode.edge) {
            CHECK(core.nextWake() == now + mode.edge);
            for (int i = 0; i < 60 && core.runtime().manifest().id == "system.clock"; ++i) {
                now = core.nextWake();
                CHECK(core.tick());
            }
        }
        CHECK(core.runtime().manifest().id == "system.launcher");
        CHECK(touch(InputKind::touch_down, 70, 200));
        CHECK(touch(InputKind::touch_move, 70, 130));
        CHECK(touch(InputKind::touch_up, 70, 130));
        CHECK(core.runtime().nextWake() == (mode.list ? now + mode.list : UINT64_MAX));
        if (mode.list) {
            now += mode.list;
            core.tick();
            CHECK(core.runtime().nextWake() == now + mode.list);
            CHECK(touch(InputKind::touch_cancel, 70, 130));
        }
        CHECK(core.runtime().nextWake() == UINT64_MAX);
    }
    return 0;
}
static int preview(const std::filesystem::path &source, Platform platform) {
    // Keep both localized rows visible regardless of directory enumeration order.
    namespace fs = std::filesystem;
    const auto factory = source.parent_path() / "preview-factory";
    fs::create_directory(factory);
    for (const auto file : {"clock.ignit", "launcher.ignit", "theme.ignit", "locale.ignit",
             "locale-ru.ignit", "settings.ignit", "services.ignit"})
        fs::copy_file(source / file, factory / file);
    uint64_t now = 1000;
    platform.power_on = false;
    platform.monotonic = [&] { return now; };
    platform.microseconds = [&] { return now * 1000; };
    for (bool readOnly : {false, true}) {
        auto host = platform;
        host.read_only_factory = readOnly;
        host.system_ui = !readOnly;
        const auto store = source.parent_path() / (readOnly ? "headless" : "mutable");
        Core disabled(store.string(), factory.string(), host);
        CHECK(disabled.begin() == Error::ok);
        disabled.tick();
        CHECK(!text(disabled).empty() && !disabled.prewarmLauncherPreview());
    }
    auto available = platform.memory;
    unsigned memoryChecks{};
    platform.available_memory = [&] {
        ++memoryChecks;
        return available;
    };
    Core core((source.parent_path() / "preview-store").string(), factory.string(), platform);
    CHECK(core.begin() == Error::ok);
    Session session{true, true, 6};
    Writer epoch;
    epoch.n(1700000039, 8); // 01:13:59 at the default UTC+3 offset.
    CHECK(Reader{core.handle({Method::time_set, 1, false, epoch.data}, session).payload}.n(2) == 0);
    core.tick();
    CHECK(!core.prewarmLauncherPreview());
    CHECK(text(core).find("01:13") != std::string::npos);
    --available.internal_bytes;
    CHECK(!core.prewarmLauncherPreview());
    ++available.internal_bytes;
    const auto generation = core.runtime().generation();
    const auto wake = core.nextWake();
    const auto pending = [] { return true; };
    memoryChecks = 0;
    CHECK(core.prewarmLauncherPreview(pending));
    const auto interrupted = memoryChecks;
    memoryChecks = 0;
    CHECK(core.prewarmLauncherPreview());
    CHECK(memoryChecks > interrupted); // Only the retry enters Runtime::launchValidated.
    CHECK(!core.prewarmLauncherPreview());
    CHECK(core.runtime().generation() == generation && core.nextWake() == wake);

    const auto drag = [&] {
        return core.postInput({InputKind::touch_down, 0, generation, 240, 120}) == Error::ok &&
            core.postInput({InputKind::touch_move, 0, generation, 40, 120}) == Error::ok;
    };
    const auto cancel = [&] {
        const auto result = core.postInput({InputKind::touch_cancel, 0, generation, 40, 120});
        now += 1000;
        core.tick();
        return result == Error::ok && !text(core).empty();
    };
    memoryChecks = 0;
    CHECK(drag());
    CHECK(text(core).find("Settings") != std::string::npos);
    now += 1000;
    core.tick();
    const auto minute = text(core);
    CHECK(minute.find("01:14") != std::string::npos);
    CHECK(minute.find("Services") != std::string::npos);
    CHECK(!memoryChecks && core.runtime().generation() == generation);

    Writer locale;
    locale.n(unsigned(Role::locale), 1);
    locale.text("system.locale-ru/ru");
    const auto blocked = source.parent_path() / "preview-store/settings.bin.tmp";
    fs::create_directory(blocked);
    const auto failed = core.handle({Method::role_set, 1, false, locale.data}, session);
    fs::remove(blocked);
    CHECK(Error(u16(failed.payload.data())) == Error::io_error);
    CHECK(text(core).find("Settings") != std::string::npos);
    const auto changed = core.handle({Method::role_set, 1, false, locale.data}, session);
    CHECK(Reader{changed.payload}.n(2) == 0);
    const auto russian = [&] {
        const auto scene = text(core);
        return scene.find("Приложения") == std::string::npos &&
            scene.find("Настройки") != std::string::npos &&
            scene.find("Службы") != std::string::npos;
    };
    CHECK(russian());
    CHECK(cancel() && core.prewarmLauncherPreview());
    memoryChecks = 0;
    CHECK(drag() && russian() && !memoryChecks);
    CHECK(core.packages().begin() == Error::ok);
    CHECK(russian() && memoryChecks); // The old snapshot cannot survive a catalog rebuild.
    CHECK(cancel() && core.prewarmLauncherPreview(pending));
    CHECK(core.prewarmLauncherPreview(pending));
    CHECK(!core.prewarmLauncherPreview()); // Only one retry per revision.

    // Keep every factory ID in the bounded index so a live preview cannot hide a stale snapshot.
    const auto indexed = source.parent_path() / "indexed-factory";
    fs::copy(factory, indexed, fs::copy_options::recursive);
    for (const auto file : {"calendar.ignit", "timer.ignit", "alarms.ignit"})
        fs::copy_file(source / file, indexed / file);
    Core warm((source.parent_path() / "indexed-store").string(), indexed.string(), platform);
    CHECK(warm.begin() == Error::ok);
    warm.tick();
    CHECK(!text(warm).empty() && warm.prewarmLauncherPreview());
    CHECK(warm.launch("system.launcher", "main") == Error::ok);
    CHECK(warm.postInput({InputKind::rotate, 4, warm.runtime().generation()}) == Error::ok);
    warm.tick();
    const auto page = [&] {
        FlintRender::Scene scene;
        CHECK(warm.scene(scene) == Error::ok);
        unsigned count = 0;
        for (unsigned i = 0; i < scene.count; ++i)
            if (scene.ops[i].kind == FlintRender::CatalogIcon) {
                CHECK(scene.ops[i].extra == count + 2);
                ++count;
            }
        CHECK(count == 4);
        return 0;
    };
    CHECK(page() == 0);
    CHECK(warm.launch("system.clock", "main") == Error::ok);
    warm.tick();
    CHECK(!text(warm).empty() && warm.prewarmLauncherPreview());
    memoryChecks = 0;
    const auto owner = warm.runtime().generation();
    CHECK(warm.postInput({InputKind::touch_down, 0, owner, 240, 120}) == Error::ok);
    CHECK(warm.postInput({InputKind::touch_move, 0, owner, 40, 120}) == Error::ok);
    CHECK(page() == 0 && !memoryChecks);
    CHECK(warm.postInput({InputKind::touch_up, 0, owner, 40, 120}) == Error::ok);
    now += 1100;
    warm.tick();
    CHECK(warm.runtime().manifest().id == "system.launcher" && page() == 0);
    return 0;
}
int main(int argc, char **argv) {
    CHECK(argc == 4);
    uint64_t now = 1000;
    bool radio = true;
    Platform::PairingPrompt pairing;
    Platform p;
    p.monotonic = [&] { return now; };
    p.pairing_prompt = [&] { return pairing; };
    p.microseconds = [&] { return now * 1000; };
    p.background.maxServices = 1;
    p.background.memoryBytes = 48 * 1024;
    p.power_on = true;
    p.read_only_factory = true;
    p.system_ui = true;
    p.capabilities |= CapBlePolicy;
    p.ble_check = [](bool) { return Error::ok; };
    p.ble_apply = [&](bool enabled) { radio = enabled; };
    CHECK(motionProfiles(std::filesystem::path(argv[1]).parent_path(), argv[2]) == 0);
    CHECK(preview(argv[2], p) == 0);
    Core core(argv[1], argv[2], p);
    CHECK(core.begin() == Error::ok);
    const std::filesystem::path output(argv[3]);
    std::filesystem::create_directories(output);
    CHECK(core.runtime().manifest().id == "system.boot");
    CHECK(image(core, output / "boot-00.ppm"));
    CHECK(!core.prewarmLauncherPreview());
    const auto initialMark = position(core, 6, 45);
    for (int i = 1; i <= 7; ++i) {
        now += 33;
        core.tick();
        CHECK(image(core, output / ("boot-0" + std::to_string(i) + ".ppm")));
    }
    CHECK(position(core, 6, 45) != initialMark);
    now = 1700;
    core.tick();
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(image(core, output / "clock.ppm"));
    const auto touch = [&](InputKind kind, int x, int y, uint8_t pointer = 0) {
        now += 16;
        const auto error = core.postInput(
            {kind, 0, core.runtime().generation(), int16_t(x), int16_t(y), pointer, now});
        core.tick();
        if (error != Error::ok || core.lastLogicError() != Error::ok)
            std::cerr << "input " << int(kind) << " error " << int(error) << " logic "
                      << int(core.lastLogicError()) << '\n';
        return error == Error::ok && core.lastLogicError() == Error::ok;
    };
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            now += 33;
            core.tick();
        }
    };
    const auto firstIconX = [&]() -> int {
        FlintRender::Scene scene;
        if (core.scene(scene) == Error::ok)
            for (unsigned i = 0; i < scene.count; ++i)
                if (scene.ops[i].kind == FlintRender::CatalogIcon)
                    return scene.ops[i].x;
        return -1;
    };
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    const auto aligned = firstIconX();
    CHECK(aligned == 24);
    const auto inApps = [&] { return core.runtime().manifest().id == "system.launcher"; };
    const auto listOffset = [&]() -> int {
        FlintRender::Scene scene;
        if (core.scene(scene) == Error::ok)
            for (unsigned i = 0; i < scene.count; ++i) {
                const auto &op = scene.ops[i];
                if (op.kind == FlintRender::CatalogIcon)
                    return 12 + 56 * (int(op.extra) - 1) - op.y;
            }
        return -9999;
    };
    const auto swipeRight = [&](int dx, int dy) {
        return touch(InputKind::touch_down, 90, 100) &&
            touch(InputKind::touch_move, 90 + dx, 100 + dy) && inApps() &&
            touch(InputKind::touch_up, 90 + dx, 100 + dy);
    };
    CHECK(listOffset() == 0);
    // The last row owns y=231. Only the bottom eight pixels start Home in Apps.
    CHECK(touch(InputKind::touch_down, 140, 231));
    CHECK(touch(InputKind::touch_move, 135, 168));
    CHECK(listOffset() > 0);
    CHECK(touch(InputKind::touch_up, 135, 168));
    frames(30);
    CHECK(inApps() && listOffset() > 0 && listOffset() % 56 == 0);
    const auto savedOffset = listOffset();
    // A rejected Settings assignment must restore the real launcher at its saved row.
    const auto stage = std::filesystem::path(argv[1]) / "settings.bin.tmp";
    CHECK(std::filesystem::create_directory(stage));
    Writer assignment;
    assignment.n(unsigned(Role::settings), 1);
    assignment.text("system.settings/main");
    Session owner{true, true, 1};
    const auto failed = core.handle({Method::role_set, 1, false, assignment.data}, owner);
    CHECK(Reader{failed.payload}.n(2) == unsigned(Error::io_error));
    CHECK(std::filesystem::remove(stage));
    CHECK(inApps() && listOffset() == savedOffset);
    core.tick();
    CHECK(inApps() && listOffset() == savedOffset);
    CHECK(touch(InputKind::touch_down, 140, 232));
    CHECK(touch(InputKind::touch_move, 135, 184));
    CHECK(inApps());
    CHECK(touch(InputKind::touch_up, 135, 184));
    CHECK(core.runtime().manifest().id == "system.clock");
    const auto nearLauncher = [&](int offset) {
        const int origin = std::max(1, offset);
        return touch(InputKind::touch_down, 280 - origin, 120) &&
            touch(InputKind::touch_move, 0, 120) && firstIconX() == aligned + origin &&
            touch(InputKind::touch_up, 0, 120) && firstIconX() == aligned + offset;
    };
    std::vector<std::string> rows;
    core.packages().visit([&](const Installed &installed) {
        for (const auto &component : installed.manifest.components)
            if (launcherApp(installed, component))
                rows.push_back(installed.manifest.id);
        return true;
    });
    // A tap during the last frame of a warm transition must open the displayed row.
    const auto first = size_t(savedOffset / 56);
    CHECK(first + 4 <= rows.size());
    const int slot = rows[first] == "system.watchfaces" ? 1 : 0;
    core.tick();
    CHECK(!text(core).empty() && core.prewarmLauncherPreview());
    CHECK(nearLauncher(0) && listOffset() == savedOffset);
    CHECK(touch(InputKind::touch_down, 120, 36 + 56 * slot));
    CHECK(touch(InputKind::touch_up, 120, 36 + 56 * slot));
    frames(20);
    CHECK(core.runtime().manifest().id == rows[first + slot]);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(nearLauncher(0) && listOffset() == savedOffset);
    frames(20);
    CHECK(inApps() && listOffset() == savedOffset);
    // Button navigation after touch starts at the restored top row.
    CHECK(core.postInput({InputKind::rotate, slot, core.runtime().generation()}) == Error::ok);
    core.tick();
    CHECK(core.postInput({InputKind::press, 0, core.runtime().generation()}) == Error::ok);
    CHECK(core.postInput({InputKind::release, 0, core.runtime().generation()}) == Error::ok);
    core.tick();
    CHECK(core.runtime().manifest().id == rows[first + slot]);
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(listOffset() == savedOffset);
    CHECK(core.postInput({InputKind::rotate, -100, core.runtime().generation()}) == Error::ok);
    core.tick();
    CHECK(listOffset() == 0 && swipeRight(56, 0) && !inApps());
    // At offset 8 the screen coordinate x=275 maps to x=267 in the first row.
    // Directory order varies. The picker opens over Apps and keeps the launcher alive.
    const auto checkRowAndDismissPicker = [&](size_t index) {
        if (rows[index] != "system.watchfaces")
            return core.runtime().manifest().id == rows[index];
        const auto chooser = text(core);
        return inApps() && chooser.find("FlinT Spark") != std::string::npos &&
            chooser.find("Preview") != std::string::npos && touch(InputKind::touch_down, 30, 28) &&
            touch(InputKind::touch_up, 30, 28) && inApps() && listOffset() == 0;
    };
    core.tick();
    CHECK(!text(core).empty() && core.prewarmLauncherPreview());
    for (int offset : {0, 8}) {
        const int x = offset ? 275 : 70;
        const auto generation = core.runtime().generation();
        CHECK(nearLauncher(offset));
        CHECK(touch(InputKind::touch_down, x, 36, 2));
        // Clock-only settings must not invalidate a tap on an unchanged launcher.
        Session owner{true, true, 6};
        Writer seconds;
        seconds.text("show_seconds");
        seconds.text(offset ? "0" : "1");
        const auto saved = core.handle({Method::settings_set, 1, false, seconds.data}, owner);
        CHECK(Reader{saved.payload}.n(2) == 0);
        CHECK(touch(InputKind::touch_up, x, 36, 1)); // Wrong pointer.
        CHECK(core.runtime().generation() == generation);
        CHECK(touch(InputKind::touch_up, x, 36, 2));
        frames(20);
        CHECK(checkRowAndDismissPicker(0));
        CHECK(core.postInput({InputKind::touch_up, 0, generation, int16_t(x), 36, 2, now}) ==
            Error::stale_handle);
        CHECK(core.launch("system.clock", "main") == Error::ok);
    }

    // An external launch can replace Apps while the picker is open. Its very next
    // down must start a swipe on the new face, before any tick or frame.
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(core.launch("system.watchfaces", "main") == Error::ok);
    CHECK(text(core).find("Preview") != std::string::npos);
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(nearLauncher(0));
    // A small move can cross a row boundary even inside the tap tolerance.
    CHECK(touch(InputKind::touch_down, 139, 63));
    CHECK(touch(InputKind::touch_move, 144, 63)); // Larger movement inside the row.
    CHECK(touch(InputKind::touch_move, 139, 64));
    CHECK(touch(InputKind::touch_move, 139, 63));
    CHECK(touch(InputKind::touch_up, 139, 63));
    frames(4);
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(core.launch("system.clock", "main") == Error::ok);

    // A preview forwards only the down and up, with bounds in launcher coordinates.
    // The same bounding box can come from a path around the track or through it.
    CHECK(rows.size() > 4);
    int trackFailures = 0;
    for (const int origin : {0, 4}) {
        for (const int y : {42, 197}) {
            const int inside = y == 42 ? 43 : 196;
            const int row = (y - 8) / 56;
            for (const bool entered : {false, true}) {
                CHECK(nearLauncher(origin));
                CHECK(touch(InputKind::touch_down, origin + 268, y));
                if (entered) {
                    CHECK(touch(InputKind::touch_move, origin + 270, inside));
                } else {
                    CHECK(touch(InputKind::touch_move, origin + 270, y));
                    CHECK(touch(InputKind::touch_move, origin + 268, inside));
                }
                CHECK(touch(InputKind::touch_move, origin + 268, y));
                CHECK(touch(InputKind::touch_up, origin + 268, y));
                frames(20);
                if (entered) {
                    if (!inApps() || firstIconX() != aligned || listOffset() != 0) {
                        std::cerr << "Preview track visit activated row " << row
                                  << " at origin " << origin << '\n';
                        ++trackFailures;
                    }
                } else {
                    CHECK(checkRowAndDismissPicker(row));
                }
                CHECK(core.launch("system.clock", "main") == Error::ok);
            }
        }
    }
    CHECK(trackFailures == 0);

    // A batch may contain more than one complete contact before a tick.
    CHECK(nearLauncher(0));
    for (int16_t y : {36, 92})
        for (auto kind : {InputKind::touch_down, InputKind::touch_up})
            CHECK(
                core.postInput({kind, 0, core.runtime().generation(), 70, y, 0, now}) == Error::ok);
    frames(4);
    CHECK(checkRowAndDismissPicker(0));
    CHECK(core.launch("system.clock", "main") == Error::ok);

    // Moving away, even temporarily, invalidates the tap. A rebuilt catalog or
    // a panel still more than eight pixels away must not replay input either.
    enum class Reject { moved, refreshed, early };
    for (auto reason : {Reject::moved, Reject::refreshed, Reject::early}) {
        CHECK(nearLauncher(reason == Reject::early ? 9 : 0));
        CHECK(touch(InputKind::touch_down, 70, 36));
        if (reason == Reject::moved) {
            CHECK(touch(InputKind::touch_move, 70, 45));
            CHECK(touch(InputKind::touch_move, 70, 36));
        } else if (reason == Reject::refreshed) {
            CHECK(core.packages().begin() == Error::ok);
        }
        CHECK(touch(InputKind::touch_up, 70, 36));
        frames(20);
        CHECK(core.runtime().manifest().id == "system.launcher");
        CHECK(core.launch("system.clock", "main") == Error::ok);
    }
    for (auto interrupt : {InputKind::touch_cancel, InputKind::focus_lost}) {
        const auto generation = core.runtime().generation();
        CHECK(nearLauncher(0));
        CHECK(touch(InputKind::touch_down, 70, 36));
        CHECK(touch(interrupt, 70, 36));
        CHECK(touch(InputKind::touch_up, 70, 36));
        frames(20);
        CHECK(core.runtime().generation() == generation && firstIconX() == -1);
    }

    // A slight rightward wobble stays a tap despite its instantaneous speed.
    CHECK(nearLauncher(0));
    CHECK(touch(InputKind::touch_down, 70, 36));
    CHECK(touch(InputKind::touch_move, 75, 36));
    CHECK(touch(InputKind::touch_up, 75, 36));
    frames(20);
    CHECK(checkRowAndDismissPicker(0));
    CHECK(core.launch("system.clock", "main") == Error::ok);
    // A selected provider that differs from the preview must never receive its
    // tap. A replay of the first row tap would open Display in Settings.
    {
        Session roleSession{true, true, 6};
        const auto selectLauncher = [&](std::string_view target) {
            Writer request;
            request.n(unsigned(Role::launcher), 1);
            request.text(target);
            auto result = core.handle({Method::role_set, 1, false, request.data}, roleSession);
            return Reader{result.payload}.n(2) == 0;
        };
        CHECK(selectLauncher("system.settings/main"));
        CHECK(core.launch("system.clock", "main") == Error::ok);
        const auto previous = core.runtime().generation();
        CHECK(nearLauncher(0));
        CHECK(touch(InputKind::touch_down, 24, 24));
        CHECK(touch(InputKind::touch_up, 24, 24));
        CHECK(!core.continuesLauncherTouch(previous, now));
        frames(20);
        CHECK(core.runtime().manifest().id == "system.settings");
        CHECK(selectLauncher("system.launcher/main"));
        CHECK(core.launch("system.clock", "main") == Error::ok);
    }

    // Input handles survive suspend on this host, but a preview contact must not.
    CHECK(nearLauncher(0));
    CHECK(touch(InputKind::touch_down, 70, 90));
    CHECK(core.runtime().suspend() == Error::ok);
    CHECK(core.runtime().resume() == Error::ok);
    CHECK(touch(InputKind::touch_up, 70, 90));
    frames(4);
    CHECK(core.runtime().manifest().id == "system.clock" && firstIconX() == -1);

    // A deliberate reversal can still grab the fully aligned preview.
    const auto beforeReversal = core.runtime().generation();
    CHECK(nearLauncher(0));
    CHECK(touch(InputKind::touch_down, 70, 90));
    CHECK(touch(InputKind::touch_move, 250, 90));
    CHECK(touch(InputKind::touch_up, 250, 90));
    frames(20);
    CHECK(core.runtime().generation() == beforeReversal && firstIconX() == -1);

    // No new contact: activate immediately on the next tick and keep old
    // releases separate from the launcher's first real tap.
    const auto sourceGeneration = core.runtime().generation();
    CHECK(nearLauncher(0));
    CHECK(core.runtime().generation() == sourceGeneration && core.nextWake() <= now);
    CHECK(core.tick());
    CHECK(core.runtime().manifest().id == "system.launcher" && firstIconX() == aligned);
    CHECK(core.continuesLauncherTouch(sourceGeneration, now));
    CHECK(!core.continuesLauncherTouch(sourceGeneration, now - 1));
    CHECK(!core.continuesLauncherTouch(sourceGeneration - 1, now));
    core.tick();
    CHECK(!core.continuesLauncherTouch(sourceGeneration, now));
    CHECK(core.postInput({InputKind::touch_up, 0, sourceGeneration, 24, 24, 0, now}) ==
        Error::stale_handle);
    CHECK(touch(InputKind::touch_down, 24, 24));
    CHECK(touch(InputKind::touch_up, 24, 24));
    CHECK(checkRowAndDismissPicker(0));
    CHECK(core.launch("system.clock", "main") == Error::ok);
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 190, 120));
    CHECK(image(core, output / "edge-01.ppm", true));
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(touch(InputKind::touch_down, 50, 90, 1)); // A second pointer cannot take over.
    CHECK(touch(InputKind::touch_move, 90, 120));
    CHECK(image(core, output / "edge-02.ppm", true));
    CHECK(touch(InputKind::touch_up, 90, 120));
    for (int i = 0; i < 12; ++i) {
        frames(1);
        CHECK(image(core, output / ("edge-settle-0" + std::to_string(i) + ".ppm"), true));
    }
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(image(core, output / "apps.ppm"));
    // Neither the margins nor the visible scroll indicator open an app.
    CHECK(rows.size() > 4);
    for (const auto &[x, y] :
        {std::pair{7, 36}, {272, 36}, {140, 7}, {140, 232}, {140, 239}, {271, 63}}) {
        CHECK(touch(InputKind::touch_down, x, y));
        CHECK(touch(InputKind::touch_up, x, y));
        CHECK(inApps() && listOffset() == 0);
    }
    for (const auto &[x, y] : {std::pair{8, 8}, {268, 63}, {8, 64}, {271, 231}}) {
        CHECK(touch(InputKind::touch_down, x, y));
        CHECK(inApps());
        CHECK(touch(InputKind::touch_up, x, y));
        CHECK(checkRowAndDismissPicker((y - 8) / 56));
        CHECK(core.launch("system.launcher", "main") == Error::ok);
        core.tick();
    }
    // Movement beyond tap slop cannot disappear when consecutive moves are coalesced.
    for (int dx : {9, 8}) {
        const auto post = [&](InputKind kind, int x) {
            now += 16;
            return core.postInput({kind, 0, core.runtime().generation(), int16_t(x), 36, 0, now});
        };
        CHECK(post(InputKind::touch_down, 100) == Error::ok);
        CHECK(post(InputKind::touch_move, 100 + dx) == Error::ok);
        CHECK(post(InputKind::touch_move, 100) == Error::ok);
        CHECK(post(InputKind::touch_up, 100) == Error::ok);
        core.tick();
        CHECK(core.lastLogicError() == Error::ok);
        CHECK(dx == 9 ? inApps() : checkRowAndDismissPicker(0));
    }
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    core.tick();
    // Stop a moving list with one touch. The same release must never launch a row.
    CHECK(touch(InputKind::touch_down, 70, 200));
    CHECK(touch(InputKind::touch_move, 70, 130));
    const auto dragged = listOffset();
    CHECK(dragged > 0);
    CHECK(touch(InputKind::touch_up, 70, 130));
    frames(1);
    const auto moving = listOffset();
    CHECK(moving > dragged);
    CHECK(touch(InputKind::touch_down, 70, 120));
    CHECK(listOffset() == moving);
    CHECK(touch(InputKind::touch_up, 70, 120));
    frames(30);
    CHECK(inApps() && listOffset() >= 0 && listOffset() % 56 == 0);
    CHECK(touch(InputKind::touch_down, 70, 200));
    CHECK(touch(InputKind::touch_move, 70, 76));
    CHECK(image(core, output / "apps-drag.ppm"));
    CHECK(touch(InputKind::touch_up, 70, 76));
    for (int i = 0; i < 12; ++i) {
        frames(1);
        CHECK(image(core, output / ("apps-inertia-" + std::to_string(i) + ".ppm")));
    }
    CHECK(inApps());
    const auto before = listOffset();
    CHECK(before > 0);
    CHECK(touch(InputKind::touch_down, 70, 120));
    CHECK(listOffset() == before); // Regrab cannot jump the list.
    CHECK(touch(InputKind::touch_cancel, 70, 120));
    frames(30);
    CHECK(inApps() && listOffset() % 56 == 0);
    CHECK(swipeRight(55, 0) && inApps());
    CHECK(swipeRight(56, 38) && inApps()); // Below the 3:2 dominance ratio.
    frames(30);
    CHECK(swipeRight(-70, 0) && inApps());
    const auto beforeReverse = listOffset();
    CHECK(swipeRight(57, 38)); // Exactly 3:2.
    CHECK(core.runtime().manifest().id == "system.clock");
    // A short edge swipe cancels. No application launch occurs on pointer-down.
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 258, 120));
    now += 100;
    CHECK(touch(InputKind::touch_up, 258, 120));
    frames(5);
    CHECK(core.runtime().manifest().id == "system.clock");
    // Reverse an opening transition before it finishes.
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 180, 120));
    CHECK(touch(InputKind::touch_up, 180, 120));
    const auto releasedX = firstIconX();
    CHECK(core.nextWake() == now + 18);
    now += 18;
    CHECK(core.tick());
    CHECK(firstIconX() > aligned && firstIconX() < releasedX);
    CHECK(touch(InputKind::touch_down, 80, 120));
    CHECK(touch(InputKind::touch_move, 240, 120));
    CHECK(touch(InputKind::touch_up, 240, 120));
    frames(5);
    CHECK(core.runtime().manifest().id == "system.clock");
    // Settings is a row in the Apps panel, never a second watchface shortcut.
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 80, 120));
    CHECK(touch(InputKind::touch_up, 80, 120));
    for (int frame = 0; frame < 15 && core.runtime().manifest().id == "system.clock"; ++frame) {
        now += 18;
        core.tick();
    }
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(listOffset() == beforeReverse);
    // Filesystem enumeration order is unspecified; find Settings in the actual catalog.
    unsigned catalogIndex = 0, settingsIndex = UINT32_MAX;
    core.packages().visit([&](const Installed &installed) {
        for (const auto &component : installed.manifest.components) {
            if (!launcherApp(installed, component))
                continue;
            if (installed.manifest.id == "system.settings")
                settingsIndex = catalogIndex;
            ++catalogIndex;
        }
        return true;
    });
    CHECK(settingsIndex != UINT32_MAX);
    CHECK(core.postInput({InputKind::rotate, int32_t(settingsIndex) - listOffset() / 56,
              core.runtime().generation()}) == Error::ok);
    core.tick();
    frames(20);
    FlintRender::Scene apps;
    CHECK(core.scene(apps) == Error::ok);
    int settingsX = -1, settingsY = -1;
    for (unsigned i = 0; i < apps.count; ++i) {
        const auto &op = apps.ops[i];
        if (op.kind == FlintRender::CatalogIcon && op.extra == settingsIndex + 1) {
            settingsX = op.x + 24;
            settingsY = op.y + 24;
        }
    }
    CHECK(settingsX == 48 && settingsY >= 36 && settingsY <= 204 && (settingsY - 36) % 56 == 0);
    CHECK(touch(InputKind::touch_down, settingsX, settingsY));
    CHECK(touch(InputKind::touch_up, settingsX, settingsY));
    CHECK(core.runtime().manifest().id == "system.settings");
    CHECK(image(core, output / "settings.ppm"));
    const auto settingsTap = [&](int y) {
        return touch(InputKind::touch_down, 100, y) && touch(InputKind::touch_up, 100, y);
    };
    const auto settingsBack = [&] {
        return touch(InputKind::touch_down, 40, 110) && touch(InputKind::touch_up, 165, 110);
    };
    CHECK(settingsTap(30));
    CHECK(text(core).find("Screen timeout") != std::string::npos);
    CHECK(text(core).find("15 s") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 220, 99));
    CHECK(image(core, output / "settings-timeout-pressed.ppm"));
    CHECK(touch(InputKind::touch_cancel, 220, 99));
    CHECK(touch(InputKind::touch_down, 220, 99));
    CHECK(touch(InputKind::touch_move, 190, 99));
    CHECK(touch(InputKind::touch_up, 220, 99));
    CHECK(touch(InputKind::touch_down, 220, 121));
    CHECK(touch(InputKind::touch_up, 220, 125)); // Cross into Seconds within tap tolerance.
    CHECK(touch(InputKind::touch_down, 220, 99, 1));
    CHECK(touch(InputKind::touch_up, 220, 99, 2));
    CHECK(touch(InputKind::touch_cancel, 220, 99, 1));
    // A one-pixel excursion and return may be folded into one move.
    const auto g = core.runtime().generation();
    CHECK(core.postInput({InputKind::touch_down, 0, g, 14, 99}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_move, 0, g, 13, 99}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_move, 0, g, 14, 99}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_up, 0, g, 14, 99}) == Error::ok);
    core.tick();
    CHECK(core.screenTimeoutSeconds() == 15);
    for (const auto next : {30u, 60u, 5u, 10u, 15u}) {
        const auto previous = core.screenTimeoutSeconds();
        CHECK(touch(InputKind::touch_down, 70, 99));
        CHECK(core.screenTimeoutSeconds() == previous);
        CHECK(touch(InputKind::touch_up, 70, 99));
        CHECK(core.screenTimeoutSeconds() == next);
        CHECK(text(core).find(std::to_string(next) + " s") != std::string::npos);
        CHECK(core.runtime().nextWake() == UINT64_MAX);
    }
    const auto &runtime = core.runtime();
    CHECK(runtime.logicPeak() + runtime.nativePeakEstimate() <= 48 * 1024);
    CHECK(runtime.diagnostic().instructions <= 4096);
    std::cout << "Settings Lua peak " << runtime.logicPeak() << ", estimated native peak "
              << runtime.nativePeakEstimate() << ", last handler instructions "
              << runtime.diagnostic().instructions << '\n';

    const auto blocked = std::filesystem::path(argv[1]) / "settings.bin.tmp";
    CHECK(std::filesystem::create_directory(blocked));
    CHECK(touch(InputKind::touch_down, 220, 99));
    CHECK(touch(InputKind::touch_up, 220, 99));
    CHECK(std::filesystem::remove(blocked));
    CHECK(core.screenTimeoutSeconds() == 15);
    CHECK(text(core).find("Storage error") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 140, 198));
    CHECK(touch(InputKind::touch_up, 140, 198));
    CHECK(text(core).find("15 s") != std::string::npos);
    CHECK(settingsBack());
    // Neither cancellation nor a small slide across the two UTC buttons may change a setting.
    CHECK(touch(InputKind::touch_down, 230, 165));
    CHECK(touch(InputKind::touch_cancel, 230, 165));
    CHECK(radio);
    CHECK(settingsTap(75));
    CHECK(touch(InputKind::touch_down, 201, 31));
    CHECK(touch(InputKind::touch_up, 207, 31));
    frames(1);
    CHECK(text(core).find("+03:00") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 180, 31));
    CHECK(touch(InputKind::touch_up, 180, 31));
    frames(1);
    CHECK(text(core).find("+02:45") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 234, 31));
    CHECK(touch(InputKind::touch_up, 234, 31));
    frames(1);
    CHECK(text(core).find("+03:00") != std::string::npos);
    {
        Platform noBle;
        noBle.system_ui = true;
        noBle.monotonic = p.monotonic;
        Core disabled(std::string(argv[1]) + "-no-ble", argv[2], noBle);
        CHECK(disabled.begin() == Error::ok);
        CHECK(disabled.launch("system.settings", "main") == Error::ok);
        const auto original = text(disabled);
        CHECK(original.find("Unavailable") != std::string::npos);
        // A change from Flare must reach an already-open, idle Settings page
        // without a touch, a relaunch or a recurring Lua timer.
        const auto stroke = [&](int endX) {
            const auto g = disabled.runtime().generation();
            return disabled.postInput({InputKind::touch_down, 0, g, 80, 75}) == Error::ok &&
                disabled.postInput({InputKind::touch_up, 0, g, int16_t(endX), 75}) == Error::ok &&
                disabled.tick();
        };
        CHECK(stroke(80));
        const auto opening = disabled.runtime().generation();
        Session remote{true, true, 42};
        const auto change = [&](std::string_view key, std::string_view value) {
            Writer input;
            input.text(key);
            input.text(value);
            auto frame = disabled.handle({Method::settings_set, 1, false, input.data}, remote);
            return Error(Reader{frame.payload}.n(2));
        };
        CHECK(disabled.runtime().nextWake() == UINT64_MAX);
        CHECK(change("power_profile", "unknown") == Error::invalid_argument);
        CHECK(disabled.runtime().nextWake() == UINT64_MAX);
        CHECK(change("power_profile", "economy") == Error::ok);
        CHECK(disabled.runtime().nextWake() <= now);
        CHECK(change("utc_offset", "-195") == Error::ok);
        CHECK(disabled.tick() && text(disabled).find("-03:15") != std::string::npos);
        CHECK(disabled.runtime().generation() == opening);
        CHECK(disabled.runtime().nextWake() == UINT64_MAX);
        CHECK(change("utc_offset", "180") == Error::ok);
        CHECK(change("power_profile", "balanced") == Error::ok);
        CHECK(disabled.tick() && stroke(185) && text(disabled) == original);
        for (const auto kind : {InputKind::touch_down, InputKind::touch_up}) {
            now += 16;
            CHECK(disabled.postInput(
                      {kind, 0, disabled.runtime().generation(), 230, 165, 0, now}) == Error::ok);
            disabled.tick();
            CHECK(disabled.lastLogicError() == Error::ok && text(disabled) == original);
        }
    }
    CHECK(settingsBack());
    CHECK(touch(InputKind::touch_down, 230, 165));
    CHECK(touch(InputKind::touch_up, 230, 165));
    CHECK(!radio);
    frames(1);
    CHECK(image(core, output / "settings-radio-off.ppm"));
    CHECK(settingsTap(75));
    CHECK(touch(InputKind::touch_down, 234, 31));
    CHECK(touch(InputKind::touch_up, 234, 31));
    frames(1);
    CHECK(text(core).find("+03:15") != std::string::npos);
    CHECK(image(core, output / "settings-all-controls.ppm"));
    CHECK(settingsBack() && settingsTap(30));
    CHECK(text(core).find("Seconds") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 230, 148));
    CHECK(touch(InputKind::touch_up, 230, 148));
    frames(1);
    CHECK(settingsBack() && settingsTap(210) && settingsTap(30));
    frames(1);
    CHECK(text(core).find("Секунды") != std::string::npos);
    CHECK(text(core).find("Тайм-аут экрана") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 214, 99));
    CHECK(touch(InputKind::touch_up, 214, 99));
    CHECK(core.screenTimeoutSeconds() == 30 && text(core).find("30 с") != std::string::npos);
    CHECK(image(core, output / "settings-timeout-ru.ppm"));
    CHECK(settingsBack() && settingsTap(210) && settingsTap(30));
    frames(1);
    CHECK(text(core).find("Seconds") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::touch_up, 230, 216));
    frames(1);
    Session session{true, true, 6};
    const auto settings = core.handle({Method::settings_get, 1, false, {}}, session);
    Reader r{settings.payload};
    CHECK(r.n(2) == 0);
    const auto count = r.n(2);
    bool reduced = false, seconds = false;
    for (unsigned i = 0; i < count; ++i) {
        const auto k = r.text(64), v = r.text(192);
        if (k == "reduce_motion")
            reduced = v == "1";
        if (k == "show_seconds")
            seconds = v == "1";
    }
    CHECK(reduced && seconds && r.done());
    CHECK(image(core, output / "settings-seconds.ppm"));
    CHECK(settingsBack() && settingsBack());
    const auto still = text(core);
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 80, 120));
    CHECK(text(core) == still); // No partially visible panel during the swipe.
    CHECK(touch(InputKind::touch_up, 80, 120));
    CHECK(core.runtime().manifest().id ==
        "system.launcher"); // Reduced motion commits immediately on release.
    CHECK(touch(InputKind::touch_down, 125, 175));
    CHECK(touch(InputKind::touch_move, 125, 89));
    CHECK(touch(InputKind::touch_up, 125, 89));
    const auto released = text(core);
    CHECK(listOffset() > 0 && listOffset() % 56 == 0);
    frames(8);
    CHECK(text(core) == released);
    CHECK(touch(InputKind::touch_down, 125, 98));
    CHECK(touch(InputKind::touch_move, 125, 205));
    CHECK(touch(InputKind::touch_up, 125, 205));
    CHECK(swipeRight(56, 0));
    CHECK(core.runtime().manifest().id == "system.clock");

    // A tap and even a fast 11 px wobble must leave the declarative clock untouched.
    const auto clockText = text(core);
    CHECK(!clockText.empty());
    CHECK(!core.prewarmLauncherPreview());
    CHECK(touch(InputKind::touch_down, 140, 120));
    CHECK(text(core) == clockText);
    CHECK(touch(InputKind::touch_up, 140, 120));
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(touch(InputKind::touch_down, 140, 120));
    CHECK(touch(InputKind::touch_move, 129, 120));
    CHECK(text(core) == clockText);
    CHECK(touch(InputKind::touch_up, 129, 120));
    CHECK(core.runtime().manifest().id == "system.clock");

    // A vertical start cannot turn into a launcher swipe halfway through the contact.
    CHECK(touch(InputKind::touch_down, 140, 120));
    CHECK(touch(InputKind::touch_move, 137, 70));
    CHECK(touch(InputKind::touch_move, 50, 70));
    CHECK(touch(InputKind::touch_up, 50, 70));
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(touch(InputKind::touch_down, 140, 120));
    CHECK(touch(InputKind::touch_move, 65, 122));
    CHECK(touch(InputKind::touch_cancel, 65, 122));
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(text(core) == clockText);

    // The normal mode still tracks the finger and refreshes its preview.
    Writer motion;
    motion.text("reduce_motion");
    motion.text("0");
    const auto restored = core.handle({Method::settings_set, 1, false, motion.data}, session);
    CHECK(Reader{restored.payload}.n(2) == 0);
    core.tick();
    CHECK(!text(core).empty());
    // The first move can already cross the commit distance. No edge hit is required.
    CHECK(touch(InputKind::touch_down, 140, 120));
    CHECK(!core.prewarmLauncherPreview());
    CHECK(touch(InputKind::touch_move, 65, 122));
    CHECK(!core.prewarmLauncherPreview());
    CHECK(core.runtime().manifest().id == "system.clock");
    // The same preview follows changes to the active locale during the drag.
    CHECK(firstIconX() > aligned && text(core).find("Sync time in Flare") != std::string::npos);
    Writer locale;
    locale.n(unsigned(Role::locale), 1);
    locale.text("system.locale-ru/ru");
    const auto changed = core.handle({Method::role_set, 1, false, locale.data}, session);
    CHECK(Reader{changed.payload}.n(2) == 0);
    CHECK(firstIconX() > aligned && text(core).find("Задайте время") != std::string::npos);
    now += 100; // Settle velocity so only the original down-to-up distance counts.
    CHECK(touch(InputKind::touch_up, 65, 122));
    frames(18);
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(swipeRight(56, 0));
    CHECK(core.runtime().manifest().id == "system.clock");

    const auto hostilePath = std::filesystem::path(argv[1]).parent_path() / "hostile.ignit";
    std::ifstream hostileFile(hostilePath, std::ios::binary);
    Bytes hostile{std::istreambuf_iterator<char>(hostileFile), {}};
    CHECK(!hostile.empty() && writeAtomic(core.packages().staging(), hostile));
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(text(core).find("Init:6") != std::string::npos); // No launch from load/update callbacks.
    // A batch preserves the final sample and both axes' extrema. A different
    // pointer or the next tick starts a fresh group, even after a long burst.
    const auto moveSample = [&](int16_t x, int16_t y, uint8_t pointer, uint64_t at) {
        return core.postInput({InputKind::touch_move, 42, core.runtime().generation(), x, y,
                   pointer, at}) == Error::ok;
    };
    CHECK(moveSample(-2, 101, 3, 1));
    CHECK(moveSample(200, 60, 3, 2));
    for (int i = 3; i <= 123; ++i)
        CHECK(moveSample(90, 70, 3, i));
    CHECK(moveSample(10, 20, 4, 124));
    core.tick();
    CHECK(text(core).find("Init:101") != std::string::npos);
    CHECK(text(core).find("Action:102") != std::string::npos);
    CHECK(moveSample(30, 40, 4, 125));
    core.tick();
    CHECK(text(core).find("Init:103") != std::string::npos);
    CHECK(touch(InputKind::touch_up, 100, 100));
    CHECK(text(core).find("Timeout:5") != std::string::npos && core.screenTimeoutSeconds() == 30);
    CHECK(text(core).find("Power:5") != std::string::npos);
    CHECK(text(core).find("About:5") != std::string::npos);
    CHECK(text(core).find("Action:5") != std::string::npos &&
        !radio); // Factory role spoofing is denied.

    // Home defers these samples. The diagonal extrema must come from real points.
    CHECK(touch(InputKind::touch_down, 140, 215, 3));
    CHECK(touch(InputKind::touch_move, 145, 215, 3));
    CHECK(touch(InputKind::touch_move, 140, 220, 3));
    CHECK(touch(InputKind::touch_up, 140, 215, 3));
    CHECK(text(core).find("Init:104") != std::string::npos);

    // Home is a system gesture, even for an untrusted app or one with no input API.
    CHECK(touch(InputKind::touch_down, 140, 212, 3));
    CHECK(touch(InputKind::touch_move, 142, 140, 3));
    CHECK(core.runtime().manifest().id == id);
    CHECK(touch(InputKind::touch_up, 142, 140, 3));
    CHECK(core.runtime().manifest().id == "system.clock");
    const auto clockGeneration = core.runtime().generation();
    CHECK(touch(InputKind::touch_down, 140, 223));
    CHECK(touch(InputKind::touch_up, 140, 120));
    CHECK(core.runtime().generation() == clockGeneration);

    // No move samples or frame ticks are required between down and release.
    for (const auto app : {"test.tile-00", "system.services", "system.settings"}) {
        CHECK(core.launch(app, "main") == Error::ok);
        core.tick();
        const auto gen = core.runtime().generation();
        CHECK(core.postInput({InputKind::touch_down, 0, gen, 140, 212, 2, now}) == Error::ok);
        now += 220;
        CHECK(core.postInput({InputKind::touch_up, 0, gen, 149, 164, 2, now}) == Error::ok);
        CHECK(core.nextWake() <= now);
        core.tick();
        CHECK(core.runtime().manifest().id == "system.clock");
    }
    CHECK(core.launch("system.settings", "main") == Error::ok);
    core.tick();
    const auto original = text(core);
    const auto gen = core.runtime().generation();
    // Focus changes and a full stroke can arrive in the same input batch.
    CHECK(core.postInput({InputKind::focus_lost, 0, gen}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_down, 0, gen, 230, 216}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_up, 0, gen, 230, 112}) == Error::ok);
    core.tick();
    CHECK(core.runtime().generation() == gen);
    CHECK(touch(InputKind::focus_gained, 0, 0));
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(core.runtime().suspend() == Error::ok);
    CHECK(core.runtime().resume() == Error::ok);
    CHECK(touch(InputKind::touch_up, 230, 112));
    CHECK(core.runtime().generation() == gen);
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::touch_move, 230, 132));
    CHECK(touch(InputKind::touch_up, 230, 216));
    frames(1);
    CHECK(text(core) == original); // A reversed swipe cannot change the language.
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::touch_up, 230, 169)); // 47 px.
    CHECK(touch(InputKind::touch_down, 230, 211));
    CHECK(touch(InputKind::touch_up, 230, 100)); // Outside the 28 px band.
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::touch_up, 162, 156)); // Not predominantly vertical.
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::touch_move, 185, 207));
    CHECK(touch(InputKind::touch_up, 230, 120)); // A horizontal drag already belongs to the app.
    CHECK(text(core) == original);

    CHECK(touch(InputKind::touch_down, 230, 216, 2));
    CHECK(touch(InputKind::touch_up, 230, 112, 1));
    CHECK(touch(InputKind::touch_cancel, 230, 112, 2));
    CHECK(touch(InputKind::touch_up, 230, 112, 2));
    CHECK(touch(InputKind::touch_down, 170, 143));
    CHECK(touch(InputKind::touch_down, 230, 216, 2));
    CHECK(touch(InputKind::touch_up, 230, 112, 2));
    CHECK(touch(InputKind::touch_cancel, 170, 143));
    CHECK(core.runtime().generation() == gen);
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::focus_lost, 0, 0));
    CHECK(touch(InputKind::focus_gained, 0, 0));
    CHECK(touch(InputKind::touch_up, 230, 112));
    CHECK(text(core) == original);

    // A modal takes ownership, including any gesture already in flight.
    CHECK(touch(InputKind::touch_down, 230, 216));
    pairing.code = 123456;
    core.tick();
    CHECK(touch(InputKind::touch_up, 230, 112));
    CHECK(touch(InputKind::touch_down, 140, 214));
    CHECK(touch(InputKind::touch_up, 140, 112));
    CHECK(core.runtime().manifest().id == "system.settings" && text(core) != original);
    pairing.code = -1;
    frames(2);
    CHECK(text(core) == original);

    // If only one slot remains, replay must not leave a lone down in the Lua queue.
    for (int i = 0; i < 15; ++i)
        CHECK(core.postInput({InputKind::focus_gained, 0, gen}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_down, 0, gen, 230, 216}) == Error::ok);
    CHECK(core.postInput({InputKind::touch_up, 0, gen, 230, 216}) == Error::quota_exceeded);
    CHECK(core.postInput({InputKind::focus_gained, 0, gen}) == Error::ok);
    core.tick();
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(core.postInput({InputKind::touch_up, 0, gen, 230, 112}) == Error::stale_handle);
    CHECK(touch(InputKind::touch_up, 230, 112));
    CHECK(core.runtime().manifest().id == "system.launcher");

    // A user-installed package follows every factory row, outside the initial window.
    // Its claimed role cannot inherit a localized factory label or survive removal.
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    core.tick();
    CHECK(core.postInput({InputKind::rotate, 100, core.runtime().generation()}) == Error::ok);
    core.tick();
    CHECK(text(core).find("Hostile") != std::string::npos);
    const auto lastPage = listOffset();
    CHECK(lastPage > 0);
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(touch(InputKind::touch_up, 100, 100)); // Publishes unrelated first/focus values.
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    CHECK(listOffset() == lastPage && text(core).find("Hostile") != std::string::npos);
    CHECK(core.packages().remove(id) == Error::ok);
    core.tick();
    CHECK(text(core).find("Hostile") == std::string::npos && listOffset() == 0);
    std::cout << "Animated boot, edge tracking/cancellation/reversal, home swipe, touch rows, "
                 "inertial scrolling, settings and reduced motion passed\n";
}
