#include "clock_rig.h"
using namespace clock_tests;
namespace {
constexpr uint64_t Leap = 1709164800; // 2024-02-29 UTC.
constexpr auto App = "system.calendar";
void swipe(Rig &r, int from, int to) {
    r.input(InputKind::touch_down, from, 120);
    r.input(InputKind::touch_move, to, 121);
    r.input(InputKind::touch_up, to, 122);
}
void browse(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.boot(0);
    if (ru)
        r.russian();
    r.launch(App);
    r.frame(ru ? "Задайте время" : "Set time first", prefix + "unset");
    r.sync(Leap);
    r.tick(1000);
    r.frame(ru ? "Фев 2024" : "Feb 2024");
    r.tap(30, 23);
    r.openRow(App, ru ? "События" : "Events", prefix + "launcher");
    r.frame("29", prefix + "month");
    r.input(InputKind::touch_down, 57, 55);
    r.frame("29", prefix + "back-pressed");
    r.input(InputKind::touch_up, 58, 55);
    r.frame("29", prefix + "back-cancelled");
    r.tap(23, 75); // Empty leading cell.
    r.input(InputKind::touch_down, 140, 196);
    r.input(InputKind::touch_cancel, 140, 196);
    r.input(InputKind::touch_up, 140, 196);
    r.frame(ru ? "Фев 2024" : "Feb 2024");
    swipe(r, 218, 50);
    r.frame(ru ? "Мар 2024" : "Mar 2024");
    swipe(r, 60, 200);
    r.tap(71, 23);
    r.tap(71, 23);
    r.frame(ru ? "Дек 2023" : "Dec 2023");
    r.tap(245, 25);
    r.frame(ru ? "Янв 2024" : "Jan 2024");
    r.tap(150, 24);
    r.frame(ru ? "Фев 2024" : "Feb 2024");
    r.tap(140, 199);
    r.frame("29.02.2024", prefix + "empty");
}
void events(Rig &r, bool ru) {
    const std::string prefix = ru ? "ru-" : "en-";
    r.tap(140, 202);
    r.frame("09:00", prefix + "edit");
    r.tap(32, 112);
    r.tap(140, 65);
    r.frame(ru ? "Название" : "Title", prefix + "keys");
    r.tap(108, 69);
    r.tap(170, 156); // Backspace.
    if (ru) {
        r.tap(44, 156); // З
        r.tap(44, 69);  // А
        r.tap(236, 155);
        r.tap(174, 69); // Л
    } else {
        r.tap(174, 112); // G
        r.tap(236, 155);
        r.tap(236, 155);
        r.tap(44, 112); // Y
        for (int i = 0; i < 3; ++i)
            r.tap(236, 155);
        r.tap(174, 69); // M
    }
    r.tap(205, 210);
    r.frame(ru ? "ЗАЛ" : "GYM");
    r.tap(180, 203);
    r.frame("10:00", prefix + "agenda");
    r.tap(30, 24);
    r.frame("·29", prefix + "marked");
    r.launch("system.clock");
    r.boot(Leap);
    r.launch(App);
    r.tap(140, 199);
    r.frame(ru ? "ЗАЛ" : "GYM");
    r.tap(140, 67);
    r.tap(245, 111);
    r.tap(180, 203);
    r.frame("10:01");
    r.tap(140, 202);
    r.tap(180, 203);
    r.frame(ru ? "Подождите" : "Wait");
    r.tick(1000);
    r.tap(180, 203);
    r.frame("09:00");
    r.tap(140, 202);
    r.tap(32, 155);
    r.tick(1000);
    r.tap(180, 203);
    r.frame("08:00", prefix + "full");
    r.tap(140, 65); // Entries sorted by time, not creation order.
    r.frame("08:00");
    r.tap(60, 200);
    r.frame(ru ? "Отмена" : "Cancel", prefix + "delete");
    r.tap(60, 200);
    r.frame("08:00");
    r.tap(60, 200);
    r.tick(1000);
    r.tap(201, 201);
    r.frame(ru ? "+ Событие" : "+ Add event");
    r.tap(140, 65);
    r.frame("09:00");
}
void deleteGesture(Rig &r) {
    r.boot(Leap);
    r.launch(App);
    r.tap(140, 199);
    r.tap(140, 202);
    r.tap(180, 203);
    r.frame("09:00");
    const auto file = (r.root / "app-system.calendar.kv").string();
    const auto saved = readText(file, 4096);
    CHECK(saved.find("202402290900 Event") != std::string::npos);
    r.tap(140, 68);
    r.tap(60, 200);
    r.tick(1000); // A real confirmation must be able to write.
    r.frame("Cancel", "delete-idle");

    const auto post = [&](InputKind kind, int16_t x, int16_t y) {
        CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), x, y, 3, r.at}) ==
            Error::ok);
    };
    const auto excursion = [&](int x, int y, int toX, int toY, bool staggered) {
        post(InputKind::touch_down, x, y);
        if (staggered)
            r.tick();
        post(InputKind::touch_move, toX, toY);
        if (staggered)
            r.tick();
        post(InputKind::touch_move, x, y);
        if (staggered)
            r.tick();
        post(InputKind::touch_up, x, y);
        r.tick();
        CHECK(readText(file, 4096) == saved);
        r.frame("Cancel");
    };
    for (bool staggered : {true, false}) {
        excursion(201, 201, 100, 201, staggered);
        excursion(201, 201, 207, 207, staggered); // Beyond the tap radius, still inside.
        excursion(144, 201, 143, 201, staggered); // One pixel outside the button.
        excursion(265, 201, 266, 201, staggered);
        excursion(201, 177, 201, 176, staggered);
        excursion(201, 223, 201, 224, staggered); // Down in the Home band.
    }
    post(InputKind::touch_down, 201, 201);
    r.tick();
    post(InputKind::touch_move, 210, 201);
    for (int i = 0; i < 64; ++i)
        post(InputKind::touch_move, 201 + i % 3, 201);
    r.tick();
    r.frame("Cancel", "delete-returned");
    post(InputKind::touch_up, 201, 201);
    r.tick();
    CHECK(readText(file, 4096) == saved);

    // Small movements inside the button must still allow an intentional tap.
    post(InputKind::touch_down, 60, 201);
    post(InputKind::touch_move, 68, 201);
    post(InputKind::touch_move, 55, 196);
    post(InputKind::touch_up, 60, 201);
    r.tick();
    r.frame("Save");
    r.tap(60, 200);
    r.frame("Cancel");
    post(InputKind::touch_down, 201, 201);
    post(InputKind::touch_up, 201, 201);
    r.tick();
    r.frame("No events");
    r.boot(Leap);
    r.launch(App);
    r.tap(140, 199);
    r.frame("No events");
}
void capacity(Rig &r) {
    r.boot(Leap);
    r.launch(App);
    for (int d = 1; d <= 16; ++d) {
        int cell = 3 + d - 1;
        r.tap(23 + cell % 7 * 39, 78 + cell / 7 * 30);
        r.frame("No events");
        r.tap(140, 203);
        r.tick(1000);
        r.tap(145, 203);
        r.frame("09:00");
        r.tap(32, 25);
    }
    r.frame("·16", "sixteen");
    r.tap(218, 138); // Saturday 17 February
    r.frame("Full");
    r.tap(140, 203);
    r.frame("Full");
    r.tap(32, 25);
    r.tap(245, 25);
    r.tap(179, 79); // Friday 1 March
    r.frame("01.03.2024");
    r.frame("Full");
    r.tap(32, 25);
    r.tap(71, 25);
    r.tap(140, 78);
    r.tap(140, 68);
    r.tap(66, 206);
    r.tick(1000);
    r.tap(202, 205);
    r.frame("No events");
    r.tap(32, 25);
    r.tap(218, 138);
    r.frame("+ Add event");
}

