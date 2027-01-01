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
    r.openTile(App, ru ? "Календарь" : "Calendar", prefix + "launcher");
    r.frame("29", prefix + "month");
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

void clockChanges(Rig &r) {
    r.boot(1709240399);
    r.launch(App);
    r.frame("Feb 2024");
    r.tick(1000);
    r.frame("Mar 2024");
    r.setting("utc_offset", "-720");
    r.tick(1000);
    r.frame("Feb 2024");
    r.setting("utc_offset", "840");
    r.tick(1000);
    r.frame("Mar 2024");
    r.sync(Monday);
    r.tick(1000);
    r.frame("Nov 2026", "six-rows");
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
} // namespace
int main(int argc, char **argv) {
    CHECK(argc == 4);
    const fs::path root = argv[1];
    for (bool ru : {false, true}) {
        Rig r{root / (ru ? "ru" : "en"), argv[2], argv[3]};
        browse(r, ru);
        events(r, ru);
    }
    Rig dates{root / "dates", argv[2], argv[3]};
    clockChanges(dates);
    Rig data{root / "storage", argv[2], argv[3]};
    storage(data);
    Rig full{root / "capacity", argv[2], argv[3]};
    capacity(full);
    Rig copy{root / "user", root / "limited", argv[3]};
    copy.launchUserCopy(argv[2], "calendar");
    copy.frame("Read failed");
    copy.tap(140, 199);
    CHECK(copy.core->runtime().component().id == "main");
    CHECK(!fs::exists(copy.root / "app-system.calendar.kv"));
}
