// The CLI scenario format has no pointer coordinates. Feed real contacts to Core
// and return the resolved display text to the Python test after each checkpoint.
#include "spark_screen.h"
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <vector>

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
    CHECK(argc == 5);
    uint64_t now = 1000;
    Platform platform;
    platform.build_id = "calculator-test";
    platform.monotonic = [&] { return now; };
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    fs::copy_file(argv[3], core.packages().staging());
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    CHECK(id == "flint.calculator");
    CHECK(core.launch(id, "main") == Error::ok);
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    FlintRender::Scene previous;
    std::vector<uint16_t> incremental(280 * 240);
    std::string command;
    while (std::cin >> command) {
        if (command == "display" || command == "frame") {
            FlintRender::Scene scene;
            CHECK(core.scene(scene) == Error::ok);
            CHECK(scene.width == 280 && scene.height == 240);
            CHECK(scene.count <= FlintRender::MaxOps && scene.used <= FlintRender::MaxData);
            if (command == "display") {
                for (unsigned i = 0; i < scene.count; ++i) {
                    const auto &op = scene.ops[i];
                    if (op.kind == FlintRender::Text && op.y < 48)
                        std::cout.write(
                            reinterpret_cast<const char *>(scene.data + op.offset), op.length);
                }
                std::cout << '\n';
                continue;
            }
            unsigned index;
            CHECK(std::cin >> index);
            std::vector<uint16_t> pixels(280 * 240);
            FlintRender::Canvas canvas(pixels.data(), 280, 240);
            core.paint(scene, canvas);
            CHECK(clearSparkCorners(canvas, scene.ops[0].color, 2));
            FlintRender::Canvas partial(incremental.data(), 280, 240);
            partial.clip = FlintRender::dirty(previous, scene);
            if (index > 0 && index <= 19)
                CHECK(partial.clip.h < 240);
            core.paint(scene, partial);
            CHECK(incremental == pixels);
            previous = scene;
            std::ofstream out(
                fs::path(argv[4]) / (std::to_string(index) + ".ppm"), std::ios::binary);
            out << "P6\n280 240\n255\n";
            for (auto pixel : pixels) {
                out.put(char((pixel >> 11) * 255 / 31));
                out.put(char(((pixel >> 5) & 63) * 255 / 63));
                out.put(char((pixel & 31) * 255 / 31));
            }
            out.close();
            CHECK(out);
        } else if (command == "pause") {
            CHECK(core.runtime().suspend() == Error::ok);
            CHECK(core.runtime().resume() == Error::ok);
        } else if (command == "russian") {
            Session session{true, true, 1};
            Writer locale;
            locale.n(unsigned(Role::locale), 1);
            locale.text("system.locale-ru/ru");
            const auto reply = core.handle({Method::role_set, 1, false, locale.data}, session);
            CHECK(Reader{reply.payload}.n(2) == 0);
        } else {
            InputEvent event{};
            unsigned pointer;
            CHECK(std::cin >> event.x >> event.y >> pointer);
            CHECK(pointer <= 15);
            event.pointer = uint8_t(pointer);
            event.at = now += 16;
            event.generation = core.runtime().generation();
            for (auto kind : {InputKind::touch_down, InputKind::touch_move, InputKind::touch_up,
                     InputKind::touch_cancel, InputKind::focus_lost, InputKind::focus_gained}) {
                if (inputName(kind) == command)
                    event.kind = kind;
            }
            CHECK(event.kind != InputKind::press);
            CHECK(core.postInput(event) == Error::ok);
            core.tick();
            CHECK(core.lastLogicError() == Error::ok);
        }
    }
    CHECK(std::cin.eof());
    std::cerr << "Lua peak bytes: " << core.runtime().logicPeak() << '\n';
}
