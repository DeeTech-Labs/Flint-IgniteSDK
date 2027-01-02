#include "clock_rig.h"
using namespace clock_tests;

namespace {
void countdown(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.boot(0, false); // No epoch, RTC or companion is required.
    if (ru)
        r.russian();
    r.openRow("system.timer", ru ? "Отсчёт" : "Countdown", prefix + "launcher");
    r.frame("00:05:00", prefix + "ready");
    r.input(InputKind::touch_down, 57, 55);
    r.frame("00:05:00", prefix + "back-pressed");
    r.input(InputKind::touch_up, 58, 55);
    r.frame("00:05:00", prefix + "back-cancelled");
    r.input(InputKind::touch_down, 45, 141);
    r.input(InputKind::touch_cancel, 45, 141);
    r.input(InputKind::touch_up, 45, 141);
    r.input(InputKind::touch_down, 45, 141);
    r.input(InputKind::touch_move, 55, 141);
    r.input(InputKind::touch_up, 45, 141);
    r.frame("00:05:00");

    r.tap(40, 140); // Quick one minute.
    r.frame("00:01:00");
    r.tick(22555);
    r.frame("00:00:38", prefix + "running");
    r.tap(205, 198);
    r.frame(ru ? "Продолжить" : "Resume", prefix + "paused");
    r.tap(30, 28);
    CHECK(r.core->runtime().manifest().id == "system.launcher");
    r.tick(85000);
    CHECK(!r.core->alarmRinging());
    r.launch("system.timer");
    r.frame("00:00:38");
    r.tap(209, 197);
    r.tap(30, 28);
    r.launch("system.settings");
    // Quiet apps must not silence a system signal or mute the hardware.
    r.setting("power_profile", "night");
    CHECK(!r.muted);
    const auto generation = r.core->runtime().generation();
    r.tick(37444);
    CHECK(r.core->nextWake() == r.at + 1 && !r.core->alarmRinging());
    r.tick(1);
    CHECK(r.core->alarmRinging() && r.beeps == 1 && r.lastDuration == 180);
    r.frame(ru ? "Повтор" : "Repeat", prefix + "ring");
    r.input(InputKind::touch_down, 64, 190);
    r.input(InputKind::touch_up, 205, 190);
    CHECK(r.core->alarmRinging());
    r.tap(64, 190);
    CHECK(!r.core->alarmRinging() && r.core->runtime().generation() == generation);
    r.launch("system.timer");
    r.frame("00:01:00");
    r.tick(8000);
    r.tap(72, 201);
    r.frame(ru ? "Старт" : "Start");
    r.tick(62000);
    CHECK(!r.core->alarmRinging() && r.beeps == 1);
    r.tap(230, 138);
    r.frame("00:15:00");
    r.tap(200, 204);
    r.tap(80, 204); // Reset from pause.
    r.frame(ru ? "Старт" : "Start");
    r.tap(142, 138);
    r.frame("00:05:00");
    r.tap(80, 204);
}

void edit(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.launch("system.timer");
    r.tap(61, 197);
    r.input(InputKind::touch_down, 140, 65);
    r.tick(449);
    r.frame("00:05:00");
    r.tick(1);
    r.tick(120);
    r.input(InputKind::touch_up, 140, 65);
    r.tick(2000);
    r.frame("00:07:00");
    r.tap(57, 55);
    r.frame("00:05:00"); // Discard draft.
    r.tap(61, 197);
    for (unsigned i = 0; i < 5; ++i)
        r.tap(140, 155);
    r.frame("00:00:00", prefix + "zero");
    r.tap(168, 199);
    r.frame(ru ? "Готово" : "Done");
    for (int x : {50, 140, 225})
        r.tap(x, 154);
    r.frame("23:59:59", prefix + "edit");
    for (int x : {50, 140, 225, 225})
        r.tap(x, 64);
    r.frame("00:00:01");
    r.tap(155, 201);
    r.launch("system.clock");
    r.launch("system.timer");
    r.frame("00:00:01");
    r.tap(202, 202);
    r.tick(999);
    r.input(InputKind::touch_down, 205, 202);
    ++r.at;
    r.input(InputKind::touch_up, 205, 202); // Expiry wins over a late Pause.
    CHECK(r.core->alarmRinging());
    r.frame(ru ? "Повтор" : "Repeat");
    r.tap(70, 190);
    r.frame("00:00:01");
    r.tick(1000);
    CHECK(r.core->alarmRinging());
    r.tap(208, 188);
    r.frame(ru ? "Старт" : "Start");
    r.setting("audio_muted", "1");
    const auto count = r.beeps;
    r.tap(202, 202);
    r.launch("system.clock");
    r.tick(5000);
    r.frame(ru ? "Без звука" : "Silent", prefix + "muted");
    r.tick(30000);
    CHECK(!r.core->alarmRinging() && r.beeps == count);
    r.launch("system.timer");
    r.frame(ru ? "Старт" : "Start");
    r.tap(202, 202);
    r.boot(0, false);
    r.tick(2000);
    CHECK(!r.core->alarmRinging() && r.beeps == count);
}

void longCountdown(Rig &r) {
    r.boot(0, false, false);
    r.launch("system.timer");
    r.tap(70, 195);
    r.tap(55, 153);
    for (unsigned i = 0; i < 6; ++i)
        r.tap(140, 153);
    r.tap(227, 153);
    r.tap(180, 203);
    r.tap(205, 203);
    r.frame("23:59:59");
    r.launch("system.settings");
    r.tick(86398999);
    CHECK(!r.core->alarmRinging() && r.core->nextWake() == r.at + 1);
    r.tick(1);
    r.frame("Silent");
    CHECK(r.beeps == 0);
    r.tap(205, 190);
    r.launch("system.timer");
    r.tap(40, 139);
    r.tick(60000);
    // Down and up can arrive in the same input batch, before the VM processes
    // the cancellation generated when the system presentation opened.
    for (auto kind : {InputKind::touch_down, InputKind::touch_up})
        CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), 62, 190, 0, r.at}) ==
            Error::ok);
    r.tick();
    r.tick(1000);
    r.frame("00:00:59");
}