void storage(Rig &r) {
    r.boot(Leap);
    r.launch(App);
    r.tap(140, 199);
    r.tap(140, 202);
    r.tap(245, 155);
    r.frame("09:59");
    r.input(InputKind::touch_down, 32, 111);
    r.tick(449);
    r.frame("09:59");
    r.tick(1);
    r.tick(120);
    r.input(InputKind::touch_up, 32, 111);
    r.frame("11:59");
    r.tap(140, 65);
    r.tap(236, 155);
    r.frame("K");
    r.tap(32, 25);
    r.frame("11:59");
    r.tap(140, 65);
    for (int i = 0; i < 9; ++i)
        r.tap(44, 69);
    r.tap(202, 205);
    r.frame("AAAAAAAA");
    r.tap(145, 205);
    r.frame("11:59");
    const auto file = (r.root / "app-system.calendar.kv").string();
    const auto data = readText(file, 4096);
    CHECK(data.find("202402291159 AAAAAAAA") != std::string::npos);
    r.tap(140, 68);
    r.tap(245, 111);
    r.tick(1000);
    CHECK(fs::create_directory(file + ".tmp"));
    r.tap(210, 205);
    r.frame("Save failed", "write-failure");
    CHECK(readText(file, 4096) == data);
    CHECK(fs::remove(file + ".tmp"));
    r.tap(210, 205);
    r.frame("11:00");
    r.tap(140, 68);
    r.tap(32, 111);
    r.tap(32, 25);
    r.frame("11:00");
    r.boot(0, false);
    r.launch(App);
    r.frame("·29");
    r.tap(140, 199);
    r.frame("11:00"); // Stored civil date remains accessible without a trusted clock.
    r.tap(32, 25);
    r.setting("utc_offset", "-720");
    r.sync(Leap);
    r.tick(1000);
    r.tap(140, 199);
    r.frame("11:00");
    AppReply ignored;
    CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(), AppService::storage_set,
              "event1", "202302290900 Invalid", ignored) == Error::ok);
    r.launch(App);
    r.frame("Read failed");
    std::ofstream(file, std::ios::binary) << "bad crc";
    r.launch(App);
    r.frame("Read failed", "read-failure");
    r.tap(140, 199);
    r.frame("Read failed");
    CHECK(readText(file, 4096) == "bad crc");
}

