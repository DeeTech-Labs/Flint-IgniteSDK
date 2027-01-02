#include "clock_rig.h"
#include <clocale>
using namespace clock_tests;

static std::string contents(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    CHECK(in);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Load the actual source, UI and saved notes with one KiB less than Spark's limit.
// Keep both edges of a tap in one dispatch budget, as for the Home band.
static void checkBudget(Core &core, const char *path, std::string_view language) {
    File file;
    Package package;
    CHECK(file.open(path) && package.open(file.source()) == Error::ok);
    const auto section = [&](uint32_t id) {
        Package::View view;
        CHECK(package.view(id, view) == Error::ok);
        Bytes bytes(view.info().size);
        CHECK(view.read(0, bytes) == Error::ok);
        return bytes;
    };
    const auto &component = core.runtime().component();
    const auto source = section(component.logicSection), ui = section(component.section);
    FlintRender::Scene scene;
    CHECK(FlintRender::decode(ui.data(), ui.size(), scene));
    struct Context {
        Core &core;
        std::string_view language;
        unsigned saves{}, deletes{};
    } context{core, language};
    AppHost host;
    CHECK(component.capabilities == (71875 | CapUtf8Cursor));
    host.enabled = true;
    host.utf8Cursor = true;
    host.context = &context;
    host.call = [](void *p, AppService service, std::string_view key, std::string_view,
                    AppReply &out) {
        auto &ctx = *static_cast<Context *>(p);
        if (service == AppService::locale)
            return out.assign(ctx.language);
        if (service == AppService::storage_get)
            return privateStorage(
                ctx.core.packages().root(), ctx.core.runtime().manifest(), service, key, {}, out);
        if (service == AppService::storage_set || service == AppService::storage_delete) {
            ++(service == AppService::storage_set ? ctx.saves : ctx.deletes);
            return Error::io_error;
        }
        return service == AppService::timer ? Error::ok : Error::not_supported;
    };
    LuaApp app;
    const auto require = [&](Error error) {
        if (error != Error::ok)
            std::cerr << language << " " << app.diagnostic().message.data()
                      << " peak=" << app.diagnostic().peak << '\n';
        CHECK(error == Error::ok);
    };
    require(app.load({reinterpret_cast<const char *>(source.data()), source.size()}, 31 * 1024,
        component.budget.instructions, scene, host));
    uint64_t now = 10;
    unsigned instructions = 0;
    const auto tap = [&](int16_t x, int16_t y) {
        InputEvent e{InputKind::touch_down, 0, 1, x, y, 0, ++now};
        require(app.beginTick(now));
        require(app.event("touch_down", 0, &e));
        e.kind = InputKind::touch_up;
        require(app.event("touch_up", 0, &e));
        instructions = std::max(instructions, app.usage().instructions);
        app.endTick();
        CHECK(app.nextWake() == UINT64_MAX);
    };
    for (int i = 0; i < 40; ++i) {
        tap(100, 70);
        tap(200, 200);
        tap(230, 155);
        tap(40, 70);
        tap(200, 200); // Reject save, then discard draft.
        tap(30, 25);
        tap(75, 200);
        tap(205, 155); // Reject delete, then cancel.
        tap(75, 200);
        tap(30, 25);
    }
    CHECK(context.saves == 40 && context.deletes == 40);
    std::cout << language << " Lua peak " << app.peak() << " bytes, max tap " << instructions
              << " instructions\n";
}

int main(int argc, char **argv) {
    CHECK(argc == 5);
    for (bool ru : {false, true}) {
        const std::string lang = ru ? "ru" : "en";
        Rig r{fs::path(argv[1]) / lang, argv[2], fs::path(argv[4]) / lang};
        r.boot(0, false);
        auto &packages = r.core->packages();
        fs::copy_file(argv[3], packages.staging());
        std::string id;
        CHECK(packages.commit(packages.staging(), id) == Error::ok && id == "flint.notes");
        if (ru)
            r.russian();
        const auto launch = [&] {
            r.launch(id);
            CHECK(r.core->runtime().nextWake() == UINT64_MAX);
        };
        const auto tap = [&](int x, int y) {
            r.tap(x, y);
            CHECK(r.core->runtime().manifest().id == id);
            CHECK(r.core->runtime().nextWake() == UINT64_MAX);
        };
        const auto row = [&](int i) { tap(110, 74 + i * 43); };
        const auto right = [&] { tap(205, 202); };
        const auto confirm = [&] { tap(205, 155); };
        const auto left = [&] { tap(75, 202); };
        const auto back = [&] { tap(30, 25); };
        const auto mode = [&] { tap(100, 155); };
        const auto letter = [&] { tap(40, 74); };
        const auto erase = [&] { tap(230, 155); };
        r.openRow(id, "Notes", "launcher");
        const char *add = ru ? "+ Добавить" : "+ New note";
        r.frame(add, "empty");
        row(0);
        r.frame(ru ? "Введите текст" : "Enter text", "editor");
        right(); // Empty save.
        if (ru) {
            mode(); // RU -> digits -> EN
            mode();
        }
        letter();
        mode();
        tap(103, 74); // А
        left();
        mode();
        letter();
        r.frame("AА 1", "mixed");
        right();
        r.frame("AА 1");
        const auto kv = r.root / "app-flint.notes.kv";
        const auto original = contents(kv);
        row(0);
        r.frame("AА 1", "read");
        right();
        erase();
        back();
        r.frame("AА 1");
        right();
        erase();
        letter();
        right(); // Core's global write rate limit.
        r.frame(ru ? "Повторить" : "Retry", "retry");
        CHECK(contents(kv) == original);
        r.tick(1000);
        CHECK(fs::create_directory(kv.string() + ".tmp"));
        right();
        r.frame(ru ? "Повторить" : "Retry");
        CHECK(contents(kv) == original && fs::remove(kv.string() + ".tmp"));
        right();
        const auto edited = contents(kv);
        CHECK(edited != original);
        r.boot(0, false);
        launch();
        r.frame(ru ? "AА Ё" : "AА A");
        row(0);
        right();
        erase();
        std::ofstream(kv, std::ios::binary) << original;
        right(); // Reject a stale draft even after the store becomes readable.
        r.frame(ru ? "Повторить" : "Retry");
        CHECK(contents(kv) == original);
        std::ofstream(kv, std::ios::binary) << edited;
        back();
        tap(139, 200);
        tap(140, 200);
        r.frame(ru ? "Изменить" : "Edit");
        left();
        right();
        r.frame(ru ? "Удалить?" : "Delete note?", "confirm");
        left();
        r.frame(ru ? "Изменить" : "Edit");
        left();
        const auto post = [&](InputKind k, int16_t x) {
            CHECK(r.core->postInput({k, 0, r.core->runtime().generation(), x, 155, 0, r.at}) ==
                Error::ok);
        };
        post(InputKind::touch_down, 144);
        post(InputKind::touch_move, 143);
        post(InputKind::touch_move, 144);
        post(InputKind::touch_up, 144);
        r.tick();
        CHECK(contents(kv) == edited);
        r.input(InputKind::touch_down, 205, 155);
        r.input(InputKind::touch_cancel, 205, 155);
        r.input(InputKind::touch_up, 205, 155);
        CHECK(contents(kv) == edited);
        CHECK(fs::create_directory(kv.string() + ".tmp"));
        confirm();
        r.frame(ru ? "Сбой записи" : "Write failed");
        CHECK(contents(kv) == edited && fs::remove(kv.string() + ".tmp"));
        confirm();
        r.frame(add);
        row(0);
        const auto key = [&](int n) { tap(44 + (n - 1) % 4 * 64, 74 + (n - 1) / 4 * 42); };
        key(11);
        if (ru) {
            for (int n : {5, 7, 4, 7, 3, 7})
                key(n);
        } else {
            key(4);
            key(11);
            key(11);
            key(9);
            key(11);
            key(3);
            key(2);
            mode();
        }
        left();
        mode();
        key(2);
        const auto example = ru ? "МОЛОКО 2" : "MILK 2";
        r.frame(example, "example");
        r.tick(1000);
        right();
        r.frame(example, "list");
        row(0);
        left();
        r.tick(1000);
        confirm();
        row(0);
        if (ru) {
            mode();
            mode();
        }
        letter();
        left();
        key(11);
        key(11);
        for (int n = 0; n < 12; ++n)
            key(5);
        r.frame("A WWWWW\nWWWWWWW", "spaced-editor");
        r.tick(1000);
        right();
        row(0);
        r.frame("A WWWWWWWWWWWW", "spaced-read");
        right();
        r.frame("A WWWWW\nWWWWWWW", "spaced-reopen");
        back();
        left();
        r.frame("A WWWWWWWWWWWW", "spaced-delete");
        r.tick(1000);
        confirm();
        for (int i = 0; i < 4; i++) {
            row(i);
            if (!ru)
                mode();
            for (int j = 0; j < 15; j++)
                key(i == 3 ? 8 : 2 + i);
            r.tick(1000);
            right();
        }
        r.boot(0, false);
        launch();
        r.frame(ru ? "Заметки" : "Notes", "full");
        for (int i = 1; i <= 4; ++i) {
            AppReply value;
            CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(),
                      AppService::storage_get, "n" + std::to_string(i), {}, value) == Error::ok);
            CHECK(value.size == 28);
        }
        row(3);
        r.frame("ЖЖЖЖЖЖЖЖЖЖЖЖЖЖ", "wide");
        right();
        r.frame("14/14", "wide-editor");
        r.input(InputKind::touch_down, 40, 74);
        r.frame("14/14", "limit-letter");
        r.input(InputKind::touch_up, 40, 74);
        r.input(InputKind::touch_down, 75, 202);
        r.frame("14/14", "limit-space");
        r.input(InputKind::touch_up, 75, 202);
        r.frame("ЖЖЖЖЖЖЖ\nЖЖЖЖЖЖЖ");
        erase();
        r.frame(ru ? "Пробел" : "Space");
        back();
        back();
        checkBudget(*r.core, argv[3], lang);
        row(0);
        r.frame("АААААААААААААА", "long");
        right();
        erase();
        letter();
        r.tick(1000);
        right();
        const auto saved = contents(kv);
        std::ofstream(kv, std::ios::binary) << "broken";
        launch();
        r.frame(ru ? "Сбой чтения" : "Read failed", "locked");
        std::ofstream(kv, std::ios::binary) << saved;
        row(0);
        right();
        CHECK(contents(kv) == saved);
        launch();
        row(0);
        r.frame(ru ? "АААААААААААААЁ" : "АААААААААААААA");
        AppReply mixed;
        CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(),
                  AppService::storage_set, "n1", "ЁЖ W 12345 ABC", mixed) == Error::ok);
        launch();
        checkBudget(*r.core, argv[3], lang);
        row(0);
        right();
        r.frame("ЁЖ W 12\n345 ABC", "mixed-full");
        back();
        for (auto invalid : {"AAAAAAAAAAAAAAA", " A", "AB?", "ЁЖ!", "ЁЖ🙂"}) {
            AppReply ignored;
            CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(),
                      AppService::storage_set, "n1", invalid, ignored) == Error::ok);
            const auto malformed = contents(kv);
            launch();
            row(0);
            r.tick(1000);
            left();
            confirm();
            CHECK(contents(kv) == malformed);
            r.frame(ru ? "Сбой чтения" : "Read failed");
            right();
            letter();
            right();
            CHECK(contents(kv) == malformed);
        }
        // A valid FKV1 checksum must not let malformed UTF-8 reach the script.
        const auto &manifest = r.core->runtime().manifest();
        AppReply ignored;
        constexpr auto truncated = "\xd0";
        CHECK(privateStorage(r.root.string(), manifest, AppService::storage_set, "n1", truncated,
                  ignored) == Error::invalid_argument);
        Writer bad;
        bad.n(0x31564b46);
        bad.text(manifest.id);
        bad.text(manifest.publisher);
        bad.n(1, 2);
        bad.text("n1");
        bad.text(truncated);
        bad.n(crc32(bad.data));
        CHECK(writeAtomic(kv.string(), bad.data));
        CHECK(privateStorage(r.root.string(), manifest, AppService::storage_get, "n1", {},
                  ignored) == Error::invalid_package);
        const auto damaged = contents(kv);
        launch();
        r.frame(ru ? "Сбой чтения" : "Read failed", "invalid-utf8");
        row(0);
        right();
        CHECK(contents(kv) == damaged);

        // Save using the default collation, then reopen the same bytes under each
        // available host collation. The app language is independently selected.
        CHECK(fs::remove(kv));
        launch();
        row(0);
        if (!ru)
            mode();
        letter(); // Ё
        tap(230, 116); // Ж
        right();
        const auto cyrillic = contents(kv);
        const std::string originalCollation = std::setlocale(LC_COLLATE, nullptr);
        for (const char *name : {"C", "ru_RU.UTF-8", "en_US.UTF-8"}) {
            if (!std::setlocale(LC_COLLATE, name)) {
                std::cout << "Unavailable LC_COLLATE=" << name << '\n';
                continue;
            }
            std::cout << lang << " LC_COLLATE=" << name << std::endl;
            r.boot(0, false);
            launch();
            row(0);
            r.frame("ЁЖ");
            right();
            r.frame(ru ? "Сохранить" : "Save", "collation-edit");
            erase();
            r.frame("Ё");
            right();
            r.boot(0, false);
            launch();
            row(0);
            r.frame("Ё");
            AppReply editedNote;
            CHECK(privateStorage(r.root.string(), r.core->runtime().manifest(),
                      AppService::storage_get, "n1", {}, editedNote) == Error::ok);
            CHECK(std::string_view(editedNote.text.data(), editedNote.size) == "Ё");
            left();
            r.frame(ru ? "Удалить?" : "Delete note?");
            confirm();
            r.frame(add);
            std::ofstream(kv, std::ios::binary) << cyrillic;
        }
        CHECK(std::setlocale(LC_COLLATE, originalCollation.c_str()));
    }
}
