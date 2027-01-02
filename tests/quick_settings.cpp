#include "spark_screen.h"
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <flint/sensor_simulation.h>
#include <fstream>
#include <iostream>
#include <vector>

using namespace flint;
namespace fs = std::filesystem;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __LINE__ << ": " #condition "\n";                                         \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

static std::string text(Core &core) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok);
    std::string result;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::Text)
            result.append(reinterpret_cast<const char *>(scene.data + op.offset), op.length);
    }
    return result;
}

static void capture(Core &core, const fs::path &path) {
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok && scene.width == 280 && scene.height == 240);
    CHECK(scene.count <= FlintRender::MaxOps && scene.used <= FlintRender::MaxData);
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind == FlintRender::Text && (op.extra & FlintRender::TextBox))
            CHECK(FlintRender::textWidth(op.font, scene.data + op.offset, op.length) <= op.w);
    }
    std::vector<uint16_t> pixels(280 * 240);
    FlintRender::Canvas canvas(pixels.data(), 280, 240);
    core.paint(scene, canvas);
    CHECK(clearSparkCorners(canvas, scene.ops[0].color));
    std::ofstream out(path, std::ios::binary);
    out << "P6\n280 240\n255\n";
    for (auto pixel : pixels) {
        out.put(char((pixel >> 11) * 255 / 31));
        out.put(char(((pixel >> 5) & 63) * 255 / 63));
        out.put(char((pixel & 31) * 255 / 31));
    }
    out.close();
    CHECK(out);
}

static Values settings(Core &core) {
    Session owner{true, true, 7};
    const auto reply = core.handle({Method::settings_get, 1, false, {}}, owner);
    Reader reader{reply.payload};
    CHECK(reader.n(2) == 0);
    const auto count = reader.n(2);
    Values result;
    for (unsigned i = 0; i < count; ++i) {
        auto key = reader.text();
        result.emplace(key, reader.text());
    }
    CHECK(reader.done());
    return result;
}

static void input(Core &core, InputKind kind, int x, int y, uint8_t pointer = 0) {
    CHECK(core.postInput({kind, 0, core.runtime().generation(), int16_t(x), int16_t(y), pointer}) ==
        Error::ok);
}
static void tap(Core &core, int x, int y) {
    input(core, InputKind::touch_down, x, y);
    input(core, InputKind::touch_up, x, y);
    core.tick();
}
static void swipe(Core &core, int x, int y, int endX, int endY) {
    input(core, InputKind::touch_down, x, y);
    input(core, InputKind::touch_up, endX, endY);
    core.tick();
}
static void openPanel(Core &core) {
    input(core, InputKind::touch_down, 142, 10);
    input(core, InputKind::touch_move, 145, 36);
    input(core, InputKind::touch_up, 150, 90);
    CHECK(core.tick());
    CHECK(text(core).find("Brightness") != std::string::npos);
}

