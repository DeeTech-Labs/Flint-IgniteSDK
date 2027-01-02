#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <iostream>
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
namespace {
void modalContacts(const char *root, const char *factory, const char *package) {
    Platform platform;
    platform.system_ui = true;
    uint64_t now = 1000;
    platform.monotonic = [&] { return now; };
    platform.pairing = [](std::string_view) { return Bytes{1}; };
    Platform::PairingPrompt prompt;
    platform.pairing_prompt = [&] { return prompt; };
    Core core(std::string(root) + "-modal", factory, platform);
    CHECK(core.begin() == Error::ok);
    std::filesystem::copy_file(package, core.packages().staging());
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    const auto input = [&](InputKind kind, uint8_t pointer) {
        CHECK(core.postInput({kind, 0, core.runtime().generation(), 30, 25, pointer, now}) ==
            Error::ok);
    };
    const auto expect = [&](std::string_view expected) {
        core.tick();
        FlintRender::Scene scene;
        CHECK(core.scene(scene) == Error::ok);
        const std::string result(reinterpret_cast<const char *>(scene.data), scene.used);
        if (result != expected)
            std::cerr << "expected " << expected << ", got " << result << '\n';
        CHECK(result == expected);
    };
    enum ContactCase { Single, FirstReleased, BothHeld };
    for (const auto scenario : {Single, FirstReleased, BothHeld}) {
        CHECK(core.launch(id, "contacts") == Error::ok);
        if (scenario != Single)
            input(InputKind::touch_down, 15);
        input(InputKind::touch_down, 3);
        if (scenario == FirstReleased)
            input(InputKind::touch_up, 15);
        const std::string before = scenario == Single ? "D3"
            : scenario == FirstReleased               ? "D15D3U15"
                                                      : "D15D3";
        expect(before);
        prompt.code = 123456;
        core.tick();
        input(InputKind::touch_up, 3);
        core.tick();
        prompt.code = -1;
        const auto cancelled = before + (scenario == BothHeld ? "X3X15" : "X3");
        expect(cancelled);
        // A late release cannot select anything. A new contact must still work.
        if (scenario == BothHeld)
            input(InputKind::touch_up, 15);
        input(InputKind::touch_down, 0);
        input(InputKind::touch_up, 0);
        expect(cancelled + "D0U0");
    }

    // A synchronous prompt can interrupt a full queue before the next tick.
    CHECK(core.launch(id, "contacts") == Error::ok);
    input(InputKind::touch_down, 3);
    expect("D3");
    input(InputKind::touch_up, 3);
    for (int i = 0; i < 14; ++i)
        input(InputKind::touch_down, i);
    input(InputKind::press, 0);
    Session session{true, true, 1};
    Writer window;
    window.text("open");
    core.handle({Method::pairing, 1, false, window.data}, session);
    core.tick();
    now += 4000;
    expect("D3X3P");
    CHECK(core.runtime().nextWake() == UINT64_MAX);
}
} // namespace
int main(int argc, char **argv) {
    CHECK(argc == 8);
    modalContacts(argv[1], argv[2], argv[7]);
    uint64_t now = 1000;
    Platform platform;
    platform.build_id = "lua-test";
    platform.monotonic = [&] { return now; };
    platform.capabilities |= CapBackground;
    platform.background.maxServices = 1;
    platform.background.memoryBytes = 256 * 1024;
    platform.microseconds = [&] { return now * 1000; };
    unsigned appTones = 0, workerTones = 0, muteCalls = 0;
    platform.beep = [&](unsigned hz, unsigned ms) {
        // Deliberately accept tones even when muted. Core must gate both callers.
        CHECK(ms == 100 && (hz == 800 || hz == 900));
        if (hz == 800)
            ++appTones;
        else
            ++workerTones;
        return Error::ok;
    };
    platform.mute_apply = [&](bool) {
        ++muteCalls;
        return Error::ok;
    };
    uint64_t rtc{};
    platform.rtc_read = [&](uint64_t &epoch) {
        epoch = rtc;
        return rtc ? Error::ok : Error::source_unavailable;
    };
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    Session session{true, true, 1};
    auto diagnostics = core.handle({Method::diagnostics, 1, false, {}}, session);
    Reader response{diagnostics.payload};
    CHECK(response.n(2) == uint16_t(Error::ok));
    Values initialDiagnostics;
    const auto diagnosticCount = response.n(2);
    CHECK(diagnosticCount <= 128);
    for (unsigned i = 0; i < diagnosticCount; ++i) {
        auto key = response.text(80);
        initialDiagnostics[key] = response.text(192);
    }
    CHECK(response.done());
    CHECK(initialDiagnostics.at("last_logic_error") == "0");
    CHECK(initialDiagnostics.at("lua_used_bytes") == "0");
    CHECK(initialDiagnostics.at("lua_peak_bytes") == "0");
    CHECK(core.runtime().launch(
              {{}, argv[3], false}, "main", platform.memory, platform.capabilities) == Error::ok);
    FlintRender::Scene before, after;
    CHECK(core.scene(before) == Error::ok);
    now += 66;
    CHECK(core.tick());
    CHECK(core.scene(after) == Error::ok);
    CHECK(before.ops[1].y != after.ops[1].y);
    Values overridden{{"app.score", "untrusted"}, {"app.dead", "untrusted"}};
    CHECK(core.runtime().render(overridden, after) == Error::ok);
    CHECK(std::string(reinterpret_cast<const char *>(after.data), after.used).find("untrusted") ==
        std::string::npos);
    CHECK(core.runtime().suspend() == Error::ok);
    now += 66;
    core.tick();
    CHECK(core.runtime().state() == State::suspended);
    CHECK(core.runtime().resume() == Error::ok);
    CHECK(core.runtime().launch(
              {{}, argv[4], false}, "main", platform.memory, platform.capabilities) == Error::ok);
    CHECK(core.runtime().update(1, true) == Error::permission_denied);
    CHECK(core.runtime().state() == State::active);
    now += 66;
    CHECK(core.tick());
    CHECK(core.runtime().manifest().id == "system.clock");
    CHECK(core.scene(after) == Error::ok);
    CHECK(core.runtime().launch(
              {{}, argv[5], false}, "main", platform.memory, platform.capabilities) == Error::ok);
    core.tick(); // Drain pending recovery events before testing an unchanged update.
    now += 66;
    CHECK(!core.tick());
    CHECK(core.runtime().state() == State::active);
    const auto send = [&](Method method, const Writer &data, Error expected = Error::ok) {
        const auto frame = core.handle({method, 1, false, data.data}, session);
        CHECK(Reader{frame.payload}.n(2) == uint16_t(expected));
    };
    const auto setting = [&](const char *key, const char *value, Error error = Error::ok) {
        Writer data;
        data.text(key);
        data.text(value);
        send(Method::settings_set, data, error);
    };
    std::filesystem::copy_file(argv[6], core.packages().staging());
    std::string id;
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    for (const char *permission : {"app.background.execute", "audio.background"}) {
        Writer grant;
        grant.text(id);
        grant.text(permission);
        grant.text("");
        grant.n(1, 1);
        send(Method::permission_set, grant);
    }
    CHECK(core.launch(id, "main") == Error::ok);
    const auto app = [&](unsigned elapsed, Error expected) {
        CHECK(core.runtime().update(elapsed, false) == Error::ok);
        CHECK(core.scene(after) == Error::ok);
        const std::string result(reinterpret_cast<const char *>(after.data), after.used);
        CHECK(result == std::to_string(unsigned(expected)));
    };
    const auto worker = [&](Error expectedStart) {
        Writer start;
        start.n(0, 1);
        start.text(id);
        start.text("worker");
        send(Method::service_control, start, expectedStart);
        if (expectedStart != Error::ok)
            return;
        now += 100;
        core.tick();
        Writer stop;
        stop.n(1, 1);
        stop.text(id);
        stop.text("worker");
        send(Method::service_control, stop);
    };
    const auto checkSound = [&](bool allowed, Error expectedStart = Error::ok) {
        const auto apps = appTones, workers = workerTones;
        app(1, allowed ? Error::ok : Error::source_unavailable);
        worker(expectedStart);
        CHECK(appTones == apps + unsigned(allowed));
        CHECK(workerTones == workers + unsigned(allowed && expectedStart == Error::ok));
    };
    const auto initialMuteCalls = muteCalls;
    checkSound(true);
    // Night and economy both prohibit service starts, but only night silences apps.
    setting("power_profile", "night");
    checkSound(false, Error::invalid_state);
    app(2, Error::invalid_argument);
    setting("power_profile", "economy");
    checkSound(true, Error::invalid_state);
    CHECK(muteCalls == initialMuteCalls);
    setting("power_profile", "balanced");
    setting("audio_muted", "1");
    checkSound(false);
    setting("power_profile", "night");
    setting("audio_muted", "0");
    checkSound(false, Error::invalid_state);
    setting("power_profile", "balanced");
    checkSound(true);
    CHECK(muteCalls == initialMuteCalls + 2);

    // A successful time_source read during load opts in even without input.focused.
    std::filesystem::copy_file(argv[7], core.packages().staging());
    CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
    const auto launch = [&](const char *component) {
        CHECK(core.launch(id, component) == Error::ok);
        core.tick();
    };
    const auto expect = [&](const std::string &value) {
        CHECK(core.runtime().manifest().id == id);
        CHECK(core.scene(after) == Error::ok);
        const std::string result(reinterpret_cast<const char *>(after.data), after.used);
        if (result != value)
            std::cerr << "expected " << value << ", got " << result << '\n';
        CHECK(result == value);
    };
    Writer epoch;
    epoch.n(1793592000, 8);
    launch("watch");
    expect("unset");
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    rtc = 1793591000;
    CHECK(core.tick());
    expect("R");
    CHECK(!core.tick());
    send(Method::time_set, epoch);
    setting("utc_offset", "-90");
    setting("hour_format", "12");
    CHECK(core.nextWake() <= now && core.runtime().nextWake() == 0);
    expect("R");
    CHECK(core.tick());
    expect("RC");
    CHECK(core.runtime().nextWake() == UINT64_MAX && core.nextWake() > now);
    setting("utc_offset", "-090"); // Numeric equivalent.
    setting("hour_format", "12");
    setting("date_format", "dmy"); // First explicit write of the default.
    setting("show_seconds", "1");
    setting("utc_offset", "999", Error::invalid_argument);
    setting("time_source", "rtc", Error::invalid_argument);
    const auto store = std::filesystem::path(argv[1]);
    CHECK(std::filesystem::create_directory(store / "settings.bin.tmp"));
    setting("hour_format", "24", Error::io_error);
    setting("utc_offset", "0", Error::io_error);
    CHECK(core.runtime().nextWake() == UINT64_MAX); // No time_changed pending before tick.
    CHECK(std::filesystem::remove(store / "settings.bin.tmp"));
    CHECK(std::filesystem::create_directory(store / "epoch.tmp"));
    send(Method::time_set, epoch, Error::io_error);
    CHECK(std::filesystem::remove(store / "epoch.tmp"));
    core.tick();
    expect("RC");
    setting("date_format", "ymd");
    core.tick();
    expect("RCC");
    setting("week_start", "sunday");
    core.tick();
    expect("RCCC");
    setting("hour_format", "24");
    core.tick();
    expect("RCCCC");

    // Suspend and screen changes discard queued events and the subscription.
    setting("utc_offset", "15");
    CHECK(core.runtime().nextWake() == 0);
    CHECK(core.runtime().suspend() == Error::ok);
    setting("utc_offset", "30");
    CHECK(core.runtime().resume() == Error::ok);
    setting("utc_offset", "45");
    core.tick();
    expect("RCCCC");
    launch("watch");
    setting("utc_offset", "60");
    launch("quiet");
    send(Method::time_set, epoch);
    core.tick();
    expect("idle");
    launch("denied");
    setting("hour_format", "12");
    core.tick();
    expect(std::to_string(unsigned(Error::permission_denied)));

    // Input first, no premature repeat, no stolen deadline or second update.
    launch("hold");
    const auto input = [&](InputKind kind) {
        CHECK(core.runtime().postInput({kind, 1, core.runtime().generation()}) == Error::ok);
    };
    input(InputKind::press);
    setting("utc_offset", "75");
    core.tick();
    expect("PC");
    const auto due = now + 450;
    CHECK(core.runtime().nextWake() == due);
    now = due - 1;
    setting("utc_offset", "90");
    core.tick();
    expect("PCC");
    CHECK(core.runtime().nextWake() == due);
    now = due;
    send(Method::time_set, epoch);
    core.tick();
    expect("PCCCTU");
    now += 450;
    input(InputKind::release);
    setting("utc_offset", "105");
    core.tick();
    expect("PCCCTUXC");
    CHECK(core.runtime().nextWake() == UINT64_MAX);

    // Both change events and the due update share the 32-call native budget.
    launch("budget");
    now += 100;
    setting("utc_offset", "120");
    setting("power_profile", "night");
    core.tick();
    expect(std::to_string(unsigned(Error::quota_exceeded)));

    const auto selectLocale = [&](const char *selection, Error error = Error::ok) {
        Writer data;
        data.n(uint8_t(Role::locale), 1);
        data.text(selection);
        send(Method::role_set, data, error);
    };
    const auto locale = [&](bool ru, Error error = Error::ok) {
        selectLocale(ru ? "system.locale-ru/ru" : "system.locale/en", error);
    };
    // Reading an unrelated setting must not subscribe, even with the permission.
    launch("quiet");
    setting("power_profile", "balanced");
    locale(false);
    core.tick();
    expect("idle");
    launch("profile");
    expect("balanced/-");
    locale(true);
    core.tick();
    expect("balanced/-");
    setting("power_profile", "night");
    CHECK(core.runtime().nextWake() == 0);
    core.tick();
    expect("[night/-]");
    launch("language");
    expect("-/ru");
    setting("power_profile", "balanced");
    core.tick();
    expect("-/ru");
    locale(false);
    core.tick();
    expect("[-/en]");
    // A new provider with the same code is silent. Losing a previously read key is a change.
    selectLocale("test.time/english");
    core.tick();
    expect("[-/en]");
    selectLocale("test.time/partial");
    core.tick();
    expect("[-/en][-/-]");

    // Reading a different locale key must not watch the language code.
    launch("quiet");
    locale(true);
    core.tick();
    expect("idle");

    // Start with an incomplete locale. A denied read must not watch availability.
    selectLocale("test.time/partial");
    launch("profile");
    expect("balanced/-");
    locale(true);
    core.tick();
    expect("balanced/-");

    // Authorized reads must notice the first available code without a profile change.
    selectLocale("test.time/partial");
    launch("language");
    expect("-/-");
    selectLocale("test.time/partial");
    CHECK(std::filesystem::create_directory(store / "settings.bin.tmp"));
    locale(true, Error::io_error);
    CHECK(std::filesystem::remove(store / "settings.bin.tmp"));
    core.tick();
    expect("-/-");
    locale(true);
    core.tick();
    expect("[-/ru]");
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    selectLocale("test.time/partial");
    core.tick();
    expect("[-/ru][-/-]");
    locale(false);
    core.tick();
    expect("[-/ru][-/-][-/en]");

    launch("both");
    expect("balanced/en");
    locale(false);
    setting("power_profile", "balanced");
    setting("power_profile", "unknown", Error::invalid_argument);
    CHECK(std::filesystem::create_directory(store / "settings.bin.tmp"));
    locale(true, Error::io_error);
    setting("power_profile", "night", Error::io_error);
    CHECK(std::filesystem::remove(store / "settings.bin.tmp"));
    CHECK(core.runtime().nextWake() == UINT64_MAX);
    core.tick();
    expect("balanced/en");

    // Hold a touch across changes. Input precedes both events and the timer stays armed.
    input(InputKind::touch_down);
    setting("power_profile", "night");
    setting("power_profile", "economy");
    locale(true);
    core.tick();
    expect("D[economy/ru]");
    CHECK(core.runtime().nextWake() == now + 450);
    now += 450;
    input(InputKind::touch_up);
    setting("utc_offset", "135");
    locale(false);
    core.tick();
    const auto trace = "D[economy/ru]UC[economy/en]" +
        std::to_string(unsigned(Error::user_interaction_required)) + "T";
    expect(trace);
    CHECK(core.runtime().nextWake() == UINT64_MAX);

    setting("power_profile", "night");
    CHECK(core.runtime().suspend() == Error::ok);
    locale(true);
    CHECK(core.runtime().resume() == Error::ok);
    core.tick();
    expect(trace + "night/ru");
    locale(false);
    core.tick();
    expect(trace + "night/ru[night/en]");
    locale(true);
    launch("profile");
    locale(false);
    core.tick();
    expect("night/-");

    std::cout << "Lua scheduler, suspend, input permission and factory recovery: "
                 "passed\n";
}
