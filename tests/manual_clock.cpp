#include "clock_rig.h"
#include <chrono>
using namespace clock_tests;

namespace {
void open(Rig &r) {
    r.launch("system.settings");
    r.tap(120, 75);
    r.tap(140, 187);
}

void history(Rig &r, uint64_t last, const char *source, const char *offset = "180") {
    Session session{true, true, 1};
    auto reply = r.core->handle({Method::settings_get, 1, false, {}}, session);
    Reader in{reply.payload};
    CHECK(in.n(2) == 0);
    Values values;
    for (auto count = in.n(2); count; --count) {
        const auto key = in.text();
        values.emplace(key, in.text());
    }
    CHECK(in.done() && values.at("last_sync_utc") == std::to_string(last) &&
        values.at("time_source") == source && values.at("utc_offset") == offset);
}

FlintRender::Scene question(Rig &r) {
    FlintRender::Scene s;
    CHECK(r.core->frameAcknowledgementPending());
    CHECK(r.core->scene(s) == Error::ok && s.valid && s.count == 10);
    r.core->notifyFramePresented(s);
    CHECK(!r.core->frameAcknowledgementPending());
    return s;
}

void apply(Rig &r) {
    question(r);
    ++r.at;
    r.tap(120, 140);
}

void editor(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.boot(0, false);
    if (ru)
        r.russian();
    open(r);
    const auto draft = ru ? "Черновик" : "Draft";
    const auto title = ru ? "Установить черновик?" : "Set draft time?";
    r.frame(draft, prefix + "draft");
    r.tap(195, 200);
    r.tap(195, 200); // Next and Edit without changing the focused field.
    r.frame(draft);
    r.tap(46, 30); // Selecting the day does not change the unset clock's placeholder.
    r.frame(draft);
    r.tap(50, 140); // Minus is disabled on the first day.
    r.frame(draft);
    r.tap(195, 200);
    r.frame("01.01.2026", prefix + "initial");
    r.frame(title);
    const auto checkHeading = [&] {
        const auto initial = question(r);
        const auto &heading = initial.ops[5];
        CHECK(heading.kind == FlintRender::Text && heading.x == 140 && heading.y == 29);
        const auto width =
            FlintRender::textWidth(heading.font, initial.data + heading.offset, heading.length);
        CHECK(width <= 240);
        std::cout << prefix << "draft heading " << width << " px\n";
    };
    checkHeading();
    CHECK(fs::create_directory(r.root / "epoch.tmp"));
    ++r.at;
    r.tap(140, 140);
    fs::remove(r.root / "epoch.tmp");
    r.frame(ru ? "Черновик не записан" : "Draft not saved", prefix + "draft-retry");
    checkHeading();
    r.tap(195, 200); // Edit after a failed save must keep the warning too.
    r.frame(draft);
    r.tap(225, 140);
    r.frame(ru ? "День" : "Day");
    r.tap(195, 200);
    r.frame("02.01.2026");
    r.frame(ru ? "Установить время?" : "Set date and time?");
    r.tap(80, 200);
    CHECK(!r.core->now() && !r.core->frameAcknowledgementPending());

    r.sync(1835395260 - 14 * 3600 + 45); // 2028-02-29 00:01:45 local.
    r.setting("utc_offset", "840");
    r.setting("hour_format", "12");
    r.tap(140, 187);
    const auto generation = r.core->runtime().generation();
    r.frame(ru ? "Минуты" : "Minute", prefix + "leap");
    r.tap(195, 200);
    r.frame("29.02.2028");
    r.frame("12:01:00 AM   UTC+14:00", prefix + "midnight");
    r.input(InputKind::touch_down, 18, 102);
    r.input(InputKind::touch_up, 120, 102);
    r.tap(240, 82); // Select AM/PM.
    r.tap(230, 145);
    r.frame("PM", prefix + "pm");
    r.tap(195, 200);
    r.frame("12:01:00 PM   UTC+14:00", prefix + "noon");
    apply(r);
    r.frame(ru ? "Задать вручную" : "Set manually", prefix + "saved");
    CHECK(r.core->runtime().generation() == generation && r.core->now() == 1835438460 - 14 * 3600);
    history(r, 1835395260 - 14 * 3600 + 45, "manual", "840");
    r.boot(0, false);
    history(r, 1835395260 - 14 * 3600 + 45, "checkpoint", "840");

    r.sync(1835438460 - 14 * 3600 + 58 * 60); // 2028-02-29 12:59.
    if (!ru)
        r.setting("date_format", "mdy");
    open(r);
    r.frame("PM", prefix + "manual-time");
    r.tap(195, 200);
    r.frame("12:59:00 PM   UTC+14:00", prefix + "manual-confirm");
    r.tap(80, 200);
    r.sync(1835438460 - 14 * 3600);

    r.setting("hour_format", "24");
    r.setting("date_format", "ymd");
    open(r);
    r.tap(95, 30);
    r.frame(ru ? "Год" : "Year", prefix + "year");
    r.tap(200, 140); // 2029-02-29 clamps to the last day of February.
    r.tap(195, 200);
    r.frame("2029-02-28");
    r.frame("12:01:00   UTC+14:00", prefix + "iso");
    r.tap(80, 200);
    r.setting("date_format", "mdy");
    r.setting("utc_offset", "-720");
    r.sync(1706705940 + 12 * 3600); // Jan 31, 12:59.
    open(r);
    r.tap(230, 140); // Disabled at 59.
    r.tap(30, 30);
    r.frame(ru ? "Месяц" : "Month", prefix + "month");
    r.tap(230, 140);
    r.tap(195, 200);
    r.frame("02/29/2024", prefix + "us");
    r.frame("12:59:00   UTC-12:00");
    apply(r);
    CHECK(r.core->now() == 1709211540 + 12 * 3600);
    history(r, 1706705940 + 12 * 3600, "manual", "-720");
    r.tap(140, 187);
    r.input(InputKind::touch_down, 10, 130);
    r.input(InputKind::touch_up, 99, 130);
    r.frame(ru ? "Задать вручную" : "Set manually");
    r.tap(140, 187);
    r.input(InputKind::touch_down, 90, 220);
    r.input(InputKind::touch_up, 90, 90);
    CHECK(r.core->runtime().manifest().id == "system.clock");
}

void bounds(Rig &r) {
    r.boot(1700000000);
    r.setting("utc_offset", "840");
    open(r);
    r.tap(200, 200);
    r.frame("Date out of range", "first-range");
    CHECK(!r.core->frameAcknowledgementPending());
    r.tap(140, 140);
    r.tap(200, 200);
    r.tap(220, 140);
    r.tap(200, 200);
    r.frame("15.11.2023");
    r.frame("12:14:00   UTC+14:00");
    apply(r);
    CHECK(r.core->now() == 1700000040);
    r.setting("utc_offset", "-720");
    r.sync(4102444800ULL);
    open(r);
    r.tap(220, 140);
    r.tap(200, 200);
    r.frame("Date out of range", "last-range");
    r.tap(200, 200);
    r.tap(50, 140);
    r.tap(200, 200);
    r.frame("31.12.2099");
    r.frame("12:00:00   UTC-12:00");
    apply(r);
    CHECK(r.core->now() == 4102444800ULL);
    r.setting("utc_offset", "0");
    open(r);
    r.tap(100, 30);
    r.tap(200, 140);
    r.tap(30, 30);
    for (int i = 0; i < 31; ++i)
        r.tap(200, 140);
    r.tap(200, 200);
    r.frame("28.02.2100");
    CHECK(!r.core->frameAcknowledgementPending());
}

void acknowledgement(Rig &r) {
    r.boot(Monday);
    open(r);
    r.tap(225, 140);
    r.tap(200, 200);
    r.frame("Set time"); // Painting does not authorize any write.
    r.tap(130, 140);
    CHECK(r.core->frameAcknowledgementPending());
    const auto stale = question(r);
    r.tap(130, 140); // Not strictly later than the callback.
    CHECK(r.core->now() == Monday);
    r.tap(200, 200);
    r.tap(225, 140);
    r.tap(200, 200);
    ++r.at;
    r.core->notifyFramePresented(stale);
    r.tap(130, 140);
    r.frame("07:02:00");
    CHECK(r.core->frameAcknowledgementPending());
    const auto confirmation = question(r);
    ++r.at;
    const auto post = [&](InputKind k, int16_t x = 140, int16_t y = 140, uint8_t id = 0) {
        CHECK(
            r.core->postInput({k, 0, r.core->runtime().generation(), x, y, id, r.at}) == Error::ok);
    };
    for (const auto [x, y, dx, dy] : {std::array<int16_t, 4>{14, 140, -1, 0}, {265, 140, 1, 0},
             {140, 113, 0, -1}, {140, 167, 0, 1}, {140, 140, 6, 3}}) {
        post(InputKind::touch_down, x, y);
        post(InputKind::touch_move, x + dx, y + dy);
        post(InputKind::touch_up, x, y);
        r.tick();
        CHECK(r.core->now() == Monday);
    }
    post(InputKind::touch_down);
    post(InputKind::touch_down, 140, 140, 1);
    post(InputKind::touch_up);
    r.tick();
    post(InputKind::touch_down);
    post(InputKind::touch_up);
    post(InputKind::touch_cancel);
    r.tick();
    CHECK(r.core->now() == Monday);
    CHECK(fs::create_directory(r.root / "epoch.tmp"));
    r.tap(140, 140);
    r.frame("Save failed", "retry");
    CHECK(r.core->now() == Monday);
    fs::remove(r.root / "epoch.tmp");
    r.core->notifyFramePresented(confirmation);
    CHECK(r.core->frameAcknowledgementPending());
    apply(r);
    CHECK(r.core->now() == Monday + 120);
    history(r, 0, "manual");
}

void interrupt(Rig &r, int scenario) {
    r.boot(scenario == 9 ? 0 : Monday);
    if (scenario == 10) {
        r.launch("system.timer");
        r.tap(40, 140);
    }
    open(r);
    r.tap(230, 145);
    r.tap(195, 200);
    question(r);
    ++r.at;
    for (auto kind : {InputKind::touch_down, InputKind::touch_up})
        CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), 140, 140, 0, r.at}) ==
            Error::ok);
    // Release is queued. All privileged or higher-priority changes win before dispatch.
    switch (scenario) {
    case 0:
        r.setting("utc_offset", "345");
        break;
    case 1:
        r.sync(Monday + 60 * 5);
        break;
    case 2:
        r.launch("system.clock");
        break;
    case 3:
        r.pairing.code = 123456;
        break;
    case 4:
        r.input(InputKind::focus_lost, 0, 0);
        break;
    case 5:
        r.core->notifyDisplayOff();
        break;
    case 6:
        r.core->consumePowerButton(DisplayState::active);
        break;
    case 7:
        r.setting("date_format", "ymd");
        break;
    case 8:
        r.core->notifyFrameFailed();
        break;
    case 9:
        r.rtc = Monday;
        break;
    case 10:
        r.at += 60000;
        break;
    case 11:
        r.russian();
        break;
    case 12:
        CHECK(r.core->runtime().suspend() == Error::ok);
        CHECK(r.core->runtime().resume() == Error::ok);
        break;
    }
    r.tick();
    CHECK(!r.core->frameAcknowledgementPending());
    CHECK(r.core->now() == Monday + (scenario == 1 ? 300 : scenario == 10 ? 60 : 0));
    if (scenario == 3)
        r.frame("123456");
    if (scenario == 8)
        for (int i = 0; i < 4; ++i) {
            r.core->notifyFrameFailed();
            CHECK(!r.core->tick() && r.core->nextWake() > r.at);
        }
    if (scenario == 10)
        CHECK(r.core->alarmRinging() && !fs::exists(r.root / "epoch"));
    if (scenario != 1)
        history(r, 0, "rtc", scenario == 0 ? "345" : "180");
}

