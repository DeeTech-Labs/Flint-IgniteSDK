#include <flint/core.h>
#include <flint/sensor_simulation.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <new>

using namespace flint;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; std::exit(1); } } while (false)
static bool trackNothrowAllocations = false;
static size_t nothrowBytes = 0;
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
    if (trackNothrowAllocations)
        nothrowBytes += size;
    try {
        return ::operator new(size);
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}
static std::string fileBytes(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
static int published(Core &core, std::string_view key) {
    FlintRender::Scene scene; CHECK(core.runtime().render({}, scene) == Error::ok);
    const std::string text(reinterpret_cast<const char *>(scene.data), scene.used);
    const auto found = text.find(std::string(key) + "="); CHECK(found != std::string::npos);
    const auto begin = found + key.size() + 1;
    return std::stoi(text.substr(begin, text.find(';', begin) - begin));
}
struct Harness {
    fs::path root;
    std::string factory;
    uint64_t now{1000}, us{}, monotonicStep{};
    bool low{}, memoryLow{};
    sensors::Simulation backend;
    Platform platform;
    std::unique_ptr<Core> core;
    Session session{true, true, 100};
    uint32_t sequence{};
    Harness(fs::path path, std::string packages, uint32_t pool = 512 * 1024) : root(std::move(path)), factory(std::move(packages)) {
        fs::create_directories(root);
        sensors::Source source; source.id = 1; source.channels = 7; source.minIntervalMs = 100;
        std::array<sensors::Vector3, 6> values{}; values[0].x = 23.5; values[1].x = 101325; values[2].x = 45;
        CHECK(backend.add(source, values) == Error::ok);
        platform.build_id = "background-core-tests";
        platform.capabilities |= CapBackground | CapComponentIpc;
        platform.memory = {512 * 1024, 0, 100000};
        platform.available_memory = [&] { return platform.memory; };
        platform.monotonic = [&] { const auto value = now; now += monotonicStep; return value; };
        platform.microseconds = [&] { return now * 1000 + ++us; };
        platform.background.maxServices = 2; platform.background.memoryBytes = pool;
        platform.background.instructionsPerWindow = 16384; platform.background.nativeCallsPerWindow = 64;
        platform.background.windowMs = 1000; platform.background.quantumInstructions = 4096;
        platform.background.quantumNativeCalls = 16; platform.background.wallUsPerWindow = 1000000;
        platform.background.callbackWallUs = 100000; platform.background.nativeWallUs = 100000;
        platform.background_available_memory = [&] { return memoryLow ? MemoryBudget{1024, 0, 100000} : platform.memory; };
        platform.background_low_energy = [&] { return low; };
        platform.sensors = &backend;
        reboot();
    }
    void reboot() {
        core.reset(); core = std::make_unique<Core>((root / "store").string(), factory, platform);
        const auto error = core->begin();
        if (error != Error::ok) std::cerr << "Core begin " << root.string() << " error " << unsigned(error) << '\n';
        CHECK(error == Error::ok); session = {true, true, ++sequence};
    }
    Frame response(Method method, Bytes data = {}) { return core->handle({method, ++sequence, false, std::move(data)}, session); }
    Error request(Method method, Bytes data = {}) {
        auto frame = response(method, std::move(data)); Reader input{frame.payload};
        auto result = Error(input.n(2)); CHECK(input.valid); return result;
    }
    std::string install(std::string name) {
        fs::copy_file(root / (name + ".ignit"), core->packages().staging(), fs::copy_options::overwrite_existing);
        std::string id; CHECK(core->packages().commit(core->packages().staging(), id) == Error::ok); return id;
    }
    Error remove(std::string_view package) {
        Writer w; w.text(package); return request(Method::remove, w.data);
    }
    Error grant(std::string_view package, std::string_view permission, bool enabled = true) {
        Writer w; w.text(package); w.text(permission); w.text(""); w.n(enabled, 1);
        return request(Method::permission_set, w.data);
    }
    Error control(unsigned action, std::string_view package) {
        Writer w; w.n(action, 1); w.text(package); w.text("worker"); return request(Method::service_control, w.data);
    }
    void tick(unsigned count = 1, uint64_t delay = 0) { now += delay; for (unsigned i = 0; i < count; ++i) core->tick(); }
    void press(int command) {
        CHECK(core->postInput({InputKind::press, command, core->runtime().generation()}) == Error::ok);
        tick();
    }
    std::map<std::string, ServiceInfo> rows(uint16_t offset = 0, uint8_t limit = 8,
        bool *hasMore = nullptr) {
        Writer w; w.n(offset, 2); w.n(limit, 1);
        const auto frame = response(Method::services, w.data); Reader r{frame.payload}; CHECK(Error(r.n(2)) == Error::ok);
        const auto count = r.n(1);
        CHECK(count <= limit);
        const auto more = r.n(1);
        CHECK(more <= 1);
        if (hasMore)
            *hasMore = more != 0;
        r.n(1);
        for (unsigned i = 0; i < 4; ++i) r.n();
        r.n(1);
        std::map<std::string, ServiceInfo> result;
        for (size_t i = 0; i < count; ++i) {
            ServiceInfo row; auto id = r.text(64); r.text(64); r.text(64);
            row.state = ServiceState(r.n(1)); row.reason = ServiceReason(r.n(1)); row.error = Error(r.n(2));
            row.instance = {r.n(8), r.n(8)}; row.used = uint32_t(r.n()); row.peak = uint32_t(r.n()); row.reserved = uint32_t(r.n());
            row.callbacks = r.n(8); row.instructions = r.n(8); row.nativeCalls = r.n(8); row.maxCallbackUs = r.n(8);
            row.wakeups = r.n(8); row.eventRejected = r.n(8); row.eventCoalesced = r.n(8);
            row.executeGranted = r.n(1); row.autostartGranted = r.n(1); row.autostart = r.n(1);
            result.emplace(std::move(id), row);
        }
        CHECK(r.done()); return result;
    }
    Error update(std::string_view fixture) {
        const auto data = fileBytes(root / (std::string(fixture) + ".ignit"));
        Sha256 sha; sha.update({reinterpret_cast<const uint8_t *>(data.data()), data.size()});
        std::string digest; constexpr char hex[] = "0123456789abcdef";
        for (auto byte : sha.finish()) { digest += hex[byte >> 4]; digest += hex[byte & 15]; }
        Writer begin; begin.n(data.size()); begin.text(digest); CHECK(request(Method::install_begin, begin.data) == Error::ok);
        for (size_t offset = 0; offset < data.size(); offset += 1024) {
            Writer chunk; chunk.n(offset); chunk.raw({reinterpret_cast<const uint8_t *>(data.data()) + offset, std::min<size_t>(1024, data.size() - offset)});
            CHECK(request(Method::install_chunk, chunk.data) == Error::ok);
        }
        return request(Method::install_commit);
    }
};
static void safeModeServices(const fs::path &fixtures, const std::string &factory) {
    Harness h(fixtures / "safe-services", factory);
    fs::copy_file(fixtures / "busy-a.ignit", h.root / "busy-a.ignit");
    const auto worker = h.install("busy-a");
    CHECK(h.grant(worker, "app.background.execute") == Error::ok);
    CHECK(h.grant(worker, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, worker) == Error::ok);
    const auto store = h.root / "store";
    const auto settings = fileBytes(store / "settings.bin");
    const auto grants = fileBytes(store / "grants.bin");
    CHECK(!settings.empty() && !grants.empty());
    h.platform.safe_mode = true;
    h.reboot();
    h.tick(3, 1000);
    CHECK(h.core->startService(worker, "worker") == Error::permission_denied);
    CHECK(h.control(0, worker) == Error::permission_denied);
    CHECK(h.control(3, worker) == Error::permission_denied);
    h.tick(3, 1000);
    const auto row = h.rows().at(worker);
    CHECK(row.autostart && row.executeGranted && row.autostartGranted);
    CHECK(row.state == ServiceState::stopped && !row.callbacks && !row.reserved);
    CHECK(
        fileBytes(store / "settings.bin") == settings && fileBytes(store / "grants.bin") == grants);
    h.platform.safe_mode = false;
    h.reboot();
    h.tick();
    CHECK(h.rows().at(worker).state == ServiceState::running);
    h.platform.safe_mode = true;
    h.reboot();
    CHECK(h.remove(worker) == Error::ok && h.rows().empty());
    h.platform.safe_mode = false;
    h.reboot();
    h.tick();
    CHECK(h.rows().empty());
}
static void publicSettings(const fs::path &fixtures, const std::string &factory) {
    Harness h(fixtures / "settings-reply", factory);
    fs::copy_file(fixtures / "busy-a.ignit", h.root / "busy-a.ignit");
    const auto worker = h.install("busy-a");
    CHECK(h.grant(worker, "app.background.execute") == Error::ok);
    CHECK(h.grant(worker, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, worker) == Error::ok);
    const auto path = h.root / "store/settings.bin";
    const auto full = fileBytes(path);
    CHECK(full.size() > MaxPayload && full.size() <= 8192);
    CHECK(u16(reinterpret_cast<const uint8_t *>(full.data())) == 128);
    const auto check = [&] {
        const auto frame = h.response(Method::settings_get);
        Reader r{frame.payload};
        CHECK(frame.payload.size() <= MaxPayload);
        const auto error = Error(r.n(2));
        if (error != Error::ok)
            std::cerr << "settings_get error " << unsigned(error) << " with 128 stored settings ("
                      << full.size() << " bytes)\n";
        CHECK(error == Error::ok);
        const auto count = r.n(2);
        CHECK(count <= 128);
        Values values;
        for (size_t i = 0; i < count; ++i) {
            const auto key = r.text(64);
            CHECK(!key.starts_with("bg."));
            CHECK(values.emplace(key, r.text(192)).second);
        }
        CHECK(r.done());
        CHECK(values.at("role1") == "system.clock/main" && values.at("hour_format") == "12");
        CHECK(values.at("date_format") == "dmy" && values.at("week_start") == "monday");
        CHECK(values.at("power_profile") == "balanced");
        CHECK(values.at("last_sync_utc") == "0" && values.at("time_source") == "unset");
        CHECK(h.rows().at(worker).autostart);
        CHECK(fileBytes(path) == full);
    };
    check();
    h.reboot();
    h.tick();
    check();
    CHECK(h.rows().at(worker).state == ServiceState::running);
    CHECK(h.control(5, worker) == Error::ok);
    h.reboot();
    h.tick();
    const auto disabled = h.rows().at(worker);
    CHECK(!disabled.autostart && disabled.state == ServiceState::stopped);
    CHECK(h.control(4, worker) == Error::ok);
    CHECK(fileBytes(path) == full);
}
static void powerProfiles(const fs::path &fixtures, const std::string &factory) {
    Harness h(fixtures / "power", factory);
    const auto install = [&](const std::string &name) {
        const auto file = name + ".ignit";
        fs::copy_file(fixtures / file, h.root / file);
        const auto id = h.install(name);
        CHECK(h.grant(id, "app.background.execute") == Error::ok);
        return id;
    };
    const auto profile = [&](std::string_view name) {
        Writer w;
        w.text("power_profile");
        w.text(name);
        CHECK(h.request(Method::settings_set, w.data) == Error::ok);
    };
    const auto a = install("busy-a"), b = install("busy-b");
    CHECK(h.grant(a, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, a) == Error::ok);
    h.tick();
    CHECK(h.rows().at(a).state == ServiceState::running);
    const auto instance = h.rows().at(a).instance;

    CHECK(h.control(0, b) == Error::ok && h.control(2, b) == Error::ok);
    for (const auto name : {"economy", "watch_only", "night"}) {
        profile(name);
        CHECK(h.control(3, b) == Error::invalid_state);
        h.tick();
        const auto rows = h.rows();
        CHECK(rows.at(a).state == ServiceState::paused && rows.at(a).reason == ServiceReason::energy);
        CHECK(rows.at(b).state == ServiceState::paused && rows.at(b).reason == ServiceReason::user);
    }
    const auto callbacks = h.rows().at(a).callbacks;
    h.low = true;
    profile("performance");
    h.tick(3, 1000);
    CHECK(h.rows().at(a).callbacks == callbacks && h.rows().at(a).reason == ServiceReason::energy);
    h.low = false;
    h.tick();
    const auto resumed = h.rows();
    CHECK(resumed.at(a).state == ServiceState::running && resumed.at(a).instance == instance);
    CHECK(resumed.at(b).state == ServiceState::paused && resumed.at(b).reason == ServiceReason::user);

    profile("economy");
    h.tick();
    CHECK(h.control(1, a) == Error::ok);
    CHECK(h.control(0, a) == Error::invalid_state);
    profile("balanced");
    h.tick();
    CHECK(h.rows().at(a).reason == ServiceReason::user && h.rows().at(a).autostart);

    // At cold boot an eligible service can wait without reserving a VM or spinning.
    profile("night");
    h.reboot();
    h.tick(3);
    const auto waiting = h.rows().at(a);
    CHECK(waiting.state == ServiceState::stopped && !waiting.reserved && waiting.autostart);
    CHECK(h.core->nextWake() > h.now);
    h.low = true;
    profile("balanced");
    h.tick();
    CHECK(h.rows().at(a).state == ServiceState::stopped);
    h.low = false;
    CHECK(h.core->nextWake() <= h.now);
    h.tick();
    CHECK(h.rows().at(a).state == ServiceState::running);
    CHECK(h.rows().at(b).state == ServiceState::stopped);

    // Manual start/stop between lifting the restriction and the deferred boot pass.
    h.low = true;
    h.reboot();
    h.tick();
    h.low = false;
    CHECK(h.control(0, a) == Error::ok && h.control(1, a) == Error::ok);
    h.tick();
    CHECK(h.rows().at(a).state == ServiceState::stopped && h.rows().at(a).autostart);
}
static void serviceRemoval(const fs::path &fixtures, const std::string &factory) {
    Harness h(fixtures / "removal", factory);
    const auto install = [&](const std::string &name) {
        const auto file = name + ".ignit";
        fs::copy_file(fixtures / file, h.root / file);
        const auto id = h.install(name);
        CHECK(h.grant(id, "app.background.execute") == Error::ok);
        return id;
    };
    const auto broken = install("load-fault");
    CHECK(h.core->startService(broken, "worker") == Error::execution_limit);
    const auto failure = h.rows().at(broken);
    CHECK(failure.state == ServiceState::faulted && !failure.reserved);
    CHECK(failure.error == Error::execution_limit && failure.reason == ServiceReason::quota);

    const auto survivor = install("busy-a");
    CHECK(h.core->startService(survivor, "worker") == Error::ok);
    const auto instance = h.rows().at(survivor).instance;
    CHECK(h.remove(broken) == Error::ok);
    // Reuse the history slot before a live service and the shared-state pool without a reboot.
    for (unsigned i = 0; i < 17; ++i) {
        const auto id = install("page-" + std::to_string(i));
        CHECK(h.core->startService(id, "worker") == Error::ok);
        h.tick(2, 1000);
        CHECK(h.rows().at(id).callbacks);
        CHECK(h.remove(id) == Error::ok);
        const auto remaining = h.rows();
        CHECK(remaining.size() == 1 && remaining.at(survivor).instance == instance);
        CHECK(remaining.at(survivor).callbacks == i + 1);
    }
    CHECK(h.remove(survivor) == Error::ok);

    // A byte-identical reinstall must not see the old preference, history or revision.
    const auto id = install("a");
    CHECK(h.grant(id, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, id) == Error::ok);
    CHECK(h.core->launch(id, "main") == Error::ok);
    CHECK(h.core->startService(id, "worker") == Error::ok);
    h.press(2);
    CHECK(published(*h.core, "result") == int(Error::ok));
    h.press(7);
    h.tick(2);
    const auto saved = h.root / "store" / ("shared-" + id + ".bin");
    CHECK(fs::exists(saved));
    h.press(6);
    h.tick(3, 1000);
    CHECK(h.rows().at(id).eventRejected > 0);
    CHECK(h.remove(id) == Error::ok);
    CHECK(!fs::exists(saved));
    CHECK(h.install("a") == id);
    const auto fresh = h.rows().at(id);
    CHECK(!fresh.autostart && !fresh.executeGranted && !fresh.autostartGranted);
    CHECK(!fresh.callbacks && fresh.instance == InstanceKey{});
    CHECK(h.grant(id, "app.background.execute") == Error::ok);
    CHECK(h.core->launch(id, "main") == Error::ok);
    CHECK(h.core->startService(id, "worker") == Error::ok);
    h.press(2);
    CHECK(published(*h.core, "result") == int(Error::ok));
    h.tick(2);
    CHECK(!h.rows().at(id).eventRejected);
    h.reboot();
    CHECK(!h.rows().at(id).autostart);

    CHECK(h.grant(id, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, id) == Error::ok);
    // A failed reference rename must leave the running instance, grants and policy intact.
    CHECK(h.core->startService(id, "worker") == Error::ok);
    const auto store = h.root / "store";
    const auto marker = store / (id + ".removing");
    const auto settings = fileBytes(store / "settings.bin");
    const auto grants = fileBytes(store / "grants.bin");
    const auto instanceBefore = h.rows().at(id).instance;
    CHECK(fs::create_directory(marker));
    CHECK(h.remove(id) == Error::io_error);
    CHECK(fileBytes(store / "settings.bin") == settings);
    CHECK(fileBytes(store / "grants.bin") == grants);
    CHECK(h.rows().at(id).instance == instanceBefore && h.rows().at(id).autostart);
    CHECK(fs::remove(marker));
    h.reboot();
    h.tick(2);
    CHECK(h.rows().at(id).autostart && h.rows().at(id).state == ServiceState::running);
    // Removing a package must also clear preferences when Core cannot allocate the pool.
    const auto pool = h.platform.background.memoryBytes;
    h.platform.background.memoryBytes = 1;
    h.reboot();
    const auto blocked = h.root / "store" / "settings.bin.tmp";
    fs::create_directory(blocked);
    CHECK(h.remove(id) == Error::io_error);
    fs::remove(blocked);
    CHECK(h.remove(id) == Error::ok);
    h.platform.background.memoryBytes = pool;
    h.reboot();
    CHECK(h.install("a") == id);
    CHECK(!h.rows().at(id).autostart);
}
static void interruptedRemoval(const fs::path &fixtures, const std::string &factory) {
    Harness h(fixtures / "interrupted", factory);
    const auto store = h.root / "store";
    const auto settings = store / "settings.bin";
    const auto grants = store / "grants.bin";
    const auto enable = [&](const std::string &name) {
        const auto file = name + ".ignit";
        fs::copy_file(fixtures / file, h.root / file);
        const auto id = h.install(name);
        CHECK(h.grant(id, "app.background.execute") == Error::ok);
        CHECK(h.grant(id, "app.background.autostart") == Error::ok);
        CHECK(h.control(4, id) == Error::ok);
        return id;
    };
    const auto survivor = enable("b");
    const auto survivorSettings = fileBytes(settings);
    const auto survivorGrants = fileBytes(grants);
    const auto id = enable("a");
    const auto marker = store / (id + ".removing");
    const auto grantsTemp = store / "grants.bin.tmp";
    const auto bothSettings = fileBytes(settings);
    const auto bothGrants = fileBytes(grants);
    CHECK(fs::create_directory(grantsTemp));
    CHECK(h.remove(id) == Error::io_error);
    CHECK(!fs::exists(marker) && !fs::exists(store / "settings.bin.tmp"));
    CHECK(fileBytes(settings) == bothSettings && fileBytes(grants) == bothGrants);
    CHECK(fs::remove(grantsTemp));
    // Fail the second publication after .ref and settings have already changed.
    fs::rename(grants, store / "saved-grants");
    CHECK(fs::create_directory(grants));
    CHECK(h.remove(id) == Error::io_error);
    CHECK(fs::is_regular_file(marker) && !h.rows().contains(id));
    CHECK(fileBytes(settings) == survivorSettings);
    CHECK(h.rows().at(survivor).autostart);
    fs::copy_file(h.root / "a.ignit", h.core->packages().staging());
    std::string installed;
    CHECK(h.core->packages().commit(h.core->packages().staging(), installed) == Error::io_error);
    h.core.reset();
    {
        Core restart(store.string(), factory, h.platform);
        CHECK(restart.begin() == Error::io_error); // An unreadable file is not an empty one.
        CHECK(fs::is_regular_file(marker));
        CHECK(fs::remove(grants));
        fs::rename(store / "saved-grants", grants);
        CHECK(fs::create_directory(grantsTemp));
        CHECK(restart.begin() == Error::io_error);
        CHECK(fileBytes(settings) == survivorSettings && fileBytes(grants) == bothGrants);
        CHECK(fs::is_regular_file(marker));
        CHECK(fs::remove(grantsTemp));
    }
    h.reboot();
    CHECK(!fs::exists(marker));
    CHECK(fileBytes(settings) == survivorSettings && fileBytes(grants) == survivorGrants);
    CHECK(h.install("a") == id);
    const auto clean = h.rows().at(id);
    CHECK(!clean.autostart && !clean.executeGranted && !clean.autostartGranted);
    // Rebuild from the latest files for each marker. Ignore abandoned temporary snapshots.
    CHECK(h.grant(id, "app.background.execute") == Error::ok);
    CHECK(h.grant(id, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, id) == Error::ok);
    const auto other = enable("busy-a");
    h.core.reset();
    // A conflicting live reference must be checked before touching either file.
    const auto allSettings = fileBytes(settings);
    const auto allGrants = fileBytes(grants);
    fs::copy_file(store / (id + ".ref"), marker);
    {
        Core restart(store.string(), factory, h.platform);
        CHECK(restart.begin() == Error::io_error);
        CHECK(fileBytes(settings) == allSettings && fileBytes(grants) == allGrants);
    }
    CHECK(fs::remove(marker));
    for (const auto &package : {id, other})
        fs::rename(store / (package + ".ref"), store / (package + ".removing"));
    std::ofstream(store / "settings.bin.tmp") << "obsolete";
    std::ofstream(grantsTemp) << "obsolete";
    // Only the second marker remains when its final data cleanup fails.
    const auto blockedData = store / ("app-" + other + ".kv");
    CHECK(fs::create_directory(blockedData));
    {
        Core restart(store.string(), factory, h.platform);
        CHECK(restart.begin() == Error::io_error);
        CHECK(!fs::exists(marker) && fs::is_regular_file(store / (other + ".removing")));
        CHECK(fileBytes(settings) == survivorSettings && fileBytes(grants) == survivorGrants);
    }
    CHECK(fs::remove(blockedData));
    h.reboot();
    CHECK(fileBytes(settings) == survivorSettings && fileBytes(grants) == survivorGrants);
    CHECK(!fs::exists(marker) && !fs::exists(store / (other + ".removing")));
    h.tick(2);
    const auto rows = h.rows();
    CHECK(rows.size() == 1 && rows.at(survivor).state == ServiceState::running);
    CHECK(rows.at(survivor).executeGranted && rows.at(survivor).autostartGranted);
    CHECK(rows.at(survivor).autostart);
}
static void checkAllIndexed(const PackageManager &packages, size_t count) {
    const auto entries = packages.list();
    CHECK(packages.catalogIndexed());
    CHECK(entries.size() == count);
    for (const auto &entry : entries) {
        Installed selected;
        File file;
        Package package;
        CHECK(packages.openKnownFactory(entry.manifest.id, Role::none, selected, file, package));
        CHECK(selected.factory && selected.path == entry.path);
    }
}
static void checkFactoryIndex(Harness &catalog, const fs::path &fixtures) {
    // Put the launcher at the tail of the actual enumeration, without relying on
    // filenames or creation order. Swap contents only in this private copy.
    const fs::path source = catalog.factory;
    const auto factory = catalog.root / "full-factory";
    fs::copy(source, factory, fs::copy_options::recursive);
    fs::path last;
    size_t count = 0;
    for (const auto &entry : fs::directory_iterator(factory)) {
        if (entry.path().extension() != ".ignit")
            continue;
        last = entry.path();
        ++count;
    }
    CHECK(count > 0);
    Installed provider;
    CHECK(catalog.core->packages().locate("system.launcher", provider) == Error::ok);
    const auto launcher = factory / fs::path(provider.path).filename();
    if (last != launcher) {
        fs::copy_file(source / last.filename(), launcher, fs::copy_options::overwrite_existing);
        fs::copy_file(source / launcher.filename(), last, fs::copy_options::overwrite_existing);
    }
    catalog.factory = factory.string();
    catalog.reboot();
    auto &packages = catalog.core->packages();
    CHECK(packages.catalogIndexed());
    checkAllIndexed(packages, count);

    // Only a successful indexed open reaches the input guard and enables a retry.
    catalog.tick();
    FlintRender::Scene scene;
    CHECK(catalog.core->scene(scene) == Error::ok);
    CHECK(catalog.core->prewarmLauncherPreview([] { return true; }));
    CHECK(catalog.core->prewarmLauncherPreview());

    // A damaged indexed package invalidates both hints and the catalog revision.
    CHECK(writeAtomic(last.string(), Bytes{0, 1, 2}));
    {
        Installed selected;
        File file;
        Package package;
        CHECK(!packages.openKnownFactory("system.launcher", Role::launcher, selected, file, package));
        CHECK(!packages.catalogIndexed());
    } // Close even a rejected file before replacing it on Windows.

    // Grow the real catalog to the protection limit with distinct service IDs.
    catalog.core.reset();
    fs::copy_file(provider.path, last, fs::copy_options::overwrite_existing);
    constexpr size_t limit = 32;
    for (size_t i = count; i < limit; ++i) {
        const auto name = "page-" + std::to_string(i - count) + ".ignit";
        fs::copy_file(fixtures / name, factory / name);
    }
    // The boundary exercises storage directly, without booting the UI for each size.
    PackageManager index((catalog.root / "index-store").string(), factory.string(),
        catalog.platform.memory, catalog.platform.capabilities, true, true, true);
    CHECK(index.begin() == Error::ok);
    checkAllIndexed(index, limit);

    fs::copy_file(fixtures / "busy-a.ignit", factory / "extra.ignit");
    CHECK(index.begin() == Error::ok);
    const auto expanded = index.list();
    CHECK(expanded.size() == limit + 1 && !index.catalogIndexed());
    const auto &tail = expanded.back();
    Installed selected;
    File file;
    Package package;
    CHECK(!index.openKnownFactory(tail.manifest.id, Role::none, selected, file, package));
    CHECK(index.locate(tail.manifest.id, selected) == Error::ok && selected.path == tail.path);
    catalog.factory = source.string();
    catalog.reboot();
}
static void factoryIndex(const fs::path &fixtures, const std::string &factory) {
    // Compare page contents with their individual rows, independent of directory order.
    Harness catalog(fixtures / "page-catalog", factory);
    catalog.platform.read_only_factory = catalog.platform.system_ui = true;
    checkFactoryIndex(catalog, fixtures);
    CHECK(catalog.rows().empty()); // The first install must invalidate this empty count.
    for (unsigned i = 0; i < 10; ++i) {
        const auto name = "page-" + std::to_string(i);
        fs::copy_file(fixtures / (name + ".ignit"), catalog.root / (name + ".ignit"));
        const auto package = catalog.install(name);
        if (i % 2 == 0)
            CHECK(catalog.grant(package, "app.background.execute") == Error::ok);
    }
    bool more = false;
    const auto page = catalog.rows(0, 8, &more);
    CHECK(page.size() == 8 && more);
    const auto tail = catalog.rows(8, 8, &more);
    CHECK(tail.size() == 2 && !more);
    CHECK(catalog.rows(10, 8, &more).empty() && !more);
    CHECK(catalog.rows(UINT16_MAX, 1, &more).empty() && !more);
    for (uint16_t n = 0; n < 10; ++n) {
        const auto individual = catalog.rows(n, 1, &more);
        CHECK(individual.size() == 1 && more == (n < 9));
        const auto &[id, info] = *individual.begin();
        const auto &expectedPage = n < 8 ? page : tail;
        CHECK(expectedPage.contains(id));
        CHECK(info.executeGranted == expectedPage.at(id).executeGranted);
    }
    // A complete service-free factory can skip package reads but must still hide
    // a user service shadowed by a factory app. A factory service needs the normal scan.
    const auto upgraded = catalog.root / "upgraded";
    fs::copy(factory, upgraded, fs::copy_options::recursive);
    fs::copy_file(fixtures / "reserved.ignit", upgraded / "app.ignit");
    catalog.factory = upgraded.string();
    catalog.reboot();
    CHECK(catalog.core->packages().catalogIndexed());
    // Make a rescan observable: losing the protected ID would expose page-0.
    CHECK(fs::remove(upgraded / "app.ignit"));
    auto visible = catalog.rows(0, 8);
    visible.merge(catalog.rows(8, 8));
    CHECK(visible.size() == 9 && !visible.contains("test.page-0"));
    catalog.core.reset();
    fs::copy_file(fixtures / "reserved.ignit", upgraded / "app.ignit");
    fs::copy_file(fixtures / "busy-a.ignit", upgraded / "service.ignit");
    catalog.reboot();
    visible = catalog.rows(0, 8);
    visible.merge(catalog.rows(8, 8));
    CHECK(visible.size() == 10 && visible.contains("test.busy-a"));
}
int main(int argc, char **argv) {
    if (argc == 4 && std::string_view(argv[3]) == "--factory-index") {
        factoryIndex(argv[1], argv[2]);
        return 0;
    }
    CHECK(argc == 3); Harness h(argv[1], argv[2]);
    // Service churn needs a working clock, but no other factory providers.
    const auto removalFactory = h.root / "removal-factory";
    fs::create_directory(removalFactory);
    fs::copy_file(fs::path(h.factory) / "clock.ignit", removalFactory / "clock.ignit");
    safeModeServices(h.root, h.factory);
    publicSettings(h.root, removalFactory.string());
    powerProfiles(h.root, removalFactory.string());
    serviceRemoval(h.root, removalFactory.string());
    interruptedRemoval(h.root, removalFactory.string());
    const auto a = h.install("a"), b = h.install("b");
    const auto busyA = h.install("busy-a"), busyB = h.install("busy-b");
    CHECK(h.core->launch(a, "main") == Error::ok);
    CHECK(h.core->startService(a, "worker") == Error::permission_denied);
    CHECK(h.grant(a, "app.background.execute") == Error::ok);
    CHECK(h.grant(a, "sensors.temperature") == Error::ok);
    CHECK(h.core->startService(a, "worker") == Error::ok);
    h.tick(3); h.tick(3, 100);
    CHECK(h.rows().at(a).state == ServiceState::running);
    CHECK(h.rows().at(a).used <= h.rows().at(a).reserved && h.rows().at(a).peak <= h.rows().at(a).reserved);
    h.press(1); CHECK(published(*h.core, "result") == 0 && published(*h.core, "read") > 0);
    const auto conversionDue = h.backend.nextWake();
    CHECK(conversionDue != UINT64_MAX && conversionDue > h.now && h.core->nextWake() <= conversionDue);
    h.press(22); CHECK(published(*h.core, "result") == 5); // Package grant cannot replace this UI's missing declaration.
    h.press(8); CHECK(published(*h.core, "result") == 14); // UI cannot cancel a service-owned sensor handle.
    h.press(2); CHECK(published(*h.core, "result") == 16); // CAS is a real shared-state conflict.
    h.press(14); CHECK(published(*h.core, "result") == 7);
    h.press(3); h.tick(3); CHECK(published(*h.core, "messages") > 0);
    // Messages accepted while paused and just after resume belong to the same live worker.
    const auto beforePause = published(*h.core, "messages");
    CHECK(h.control(2, a) == Error::ok);
    h.press(3);
    CHECK(published(*h.core, "result") == 0);
    h.tick(2, 1000);
    CHECK(published(*h.core, "messages") == beforePause);
    CHECK(h.control(3, a) == Error::ok);
    h.press(3);
    CHECK(published(*h.core, "result") == 0);
    h.tick(3);
    CHECK(published(*h.core, "messages") == beforePause + 2);
    // Returning from low energy queues policy(false) before the first resumed dispatch.
    h.low = true;
    h.tick();
    h.low = false;
    h.tick(3, 1000);
    CHECK(published(*h.core, "messages") == beforePause + 3);
    const auto deliveredBeforeStop = published(*h.core, "messages");
    h.press(3); // Response is queued after the foreground dispatch in this Core pass.
    CHECK(h.core->stopService(a) == Error::ok); h.tick(3);
    CHECK(published(*h.core, "messages") == deliveredBeforeStop);
    CHECK(h.core->startService(a, "worker") == Error::ok); h.tick(3, 1000);
    // Stopping instead of resuming must discard requests queued for the old worker.
    CHECK(h.control(2, a) == Error::ok);
    h.press(3);
    CHECK(published(*h.core, "result") == 0);
    CHECK(h.core->stopService(a) == Error::ok);
    CHECK(h.core->startService(a, "worker") == Error::ok);
    h.tick(3, 1000);
    CHECK(published(*h.core, "messages") == deliveredBeforeStop);
    h.press(6); CHECK(published(*h.core, "read") >= 4);
    CHECK(h.rows().at(a).eventRejected >= 4);
    h.tick(5, 1000);
    CHECK(h.grant(b, "app.background.execute") == Error::ok && h.grant(b, "sensors.temperature") == Error::ok);
    CHECK(h.core->startService(b, "worker") == Error::ok); h.tick(4);
    const auto generation = h.rows().at(a).instance;
    CHECK(h.core->launch(b, "main") == Error::ok); h.tick(4, 1000);
    CHECK(h.rows().at(a).instance == generation && h.rows().at(a).state == ServiceState::running);
    CHECK(h.core->runtime().stop() == Error::ok);
    const auto physical = h.backend.sampleCount(); h.tick(4, 100);
    CHECK(h.backend.sampleCount() == physical + 1); // Both services consume one physical collection.
    CHECK(h.rows().at(a).state == ServiceState::running && h.rows().at(b).state == ServiceState::running);
    h.low = true; h.tick(2);
    CHECK(h.rows().at(a).state == ServiceState::paused && h.rows().at(b).state == ServiceState::paused);
    const auto stoppedSamples = h.backend.sampleCount(); h.tick(4, 1000);
    CHECK(h.backend.sampleCount() == stoppedSamples);
    CHECK(h.grant(a, "app.background.execute", false) == Error::ok);
    CHECK(h.rows().at(a).state == ServiceState::stopped && !h.rows().at(a).reserved);
    h.low = false; h.tick(3); CHECK(h.rows().at(b).state == ServiceState::running);
    CHECK(h.grant(a, "app.background.execute") == Error::ok);
    CHECK(h.core->startService(a, "worker") == Error::ok); h.tick(4, 1000);
    CHECK(h.core->launch(a, "main") == Error::ok);
    h.press(15); CHECK(h.core->stopService(a) == Error::ok);
    CHECK(h.core->startService(a, "worker") == Error::ok); h.tick(3, 1000);
    h.press(16); h.tick(3); h.press(17); CHECK(published(*h.core, "read") == 14);
    const auto store = fs::path(h.core->packages().root());
    fs::create_directory(store / "grants.bin.tmp");
    CHECK(h.grant(a, "app.background.execute", false) == Error::io_error);
    CHECK(h.rows().at(a).state == ServiceState::stopped);
    CHECK(h.core->startService(a, "worker") == Error::permission_denied);
    h.press(3); CHECK(published(*h.core, "result") == 7); // Another package's live "worker" is not an IPC destination.
    fs::remove(store / "grants.bin.tmp");
    CHECK(h.grant(a, "app.background.execute") == Error::ok);
    h.memoryLow = true; CHECK(h.core->startService(a, "worker") == Error::resource_exhausted);
    CHECK(h.core->runtime().manifest().id == a && h.rows().at(b).state == ServiceState::running);
    h.memoryLow = false;
    // An invalid batch faults only its calling UI and cannot partially modify shared state.
    CHECK(h.core->startService(a, "worker") == Error::ok); h.tick(3, 1000);
    h.press(4); CHECK(h.core->lastLogicError() == Error::invalid_argument);
    CHECK(h.rows().at(a).state == ServiceState::running);
    CHECK(h.core->launch(a, "main") == Error::ok); h.press(5); CHECK(published(*h.core, "result") == 7);
    // Service faults are isolated, and a fault is not automatically retried.
    for (int command : {10, 11, 12}) {
        if (command == 10) {
            CHECK(h.grant(a, "app.background.autostart") == Error::ok);
            CHECK(h.control(4, a) == Error::ok);
        }
        h.tick(3, 1000); h.press(command); h.tick(4);
        CHECK(h.rows().at(a).state == ServiceState::faulted);
        CHECK(h.rows().at(a).error == (command == 12 ? Error::resource_exhausted : Error::execution_limit));
        CHECK(!h.rows().at(a).reserved && h.rows().at(b).state == ServiceState::running);
        CHECK(h.core->runtime().manifest().id == a && h.core->runtime().state() == State::active);
        const auto callbacks = h.rows().at(a).callbacks; h.tick(10, 1000);
        CHECK(h.rows().at(a).callbacks == callbacks);
        if (command == 10) {
            CHECK(!h.rows().at(a).autostart);
            h.reboot(); h.tick(5);
            CHECK(h.rows().at(a).state == ServiceState::stopped);
            CHECK(h.core->launch(a, "main") == Error::ok);
            CHECK(h.core->startService(b, "worker") == Error::ok);
        }
        CHECK(h.core->startService(a, "worker") == Error::ok);
    }
    CHECK(h.core->stopService(a) == Error::ok);
    CHECK(h.core->stopService(b) == Error::ok);
    CHECK(h.grant(a, "app.background.autostart", false) == Error::ok);
    // Always-ready services exercise the monotonic-window budget and rotating dispatch order.
    for (const auto &id : {busyA, busyB}) { CHECK(h.grant(id, "app.background.execute") == Error::ok); CHECK(h.core->startService(id, "worker") == Error::ok); }
    h.tick(100, 1000);
    const auto fair = h.rows(); const auto &fa = fair.at(busyA), &fb = fair.at(busyB);
    CHECK(fa.state == ServiceState::running && fb.state == ServiceState::running && fa.callbacks && fb.callbacks);
    CHECK(fa.instructions + fb.instructions <= h.platform.background.instructionsPerWindow);
    CHECK(fa.nativeCalls + fb.nativeCalls <= h.platform.background.nativeCallsPerWindow);
    CHECK(std::abs(int64_t(fa.callbacks) - int64_t(fb.callbacks)) <= 1);
    h.tick(100); CHECK(h.rows().at(busyA).callbacks == fa.callbacks && h.rows().at(busyB).callbacks == fb.callbacks);
    CHECK(h.core->nextWake() > h.now); // Exhausted owner events cannot create a busy loop.
    h.tick(4, 1000); CHECK(h.rows().at(busyA).callbacks > fa.callbacks && h.rows().at(busyB).callbacks > fb.callbacks);
    CHECK(h.core->stopService(busyA) == Error::ok && h.core->stopService(busyB) == Error::ok);
    CHECK(!h.rows().at(busyA).used && !h.rows().at(busyB).used);
    // Autostart requires both grants and the explicit generation-bound preference.
    CHECK(h.control(4, a) == Error::permission_denied);
    CHECK(h.grant(a, "app.background.autostart") == Error::ok && h.control(4, a) == Error::ok);
    // Loading may advance real time within the same Core pass, unlike a frozen simulator.
    h.monotonicStep = 1;
    h.reboot(); h.tick(4); CHECK(h.rows().at(a).state == ServiceState::running);
    // A read-only system UI must still run the generation-checked autostart pass.
    h.platform.read_only_factory = h.platform.system_ui = true;
    h.reboot();
    h.tick(4);
    CHECK(h.rows().at(a).state == ServiceState::running);
    h.monotonicStep = 0;
    CHECK(h.core->launch(a, "main") == Error::ok); h.tick(3, 1000);
    const auto grants = fileBytes(store / "grants.bin"), epoch = fileBytes(store / "epoch");
    for (unsigned i = 0; i < 10; ++i) h.tick(3, 100);
    CHECK(fileBytes(store / "grants.bin") == grants && fileBytes(store / "epoch") == epoch);
    CHECK(!fs::exists(store / "shared-test.a.bin"));
    h.press(13); h.tick(4); h.press(9); CHECK(published(*h.core, "read") == 0);
    CHECK(fs::exists(store / "shared-test.a.bin"));
    const auto persisted = fileBytes(store / "shared-test.a.bin");
    h.press(13); h.tick(4); h.press(9); CHECK(published(*h.core, "read") == 9);
    CHECK(fileBytes(store / "shared-test.a.bin") == persisted);
    h.tick(3, 60000); h.press(13); h.tick(4); h.press(9); CHECK(published(*h.core, "read") == 0);
    CHECK(h.update("a-v2") == Error::ok);
    CHECK(h.rows().at(a).state == ServiceState::stopped);
    CHECK(h.core->startService(a, "worker") == Error::permission_denied);
    h.reboot(); h.tick(4); CHECK(h.rows().at(a).state == ServiceState::stopped);
    CHECK(h.grant(a, "app.background.execute") == Error::ok && h.grant(a, "sensors.temperature") == Error::ok);
    CHECK(h.grant(a, "app.background.autostart") == Error::ok);
    h.reboot(); h.tick(4); // Reapproval alone cannot resurrect an old package-generation preference.
    CHECK(h.rows().at(a).state == ServiceState::stopped);
    CHECK(h.core->startService(a, "worker") == Error::ok); h.tick(3, 1000);
    CHECK(h.remove(a) == Error::ok);
    CHECK(!h.rows().contains(a));
    const auto example = h.install("example");
    for (const auto *permission : {"app.background.execute", "sensors.temperature", "sensors.humidity"})
        CHECK(h.grant(example, permission) == Error::ok);
    CHECK(h.core->startService(example, "worker") == Error::ok); h.tick(4, 1000);
    const auto exampleState = store / ("shared-" + example + ".bin");
    for (unsigned i = 0; i < 11; ++i) h.tick(4, 5000);
    CHECK(!fs::exists(exampleState));
    h.tick(4, 5000); CHECK(fs::exists(exampleState));
    const auto savedExample = fileBytes(exampleState);
    h.tick(4, 5000); CHECK(fileBytes(exampleState) == savedExample);
    CHECK(h.core->stopService(example) == Error::ok);
    // A failing lifecycle callback releases the instance and its handles on every pause path.
    for (const auto *fixture : {"pause-fault", "resume-fault"}) {
        const auto package = h.install(fixture);
        CHECK(h.grant(package, "app.background.execute") == Error::ok);
        CHECK(h.grant(package, "sensors.temperature") == Error::ok);
        CHECK(h.core->startService(package, "worker") == Error::ok); h.tick(4, 1000);
        if (std::string_view(fixture) == "pause-fault") {
            CHECK(h.control(2, package) == Error::execution_limit);
        } else {
            CHECK(h.control(2, package) == Error::ok);
            CHECK(h.control(3, package) == Error::ok); h.tick(4, 1000);
        }
        CHECK(h.rows().at(package).state == ServiceState::faulted);
        CHECK(!h.rows().at(package).reserved && !h.rows().at(package).autostart);
        const auto samples = h.backend.sampleCount(); h.tick(5, 1000);
        CHECK(h.backend.sampleCount() == samples && h.backend.nextWake() == UINT64_MAX);
        CHECK(h.core->startService(package, "worker") == Error::ok); h.tick(4, 1000);
        h.low = true; h.tick(2);
        if (std::string_view(fixture) == "pause-fault") {
            CHECK(h.rows().at(package).state == ServiceState::faulted && !h.rows().at(package).reserved);
        } else {
            CHECK(h.rows().at(package).state == ServiceState::paused);
        }
        h.low = false; h.tick(4, 1000);
        CHECK(h.rows().at(package).state == ServiceState::faulted && !h.rows().at(package).reserved);
    }
    const auto stopFault = h.install("stop-fault");
    CHECK(h.grant(stopFault, "app.background.execute") == Error::ok);
    CHECK(h.grant(stopFault, "sensors.temperature") == Error::ok);
    CHECK(h.grant(stopFault, "app.background.autostart") == Error::ok);
    CHECK(h.control(4, stopFault) == Error::ok);
    CHECK(h.core->startService(stopFault, "worker") == Error::ok); h.tick(4, 1000);
    CHECK(h.control(1, stopFault) == Error::execution_limit);
    CHECK(h.rows().at(stopFault).state == ServiceState::faulted);
    CHECK(!h.rows().at(stopFault).reserved && !h.rows().at(stopFault).autostart);
    const auto samplesAfterStopFault = h.backend.sampleCount(); h.tick(4, 1000);
    CHECK(h.backend.sampleCount() == samplesAfterStopFault);
    // The actual two example VMs fit the real model pool without changing their budgets.
    Harness model(h.root / "model-pool", argv[2], 131072);
    for (const auto *name : {"pool-a", "pool-b"}) {
        fs::copy_file(h.root / (std::string(name) + ".ignit"), model.root / (std::string(name) + ".ignit"), fs::copy_options::overwrite_existing);
        const auto package = model.install(name);
        for (const auto *permission : {"app.background.execute", "sensors.temperature", "sensors.humidity"})
            CHECK(model.grant(package, permission) == Error::ok);
        CHECK(model.core->startService(package, "worker") == Error::ok);
    }
    model.tick(5, 1000);
    const auto poolRows = model.rows();
    CHECK(poolRows.size() == 2);
    for (const auto &[id, row] : poolRows) {
        (void)id;
        CHECK(row.state == ServiceState::running && row.reserved == 49152);
        CHECK(row.used <= row.reserved && row.peak <= row.reserved && row.callbacks > 0);
    }
    // One dispatch per window, plus one foreground-driven pass after the budget runs out.
    // A deferred attempt must not consume a worker's turn in the next window.
    h.platform.background.nativeCallsPerWindow = h.platform.background.quantumNativeCalls;
    h.reboot();
    for (const auto &id : {busyA, busyB})
        CHECK(h.core->startService(id, "worker") == Error::ok);
    for (unsigned window = 0; window < 4; ++window) {
        h.tick(2, h.platform.background.windowMs);
        CHECK(h.core->nextWake() > h.now);
    }
    const auto rotations = h.rows();
    CHECK(rotations.at(busyA).callbacks == 2 && rotations.at(busyB).callbacks == 2);

    // The model ceiling is higher than the workers' requested instruction budgets.
    // The second worker can run immediately on the credits left by the first.
    h.platform.background.nativeCallsPerWindow = 64;
    h.platform.background.instructionsPerWindow = h.platform.background.quantumInstructions = 8192;
    h.reboot();
    for (const auto &id : {busyA, busyB})
        CHECK(h.core->startService(id, "worker") == Error::ok);
    h.tick(1, h.platform.background.windowMs);
    CHECK(h.core->nextWake() <= h.now);
    h.tick();
    const auto paired = h.rows();
    CHECK(paired.at(busyA).callbacks == 1 && paired.at(busyB).callbacks == 1);
    // A configured pool that cannot hold the fixed infrastructure is not admitted.
    // Compare it with background support disabled to isolate the bootstrap allocation.
    Platform minimal = h.platform;
    minimal.background.maxServices = 0;
    const auto bootstrapBytes = [&](Platform platform) {
        Core core((h.root / "bootstrap").string(), h.factory, std::move(platform));
        nothrowBytes = 0;
        trackNothrowAllocations = true;
        const auto error = core.begin();
        trackNothrowAllocations = false;
        CHECK(error == Error::ok);
        CHECK(core.runtime().state() == State::active);
        return nothrowBytes;
    };
    const auto withoutBackground = bootstrapBytes(minimal);
    minimal.background.maxServices = 1;
    minimal.background.memoryBytes = 1;
    const auto withTinyPool = bootstrapBytes(minimal);
    if (withTinyPool != withoutBackground)
        std::cerr << "Background bootstrap bytes (disabled / tiny pool): "
                  << withoutBackground << " / " << withTinyPool << '\n';
    CHECK(withTinyPool == withoutBackground);
    // An accepted flush must retain space to report its completion even when
    // ordinary messages arrive before the asynchronous write.
    for (int scenario : {1, 2, 3}) {
        const int command = scenario == 2 ? 2 : 1;
        Harness pressured(h.root / ("flush-test-" + std::to_string(scenario)), argv[2]);
        fs::copy_file(h.root / "flush.ignit", pressured.root / "flush.ignit");
        const auto package = pressured.install("flush");
        CHECK(pressured.grant(package, "app.background.execute") == Error::ok);
        CHECK(pressured.core->launch(package, "main") == Error::ok);
        CHECK(pressured.core->startService(package, "worker") == Error::ok);
        const auto saved = pressured.root / "store" / ("shared-" + package + ".bin");
        if (scenario == 3)
            fs::create_directory(saved.string() + ".tmp");
        pressured.tick(2);
        pressured.press(command);
        pressured.tick(1, 100);
        pressured.tick(3);
        pressured.press(3);
        const auto status = published(*pressured.core, "status");
        const auto posts = published(*pressured.core, "posts");
        const auto ack = published(*pressured.core, "ack");
        if (command == 1) {
            const auto expected = scenario == 3 ? Error::io_error : Error::ok;
            CHECK(status == int(Error::ok) && fs::exists(saved) == (expected == Error::ok));
            CHECK(ack == int(expected) && posts == 7);
        } else {
            CHECK(status == int(Error::quota_exceeded) && posts == 8);
            CHECK(ack == -1 && !fs::exists(saved));
        }
    }
    std::cout << "Background Core permissions, ownership, lifecycle, budgets, IPC, persistence and updates passed\n";
}