int main(int argc, char **argv) {
    CHECK(argc == 4);
    const fs::path store = argv[1], output = argv[3];
    fs::create_directories(output);
    uint64_t now = 1000;
    Platform p;
    p.system_ui = true;
    p.monotonic = [&] { return now; };
    unsigned brightness = 0, changes = 0;
    bool muted = false, failMute = false, failLevel = false, rejected = false;
    p.brightness_apply = [&](unsigned percent) {
        ++changes;
        if (failLevel)
            return Error::io_error;
        brightness = percent;
        return Error::ok;
    };
    p.mute_apply = [&](bool silent) {
        if (failMute)
            return Error::io_error;
        muted = silent;
        return Error::ok;
    };
    Platform::PairingPrompt prompt;
    p.pairing_prompt = [&] { return prompt; };
    p.pairing = [&](std::string_view command) {
        rejected = command == "reject";
        return Bytes{};
    };
    sensors::Simulation light;
    sensors::Source source;
    source.id = 1;
    source.channels = sensors::bit(sensors::Channel::ambient_light);
    CHECK(light.add(source) == Error::ok);
    p.sensors = &light;
    Core core((store / "live").string(), argv[2], p);
    CHECK(core.begin() == Error::ok);
    core.tick();
    const auto face = text(core);
    const auto generation = core.runtime().generation();
    CHECK(brightness == 100 && !muted && !face.empty());
#ifdef FLINT_ENABLE_LUA
    swipe(core, 140, 28, 140, 180);
    CHECK(text(core) == face);
#endif
    swipe(core, 140, 27, 140, 74); // Short by one pixel.
    swipe(core, 140, 27, 175, 75); // Diagonal.
    input(core, InputKind::touch_down, 130, 8);
    input(core, InputKind::touch_move, 130, 100);
    input(core, InputKind::touch_up, 130, 15);
    for (const auto kind : {InputKind::touch_cancel, InputKind::focus_lost}) {
        input(core, InputKind::touch_down, 100, 5);
        input(core, kind, 100, 60);
        const auto result = core.postInput({InputKind::touch_up, 0, generation, 100, 90});
        CHECK(result == Error::ok || result == Error::not_supported);
        core.tick();
        CHECK(text(core) == face);
    }
    CHECK(core.postInput({InputKind::touch_down, 0, generation - 1, 80, 5}) == Error::stale_handle);
    input(core, InputKind::touch_down, 140, 27, 2);
    input(core, InputKind::touch_up, 140, 90, 1);
    core.tick();
    CHECK(text(core) == face);
    input(core, InputKind::touch_up, 140, 75, 2);
    CHECK(core.nextWake() == now && core.tick());
    CHECK(text(core).find("100%") != std::string::npos);
    CHECK(text(core).find("Auto") != std::string::npos);
    capture(core, output / "en.ppm");
    // The entire 58x56 header target is separate from the auto-brightness card.
    tap(core, 57, 56);
    tap(core, 58, 55);
    tap(core, 196, 55);
    CHECK(text(core).find("Brightness") != std::string::npos);
    CHECK(settings(core).at("brightness_mode") == "manual");
    swipe(core, 57, 55, 57, 56);
    CHECK(text(core).find("Brightness") != std::string::npos);
    tap(core, 57, 55);
    CHECK(text(core) == face);
    openPanel(core);
    input(core, InputKind::touch_down, 74, 180, 1);
    capture(core, output / "sound-pressed.ppm");
    input(core, InputKind::touch_up, 74, 180, 2);
    CHECK(core.postInput({InputKind::touch_up, 0, generation, 74, 180, 1, now - 1}) ==
        Error::invalid_argument);
    CHECK(core.postInput({InputKind::touch_up, 0, generation, 74, 180, 1, now + 1}) ==
        Error::invalid_argument);
    input(core, InputKind::touch_cancel, 74, 180, 1);
    core.tick();
    CHECK(!muted);

    // Preview only while dragging, including a cancelled release or a change of target.
    input(core, InputKind::touch_down, 32, 110);
    input(core, InputKind::touch_move, 140, 110);
    CHECK(core.tick() && text(core).find("53%") != std::string::npos);
    CHECK(changes == 1 && settings(core).at("brightness_manual") == "100");
    input(core, InputKind::touch_cancel, 140, 110);
    input(core, InputKind::touch_up, 140, 110);
    core.tick();
    CHECK(text(core).find("100%") != std::string::npos);
    swipe(core, 55, 110, 75, 155);
    CHECK(settings(core).at("brightness_manual") == "100" && !muted);
    tap(core, 12, 110);
    CHECK(settings(core).at("brightness_manual") == "5");
    now += 1000;
    core.tick();
    CHECK(brightness == 5);
    tap(core, 267, 110);
    now += 1000;
    core.tick();
    CHECK(brightness == 100);
    tap(core, 196, 56);
    CHECK(settings(core).at("brightness_mode") == "automatic");
    now += 1000;
    core.tick();
    CHECK(brightness == 95);
    capture(core, output / "automatic.ppm");
    tap(core, 224, 75);
    CHECK(settings(core).at("brightness_mode") == "manual");
    now += 1000;
    core.tick();
    CHECK(brightness == 100);
    tap(core, 224, 75);
    const auto block = store / "live/settings.bin.tmp";
    CHECK(fs::create_directory(block));
    tap(core, 140, 110);
    CHECK(settings(core).at("brightness_mode") == "automatic");
    CHECK(settings(core).at("brightness_manual") == "100");
    CHECK(text(core).find("Action failed") != std::string::npos);
    CHECK(fs::remove(block));
    swipe(core, 220, 100, 140, 120);
    CHECK(settings(core).at("brightness_mode") == "manual");
    failLevel = true;
    now += 1000;
    CHECK(core.tick());
    CHECK(brightness == 100 && text(core).find("Action failed") != std::string::npos);
    failLevel = false;
    now += 1000;
    CHECK(core.tick() && brightness == 53);
    CHECK(text(core).find("53%") != std::string::npos);
    // Returning to the last acknowledged level must clear a later failed attempt too.
    failLevel = true;
    tap(core, 32, 110);
    now += 1000;
    core.tick();
    CHECK(text(core).find("Action failed") != std::string::npos);
    failLevel = false;
    tap(core, 140, 110);
    now += 1000;
    core.tick();
    CHECK(text(core).find("53%") != std::string::npos);

    const auto profile = [&](std::string_view name) {
        Writer w;
        w.text("power_profile");
        w.text(name);
        Session owner{true, true, 7};
        const auto reply = core.handle({Method::settings_set, 1, false, w.data}, owner);
        CHECK(Reader{reply.payload}.n(2) == 0);
        core.tick();
    };
    profile("economy");
    CHECK(brightness == 40 && text(core).find("Max 40%40%") != std::string::npos);
    capture(core, output / "economy.ppm");
    CHECK(settings(core).at("brightness_manual") == "53");
    input(core, InputKind::touch_down, 248, 110);
    CHECK(text(core).find("Max 40%100%") != std::string::npos);
    input(core, InputKind::touch_cancel, 248, 110);
    failLevel = true;
    profile("night");
    CHECK(brightness == 40 && text(core).find("Action failed") != std::string::npos);
    const auto failedCalls = changes;
    failLevel = false;
    now += 999;
    core.tick();
    CHECK(changes == failedCalls);
    ++now;
    core.tick();
    CHECK(brightness == 10 && text(core).find("10%") != std::string::npos);
    const auto nightSlider = [&](const std::string &language, const std::string &label) {
        const auto checkFrame = [&](int percent, int thumbCenter, const char *state) {
            FlintRender::Scene scene;
            CHECK(core.scene(scene) == Error::ok);
            CHECK(text(core).find(label + std::to_string(percent) + "%") != std::string::npos);
            const auto &thumb = scene.ops[12];
            CHECK(thumb.x + thumb.w / 2 == thumbCenter);
            capture(core, output / (language + "-night-" + state + ".ppm"));
            CHECK(brightness == 10);
        };
        input(core, InputKind::touch_down, 248, 110);
        checkFrame(100, 248, "held-100");
        input(core, InputKind::touch_up, 248, 110);
        core.tick();
        CHECK(settings(core).at("brightness_manual") == "100");
        checkFrame(10, 43, "released-100");
        input(core, InputKind::touch_down, 248, 110);
        input(core, InputKind::touch_move, 140, 110);
        checkFrame(53, 141, "held-53");
        input(core, InputKind::touch_up, 140, 110);
        core.tick();
        CHECK(settings(core).at("brightness_manual") == "53");
        checkFrame(10, 43, "released-53");
    };
    nightSlider("en", "Max 10%");
    profile("balanced");
    CHECK(text(core).find("10%") != std::string::npos); // Last acknowledged until the next write.
    now += 1000;
    core.tick();
    CHECK(brightness == 53 && text(core).find("53%") != std::string::npos);

    swipe(core, 74, 180, 207, 180);
    CHECK(!muted && core.runtime().generation() == generation);
    input(core, InputKind::touch_down, 74, 180);
    input(core, InputKind::touch_move, 74, 155);
    input(core, InputKind::touch_up, 74, 180);
    core.tick();
    CHECK(!muted);
    failMute = true;
    tap(core, 74, 180);
    CHECK(!muted && settings(core).at("audio_muted") == "1");
    CHECK(text(core).find("Error") != std::string::npos);
    failMute = false;
    tap(core, 74, 180);
    CHECK(muted && text(core).find("Silent") != std::string::npos);
    capture(core, output / "silent.ppm");
    tap(core, 33, 29);
    CHECK(text(core) == face);
    openPanel(core);
    swipe(core, 74, 180, 74, 98);
    CHECK(muted && text(core) == face);

    // If the prompt arrives before dispatch, it takes precedence over a completed tap.
    openPanel(core);
    input(core, InputKind::touch_down, 74, 180);
    input(core, InputKind::touch_up, 74, 180);
    prompt.code = 123456;
    core.tick();
    CHECK(text(core).find("123456") != std::string::npos && muted);
    swipe(core, 140, 5, 140, 110);
    CHECK(text(core).find("123456") != std::string::npos && !rejected);
    tap(core, 140, 200);
    CHECK(rejected);
    prompt.code = -1;
    core.tick();
    CHECK(text(core) == face);

    openPanel(core);
    tap(core, 74, 180);
    CHECK(!muted && text(core).find("Sound on") != std::string::npos);
    tap(core, 74, 180);
    CHECK(muted);
    // Receiving a package cancels the panel's uncommitted gesture.
    input(core, InputKind::touch_down, 74, 180);
    Session installer{true, true, 8};
    Writer transfer;
    transfer.n(1024);
    transfer.text(std::string(64, 'a'));
    const auto reply = core.handle({Method::install_begin, 1, false, transfer.data}, installer);
    CHECK(Reader{reply.payload}.n(2) == 0);
    input(core, InputKind::touch_up, 74, 180);
    core.tick();
    CHECK(muted && text(core).find("Receiving") != std::string::npos);
    tap(core, 140, 200);
    CHECK(text(core) == face);
    openPanel(core);
    tap(core, 205, 180);
#ifdef FLINT_ENABLE_LUA
    CHECK(core.runtime().manifest().id == "system.settings");
    tap(core, 28, 30);
    CHECK(core.runtime().manifest().id == "system.clock");
    swipe(core, 160, 12, 30, 13);
    now += 1100;
    core.tick();
    CHECK(core.runtime().manifest().id == "system.launcher");
    CHECK(core.launch("system.clock", "main") == Error::ok);
    openPanel(core);
#else
    CHECK(text(core).find("Brightness") != std::string::npos);
#endif
    Session session{true, true, 5};
    Writer locale;
    locale.n(unsigned(Role::locale), 1);
    locale.text("system.locale-ru/ru");
    auto response = core.handle({Method::role_set, 1, false, locale.data}, session);
    CHECK(Reader{response.payload}.n(2) == 0);
    CHECK(text(core).find("Без звука") != std::string::npos);
    capture(core, output / "ru.ppm");
    profile("night");
    nightSlider("ru", "До 10%");
    profile("balanced");
    now += 1000;
    core.tick();
    input(core, InputKind::touch_down, 75, 180);
    capture(core, output / "silent-pressed.ppm");
    input(core, InputKind::focus_lost, 75, 180);
    CHECK(muted && text(core).find("Яркость") == std::string::npos);

    p.sensors = nullptr;
    brightness = 0;
    muted = false;
    Core restored((store / "live").string(), argv[2], p);
    CHECK(restored.begin() == Error::ok && muted && brightness == 53);
    swipe(restored, 130, 5, 130, 110);
    CHECK(text(restored).find("Авто") == std::string::npos);
    capture(restored, output / "manual.ppm");
    p.mute_apply = {};
    p.brightness_apply = {};
    Core limited((store / "limited").string(), argv[2], p);
    CHECK(limited.begin() == Error::ok);
    openPanel(limited);
    tap(limited, 32, 110);
    tap(limited, 74, 180);
    CHECK(text(limited).find("No audio") != std::string::npos);
    CHECK(text(limited).find('%') == std::string::npos);
    capture(limited, output / "limited.ppm");
    CHECK(limited.launch("system.clock", "main") == Error::ok);
    CHECK(text(limited).find("Brightness") == std::string::npos);
#ifdef FLINT_ENABLE_LUA
    CHECK(limited.launch("test.face", "main") == Error::ok);
    tap(limited, 100, 14);
    CHECK(text(limited) == "1/1");
    swipe(limited, 100, 28, 100, 130);
    CHECK(text(limited) == "2/2");
    openPanel(limited);
    tap(limited, 30, 30);
    CHECK(text(limited) == "2/2");
    p.system_ui = false;
    Core headless((store / "headless").string(), argv[2], p);
    CHECK(headless.begin() == Error::ok);
    swipe(headless, 140, 5, 140, 120);
    CHECK(text(headless) == face);
#endif
    std::cout << "Quick panel, gestures, persistence, hardware errors and pairing passed\n";
}