void idleCalendar(Rig &r) {
    r.boot(Monday);
    r.launch(App);
    r.core->notifyDisplayOff();
    const auto end = r.at + 3600000;
    unsigned wakes = 0;
    while (r.core->nextWake(DisplayState::off) <= end) {
        const auto next = r.core->nextWake(DisplayState::off);
        CHECK(next > r.at);
        r.tick(next - r.at);
        ++wakes;
    }
    std::cout << "Calendar deadlines per hidden hour " << wakes << std::endl;
    CHECK(wakes == 60 && r.at == end);
    r.core->notifyDisplayWake();
    r.frame("Nov 2026");

    // The local date changes a millisecond after launch, not a second later.
    r.boot(Leap + 21 * 3600 - 1);
    r.tick(999);
    r.launch(App);
    r.frame("Feb 2024");
    CHECK(r.core->runtime().nextWake() == r.at + 1);
    r.tick();
    CHECK(r.core->runtime().nextWake() == r.at + 1);
    r.tick(1);
    r.frame("Mar 2024");
    CHECK(r.core->runtime().nextWake() == r.at + Day * 1000);

    // Defer a rollover under a held finger until the gesture ends.
    r.sync(Leap + 21 * 3600 - 1);
    r.frame("Feb 2024");
    r.input(InputKind::touch_down, 140, 199);
    r.tick(1000);
    r.frame("Feb 2024");
    r.input(InputKind::touch_cancel, 140, 199);
    r.frame("Mar 2024");
    CHECK(r.core->runtime().nextWake() == r.at + Day * 1000);
    r.setting("utc_offset", "-720");
    r.frame("Feb 2024");
    CHECK(r.core->runtime().suspend() == Error::ok);
    r.setting("utc_offset", "840");
    CHECK(r.core->runtime().resume() == Error::ok);
    r.tick();
    r.frame("Mar 2024");
    r.setting("utc_offset", "-720");
    r.frame("Feb 2024");

    // A swipe spanning midnight advances one month, preserving manual navigation.
    r.sync(Leap + 36 * 3600 - 1);
    r.input(InputKind::touch_down, 200, 120);
    r.tick(1000);
    r.input(InputKind::touch_up, 60, 120);
    r.frame("Mar 2024");
    swipe(r, 200, 60);
    r.sync(Leap + 3 * Day);
    r.frame("Apr 2024");
    r.tap(140, 25);
    r.frame("Mar 2024");

    // Expiration of trusted UTC can precede local midnight.
    r.sync(4102444800ULL);
    r.tick(999);
    r.launch(App);
    CHECK(r.core->runtime().nextWake() == r.at + 1);
    r.tick(1);
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);

    r.boot(0);
    r.launch(App);
    r.frame("Set time first");
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    r.rtc = Leap + 12 * 3600;
    r.tick();
    r.frame("Feb 2024");
    CHECK(r.core->runtime().nextWake() == r.at + Day * 1000);
}
void clockChanges(Rig &r) {
    r.boot(1709240399);
    r.launch(App);
    r.frame("Feb 2024");
    // The local day rolls over and the week layout changes at the same deadline.
    r.at += 1000;
    r.setting("week_start", "sunday");
    r.frame("Mar 2024");
    r.setting("week_start", "monday");
    r.setting("utc_offset", "-720");
    r.tick(1000);
    r.frame("Feb 2024");
    r.setting("utc_offset", "840");
    r.tick(1000);
    r.frame("Mar 2024");
    r.sync(Monday);
    r.tick(1000);
    r.frame("Nov 2026", "six-rows");
    r.sync(1795996800); // The last Monday is in the bottom-left corner of the sixth row.
    r.tick(1000);
    r.frame("30", "last-monday");
    r.input(InputKind::touch_down, 23, 205);
    r.frame("30", "last-monday-pressed");
    r.input(InputKind::touch_cancel, 23, 205);
    r.tap(23, 205);
    r.frame("30.11.2026");
    r.tap(32, 25);
    r.sync(4102444799ULL); // Arrive exactly at the last trusted UTC second on tick.
    r.tick(1000);
    r.frame("Jan 2100");
    r.tap(245, 25);
    r.frame("Feb 2100");
    r.tap(23, 206);
    r.frame("Feb 2100"); // Century not divisible by 400.
}
void weekLayout(Rig &r, bool ru, bool sunday) {
    // March 2025 begins on Saturday and needs six rows in either layout.
    r.boot(1743379200); // 31 March 2025 UTC.
    if (ru)
        r.russian();
    r.setting("week_start", sunday ? "sunday" : "monday");
    r.setting("date_format", sunday ? "mdy" : "ymd");
    r.setting("hour_format", "12");
    r.setting("power_profile", "economy");
    r.launch(App);
    r.frame(ru ? "Мар 2025" : "Mar 2025");
    const auto checkGrid = [&](int rows, bool sundayFirst) {
        FlintRender::Scene scene;
        CHECK(r.core->scene(scene) == Error::ok);
        constexpr const char *en[] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
        constexpr const char *russian[] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
        unsigned headers = 0, lines = 0;
        uint16_t colors[7]{}, accent{};
        for (unsigned i = 0; i < scene.count; ++i) {
            const auto &op = scene.ops[i];
            if (op.kind != FlintRender::Text)
                continue;
            const std::string_view label(
                reinterpret_cast<const char *>(scene.data + op.offset), op.length);
            if (label == "←")
                accent = op.color;
            if (op.y == 64) {
                const int col = (op.x - 23) / 39;
                CHECK(col >= 0 && col < 7 && op.x == 23 + col * 39);
                const int day = (col + (sundayFirst ? 6 : 0)) % 7;
                CHECK(label == (ru ? russian[day] : en[day]));
                colors[day] = op.color;
                headers |= 1u << col;
            } else if (op.y >= 86)
                ++lines;
        }
        CHECK(headers == 127 && int(lines) == rows);
        for (unsigned day = 0; day < 7; ++day)
            CHECK((colors[day] == accent) == (day >= 5));
    };
    checkGrid(6, sunday);
    const auto openLast = [&] { r.tap(sunday ? 62 : 23, 200); };
    openLast();
    r.frame(sunday ? "03/31/2025" : "2025-03-31");
    r.tap(140, 202);
    r.frame("9:00 AM");
    for (int i = 0; i < 9; ++i)
        r.tap(32, 155);
    r.frame("12:00 AM");
    for (int i = 0; i < 12; ++i)
        r.tap(32, 112);
    r.frame("12:00 PM");
    FlintRender::Scene editor;
    CHECK(r.core->scene(editor) == Error::ok);
    for (unsigned i = 0; i < editor.count; ++i) {
        const auto &op = editor.ops[i];
        if (op.kind == FlintRender::Text &&
            std::string_view(reinterpret_cast<const char *>(editor.data + op.offset), op.length) ==
                "12:00 PM") {
            const auto width = FlintRender::textWidth(op.font, editor.data + op.offset, op.length);
            CHECK(op.x - width / 2 >= 56 && op.x + (width + 1) / 2 <= 224);
        }
    }
    r.tap(180, 203);
    r.frame("12:00 PM");
    r.tap(30, 25);
    r.frame("·31");
    // February 2025 fits in five rows, with leading blank cells in both layouts.
    swipe(r, 60, 200);
    checkGrid(5, sunday);
    const auto generation = r.core->runtime().generation();
    r.input(InputKind::touch_down, 257, 108);
    r.setting("week_start", sunday ? "monday" : "sunday");
    checkGrid(5, !sunday);
    r.input(InputKind::touch_up, 257, 108);
    CHECK(r.core->runtime().generation() == generation);
    r.frame(ru ? "Фев 2025" : "Feb 2025");
    CHECK(r.core->runtime().suspend() == Error::ok);
    r.setting("week_start", sunday ? "sunday" : "monday");
    CHECK(r.core->runtime().resume() == Error::ok);
    r.tick();
    checkGrid(5, sunday);
    r.tap(23, 78);
    r.frame(ru ? "Фев 2025" : "Feb 2025");
    r.tap(245, 25);
    openLast();
    r.frame("12:00 PM");
    r.tap(30, 25);
    // Use a 28-day February starting on the chosen first weekday.
    r.sync(sunday ? 1769904000 : 1801440000); // 1 February 2026 / 2027.
    r.tick(1000);
    checkGrid(4, sunday);
    r.tap(257, 168);
    r.frame(sunday ? "02/28/2026" : "2027-02-28");
}

