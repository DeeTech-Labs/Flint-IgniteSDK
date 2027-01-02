#include "clock_rig.h"
using namespace clock_tests;

int main(int argc, char **argv) {
    CHECK(argc == 4);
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
    const auto confirm = [&] {
        r.launch("system.launcher");
        int index = 0;
        r.core->packages().visit([&](const Installed &p) {
            for (const auto &c : p.manifest.components) {
                if (p.manifest.id == "demo.notes" && c.id == "lists")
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
            r.core->consumePowerButton(DisplayState::active);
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
}
