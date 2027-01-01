// The CLI scenario schema has neither wall-clock controls nor pointer coordinates.
// Drive the installed app through Core, using the protocol for time, offset and locale.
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
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    uint64_t now = 1000;
    Platform platform;
    platform.build_id = "calendar-test";
    platform.monotonic = [&] { return now; };
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    fs::copy_file(argv[3], core.packages().staging());
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    CHECK(id == "flint.calendar");
    CHECK(core.launch(id, "main") == Error::ok);

    Session session{true, true, 1};
    const auto apply = [&](Method method, Writer &writer) {
        auto reply = core.handle({method, 1, false, writer.data}, session);
        return Reader{reply.payload}.n(2) == 0;
    };
    unsigned maxData = 0;
    size_t peak = core.runtime().logicPeak();
    uint32_t instructions = core.runtime().diagnostic().instructions;
    FlintRender::Scene previous;
    std::vector<uint16_t> incremental(280 * 240);
    std::string command;
    while (std::cin >> command) {
        if (command == "view" || command == "frame") {
            FlintRender::Scene scene;
            CHECK(core.scene(scene) == Error::ok);
            CHECK(scene.width == 280 && scene.height == 240);
            CHECK(scene.count <= FlintRender::MaxOps && scene.used <= FlintRender::MaxData);
            maxData = std::max(maxData, unsigned(scene.used));
            if (command == "view") {
                int x = -1, y = -1;
                for (unsigned i = 0; i < scene.count; ++i) {
                    const auto &op = scene.ops[i];
                    if (op.kind == FlintRender::Text) {
                        if (op.y == 26) {
                            // Leave the two arrow buttons clear, including the longest title.
                            const auto bounds = FlintRender::bounds(scene, op);
                            CHECK(bounds.x >= 52 && bounds.x + bounds.w <= 228);
                        }
                        std::cout.write(
                            reinterpret_cast<const char *>(scene.data + op.offset), op.length);
                        std::cout << '|';
                    } else if (op.kind == FlintRender::Rounded && op.w == 32 && op.h == 24) {
                        x = op.x + 16;
                        y = op.y + 12;
                    }
                }
                std::cout << x << '|' << y << '\n';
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
        } else if (command == "time") {
            uint64_t epoch;
            CHECK(std::cin >> epoch);
            Writer writer;
            writer.n(epoch, 8);
            CHECK(apply(Method::time_set, writer));
        } else if (command == "offset" || command == "locale") {
            std::string value;
            CHECK(std::cin >> value);
            Writer writer;
            if (command == "offset") {
                writer.text("utc_offset");
                writer.text(value);
                CHECK(apply(Method::settings_set, writer));
            } else {
                writer.n(unsigned(Role::locale), 1);
                writer.text(value == "ru" ? "system.locale-ru/ru" : "system.locale/en");
                CHECK(apply(Method::role_set, writer));
            }
        } else if (command == "advance") {
            uint64_t elapsed;
            CHECK(std::cin >> elapsed);
            now += elapsed;
            core.tick();
        } else if (command == "burst") {
            // All sixteen encoder detents arrive before the next Core dispatch.
            for (int i = 0; i < 16; ++i)
                CHECK(core.postInput({InputKind::rotate, 1, core.runtime().generation()}) ==
                    Error::ok);
            core.tick();
        } else if (command == "restart") {
            CHECK(core.launch(id, "main") == Error::ok);
        } else if (command == "pause") {
            CHECK(core.runtime().suspend() == Error::ok);
            CHECK(core.runtime().resume() == Error::ok);
        } else {
            InputEvent event{};
            unsigned pointer;
            CHECK(std::cin >> event.value >> event.x >> event.y >> pointer);
            CHECK(pointer <= 15);
            event.pointer = uint8_t(pointer);
            event.generation = core.runtime().generation();
            event.at = now;
            bool known = false;
            for (auto kind : {InputKind::touch_down, InputKind::touch_move, InputKind::touch_up,
                     InputKind::touch_cancel, InputKind::focus_lost, InputKind::focus_gained,
                     InputKind::rotate, InputKind::press}) {
                if (inputName(kind) == command) {
                    event.kind = kind;
                    known = true;
                }
            }
            CHECK(known);
            CHECK(core.postInput(event) == Error::ok);
            core.tick();
        }
        if (core.lastLogicError() != Error::ok)
            std::cerr << command << " failed with Core error " << unsigned(core.lastLogicError())
                      << '\n';
        CHECK(core.lastLogicError() == Error::ok && core.runtime().manifest().id == id);
        peak = std::max(peak, core.runtime().logicPeak());
        instructions = std::max(instructions, core.runtime().diagnostic().instructions);
        CHECK(core.runtime().logicPeak() + core.runtime().nativePeakEstimate() <= 49152);
    }
    CHECK(std::cin.eof());
    CHECK(peak > 0 && peak <= 32768 && instructions > 0 && instructions <= 4096);
    std::cerr << "Max scene data: " << maxData << ", Lua peak: " << peak
              << ", max observed instructions: " << instructions << '\n';
}