void liveFormats(Rig &r, bool ru) {
    r.boot(Leap);
    if (ru)
        r.russian();
    r.launch(App);
    AppReply reply;
    CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(), AppService::storage_set,
              "event1", "202402291315 Meeting", reply) == Error::ok);
    const auto file = (r.root / "app-system.calendar.kv").string();
    const auto saved = readText(file, 4096);
    r.tap(140, 199);
    r.frame("13:15   Meeting");
    const auto change = [&](const char *key, const char *value) {
        const auto generation = r.core->runtime().generation();
        r.setting(key, value);
        CHECK(r.core->runtime().generation() == generation);
    };
    const auto blocked = r.root / "settings.bin.tmp";
    CHECK(fs::create_directory(blocked));
    Session companion{true, true, 1};
    const auto writeSetting = [&](const char *key, const char *value) {
        Writer write;
        write.text(key);
        write.text(value);
        auto response = r.core->handle({Method::settings_set, 1, false, write.data}, companion);
        return Error(Reader{response.payload}.n(2));
    };
    CHECK(writeSetting("hour_format", "12") == Error::io_error);
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    CHECK(fs::remove(blocked));
    r.tick();
    r.frame("13:15   Meeting");

    const auto agenda = r.core->runtime().generation();
    CHECK(writeSetting("hour_format", "12") == Error::ok);
    CHECK(writeSetting("date_format", "ymd") == Error::ok);
    r.tick();
    CHECK(r.core->runtime().generation() == agenda);
    r.frame("1:15 PM   Meeting");
    r.frame("2024-02-29");
    CHECK(r.core->runtime().suspend() == Error::ok);
    change("date_format", "mdy");
    CHECK(r.core->runtime().resume() == Error::ok);
    r.tick();
    r.frame("02/29/2024");
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);

    r.tap(140, 68);
    r.tap(245, 111);
    r.frame("1:16 PM");
    r.tap(140, 65);
    r.tap(44, 69);
    r.input(InputKind::touch_down, 108, 69);
    change("date_format", "dmy");
    change("hour_format", "24");
    r.input(InputKind::touch_up, 108, 69);
    r.tap(205, 210);
    const auto draft = ru ? "АБ" : "AB";
    r.frame(draft);
    r.frame("29.02.2024");
    r.frame("13:16");

    r.input(InputKind::touch_down, 245, 111);
    r.tick(449);
    change("hour_format", "12");
    change("date_format", "ymd");
    r.frame("1:16 PM");
    r.frame("2024-02-29");
    r.tick(1);
    r.frame("1:17 PM");
    r.tick(119);
    change("hour_format", "24");
    r.frame("13:17");
    r.tick(1);
    r.input(InputKind::touch_up, 245, 111);
    r.frame("13:18");
    CHECK(r.core->runtime().nextWake() == UINT64_MAX);
    r.input(InputKind::touch_down, 245, 111);
    CHECK(r.core->runtime().suspend() == Error::ok);
    change("date_format", "mdy");
    r.tick(600);
    CHECK(r.core->runtime().resume() == Error::ok);
    r.input(InputKind::touch_up, 245, 111);
    r.frame("02/29/2024");
    r.frame("13:18");
    r.frame(draft);
    change("date_format", "ymd");

    // Deliver the release and a different contact after the repeat deadline in one tick.
    r.input(InputKind::touch_down, 245, 111);
    r.at += 500;
    const auto queue = [&](InputKind kind, int16_t x, int16_t y) {
        CHECK(r.core->postInput({kind, 0, r.core->runtime().generation(), x, y, 0, r.at}) ==
            Error::ok);
    };
    queue(InputKind::touch_up, 245, 111);
    queue(InputKind::touch_down, 140, 65);
    r.tick();
    r.frame("13:19"); // A single tap. The keyboard must wait for its own release.
    r.input(InputKind::touch_cancel, 140, 65);
    r.tap(245, 155);
    r.frame("13:18");
    r.tap(60, 200);
    change("hour_format", "12");
    r.frame(ru ? "Отмена" : "Cancel");
    r.frame("1:18 PM");
    r.tap(60, 200);
    r.frame(draft);
    CHECK(readText(file, 4096) == saved);
    r.tick(1000);
    CHECK(fs::create_directory(file + ".tmp"));
    queue(InputKind::touch_down, 180, 203);
    queue(InputKind::touch_up, 180, 203);
    change("date_format", "dmy"); // Save fails in the same tick as the format refresh.
    r.frame(ru ? "Ошибка записи" : "Save failed");
    CHECK(readText(file, 4096) == saved);
    CHECK(fs::remove(file + ".tmp"));
    change("date_format", "ymd");
    r.tap(180, 203);
    r.frame("2024-02-29");
    r.frame(std::string("1:18 PM   ") + draft);
    const auto updated = readText(file, 4096);
    CHECK(updated.find(std::string("202402291318 ") + draft) != std::string::npos);
    r.tap(140, 68);
    r.tap(60, 200);
    queue(InputKind::touch_down, 201, 201);
    queue(InputKind::touch_up, 201, 201);
    change("hour_format", "24"); // Deleting directly after Save hits the write rate limit.
    r.frame(ru ? "Подождите 1 с" : "Wait 1 second");
    r.frame("13:18");
    r.frame(ru ? "Отмена" : "Cancel");
    CHECK(readText(file, 4096) == updated);
}

