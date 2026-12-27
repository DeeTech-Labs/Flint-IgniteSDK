#include "spark_screen.h"
#include <cstdlib>
#include <filesystem>
#include <flint/runtime.h>
#include <fstream>
#include <iostream>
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

namespace {
Values values(const fs::path &path) {
    File file;
    Package package;
    Manifest manifest;
    Values result;
    CHECK(file.open(path.string()));
    CHECK(package.open(file.source()) == Error::ok);
    CHECK(loadManifest(package, manifest) == Error::ok && manifest.components.size() == 1);
    CHECK(loadValues(package, manifest.components.front(), result) == Error::ok);
    return result;
}

struct Catalog {
    Values locale;
    uint64_t now{1000};
    size_t count{};
    std::array<ServiceInfo, 7> rows{};
    std::vector<ServiceRequest> commands;
    Error listError{}, controlError{};
    bool launcherRequested{};

    AppHost host() {
        AppHost h;
        h.enabled = true;
        h.context = this;
        h.monotonic = [](void *ctx) { return static_cast<Catalog *>(ctx)->now; };
        h.call = [](void *ctx, AppService service, std::string_view key, std::string_view value,
                     AppReply &reply) {
            if (service == AppService::navigate && key == "role" && value == "launcher") {
                static_cast<Catalog *>(ctx)->launcherRequested = true;
                return Error::ok;
            }
            if (service != AppService::locale)
                return Error::not_supported;
            const auto &locale = static_cast<Catalog *>(ctx)->locale;
            const auto it = locale.find(key);
            return it == locale.end() ? Error::source_unavailable : reply.assign(it->second);
        };
        h.services = [](void *ctx, const ServiceRequest &q, ServiceInfo &out) {
            auto &self = *static_cast<Catalog *>(ctx);
            if (q.operation != ServiceOperation::list) {
                self.commands.push_back(q);
                return self.controlError;
            }
            if (self.listError != Error::ok)
                return self.listError;
            if (q.index >= self.count)
                return Error::source_unavailable;
            out = self.rows[q.index];
            return Error::ok;
        };
        return h;
    }
};

void preview(FlintRender::Scene &scene, const Values &theme, const fs::path &file) {
    constexpr const char *keys[]{"muted", "pressed", "surface", "text", "background", "accent"};
    for (unsigned i = 0; i < scene.count; ++i) {
        auto &color = scene.ops[i].color;
        if (color >= 0xfff9 && color <= 0xfffe)
            color = uint16_t(std::stoul(theme.at(keys[color - 0xfff9]), nullptr, 16));
    }
    std::vector<uint16_t> pixels(280 * 240);
    FlintRender::Canvas canvas(pixels.data(), 280, 240);
    FlintRender::render(scene, canvas);
    CHECK(clearSparkCorners(canvas, scene.ops[0].color, 2));
    if (file.empty())
        return;
    std::ofstream f(file, std::ios::binary);
    f << "P6\n280 240\n255\n";
    for (const auto pixel : pixels) {
        const char rgb[]{char(((pixel >> 11) & 31) * 255 / 31),
            char(((pixel >> 5) & 63) * 255 / 63), char((pixel & 31) * 255 / 31)};
        f.write(rgb, 3);
    }
    CHECK(f);
}

void exercise(const fs::path &path, const fs::path &output, bool ru) {
    Catalog catalog;
    const auto dir = path.parent_path();
    catalog.locale = values(dir / (ru ? "locale-ru.ignit" : "locale.ignit"));
    const auto theme = values(dir / "theme.ignit");
    for (size_t i = 0; i < catalog.rows.size(); ++i) {
        auto &row = catalog.rows[i];
        auto name = "test.weather." + std::to_string(i);
        std::copy(name.begin(), name.end(), row.package.begin());
        std::copy_n("worker", 6, row.component.begin());
        std::string_view label = i == 0
            ? (ru ? "Погода и измерения температуры" : "Weather and temperature measurements")
            : i == 1 ? (ru ? "Пульс" : "Heart rate")
            : i == 2 ? (ru ? "Карты" : "Maps")
            : i == 3 ? "Pedometer"
                     : "Steps";
        CHECK(label.size() < row.label.size());
        std::copy(label.begin(), label.end(), row.label.begin());
        row.state = i == 0 ? ServiceState::running
            : i == 2       ? ServiceState::faulted
                           : ServiceState::paused;
        row.reason = i == 0 ? ServiceReason::none
            : i == 2        ? ServiceReason::update
                            : ServiceReason::permission;
        row.instance = {i + 1, 1};
        row.executeGranted = row.autostartGranted = true;
        row.autostart = i == 0;
    }
    Runtime app;
    app.host(catalog.host());
    CHECK(app.launch({{}, path.string(), true}, "main", {49152, 0, 4096}, UINT64_MAX) == Error::ok);
    auto post = [&](InputKind kind, int x = 0, int y = 0, int v = 0) {
        CHECK(app.postInput({kind, v, app.generation(), int16_t(x), int16_t(y), 0, catalog.now}) ==
            Error::ok);
    };
    auto frame = [&](int delta = 20) {
        catalog.now += delta;
        const auto result = app.tick(catalog.now);
        if (result != Error::ok)
            std::cerr << app.diagnostic().message.data() << "\n";
        CHECK(result == Error::ok);
    };
    auto tap = [&](int x, int y) {
        post(InputKind::touch_down, x, y);
        post(InputKind::touch_up, x, y);
        frame();
    };
    auto draw = [&](std::string name) {
        FlintRender::Scene scene;
        CHECK(
            app.render({{"locale:services", catalog.locale.at("services")}}, scene) == Error::ok &&
            scene.valid);
        std::string text;
        for (unsigned i = 0; i < scene.count; ++i) {
            const auto &op = scene.ops[i];
            if (op.kind != FlintRender::Text)
                continue;
            if ((op.extra & FlintRender::TextBox) && (op.extra & FlintRender::TextCentered))
                CHECK(FlintRender::textWidth(op.font, scene.data + op.offset, op.length) <= op.w);
            text.append(reinterpret_cast<const char *>(scene.data + op.offset), op.length);
        }
        preview(scene, theme,
            output.empty() ? fs::path() : output / (name + (ru ? "-ru.ppm" : "-en.ppm")));
        return text;
    };
    frame();
    const auto empty = draw("empty");
    CHECK(empty.find(catalog.locale.at("no_services")) != std::string::npos);
    CHECK(empty.find(catalog.locale.at("service_hint")) != std::string::npos);
    catalog.listError = Error::not_supported;
    frame(1000);
    CHECK(draw("unsupported").find(catalog.locale.at("error_4")) != std::string::npos);
    catalog.listError = Error::ok;
    catalog.count = catalog.rows.size();
    frame(1000);
    auto &first = catalog.rows[0];
    const auto list = draw("list");
    CHECK(list.find(first.label.data()) != std::string::npos);
    tap(244, 26);
    CHECK(draw("page2").find("Pedometer") != std::string::npos);
    tap(244, 26);
    CHECK(draw("page3").find("Steps") != std::string::npos);
    tap(203, 23);
    tap(203, 23);
    tap(90, 81);
    CHECK(draw("detail").find(ru ? "Отозвать" : "Revoke") != std::string::npos);

    // A short slide from any neighbour into Revoke must not issue either command.
    const auto &commands = catalog.commands;
    post(InputKind::touch_down, 205, 171);
    post(InputKind::touch_up, 205, 176);
    frame();
    post(InputKind::touch_down, 136, 201);
    post(InputKind::touch_up, 143, 201);
    frame();
    post(InputKind::touch_down, 205, 201);
    post(InputKind::touch_move, 203, 192);
    post(InputKind::touch_up, 205, 201);
    frame();
    for (const auto kind : {InputKind::touch_cancel, InputKind::catalog_changed}) {
        post(InputKind::touch_down, 205, 201);
        frame();
        if (kind == InputKind::touch_cancel)
            draw("pressed");
        post(kind);
        post(InputKind::touch_up, 205, 201);
        frame();
    }
    // The same package and component may be restarted during a press, with or without a refresh.
    post(InputKind::touch_down, 205, 201);
    frame();
    ++first.instance.generation;
    frame(1000);
    post(InputKind::touch_up, 205, 201);
    frame();
    post(InputKind::touch_down, 205, 201);
    frame();
    ++first.instance.id;
    post(InputKind::touch_up, 205, 201);
    frame();
    post(InputKind::touch_down, 75, 146);
    frame();
    first.state = ServiceState::stopped;
    post(InputKind::touch_up, 75, 146);
    frame();
    draw("stopped");
    tap(201, 146);
    CHECK(commands.empty());

    auto command = [&](int x, int y, ServiceOperation op) {
        auto before = commands.size();
        tap(x, y);
        CHECK(commands.size() == before + 1 && commands.back().operation == op);
        CHECK(commands.back().package == first.package &&
            commands.back().component == first.component);
    };
    command(75, 146, ServiceOperation::start);
    first.state = ServiceState::running;
    frame(1000);
    command(75, 146, ServiceOperation::stop);
    command(201, 146, ServiceOperation::pause);
    first.state = ServiceState::paused;
    frame(1000);
    draw("paused");
    command(201, 146, ServiceOperation::resume);
    command(75, 201, ServiceOperation::autostart_off);
    first.autostart = false;
    frame(1000);
    catalog.controlError = Error::permission_denied;
    command(75, 201, ServiceOperation::autostart_on);
    CHECK(draw("denied").find(catalog.locale.at("error_5")) != std::string::npos);
    catalog.controlError = Error::ok;
    command(204, 201, ServiceOperation::revoke_execute);
    first.state = ServiceState::stopped;
    first.executeGranted = false;
    frame(1000);
    CHECK(draw("no-access").find(catalog.locale.at("error_5")) != std::string::npos);
    tap(204, 201);
    CHECK(commands.size() == 7);

    tap(32, 27);
    post(InputKind::rotate, 0, 0, 1);
    frame();
    draw("focus");
    post(InputKind::press);
    post(InputKind::release);
    frame();
    CHECK(draw("key-detail").find(catalog.rows[1].label.data()) != std::string::npos);
    post(InputKind::press, 0, 0, 2);
    post(InputKind::release, 0, 0, 2);
    post(InputKind::press);
    post(InputKind::release);
    frame();
    CHECK(commands.size() == 8 && commands.back().operation == ServiceOperation::resume);
    CHECK(commands.back().package == catalog.rows[1].package);
    tap(32, 27);
    // Exercise each state and reason across repeated VM allocations in the declared budget.
    for (unsigned i = 0; i < 90; i++) {
        first.reason = ServiceReason(i % 9);
        first.state = ServiceState(i % 5);
        frame(1000);
    }
    CHECK(!catalog.launcherRequested);
    tap(32, 27);
    CHECK(catalog.launcherRequested);
    CHECK(app.nativePeakEstimate() + app.logicPeak() <= 49152);
}
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 2 || argc == 3);
    const fs::path output = argc == 3 ? argv[2] : "";
    if (!output.empty())
        fs::create_directories(output);
    exercise(argv[1], output, false);
    exercise(argv[1], output, true);
    std::cout << "Services UI checks passed\n";
}
