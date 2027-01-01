// Exercise physical contact semantics that the CLI scenario format cannot express.
#include "spark_screen.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <vector>

using namespace flint;
namespace fs = std::filesystem;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

// A high-water mark can include garbage that Lua reclaims on allocation.
// Exercise a full restore with 1 KiB less than the Spark Lua heap ceiling.
static void checkRestoreBudget(Core &core, const char *path, std::string_view language) {
    File file;
    Package package;
    CHECK(file.open(path));
    CHECK(package.open(file.source()) == Error::ok);
    const auto readSection = [&](uint32_t id) {
        Package::View view;
        CHECK(package.view(id, view) == Error::ok);
        Bytes bytes(view.info().size);
        CHECK(view.read(0, bytes) == Error::ok);
        return bytes;
    };
    const auto &component = core.runtime().component();
    const auto source = readSection(component.logicSection);
    const auto ui = readSection(component.section);
    FlintRender::Scene scene;
    CHECK(FlintRender::decode(ui.data(), ui.size(), scene));
    struct Context {
        Core &core;
        std::string_view language;
    } context{core, language};
    AppHost host;
    host.enabled = true;
    host.context = &context;
    host.call = [](void *p, AppService service, std::string_view key, std::string_view,
                    AppReply &out) {
        const auto &ctx = *static_cast<Context *>(p);
        if (service == AppService::locale)
            return out.assign(ctx.language);
        if (service == AppService::storage_get)
            return privateStorage(
                ctx.core.packages().root(), ctx.core.runtime().manifest(), service, key, {}, out);
        return service == AppService::timer ? Error::ok : Error::not_supported;
    };
    LuaApp app;
    const auto error = app.load({reinterpret_cast<const char *>(source.data()), source.size()},
        31 * 1024, 4096, scene, host);
    if (error != Error::ok)
        std::cerr << language << " restore failed " << int(error) << " "
                  << app.diagnostic().message.data() << " peak " << app.diagnostic().peak << '\n';
    CHECK(error == Error::ok);
    const auto values = app.values();
    CHECK(std::any_of(values.begin(), values.end(), [](const LuaValue &v) {
        return std::string_view(v.text.data(), v.length).find("8/8   01:00:01.34") !=
            std::string_view::npos;
    }));
}

