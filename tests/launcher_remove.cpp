#include "clock_rig.h"
using namespace clock_tests;

static void checkConfirmation(const FlintRender::Scene &scene, std::string_view id, bool ru) {
    using namespace FlintRender;
    const auto text = [&](unsigned i) {
        const auto &op = scene.ops[i];
        return std::string_view(reinterpret_cast<const char *>(scene.data + op.offset), op.length);
    };
    const auto width = [](std::string_view s) {
        return textWidth(Body, reinterpret_cast<const uint8_t *>(s.data()), s.size());
    };
    const bool extended = width(id) > 240;
    std::vector<std::string_view> visible;
    unsigned target = scene.count;
    uint16_t background = 0, accent = 0;
    bool remove = false, cancel = false;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &item = scene.ops[i];
        if (item.kind == Rect)
            background = item.color;
        if (item.kind == Rounded) {
            remove |= item.y == 132 && item.h == 44;
            cancel |= item.y == 182 && item.h == 46;
        }
        if (item.kind != Text)
            continue;
        if (item.y == 35 && item.w == 240)
            accent = item.color;
        if (text(i).empty())
            continue;
        std::string raw(text(i));
        std::erase(raw, '\n');
        if (raw == id) {
            CHECK(target == scene.count);
            target = i;
        } else {
            auto value = text(i);
            while (!value.empty()) {
                const auto end = value.find('\n');
                const auto line = value.substr(0, end);
                CHECK(width(line) <= item.w);
                if (!line.empty())
                    visible.push_back(line);
                if (end == std::string_view::npos)
                    break;
                value.remove_prefix(end + 1);
            }
        }
    }
    CHECK(remove && cancel && target < scene.count);
    const auto &op = scene.ops[target];
    const int lines = 1 + std::count(text(target).begin(), text(target).end(), '\n');
    std::vector<std::string_view> labels{ru ? "Удалить пакет?" : "Remove package?",
        ru ? "Удалить" : "Remove", ru ? "Отмена" : "Cancel"};
    if (!extended)
        labels.push_back("Notebook");
    if (lines == 4)
        labels.push_back(ru ? "Данные пакета удалятся." : "All package data will be lost.");
    else {
        labels.push_back(ru ? "Все компоненты" : "All components and");
        labels.push_back(ru ? "и данные будут удалены." : "their data will be lost.");
    }
    std::sort(visible.begin(), visible.end());
    std::sort(labels.begin(), labels.end());
    CHECK(visible == labels && op.color != background);
    if (!extended) {
        CHECK(text(target) == id && op.y == 57);
        return;
    }
    if (id.ends_with(".notebook.client"))
        CHECK(text(target).starts_with("org.example.productivity.\n"));
    CHECK(op.color == accent && op.w == 260);
    CHECK(lines <= 4 && op.h >= 21 * lines);
    CHECK(op.y == (lines == 1 ? 45 : lines == 2 ? 35 : 24));
    // Compare to unclipped glyphs so an extra wrap or lost suffix fails the test.
    auto base = scene;
    base.ops[target].length = 0;
    std::vector<uint16_t> actual(280 * 240), expected(actual.size());
    Canvas canvas(actual.data(), 280, 240), reference(expected.data(), 280, 240);
    render(scene, canvas);
    render(base, reference);
    auto label = text(target);
    int y = op.y + 18;
    std::string joined;
    while (!label.empty()) {
        const auto end = label.find('\n');
        const auto line = label.substr(0, end);
        CHECK(!line.empty() && width(line) <= 256);
        joined += line;
        reference.label(10 + (260 - width(line)) / 2, y,
            reinterpret_cast<const uint8_t *>(line.data()), line.size(), op.color, Body, false);
        if (end == std::string_view::npos)
            break;
        label.remove_prefix(end + 1);
        y += 21;
    }
    CHECK(joined == id && actual == expected);
}

