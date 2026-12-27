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
static bool image(Core &core, const std::filesystem::path &path) {
    FlintRender::Scene scene;
    const auto err = core.scene(scene);
    if (err != Error::ok) {
        std::cerr << "scene error " << int(err) << '\n';
        return false;
    }
    std::vector<uint16_t> pixels(280 * 240);
    FlintRender::Canvas canvas(pixels.data(), 280, 240);
    core.paint(scene, canvas);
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
int main(int argc, char **argv) {
    CHECK(argc == 4);
    uint64_t now = 1000;
    bool radio = true;
    Platform p;
    p.monotonic = [&] { return now; };
    p.power_on = true;
    p.system_ui = true;
    p.capabilities |= CapBlePolicy;
    p.ble_check = [](bool) { return Error::ok; };
    p.ble_apply = [&](bool enabled) { radio = enabled; };
    Core core(argv[1], argv[2], p);
    CHECK(core.begin() == Error::ok);
    const std::filesystem::path output(argv[3]);
    std::filesystem::create_directories(output);
    CHECK(core.runtime().manifest().id == "system.boot");
    CHECK(image(core, output / "boot-00.ppm"));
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
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 190, 120));
    CHECK(image(core, output / "edge-01.ppm"));
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(touch(InputKind::touch_down, 50, 90, 1)); // A second pointer cannot take over.
    CHECK(touch(InputKind::touch_move, 90, 120));
    CHECK(image(core, output / "edge-02.ppm"));
    CHECK(touch(InputKind::touch_up, 90, 120));
    for (int i = 0; i < 12; ++i) {
        frames(1);
        CHECK(image(core, output / ("edge-settle-0" + std::to_string(i) + ".ppm")));
    }
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(image(core, output / "apps.ppm"));
    // Drag does not activate a tile; release transfers its velocity to the scroll controller.
    CHECK(touch(InputKind::touch_down, 70, 200));
    CHECK(touch(InputKind::touch_move, 70, 76));
    CHECK(image(core, output / "apps-drag.ppm"));
    CHECK(touch(InputKind::touch_up, 70, 76));
    for (int i = 0; i < 12; ++i) {
        frames(1);
        CHECK(image(core, output / ("apps-inertia-" + std::to_string(i) + ".ppm")));
    }
    CHECK(core.runtime().manifest().id == "system.launcher");
    const auto before = position(core, 124, 82);
    CHECK(touch(InputKind::touch_down, 70, 120));
    CHECK(position(core, 124, 82) == before); // Regrab cannot jump the list.
    CHECK(touch(InputKind::touch_cancel, 70, 120));
    frames(20);
    // Header back target is 56x56.
    CHECK(touch(InputKind::touch_down, 24, 24));
    CHECK(touch(InputKind::touch_up, 24, 24));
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
    frames(1);
    CHECK(touch(InputKind::touch_down, 80, 120));
    CHECK(touch(InputKind::touch_move, 240, 120));
    CHECK(touch(InputKind::touch_up, 240, 120));
    frames(5);
    CHECK(core.runtime().manifest().id == "system.clock");
    // Settings is a tile in the Apps panel, never a second watchface shortcut.
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 80, 120));
    CHECK(touch(InputKind::touch_up, 80, 120));
    frames(12);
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
    CHECK(core.postInput({InputKind::rotate, int32_t(settingsIndex), core.runtime().generation()}) == Error::ok);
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
    CHECK(settingsX >= 0 && settingsY >= 56 && settingsY < 240);
    CHECK(touch(InputKind::touch_down, settingsX, settingsY));
    CHECK(touch(InputKind::touch_up, settingsX, settingsY));
    CHECK(core.runtime().manifest().id == "system.settings");
    CHECK(image(core, output / "settings.ppm"));
    // Neither cancellation nor a small slide across the two UTC buttons may change a setting.
    CHECK(touch(InputKind::touch_down, 230, 78));
    CHECK(touch(InputKind::touch_cancel, 230, 78));
    CHECK(radio);
    CHECK(touch(InputKind::touch_down, 201, 124));
    CHECK(touch(InputKind::touch_up, 207, 124));
    frames(1);
    CHECK(text(core).find("+03:00") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 180, 124));
    CHECK(touch(InputKind::touch_up, 180, 124));
    frames(1);
    CHECK(text(core).find("+02:45") != std::string::npos);
    CHECK(touch(InputKind::touch_down, 234, 124));
    CHECK(touch(InputKind::touch_up, 234, 124));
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
        for (const auto kind : {InputKind::touch_down, InputKind::touch_up}) {
            now += 16;
            CHECK(disabled.postInput({kind, 0, disabled.runtime().generation(), 230, 78, 0, now}) ==
                Error::ok);
            disabled.tick();
            CHECK(disabled.lastLogicError() == Error::ok && text(disabled) == original);
        }
    }
    CHECK(touch(InputKind::touch_down, 230, 78));
    CHECK(touch(InputKind::touch_up, 230, 78));
    CHECK(!radio);
    frames(1);
    CHECK(image(core, output / "settings-radio-off.ppm"));
    CHECK(touch(InputKind::touch_down, 234, 124));
    CHECK(touch(InputKind::touch_up, 234, 124));
    frames(1);
    CHECK(text(core).find("+03:15") != std::string::npos);
    CHECK(image(core, output / "settings-all-controls.ppm"));
    CHECK(touch(InputKind::touch_down, 230, 216));
    CHECK(touch(InputKind::touch_up, 230, 216));
    frames(1);
    Session session{true, true, 6};
    const auto settings = core.handle({Method::settings_get, 1, false, {}}, session);
    Reader r{settings.payload};
    CHECK(r.n(2) == 0);
    const auto count = r.n(2);
    bool reduced = false;
    for (unsigned i = 0; i < count; ++i) {
        const auto k = r.text(64), v = r.text(192);
        if (k == "reduce_motion")
            reduced = v == "1";
    }
    CHECK(reduced && r.done());
    CHECK(touch(InputKind::touch_down, 24, 24));
    CHECK(touch(InputKind::touch_up, 24, 24));
    CHECK(touch(InputKind::touch_down, 268, 120));
    CHECK(touch(InputKind::touch_move, 80, 120));
    CHECK(touch(InputKind::touch_up, 80, 120));
    CHECK(core.runtime().manifest().id ==
        "system.launcher"); // Reduced motion commits immediately on release.
    CHECK(touch(InputKind::touch_down, 24, 24));
    CHECK(touch(InputKind::touch_up, 24, 24));
    CHECK(core.runtime().manifest().id == "system.clock");

    // A tap and even a fast 11 px wobble must leave the declarative clock untouched.
    const auto clockText = text(core);
    CHECK(!clockText.empty());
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

    // The first move can already cross the commit distance. No edge hit is required.
    CHECK(touch(InputKind::touch_down, 140, 120));
    CHECK(touch(InputKind::touch_move, 65, 122));
    CHECK(core.runtime().manifest().id == "system.clock");
    // The same preview follows changes to the active locale during the drag.
    CHECK(text(core).find("Apps") != std::string::npos);
    Writer locale;
    locale.n(unsigned(Role::locale), 1);
    locale.text("system.locale-ru/ru");
    const auto changed = core.handle({Method::role_set, 1, false, locale.data}, session);
    CHECK(Reader{changed.payload}.n(2) == 0);
    CHECK(text(core).find("Приложения") != std::string::npos);
    now += 100; // Settle velocity so only the original down-to-up distance counts.
    CHECK(touch(InputKind::touch_up, 65, 122));
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(touch(InputKind::touch_down, 24, 24));
    CHECK(touch(InputKind::touch_up, 24, 24));
    CHECK(core.runtime().manifest().id == "system.clock");

    const auto hostilePath = std::filesystem::path(argv[1]).parent_path() / "hostile.ignit";
    std::ifstream hostileFile(hostilePath, std::ios::binary);
    Bytes hostile{std::istreambuf_iterator<char>(hostileFile), {}};
    CHECK(!hostile.empty() && writeAtomic(core.packages().staging(), hostile));
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(text(core).find("Init:6") != std::string::npos); // No launch from load/update callbacks.
    CHECK(touch(InputKind::touch_up, 100, 100));
    CHECK(text(core).find("Action:5") != std::string::npos &&
        !radio); // Factory role spoofing is denied.

    // A user-installed package follows every factory tile, outside the initial window.
    // Its claimed role cannot inherit a localized factory label or survive removal.
    CHECK(core.launch("system.launcher", "main") == Error::ok);
    core.tick();
    CHECK(core.postInput({InputKind::rotate, 100, core.runtime().generation()}) == Error::ok);
    core.tick();
    CHECK(text(core).find("Hostile") != std::string::npos);
    CHECK(core.packages().remove(id) == Error::ok);
    core.tick();
    CHECK(text(core).find("Hostile") == std::string::npos);
    std::cout << "Animated boot, edge tracking/cancellation/reversal, touch tiles, inertial "
                 "scrolling, settings and reduced motion passed\n";
}