int main(int argc, char **argv) {
    CHECK(argc == 6);
    const bool ru = std::string_view(argv[5]) == "ru";
    const auto output = fs::path(argv[4]) / argv[5];
    fs::create_directories(output);
    uint64_t now = 1000;
    Platform platform;
    platform.monotonic = [&] { return now; };
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    if (ru) {
        Session session{true, true, 6};
        Writer locale;
        locale.n(unsigned(Role::locale), 1);
        locale.text("system.locale-ru/ru");
        const auto reply = core.handle({Method::role_set, 1, false, locale.data}, session);
        CHECK(Reader{reply.payload}.n(2) == 0);
    }
    fs::copy_file(argv[3], core.packages().staging());
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    CHECK(id == "flint.stopwatch");
    const auto launch = [&] {
        const auto error = core.launch(id, "main");
        if (error != Error::ok)
            std::cerr << "Launch failed " << int(error) << " "
                      << core.runtime().diagnostic().message.data() << '\n';
        CHECK(error == Error::ok);
    };
    launch();
    const auto tick = [&] {
        core.tick();
        CHECK(core.lastLogicError() == Error::ok);
        CHECK(core.runtime().manifest().id == id);
    };
    const auto post = [&](InputKind kind, int x, int y, uint8_t pointer = 0) {
        CHECK(core.postInput({kind, 0, core.runtime().generation(), int16_t(x), int16_t(y), pointer,
                  now}) == Error::ok);
    };
    const auto tap = [&](int x, int y) {
        post(InputKind::touch_down, x, y);
        post(InputKind::touch_up, x, y);
        tick();
    };
    const auto frame = [&](const char *name, std::string_view expected) {
        FlintRender::Scene scene;
        CHECK(core.scene(scene) == Error::ok && scene.width == 280 && scene.height == 240);
        const std::string_view content(reinterpret_cast<const char *>(scene.data), scene.used);
        if (content.find(expected) == std::string_view::npos)
            std::cerr << name << " expected " << expected << " in " << content << '\n';
        CHECK(content.find(expected) != std::string_view::npos);
        std::vector<uint16_t> pixels(280 * 240);
        FlintRender::Canvas canvas(pixels.data(), 280, 240);
        core.paint(scene, canvas);
        CHECK(clearSparkCorners(canvas, scene.ops[0].color));
        std::ofstream file(output / (std::string(name) + ".ppm"), std::ios::binary);
        file << "P6\n280 240\n255\n";
        for (auto pixel : pixels) {
            const char rgb[]{char(((pixel >> 11) & 31) * 255 / 31),
                char(((pixel >> 5) & 63) * 255 / 63), char((pixel & 31) * 255 / 31)};
            file.write(rgb, 3);
        }
        CHECK(file);
        return FlintRender::pixelHash(canvas);
    };
    using enum InputKind;
    const auto idle = frame("idle", ru ? "Секундомер" : "Stopwatch");
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    tap(143, 190); // The gap between the two buttons cannot start a run.
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    post(touch_down, 144, 190);
    tick();
    CHECK(frame("pressed", "00:00") != idle);
    post(touch_cancel, 144, 190);
    post(touch_up, 200, 190);
    post(touch_down, 200, 190);
    post(touch_move, 210, 190);
    post(touch_up, 200, 190);
    tick();
    CHECK(frame("cancelled", "00:00") == idle);
    post(touch_down, 200, 190);
    post(touch_up, 200, 190, 1);
    post(focus_lost, 0, 0);
    post(focus_gained, 0, 0);
    post(touch_up, 200, 190);
    tick();
    CHECK(frame("focus", "00:00") == idle);

    // Two taps delivered in one tick must still be separated by the release timestamps.
    post(touch_down, 200, 190);
    post(touch_up, 200, 190);
    now += 12345;
    tap(70, 190);
    frame("running", "1/1   00:12.34");
    CHECK(core.runtime().nextWake() != UINT64_MAX);
    now += 3123;
    tap(200, 190);
    const auto paused = frame("paused", ru ? "Сохранить" : "Save");
    post(touch_down, 198, 28);
    tick();
    CHECK(frame("save-down", "00:15") != paused);
    post(touch_cancel, 198, 28);
    tick();
    CHECK(frame("save-cancelled", "00:15") == paused);
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    now += 10000;
    tap(200, 190);
    now += 1000;
    tap(70, 190);
    frame("second", "2/2   00:04.12");
    tap(140, 140);
    frame("first", "1/2   00:12.34");
    now += 1508;
    tap(200, 190);
    tap(200, 25);
    const auto saved = frame("saved", ru ? "Сохранено" : "Saved");
    tap(70, 190);
    CHECK(frame("reset", "00:00") == idle);
    launch();
    frame("restored", "2/2   00:04.12");
    tap(140, 140);
    CHECK(frame("recalled", "00:17") == saved);

    // A failed replacement must not be reported as successful or replace the older run.
    tap(200, 190);
    now += 1200;
    tap(200, 190);
    auto blocker = fs::path(argv[1]) / "app-flint.stopwatch.kv.tmp";
    fs::create_directory(blocker);
    tap(200, 25);
    frame("failed", ru ? "Сбой записи" : "Save failed");
    fs::remove(blocker);
    launch();
    frame("preserved", "00:17");
    tap(70, 190);
    tap(200, 190);
    // Fill the 16-event input queue with eight laps, then repeat with focused keys.
    for (int i = 0; i < 8; ++i) {
        now += 3601345;
        post(touch_down, 70, 190);
        post(touch_up, 70, 190);
    }
    tick();
    for (int i = 0; i < 16; ++i)
        post(press, 0, 0);
    tick();
    now += 3601345;
    tap(70, 190);
    frame("full", "8/8   01:00:01.34");
    tap(200, 190);
    tap(200, 25);
    launch();
    frame("full-restored", "8/8   01:00:01.34");
    checkRestoreBudget(core, argv[3], argv[5]);
    tap(200, 190);
    now += 360000000;
    tick();
    const auto limit = frame("limit", ru ? "99ч" : "99h");
    post(touch_down, 206, 190);
    tick();
    CHECK(frame("limit-pressed", "59:59") == limit);
    post(touch_up, 206, 190);
    tick();
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    tap(70, 190);
    tap(200, 190);
    now += 333;
    tick();
    // The host can advance beyond the signed range of App API time reads.
    now = uint64_t(INT64_MAX) + 1;
    tick();
    frame("clock-error", ru ? "Сбой часов" : "Clock error");
}