int main(int argc, char **argv) {
    CHECK(argc > 4);
    const fs::path root(argv[1]);
    Rig r{root / "store", argv[2], argv[3]};
    const auto ref = r.root / "demo.notes.ref";
    const auto marker = r.root / "demo.notes.removing";
    const auto data = r.root / "app-demo.notes.kv";
    Platform p;
    p.background.maxServices = 1;
    p.background.memoryBytes = 512 * 1024;
    p.memory = {512 * 1024, 0, 100000};
    p.background_available_memory = [memory = p.memory] { return memory; };
    p.microseconds = [&] { return r.at * 1000; };
    r.boot(Monday, true, true, p);
    const auto install = [&](int version) {
        auto &packages = r.core->packages();
        fs::copy_file(root / (std::to_string(version) + ".ignit"), packages.staging());
        std::string id;
        CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "demo.notes");
    };
    install(1);
    fs::copy_file(ref, root / "original");
    const auto present = [&](const char *message, const char *name = "") {
        CHECK(r.core->frameAcknowledgementPending());
        r.frame(message, name);
        FlintRender::Scene scene;
        CHECK(r.core->scene(scene) == Error::ok);
        r.core->notifyFramePresented(scene);
        CHECK(!r.core->frameAcknowledgementPending());
        ++r.at;
    };
    const auto post = [&](InputKind kind, int16_t y) {
        CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), 120, y, 0, ++r.at}) ==
            Error::ok);
    };
    const auto click = [&](int y) {
        post(InputKind::touch_down, y);
        post(InputKind::touch_up, y);
    };
    const auto openCard = [&](std::string_view target) {
        r.launch("system.launcher");
        int index = 0;
        r.core->packages().visit([&](const Installed &p) {
            for (const auto &c : p.manifest.components) {
                if (p.manifest.id == target && c.id == "lists")
                    return false;
                if (launcherApp(p, c))
                    ++index;
            }
            return true;
        });
        for (int delta : {-100, index}) {
            CHECK(r.core->postInput({InputKind::rotate, delta, r.core->runtime().generation()}) ==
                Error::ok);
            r.tick();
        }
        const int y = 36 + 56 * (index - r.firstLauncherRow());
        r.input(InputKind::touch_down, 120, y);
        r.tick(600);
        r.input(InputKind::touch_up, 120, y);
    };
    const auto confirm = [&] {
        openCard("demo.notes");
        present("/lists", "card");
        click(202);
        click(150); // Both taps in one batch must only open the question.
        r.tick();
        present("Remove package?", "confirm");
        CHECK(fs::exists(ref));
    };
    for (int i = 0; i < 8; ++i) {
        confirm();
        click(150);
        switch (i) {
        case 0:
            r.core->notifyFrameFailed();
            break;
        case 1:
            CHECK(r.core->consumePowerButton(DisplayState::active));
            CHECK(!r.core->consumePowerButton(DisplayState::active));
            break;
        case 2:
            post(InputKind::focus_lost, 150);
            break;
        case 3:
            post(InputKind::touch_cancel, 150);
            break;
        case 4:
            r.pairing.code = 123456;
            break;
        case 5:
            click(150);
            break;
        case 6:
            r.launch("system.clock");
            break;
        case 7:
            install(2);
            break;
        }
        r.tick();
        CHECK(fs::exists(ref));
        if (i == 4) {
            r.frame("123456");
            r.pairing.code = -1;
            r.tick();
        }
    }
    confirm();
    CHECK(!r.core->consumePowerButton(DisplayState::off));
    r.tick();
    CHECK(!r.core->frameAcknowledgementPending() && fs::exists(ref));

    // Simulate a changed reference without a catalog notification.
    confirm();
    click(150);
    fs::copy_file(ref, root / "current");
    fs::copy_file(root / "original", ref, fs::copy_options::overwrite_existing);
    r.tick();
    CHECK(fs::exists(ref) && !r.core->frameAcknowledgementPending());
    fs::copy_file(root / "current", ref, fs::copy_options::overwrite_existing);
    r.launch("system.timer");
    r.tap(40, 140);
    r.frame("00:01:00");
    confirm();
    click(150);
    r.tick(60000);
    CHECK(r.core->alarmRinging() && fs::exists(ref));
    r.tap(64, 190);
    CHECK(!r.core->alarmRinging());

    Writer role;
    role.n(unsigned(Role::clock), 1);
    role.text("demo.notes/face");
    r.send(Method::role_set, role);
    Writer grant;
    grant.text("demo.notes");
    grant.text("app.background.execute");
    grant.text("");
    grant.n(1, 1);
    r.send(Method::permission_set, grant);
    CHECK(r.core->startService("demo.notes", "worker") == Error::ok);
    confirm();
    CHECK(fs::create_directory(marker));
    r.tap(120, 150);
    present("Package still installed.", "failure");
    CHECK(fs::exists(ref) && fs::remove(marker));
    r.tap(120, 200);
    CHECK(r.core->runtime().manifest().id == "system.launcher");
    CHECK(r.core->stopService("demo.notes") == Error::ok);
    r.boot(Monday, true, true, p);
    CHECK(r.core->runtime().manifest().id == "demo.notes");
    CHECK(r.core->startService("demo.notes", "worker") == Error::ok);
    confirm();
    CHECK(fs::create_directory(data));
    r.tap(120, 150);
    present("Cleanup will resume", "cleanup");
    CHECK(!fs::exists(ref) && fs::exists(marker));
    r.tap(120, 200);
    CHECK(r.core->runtime().manifest().id == "system.launcher");
    CHECK(r.core->stopService("demo.notes") == Error::source_unavailable);
    CHECK(fs::remove(data));
    r.boot(Monday, true, true, p);
    CHECK(!fs::exists(marker) && !fs::exists(ref));
    CHECK(r.core->runtime().manifest().id == "system.clock");

    for (const bool ru : {false, true}) {
        if (ru)
            r.russian();
        for (int arg = 4; arg < argc; ++arg) {
            const std::string variant = argv[arg];
            auto &packages = r.core->packages();
            fs::copy_file(root / (variant + ".ignit"), packages.staging());
            std::string id;
            CHECK(packages.commit(packages.staging(), id) == Error::ok);
            const auto path = r.root / (id + ".ref");
            const auto checkPage = [&](const char *page, int y) {
                const auto name = (ru ? "ru-" : "en-") + variant + "-" + page;
                const bool question = std::string_view(page) == "confirm";
                present(question ? (ru ? "Удалить пакет?" : "Remove package?") : "Notebook",
                    name.c_str());
                FlintRender::Scene scene;
                CHECK(r.core->scene(scene) == Error::ok);
                if (question) {
                    checkConfirmation(scene, id, ru);
                    return;
                }
                for (unsigned i = 0; i < scene.count; ++i) {
                    const auto &op = scene.ops[i];
                    if (op.kind != FlintRender::Text || op.y != y)
                        continue;
                    const auto *data = scene.data + op.offset;
                    const std::string_view shown(reinterpret_cast<const char *>(data), op.length);
                    CHECK(FlintRender::textWidth(op.font, data, op.length) <= op.w);
                    if (FlintRender::textWidth(op.font,
                            reinterpret_cast<const uint8_t *>(id.data()), id.size()) <= op.w)
                        CHECK(shown == id);
                    else {
                        const auto marker = shown.find("…");
                        CHECK(marker != std::string_view::npos && marker > 0);
                        CHECK(id.starts_with(shown.substr(0, marker)));
                        CHECK(id.ends_with(shown.substr(marker + std::string_view("…").size())));
                        if (variant == "stable" || variant == "beta")
                            CHECK(shown.ends_with("." + variant));
                    }
                    return;
                }
                CHECK(false);
            };
            openCard(id);
            checkPage("card", 76);
            if (variant == "stable") {
                for (int y : {180, 181}) {
                    r.tap(120, y);
                    checkPage("confirm", 57);
                    r.tap(120, y);
                    checkPage("card", 76);
                    CHECK(fs::exists(path));
                }
            }
            r.tap(120, 202);
            checkPage("confirm", 57);
            r.tap(120, 150);
            checkPage("result", 84);
            CHECK(!fs::exists(path));
            r.tap(120, 200);
        }
    }
}