void rtcLimit(Rig &r) {
    // PCF85063 on Spark stops at 2099, one second before Core's inclusive endpoint.
    unsigned writes = 0;
    Platform p;
    p.rtc_set = [&](uint64_t epoch, uint64_t &) {
        CHECK(epoch == 4102444800ULL);
        ++writes;
        return Error::invalid_argument;
    };
    r.boot(4102444740ULL, true, true, p);
    open(r); // 2100-01-01 02:59 UTC+03:00
    r.tap(35, 85);
    r.tap(225, 140);
    r.tap(190, 85);
    for (int i = 0; i < 59; ++i)
        r.tap(40, 140);
    r.tap(200, 200);
    r.frame("01.01.2100");
    r.frame("03:00:00   UTC+03:00");
    apply(r);
    r.frame("Time set");
    r.frame("RTC unconfirmed", "rtc-limit");
    r.tap(140, 140);
    CHECK(writes == 1 && r.core->now() == 4102444800ULL);
    history(r, 0, "manual");
}

void rtc(Rig &r, int outcome, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    unsigned writes = 0;
    bool complete = false;
    Platform p;
    p.rtc_set = [&](uint64_t epoch, uint64_t &token) {
        CHECK(epoch == Monday + 60);
        token = ++writes;
        return outcome == 1 ? Error::io_error : Error::ok;
    };
    p.rtc_result = [&](uint64_t token, bool &ready) {
        CHECK(token == 1);
        ready = complete;
        return outcome == 2 ? Error::io_error : Error::ok;
    };
    r.boot(Monday, true, true, p);
    if (ru)
        r.russian();
    open(r);
    r.tap(225, 140);
    r.tap(195, 200);
    apply(r);
    CHECK(r.core->now() == Monday + 60 && writes == 1);
    if (outcome != 1) {
        const auto waiting = ru ? "Запись в RTC…" : "Writing to RTC…";
        r.frame(waiting, prefix + "waiting");
        r.tick();
        if (outcome != 2) {
            CHECK(r.core->nextWake() == r.at + 50);
            r.tap(140, 140);
            if (outcome == 3) {
                r.tick(4999);
                r.frame(waiting);
                r.tick(1);
            } else {
                complete = true;
                r.tick(50);
            }
        }
    }
    if (outcome != 0) {
        // Neither an error reading back the RTC nor a timeout proves it stayed unchanged.
        const char *const names[]{"", "refused", "readback", "timeout"};
        r.frame(ru ? "Время задано" : "Time set");
        r.frame(ru ? "RTC не подтверждён" : "RTC unconfirmed", prefix + names[outcome]);
        r.frame(ru ? "Готово" : "Done");
        FlintRender::Scene scene;
        CHECK(r.core->scene(scene) == Error::ok && scene.valid && scene.count == 6);
        for (int i : {1, 2}) {
            const auto &op = scene.ops[i];
            CHECK(op.kind == FlintRender::Text && op.x == 140);
            CHECK(FlintRender::textWidth(op.font, scene.data + op.offset, op.length) <= 240);
        }
        CHECK(!r.core->frameAcknowledgementPending());
        r.tap(140, 140);
    }
    r.frame(ru ? "Задать вручную" : "Set manually");
    r.tick();
    history(r, 0, "manual");
    CHECK(writes == 1 && r.core->nextWake() > r.at);
}
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 3);
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path out = argv[2], root = out / ("storage-" + std::to_string(unique));
    CHECK(fs::create_directories(root));
    const auto device = [&](std::string name) { return Rig{root / name, argv[1], out}; };
    for (bool ru : {false, true}) {
        auto r = device(ru ? "ru" : "en");
        editor(r, ru);
    }
    {
        auto r = device("bounds");
        bounds(r);
        auto a = device("ack");
        acknowledgement(a);
        auto limit = device("rtc-limit");
        rtcLimit(limit);
    }
    for (int i = 0; i < 13; ++i) {
        auto r = device("interrupt-" + std::to_string(i));
        interrupt(r, i);
    }
    for (bool ru : {false, true}) {
        for (int i = 0; i < 4; ++i) {
            auto r = device((ru ? "ru-rtc-" : "en-rtc-") + std::to_string(i));
            rtc(r, i, ru);
        }
    }
    {
        Rig copy{root / "copy", root / "limited", out};
        copy.launchUserCopy(argv[1], "settings");
        CHECK(copy.core->launch("system.status", "manual_time") == Error::permission_denied);
        copy.tap(120, 75);
        copy.tap(140, 187);
        copy.tap(200, 200);
        CHECK(!copy.core->frameAcknowledgementPending());
        history(copy, 0, "rtc");
    }
    fs::remove_all(root);
}
