#include "spark_screen.h"
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>

using namespace flint;
namespace fs = std::filesystem;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

int main(int argc, char **argv) {
    CHECK(argc >= 4);
    const fs::path root(argv[1]), output(argv[2]), store = root / "store";
    const auto factory = (root / "factory").string();
    uint64_t at = 1000;
    Platform platform;
    platform.system_ui = true;
    Platform::PairingPrompt prompt;
    platform.pairing_prompt = [&] { return prompt; };
    platform.read_only_factory = true;
    platform.capabilities |= CapTouchEvents;
    platform.monotonic = [&] { return at; };
    platform.microseconds = [&] { return at * 1000; };
    auto available = platform.memory;
    platform.available_memory = [&] { return available; };
    Session session{true, true, 1};
    std::unique_ptr<Core> core;
    const auto boot = [&] {
        core.reset();
        core = std::make_unique<Core>(store.string(), factory, platform);
        if (core->begin() != Error::ok)
            return false;
        core->tick();
        return true;
    };
    const auto call = [&](Method method, Writer &writer) {
        const auto reply = core->handle({method, 1, false, writer.data}, session);
        return Error(u16(reply.payload.data()));
    };
    const auto select = [&](Role role, const std::string &target) {
        Writer writer;
        writer.n(unsigned(role), 1);
        writer.text(target);
        return call(Method::role_set, writer);
    };
    const auto savedClock = [&]() -> std::string {
        const auto reply = core->handle({Method::settings_get, 1, false, {}}, session);
        Reader reader{reply.payload};
        if (reader.n(2) != 0)
            return {};
        const auto count = reader.n(2);
        for (size_t i = 0; i < count; ++i) {
            const auto key = reader.text(64);
            const auto value = reader.text();
            if (key == "role1")
                return value;
        }
        return {};
    };
    const auto sample = [&](InputKind kind, int x, int y, uint64_t when, uint8_t pointer = 0) {
        return core->postInput({kind, 0, core->runtime().generation(), int16_t(x), int16_t(y),
                   pointer, when}) == Error::ok;
    };
    const auto touch = [&](InputKind kind, int x, int y, uint8_t pointer = 0) {
        return sample(kind, x, y, at, pointer);
    };
    const auto down = InputKind::touch_down, up = InputKind::touch_up;
    const auto tap = [&](int x, int y) { return touch(down, x, y) && touch(up, x, y); };
    const auto hold = [&] {
        const int x = core->runtime().scripted() ? 255 : 200;
        if (!touch(down, x, 201))
            return false;
        at += 600;
        return core->tick() && touch(up, x, 201);
    };
    const auto text = [&]() -> std::string {
        FlintRender::Scene scene;
        if (core->scene(scene) != Error::ok)
            return {};
        return {reinterpret_cast<const char *>(scene.data), scene.used};
    };
    const auto frame = [&](const std::string &name, bool menu = true) {
        FlintRender::Scene scene;
        std::vector<uint16_t> pixels(280 * 240);
        if (core->scene(scene) != Error::ok || !scene.valid || scene.width != 280 ||
            scene.height != 240)
            return std::vector<uint16_t>{};
        if (menu) {
            // A package name may legitimately elide. All system labels must fit.
            for (unsigned i = 0; i < scene.count; ++i) {
                const auto &op = scene.ops[i];
                if (op.kind == FlintRender::Text && op.y != 65 &&
                    FlintRender::textWidth(op.font, scene.data + op.offset, op.length) > op.w) {
                    std::cerr << name << " clipped at " << op.x << "," << op.y << '\n';
                    return std::vector<uint16_t>{};
                }
            }
        }
        FlintRender::Canvas canvas(pixels.data(), 280, 240);
        core->paint(scene, canvas);
        if (menu && !clearSparkCorners(canvas, scene.ops[0].color))
            return std::vector<uint16_t>{};
        std::ofstream file(output / (name + ".ppm"), std::ios::binary);
        file << "P6\n280 240\n255\n";
        for (auto pixel : pixels) {
            const char rgb[]{char((pixel >> 11) * 255 / 31), char(((pixel >> 5) & 63) * 255 / 63),
                char((pixel & 31) * 255 / 31)};
            file.write(rgb, 3);
        }
        return file ? pixels : std::vector<uint16_t>{};
    };
    const auto install = [&](const fs::path &path) {
        auto &packages = core->packages();
        fs::copy_file(path, packages.staging(), fs::copy_options::overwrite_existing);
        std::string id;
        return packages.commit(packages.staging(), id) == Error::ok;
    };
    const auto target = [&] {
        return core->runtime().manifest().id + "/" + core->runtime().component().id;
    };
    const std::string stock = "system.clock/main";
    CHECK(boot() && target() == stock && !core->clockChooserState());
    CHECK(select(Role::locale, "system.locale/en") == Error::ok);
    CHECK(install(root / "other.ignit"));
    CHECK(select(Role::clock, "test.other/face-0") != Error::ok);
    core->tick();
    const auto setting = [&](std::string_view key, std::string_view value) {
        Writer writer;
        writer.text(key);
        writer.text(value);
        return call(Method::settings_set, writer);
    };
    CHECK(setting("show_seconds", "1") == Error::ok);
    core->tick();
    const auto clock = text();
    CHECK(clock.find("--:--:--") != std::string::npos);
    CHECK(setting("hour_format", "12") == Error::ok);
    CHECK(setting("date_format", "ymd") == Error::ok);
    CHECK(text() == clock); // Neither a period nor a fabricated date before sync.
    CHECK(setting("hour_format", "24") == Error::ok);
    CHECK(setting("date_format", "dmy") == Error::ok);
    // Both external entry points can replace the same face without a tick or scene.
    // The first top-edge swipe belongs to the new clock, even during a preview.
    for (bool preview : {false, true}) {
        CHECK(hold());
        CHECK(core->launch("test.missing", "main") != Error::ok);
        CHECK(text().find("Watch faces") != std::string::npos);
        if (preview)
            CHECK(tap(140, 150) && text() == clock);
        CHECK(touch(down, 200, 201));
        const auto previous = core->runtime().generation();
        CHECK((preview ? select(Role::clock, stock) : core->launch("system.clock", "main")) ==
            Error::ok);
        CHECK(!core->clockChooserState()); // Owner changed before tick/scene.
        CHECK(touch(down, 140, 10));
        CHECK(core->postInput({up, 0, previous, 200, 201, 0, at}) == Error::stale_handle);
        CHECK(touch(up, 140, 95));
        core->tick();
        CHECK(text().find("Use Economy") != std::string::npos);
        CHECK(tap(31, 28));
        core->tick();
        CHECK(text() == clock);
    }
    // Spark drains touch records before tick. Process both samples at 624 ms,
    // keeping the acquisition time of the first movement on either side of 600 ms.
    const auto delayedSwipe = [&](int x, unsigned firstMove, int distance) {
        const auto start = at;
        if (!touch(down, x, 10))
            return false;
        at += 624;
        if (!sample(InputKind::touch_move, x, 10 + distance, start + firstMove) ||
            !touch(up, x, 95))
            return false;
        return core->tick();
    };
    struct Swipe {
        unsigned firstMove;
        int distance;
        const char *screen;
    };
    for (const Swipe swipe : {Swipe{608, 85, "Watch faces"}, Swipe{600, 85, "Watch faces"},
             Swipe{599, 85, "Use Economy"}, Swipe{592, 8, "Watch faces"},
             Swipe{592, 9, "Use Economy"}}) {
        CHECK(delayedSwipe(140, swipe.firstMove, swipe.distance));
        CHECK(text().find(swipe.screen) != std::string::npos);
        CHECK(tap(31, 28));
        core->tick();
        CHECK(text() == clock);
    }
    // A coalesced release and a late horizontal drag obey the same deadline.
    CHECK(touch(down, 140, 10));
    at += 624;
    CHECK(touch(up, 140, 95) && text().find("Watch faces") != std::string::npos);
    CHECK(tap(31, 28) && text() == clock);
    CHECK(touch(down, 230, 120));
    at += 624;
    CHECK(sample(InputKind::touch_move, 90, 120, at - 16) && touch(up, 70, 120));
    CHECK(text().find("Watch faces") != std::string::npos);
    CHECK(tap(31, 28) && text() == clock);
    for (auto kind : {InputKind::touch_cancel, InputKind::focus_lost}) {
        CHECK(touch(down, 140, 10));
        at += 624;
        CHECK(touch(kind, 140, 10));
        core->tick();
        CHECK(text() == clock);
    }
    CHECK(touch(down, 110, 120) && core->nextWake() == at + 600);
    at += 599;
    core->tick();
    CHECK(text() == clock && touch(up, 110, 120));
    for (auto kind : {InputKind::touch_cancel, InputKind::focus_lost, InputKind::touch_move}) {
        CHECK(touch(down, 110, 120) && touch(kind, 110, 129));
        at += 601;
        core->tick();
        CHECK(touch(up, 110, 120) && text() == clock);
    }
    CHECK(hold() && text().find("1/1") != std::string::npos);
    CHECK(!frame("only-stock").empty());
    const auto initialCard = core->clockChooserState();
    CHECK(initialCard && initialCard->target == stock && initialCard->name == "FlinT Spark" &&
        initialCard->index == 1 && initialCard->count == 1 && initialCard->selected &&
        initialCard->done && !initialCard->preview && initialCard->error.empty());
    CHECK(text().find("Done") != std::string::npos);
    CHECK(tap(140, 150) && text() == clock);
    CHECK(tap(201, 200) && text().find("Watch faces") != std::string::npos);
    CHECK(tap(58, 55) && text().find("Watch faces") != std::string::npos);
    CHECK(touch(down, 57, 55) && !frame("back-pressed").empty());
    CHECK(touch(up, 57, 55) && text() == clock);
    CHECK(touch(down, 100, 100));
    at += 600;
    CHECK(touch(up, 100, 100) && text().find("Current") != std::string::npos);
    CHECK(touch(InputKind::focus_lost, 0, 0) && text() == clock);
    CHECK(!core->clockChooserState());
    // A higher-priority system presentation must not expose the preview underneath.
    CHECK(hold() && tap(140, 150) && text() == clock);
    const auto stockPreview = core->clockChooserState();
    CHECK(stockPreview && stockPreview->preview && stockPreview->target == stock &&
        stockPreview->done);
    prompt.code = 123456;
    core->tick();
    CHECK(text().find("123456") != std::string::npos && !core->clockChooserState());
    prompt.code = -1;
    core->tick();
    CHECK(text() == clock && !core->clockChooserState());
    for (int i = 3; i < argc; ++i)
        CHECK(install(argv[i]));
    std::vector<std::string> targets;
    core->packages().visit([&](const Installed &p) {
        for (const auto &component : p.manifest.components)
            if (component.role == Role::clock && component.type == Component::watchface)
                targets.push_back(p.manifest.id + "/" + component.id);
        return true;
    });
    CHECK(targets.size() == (argc == 4 ? 15u : size_t(argc - 2)) && targets.front() == stock);
    Writer epoch;
    epoch.n(1700000000, 8);
    CHECK(call(Method::time_set, epoch) == Error::ok);
    core->tick();
    const auto current = core->runtime().generation();
    CHECK(hold() && touch(down, 240, 90) && touch(up, 82, 91));
    const auto first = text();
    CHECK(first.find("2/") != std::string::npos && !frame("candidate").empty());
    CHECK(touch(down, 200, 201) && !frame("pressed").empty());
    CHECK(touch(up, 200, 201, 1) && touch(InputKind::touch_move, 210, 201) && touch(up, 200, 201));
    CHECK(text() == first && core->runtime().generation() == current);
    CHECK(tap(140, 150) && tap(220, 202) && text() == first);
    CHECK(tap(32, 28) && target() == stock && core->runtime().generation() == current);
    CHECK(hold() && tap(250, 88));
    const auto blocked = store / "settings.bin.tmp";
    CHECK(fs::create_directory(blocked));
    CHECK(tap(205, 204) && target() == stock && text().find("Storage error") != std::string::npos);
    CHECK(!frame("write-error").empty() && fs::remove(blocked));
    const auto failed = core->clockChooserState();
    CHECK(failed && failed->error == "Storage error" && failed->target == targets[1] &&
        !failed->selected && !failed->done && !failed->preview);
    CHECK(tap(252, 90) && text().find("Storage error") == std::string::npos);
    const auto changed = core->clockChooserState();
    CHECK(changed && changed->target == targets[2] && changed->error.empty());
    CHECK(failed->target == targets[1] && failed->error == "Storage error");
    CHECK(tap(31, 28) && target() == stock);
    CHECK(boot() && target() == stock);

    // Companion must restore the previous foreground and the persistent choice.
    CHECK(select(Role::clock, targets[1]) == Error::ok && savedClock() == targets[1]);
    const auto settingsFile = (store / "settings.bin").string();
    const auto saved = readText(settingsFile, 8192);
    CHECK(saved.find(targets[1]) != std::string::npos);
    const auto before = frame("role-before", false);
    CHECK(!before.empty());
    const auto generation = core->runtime().generation();
    CHECK(select(Role::clock, "test.missing/main") == Error::source_unavailable);
    CHECK(core->runtime().generation() == generation && savedClock() == targets[1]);
    CHECK(frame("role-missing", false) == before);
    CHECK(fs::create_directory(blocked));
    CHECK(select(Role::clock, targets[2]) == Error::io_error);
    CHECK(savedClock() == targets[1] && readText(settingsFile, 8192) == saved);
    CHECK(frame("role-failed", false) == before && target() == targets[1]);
    CHECK(fs::remove(blocked));
    CHECK(boot() && target() == targets[1] && savedClock() == targets[1]);
    CHECK(frame("role-reboot", false) == before);
    CHECK(select(Role::clock, targets[2]) == Error::ok && target() == targets[2]);
    const auto retried = frame("role-retry", false);
    CHECK(!retried.empty() && retried != before && savedClock() == targets[2]);
    CHECK(boot() && target() == targets[2] && frame("role-saved", false) == retried);

#ifdef FLINT_ENABLE_LUA
    // A restarted splash would lose its generation-bound handoff to the saved clock.
    platform.power_on = true;
    CHECK(boot() && target() == "system.boot/main" && !frame("role-splash", false).empty());
    at += 200;
    CHECK(fs::create_directory(blocked));
    CHECK(select(Role::clock, stock) == Error::io_error);
    CHECK(fs::remove(blocked));
    CHECK(target() == targets[2] && savedClock() == targets[2]);
    at += 700;
    core->tick();
    CHECK(target() == targets[2] && core->lastLogicError() == Error::ok);
    // Leave the old splash deadline pending until after another app launches.
    CHECK(boot() && target() == "system.boot/main" && !text().empty());
    platform.power_on = false;
#endif
    // The foreground can differ from the saved clock. Retry without a restart.
    CHECK(core->launch("system.status", "main") == Error::ok);
    const auto app = frame("role-app", false);
    CHECK(!app.empty() && fs::create_directory(blocked));
    CHECK(select(Role::clock, stock) == Error::io_error);
    CHECK(target() == "system.status/main" && savedClock() == targets[2]);
    CHECK(frame("role-app-restored", false) == app);
    at += 700;
    core->tick();
    CHECK(target() == "system.status/main");
    // Launcher entry: the saved clock is selected, but the caller is another app.
    CHECK(core->launch("system.watchfaces", "main") == Error::ok);
    const auto launched = text();
    const auto savedCard = core->clockChooserState();
    CHECK(savedCard && savedCard->target == targets[2] && savedCard->selected &&
        !savedCard->done && launched.find("Current") != std::string::npos &&
        launched.find("Apply") != std::string::npos);
    CHECK(tap(28, 28) && !core->clockChooserState() && target() == "system.status/main");
    CHECK(fs::remove(blocked));
    CHECK(select(Role::clock, stock) == Error::ok && target() == stock && savedClock() == stock);
    CHECK(select(Role::locale, "system.locale-ru/ru") == Error::ok);
    const auto stockPixels = frame("stock", false);
    CHECK(!stockPixels.empty());
    CHECK(hold() && text().find("Циферблаты") != std::string::npos);
    CHECK(!frame("stock-ru").empty());
    CHECK(tap(140, 150) && text().find("Циферблаты") == std::string::npos);
    CHECK(!frame("stock-preview", false).empty() && tap(140, 120));
    CHECK(tap(28, 90) && text().find(std::to_string(targets.size()) + "/") != std::string::npos);
    const auto last = core->clockChooserState();
    CHECK(last && last->index == targets.size() && last->target == targets.back() && !last->preview);
    CHECK(tap(70, 204) && text().find("1/") != std::string::npos);
    const auto reset = core->clockChooserState();
    CHECK(reset && reset->done && reset->selected && reset->target == stock &&
        text().find("Готово") != std::string::npos);
    CHECK(tap(207, 204) && !core->clockChooserState() && target() == stock);
    for (size_t i = 1; i < targets.size(); ++i) {
        CHECK(hold() && text().find("Текущий") != std::string::npos);
        CHECK(tap(246, 89) && text().find(std::to_string(i + 1) + "/") != std::string::npos);
        CHECK(!frame("menu-" + std::to_string(i)).empty());
        const auto card = core->clockChooserState();
        const auto labels = text();
        CHECK(card && card->target == targets[i] && card->index == i + 1 &&
            card->count == targets.size() && !card->name.empty() && !card->selected &&
            !card->preview && !card->done && card->error.empty() &&
            labels.find(card->name) != std::string::npos &&
            labels.find("Выбрать") != std::string::npos);
        CHECK(tap(142, 151));
        const auto pixels = frame("preview-" + std::to_string(i), false);
        CHECK(!pixels.empty() && target() == targets[i - 1]);
        const auto full = core->clockChooserState();
        CHECK(full && full->target == card->target && full->preview && full->index == i + 1);
        CHECK(tap(204, 202) && target() == targets[i - 1]);
        CHECK(tap(207, 204) && target() == targets[i] && !core->clockChooserState());
        CHECK(frame("active-" + std::to_string(i), false) == pixels);
    }
    CHECK(boot() && target() == targets.back());
    CHECK(hold() && tap(65, 202) && target() == targets.back());
    CHECK(tap(203, 202) && target() == stock);
    CHECK(boot() && target() == stock);
    CHECK(hold() && tap(250, 88));
    available.internal_bytes = 0;
    CHECK(tap(205, 204) && target() == stock);
    available = platform.memory;
    CHECK(tap(205, 204) && target() == targets[1]);
    Installed removed;
    CHECK(core->packages().locate(core->runtime().manifest().id, removed) == Error::ok);
    fs::copy_file(removed.path, root / "reinstall.ignit");
    Writer remove;
    remove.text(core->runtime().manifest().id);
    CHECK(call(Method::remove, remove) == Error::ok && target() == stock);
    CHECK(boot() && target() == stock);
    CHECK(hold() && touch(down, 200, 202));
    CHECK(install(root / "reinstall.ignit"));
    CHECK(!core->clockChooserState()); // Catalog invalidated before another frame.
    CHECK(!touch(up, 200, 202) && target() == stock);
    CHECK(hold() && tap(250, 88));
    Installed broken;
    std::string victim;
    core->packages().visit([&](const Installed &p) {
        for (const auto &component : p.manifest.components)
            if (!p.factory && component.role == Role::clock) {
                victim = p.manifest.id + "/" + component.id;
                broken = p;
                return false;
            }
        return true;
    });
    CHECK(!victim.empty());
    const auto backup = root / "backup";
    fs::copy_file(broken.path, backup);
    CHECK(writeAtomic(broken.path, Bytes{0, 1, 2}));
    CHECK(tap(140, 150) && target() == stock && text().find("Циферблаты") != std::string::npos);
    const auto brokenCard = core->clockChooserState();
    CHECK(brokenCard && !brokenCard->preview && brokenCard->target == victim &&
        !brokenCard->error.empty() && text().find(brokenCard->error) != std::string::npos);
    CHECK(tap(205, 204) && target() == stock);
    fs::copy_file(backup, broken.path, fs::copy_options::overwrite_existing);
    CHECK(tap(30, 29) && select(Role::clock, victim) == Error::ok);
    core.reset();
    CHECK(writeAtomic(broken.path, Bytes{0, 1, 2}));
    CHECK(boot() && target() == stock && hold() && text().find("Текущий") != std::string::npos);
    CHECK(!frame("recovered").empty());
    const auto recovered = core->clockChooserState();
    CHECK(recovered && recovered->selected && !recovered->done && recovered->target == stock &&
        text().find("Выбрать") != std::string::npos);
    CHECK(tap(204, 200) && target() == stock);
    CHECK(readText((store / "settings.bin").string(), 8192).find(victim) == std::string::npos);
#ifdef FLINT_ENABLE_LUA
    CHECK(install(root / "script.ignit"));
    CHECK(call(Method::time_set, epoch) == Error::ok); // 2023-11-14 22:13:20 UTC.
    CHECK(setting("utc_offset", "0") == Error::ok);
    const std::string initial = " 22:13 14.11.2023 UTC 0 S 1";
    CHECK(select(Role::clock, "test.interactive/main") == Error::ok);
    CHECK(fs::create_directory(blocked));
    CHECK(select(Role::clock, stock) == Error::io_error);
    CHECK(target() == "test.interactive/main" && savedClock() == target());
    CHECK(core->runtime().scripted() && text() == "idle" + initial);
    CHECK(fs::remove(blocked));
    // Lua faces reserve only the right edge for the chooser.
    CHECK(delayedSwipe(244, 608, 85) && text().find("Циферблаты") != std::string::npos);
    CHECK(tap(31, 28) && text() == "idle" + initial);
    CHECK(delayedSwipe(243, 608, 85) && text().find("Включить экономию") != std::string::npos);
    CHECK(tap(31, 28));
    core->tick();
    CHECK(text() == "idle" + initial);
    CHECK(touch(down, 255, 100) && touch(InputKind::touch_move, 255, 140));
    at += 600;
    core->tick();
    CHECK(touch(up, 255, 140));
    core->tick();
    CHECK(text() == "idle" + initial);
    CHECK(touch(down, 120, 100));
    at += 620;
    core->tick();
    CHECK(touch(up, 120, 100));
    core->tick();
    CHECK(text() == "released" + initial);
    CHECK(touch(down, 255, 100));
    at += 600;
    CHECK(core->tick() && touch(up, 255, 100));
    CHECK(text().find("Циферблаты") != std::string::npos);
    CHECK(tap(140, 150) && text() == "snapshot 0" + initial);
    CHECK(!fs::exists(store / "app-test.interactive.kv"));
    const auto frozen = frame("script-before", false);
    CHECK(!frozen.empty());
    CHECK(setting("utc_offset", "180") == Error::ok);
    at += 60000;
    core->tick();
    // The Lua read, local time, date and offset must still describe the same instant.
    const auto updated = text();
    if (updated != "snapshot 0" + initial)
        std::cerr << "Preview after UTC change: " << updated << '\n';
    CHECK(frame("script-after", false) == frozen);
    CHECK(updated == "snapshot 0" + initial);
    CHECK(setting("show_seconds", "0") == Error::ok);
    CHECK(text() == "snapshot 0 22:13 14.11.2023 UTC 0 S 0");
    CHECK(tap(120, 100) && text().find("Циферблаты") != std::string::npos);
    CHECK(tap(140, 150) && text() == "snapshot 180 01:14 15.11.2023 UTC 180 S 0");
    CHECK(!frame("script-reopened", false).empty());
    CHECK(tap(120, 100) && tap(30, 28) && text() == "released 01:14 15.11.2023 UTC 180 S 0");
    CHECK(setting("utc_offset", "-90") == Error::ok);
    CHECK(text() == "released 20:44 14.11.2023 UTC -90 S 0");
#endif
    // A newly generated face must be selectable, including after a restart.
    CHECK(install(root / "starter.ignit"));
    CHECK(select(Role::clock, "demo.clock/main") == Error::ok);
    CHECK(target() == "demo.clock/main" && boot() && target() == "demo.clock/main");
    CHECK(install(root / "overflow.ignit"));
    const auto starter = text();
    CHECK(!starter.empty());
    CHECK(select(Role::clock, "test.overflow/face-0") == Error::quota_exceeded);
    CHECK(target() == "demo.clock/main" && savedClock() == target() && text() == starter);
    CHECK(select(Role::clock, stock) == Error::ok);
    // The preview can launch successfully but fail while expanding bindings.
    CHECK(hold());
    auto overflow = core->clockChooserState();
    CHECK(overflow);
    for (size_t i = 0; i < overflow->count && overflow->target != "test.overflow/face-0"; ++i) {
        CHECK(tap(252, 90));
        overflow = core->clockChooserState();
        CHECK(overflow);
    }
    CHECK(overflow->target == "test.overflow/face-0" && tap(140, 150));
    const auto fallbackLabels = text();
    const auto fallback = core->clockChooserState();
    CHECK(fallback && fallback->target == overflow->target && !fallback->preview &&
        !fallback->error.empty() && fallbackLabels.find(fallback->error) != std::string::npos);
    CHECK(tap(28, 28) && !core->clockChooserState());
    CHECK(setting("utc_offset", "60") == Error::ok);
    CHECK(setting("hour_format", "12") == Error::ok);
    CHECK(setting("date_format", "ymd") == Error::ok);
    CHECK(setting("show_seconds", "1") == Error::ok);
    Writer leap;
    leap.n(1709247600, 8); // 29 February 23:00 UTC, 1 March midnight locally.
    CHECK(call(Method::time_set, leap) == Error::ok);
    CHECK(text() == "2024-03-0112:00:00AM");
    CHECK(!frame("trusted-midnight", false).empty());
    CHECK(boot() && target() == stock);
    for (bool ru : {false, true}) {
        CHECK(select(Role::locale, ru ? "system.locale-ru/ru" : "system.locale/en") == Error::ok);
        const std::string warning = ru ? "Время неточное" : "Time approximate";
        CHECK(text() == "2024-03-0112:00:00AM" + warning);
        auto pixels = frame(ru ? "ru-approximate" : "en-approximate", false);
        CHECK(!pixels.empty());
        FlintRender::Canvas canvas(pixels.data(), 280, 240);
        CHECK(clearSparkCorners(canvas, pixels[0]));
        CHECK(setting("show_seconds", "0") == Error::ok);
        CHECK(text() == "2024-03-0112:00AM" + warning);
        CHECK(!frame(ru ? "ru-approximate-min" : "en-approximate-min", false).empty());
        CHECK(setting("show_seconds", "1") == Error::ok);
        CHECK(setting("utc_offset", "780") == Error::ok);
        CHECK(text() == "2024-03-0112:00:00PM" + warning);
        CHECK(!frame(ru ? "ru-approximate-pm" : "en-approximate-pm", false).empty());
        CHECK(setting("utc_offset", "60") == Error::ok);
    }
    CHECK(call(Method::time_set, leap) == Error::ok);
    CHECK(text() == "2024-03-0112:00:00AM");
    at += 1000;
    core->tick();
    CHECK(text() == "2024-03-0112:00:01AM");
    CHECK(hold());
    CHECK(tap(140, 150));
    const auto preview = frame("12h-midnight-preview", false);
    CHECK(!preview.empty() && text() == "2024-03-0112:00:01AM");
    CHECK(tap(120, 100) && tap(30, 28));
    CHECK(frame("12h-midnight", false) == preview);
    at += 12 * 3600000;
    core->tick();
    CHECK(text() == "2024-03-0112:00:01PM");
    CHECK(setting("power_profile", "watch_only") == Error::ok);
    CHECK(text() == "2024-03-0112:00PM");
    CHECK(setting("power_profile", "balanced") == Error::ok);
    CHECK(text() == "2024-03-0112:00:01PM");
    CHECK(setting("hour_format", "24") == Error::ok);
    CHECK(setting("date_format", "mdy") == Error::ok);
    CHECK(text() == "03/01/202412:00:01");
#ifdef FLINT_ENABLE_LUA
    fs::copy_file(root / "settings-probe.ignit", root / "factory/settings.ignit");
    CHECK(boot());
    const auto readFormats = [&] {
        return core->launch("system.settings", "main") == Error::ok ? text() : std::string{};
    };
    const auto cycle = [&](int key) {
        if (core->postInput({InputKind::release, key, core->runtime().generation()}) != Error::ok)
            return false;
        core->tick();
        return core->lastLogicError() == Error::ok;
    };
    CHECK(readFormats() == "24/mdy/monday");
    CHECK(cycle(1) && readFormats() == "12/mdy/monday");
    CHECK(cycle(2) && readFormats() == "12/ymd/monday");
    CHECK(cycle(3) && readFormats() == "12/ymd/sunday");
    CHECK(boot() && readFormats() == "12/ymd/sunday");
    const auto committed = readText(settingsFile, 8192);
    CHECK(fs::create_directory(blocked));
    CHECK(setting("date_format", "mdy") == Error::io_error);
    CHECK(readFormats() == "12/ymd/sunday" && readText(settingsFile, 8192) == committed);
    CHECK(fs::remove(blocked));
    CHECK(cycle(2) && readFormats() == "12/dmy/sunday");
    CHECK(cycle(2) && readFormats() == "12/mdy/sunday");
    CHECK(cycle(3) && readFormats() == "12/mdy/monday");
    CHECK(cycle(1) && readFormats() == "24/mdy/monday");

    // A user app can distinguish approximate time without a time.read grant.
    CHECK(core->launch("test.interactive", "denied") == Error::ok);
    CHECK(text() == std::to_string(unsigned(Error::permission_denied)));
    CHECK(setting("time_source", "rtc") == Error::invalid_argument);
    CHECK(core->launch("test.interactive", "source") == Error::ok);
    CHECK(text() == "checkpoint");
    uint64_t rtc{};
    platform.rtc_read = [&](uint64_t &utc) {
        utc = rtc;
        return rtc ? Error::ok : Error::source_unavailable;
    };
    platform.rtc_set = [](uint64_t, uint64_t &) { return Error::io_error; };
    CHECK(boot() && core->launch("test.interactive", "source") == Error::ok);
    CHECK(text() == "unset");
    const auto refreshSource = [&] {
        at += 100;
        core->tick();
        return text();
    };
    rtc = 1700000000;
    CHECK(refreshSource() == "rtc");
    // Companion is the current source even when the RTC write failed.
    CHECK(call(Method::time_set, leap) == Error::ok);
    CHECK(refreshSource() == "companion");
#endif
    std::cout << "Checked " << targets.size()
              << " clock faces, holds, previews, confirmation, persistence and recovery\n";
}
