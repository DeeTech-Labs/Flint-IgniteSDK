#include "clock_rig.h"
using namespace clock_tests;

int main(int argc, char **argv) {
    CHECK(argc == 5);
    Rig r{argv[1], argv[2], argv[4]};
    r.boot(0);
    auto &packages = r.core->packages();
    fs::copy_file(argv[3], packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "example.multi-screen");
    r.launch(id);
    const auto &runtime = r.core->runtime();
    const auto generation = runtime.generation();
    auto post = [&](InputKind kind, int16_t x, int16_t y, uint8_t pointer = 3) {
        CHECK(r.core->postInput({kind, 0, generation, x, y, pointer, r.at}) == Error::ok);
    };
    auto frame = [&](const std::string &text, const std::string &name = {}) {
        r.frame(text, name);
        CHECK(runtime.generation() == generation && runtime.nextWake() == UINT64_MAX);
        FlintRender::Scene scene;
        CHECK(r.core->scene(scene) == Error::ok);
        for (unsigned i = 0; i < scene.count; ++i) {
            const auto &op = scene.ops[i];
            if (op.kind == FlintRender::Text)
                CHECK(FlintRender::textWidth(op.font, scene.data + op.offset, op.length) <= op.w);
        }
        CHECK(runtime.logicPeak() + runtime.nativePeakEstimate() <= 48 * 1024);
        CHECK(runtime.diagnostic().instructions <= 4096);
    };

    for (bool ru : {false, true}) {
        const std::string lang = ru ? "ru-" : "en-";
        const auto title = ru ? "Шаги Ignite" : "Ignite Steps";
        if (ru) {
            r.input(InputKind::touch_down, 100, 80);
            r.russian();
            r.input(InputKind::touch_up, 100, 80);
        }
        frame(title);
        r.tap(120, 109); // Between cards.
        r.input(InputKind::touch_down, 100, 134);
        frame(title, lang + "pressed");
        r.input(InputKind::touch_cancel, 100, 134);
        r.input(InputKind::touch_up, 100, 134);
        frame(title);
        // A diagonal excursion or a small crossing of a card edge cancels
        // even if the last batched sample and release are inside again.
        for (auto y : {113, 135}) {
            post(InputKind::touch_down, 100, y);
            post(InputKind::touch_move, y == 113 ? 100 : 105, y == 113 ? 112 : 140);
            post(InputKind::touch_move, 100, y);
            post(InputKind::touch_up, 100, y);
            r.tick();
            frame(title);
        }
        r.input(InputKind::touch_down, 100, 80);
        r.input(InputKind::focus_lost, 0, 0);
        r.input(InputKind::focus_gained, 0, 0);
        r.input(InputKind::touch_up, 100, 80);
        frame(title);
        int y = 80;
        for (auto command : {"ignite init", "ignite build", "ignite run"}) {
            const auto index = std::to_string(1 + (y - 80) / 58);
            post(InputKind::touch_down, 100, y);
            post(InputKind::touch_down, 120, y, 4);
            post(InputKind::touch_up, 120, y, 4);
            r.tick();
            frame(title);
            post(InputKind::touch_up, 104, y + 4);
            r.tick();
            frame(command, lang + "detail-" + index);
            r.tap(100, y); // Hidden cards cannot intercept input.
            r.input(InputKind::touch_down, 30, 28);
            r.input(InputKind::touch_up, 39, 28);
            frame(command);
            r.tap(30, 28);
            frame(title, lang + "list-" + index);
            frame(index + " / 3");
            y += 58;
        }
    }
    std::cout << "Lua peak " << runtime.logicPeak() << ", native estimate "
              << runtime.nativePeakEstimate() << '\n';
    r.tap(30, 28);
    CHECK(runtime.manifest().id == "system.launcher");
}