void agendaWidths(Rig &r, bool ru) {
    r.boot(Leap);
    if (ru)
        r.russian();
    r.launch(App);
    // Eight characters per event: a wide Cyrillic title, a wide Latin title, and a narrow one.
    constexpr const char *names[] = {"ЩЩЩЩЩЩЩЩ", "WWWWWWWW", "IIIIIIII"};
    constexpr const char *times[] = {"0000", "1200", "2359"};
    for (int i = 0; i < 3; ++i) {
        AppReply reply;
        CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(), AppService::storage_set,
                  "event" + std::to_string(i + 1),
                  std::string("20240229") + times[i] + " " + names[i], reply) == Error::ok);
    }
    r.tap(140, 199);
    for (bool twelve : {false, true}) {
        r.setting("hour_format", twelve ? "12" : "24");
        r.frame("29.02.2024", std::string(ru ? "ru" : "en") + "-agenda-" + (twelve ? "12" : "24"));
        FlintRender::Scene scene;
        CHECK(r.core->scene(scene) == Error::ok);
        std::vector<uint16_t> actual(280 * 240), expected(280 * 240);
        FlintRender::Canvas displayed(actual.data(), 280, 240),
            reference(expected.data(), 280, 240);
        r.core->paint(scene, displayed);

        // Render independent, explicit visible strings on the original card surfaces.
        const char *visible12[] = {"12:00 AM   ЩЩЩЩЩ…", "12:00 PM   WWWWW…", "11:59 PM   IIIIIIII"};
        const char *visible24[] = {"00:00   ЩЩЩЩЩЩЩ…", "12:00   WWWWWWWW", "23:59   IIIIIIII"};
        const auto &visible = twelve ? visible12 : visible24;
        uint16_t colors[3]{};
        unsigned rows = 0;
        for (unsigned i = 0; i < scene.count; ++i) {
            auto &op = scene.ops[i];
            const std::string_view value(
                reinterpret_cast<const char *>(scene.data + op.offset), op.length);
            if (op.kind == FlintRender::Text && rows < 3 && value.ends_with(names[rows])) {
                colors[rows++] = op.color;
                op.length = 0;
            }
        }
        CHECK(rows == 3);
        r.core->paint(scene, reference);
        for (unsigned i = 0; i < rows; ++i) {
            const std::string_view line(visible[i]);
            reference.label(140, 81 + 41 * i, reinterpret_cast<const uint8_t *>(line.data()),
                line.size(), colors[i], FlintRender::Body, true);
        }
        CHECK(actual == expected);
        r.tap(140, 75);
        r.frame(names[0]);
        r.tap(30, 24);
    }
}