void wallClock(Rig &r) {
    r.boot(Monday);
    r.launch("system.timer");
    r.tap(50, 140);
    r.tick(20000);
    r.sync(Monday + 300 * Day);
    r.setting("utc_offset", "-720");
    r.sync(Monday - Day);
    r.setting("utc_offset", "840");
    r.frame("00:00:40");
    r.tick(39999);
    CHECK(!r.core->alarmRinging());
    r.tick(1);
    r.frame("Repeat");
    r.tick(29990);
    CHECK(r.lastDuration == 10);
    r.tick(10);
    CHECK(!r.core->alarmRinging());
    r.tick();
    r.frame("Start");
}

void overlap(Rig &r, bool timerFirst) {
    r.boot(Monday - (timerFirst ? 65 : 60));
    r.launch();
    r.tap(80, 80);
    r.tap(190, 203);
    r.launch("system.timer");
    r.tap(48, 141);
    r.launch("system.clock");
    r.tick(60000);
    if (timerFirst) {
        r.frame("Repeat");
        r.input(InputKind::touch_down, 60, 192);
        r.tick(5000);
        r.input(InputKind::touch_up, 60, 192);
    } else
        CHECK(r.beeps == 1);
    r.frame("Snooze 5m");
    r.tap(208, 194);
    r.frame("Repeat");
    r.tick(timerFirst ? 24999 : 29999);
    CHECK(r.core->alarmRinging());
    r.tick(1);
    CHECK(!r.core->alarmRinging());
    r.tick(300000);
    CHECK(!r.core->alarmRinging());
}

void withUserTimer(Rig &r, const fs::path &sample, bool ru) {
    r.boot(Monday);
    auto &packages = r.core->packages();
    fs::copy_file(sample, packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "flint.timer");
    // Both packages must remain launchable after a restart. Only Countdown owns the alert.
    r.boot(Monday);
    if (ru)
        r.russian();
    r.openRow("system.timer", ru ? "Отсчёт" : "Countdown", {});
    r.tap(40, 140);
    r.openRow(id, "Timer", {});
    r.tick(60000);
    CHECK(r.core->alarmRinging());
    r.frame(ru ? "Повтор" : "Repeat");
    r.tap(205, 190);
    CHECK(!r.core->alarmRinging() && r.core->runtime().manifest().id == id);
}

void untrusted(Rig &r, const fs::path &source) {
    r.launchUserCopy(source, "timer");
    r.frame("Unavailable");
    r.tap(48, 141);
    r.tick(60000);
    CHECK(!r.core->alarmRinging() && !r.beeps);
}
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 5);
    const fs::path root = argv[1];
    for (bool ru : {false, true}) {
        Rig rig{root / (ru ? "ru" : "en"), argv[2], argv[3]};
        countdown(rig, ru);
        edit(rig, ru);
        Rig alerts{root / (ru ? "early" : "same"), argv[2], argv[3]};
        overlap(alerts, ru);
        Rig installed{root / (ru ? "both-ru" : "both-en"), argv[2], argv[3]};
        withUserTimer(installed, argv[4], ru);
    }
    Rig maximum{root / "maximum", argv[2], argv[3]};
    longCountdown(maximum);
    Rig sync{root / "clock", argv[2], argv[3]};
    wallClock(sync);
    Rig copy{root / "user", root / "limited", argv[3]};
    untrusted(copy, argv[2]);
}