void civilDates(Rig &r) {
    // Exercise storage through the grid, including the year rollover and leap day.
    constexpr uint64_t December = 1703980800; // 2023-12-31 UTC.
    struct Date {
        int x, y;
        const char *label, *time, *record;
    };
    constexpr Date dates[] = {{257, 198, "31.12.2023", "09:00", "202312310900 Event"},
        {23, 78, "01.01.2024", "10:00", "202401011000 Event"},
        {140, 198, "29.02.2024", "11:00", "202402291100 Event"},
        {179, 78, "01.03.2024", "12:00", "202403011200 Event"}};
    for (bool create : {true, false}) {
        r.boot(December);
        if (!create)
            r.setting("utc_offset", "-720");
        r.launch(App);
        int step = 0;
        for (const auto &day : dates) {
            if (step)
                swipe(r, 212, 60);
            r.tap(day.x, day.y);
            r.frame(day.label);
            if (create) {
                r.frame("No events");
                r.tap(140, 203);
                for (int h = 0; h < step; ++h)
                    r.tap(32, 112);
                r.tick(1000);
                r.tap(180, 203);
            }
            r.frame(day.time);
            r.tap(30, 25);
            ++step;
        }
        const auto bytes = readText((r.root / "app-system.calendar.kv").string(), 4096);
        for (const auto &day : dates)
            CHECK(bytes.find(day.record) != std::string::npos);
    }
    // Delete 1 March. The leap day and 1 January must still have their own records.
    r.tap(179, 78);
    r.tap(140, 68);
    r.tap(66, 206);
    r.tick(1000);
    r.tap(202, 205);
    r.frame("No events");
    r.tap(32, 25);
    swipe(r, 60, 212);
    r.tap(140, 198);
    r.frame("11:00");
    r.tap(32, 25);
    swipe(r, 60, 212);
    r.tap(23, 78);
    r.frame("10:00");
}

void withExample(Rig &r, const fs::path &sample, bool ru) {
    r.boot(Leap);
    auto &packages = r.core->packages();
    fs::copy_file(sample, packages.staging());
    std::string id;
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "flint.calendar");
    r.boot(Leap);
    if (ru)
        r.russian();
    const auto examplePage = r.openRow(id, "Calendar", {});
    CHECK(examplePage > 0); // The installed example follows the system apps.
    r.input(InputKind::touch_down, 140, 235);
    r.input(InputKind::touch_move, 140, 170);
    r.input(InputKind::touch_up, 140, 170);
    CHECK(r.core->runtime().manifest().id == "system.clock");
    swipe(r, 279, 0);
    r.tick(1100);
    CHECK(r.firstLauncherRow() == examplePage);
    r.frame("Calendar");

    const auto label = ru ? "События" : "Events";
    const auto eventsPage = r.openRow(App, label, {});
    r.frame(ru ? "Фев 2024" : "Feb 2024");
    CHECK(r.core->runtime().component().id == "main");
    r.tap(30, 23);
    CHECK(r.firstLauncherRow() == eventsPage);
    r.frame(label);
}
} // namespace
int main(int argc, char **argv) {
    CHECK(argc == 5);
    const fs::path root = argv[1];
    Rig idle{root / "idle", argv[2], argv[3]};
    idleCalendar(idle);
    for (bool ru : {false, true}) {
        Rig live{root / (ru ? "live-ru" : "live-en"), argv[2], argv[3]};
        liveFormats(live, ru);
        Rig r{root / (ru ? "ru" : "en"), argv[2], argv[3]};
        browse(r, ru);
        events(r, ru);
        Rig agenda{root / (ru ? "wide-ru" : "wide-en"), argv[2], argv[3]};
        agendaWidths(agenda, ru);
        for (bool sunday : {false, true}) {
            Rig month{root / ((ru ? std::string("ru") : "en") + (sunday ? "-sun" : "-mon")),
                argv[2], argv[3]};
            weekLayout(month, ru, sunday);
        }
        Rig both{root / (ru ? "both-ru" : "both-en"), argv[2], argv[3]};
        withExample(both, argv[4], ru);
    }
    Rig dates{root / "dates", argv[2], argv[3]};
    clockChanges(dates);
    Rig boundaries{root / "boundaries", argv[2], argv[3]};
    civilDates(boundaries);
    Rig data{root / "storage", argv[2], argv[3]};
    storage(data);
    Rig deletion{root / "deletion", argv[2], argv[3]};
    deleteGesture(deletion);
    Rig full{root / "capacity", argv[2], argv[3]};
    capacity(full);
    Rig copy{root / "user", root / "limited", argv[3]};
    copy.launchUserCopy(argv[2], "calendar");
    copy.frame("Read failed");
    copy.tap(140, 199);
    CHECK(copy.core->runtime().component().id == "main");
    CHECK(!fs::exists(copy.root / "app-system.calendar.kv"));
}
