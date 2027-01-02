#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <iterator>

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
using namespace flint;
static Bytes load(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
struct SourceState {
    const Bytes &bytes;
    size_t calls{}, readBytes{}, failAt{};
    Source source() {
        return {this, uint32_t(bytes.size()),
            [](void *context, uint32_t offset, std::span<uint8_t> output) {
                auto &state = *static_cast<SourceState *>(context);
                if (++state.calls == state.failAt)
                    return false;
                if (offset > state.bytes.size() || output.size() > state.bytes.size() - offset)
                    return false;
                state.readBytes += output.size();
                std::copy_n(state.bytes.data() + offset, output.size(), output.data());
                return true;
            }};
    }
};
static void checkManifestReadErrors(const Bytes &bytes) {
    SourceState source{bytes};
    Package package;
    CHECK(package.open(source.source()) == Error::ok);
    Manifest manifest;
    source.calls = 0;
    CHECK(loadManifest(package, manifest) == Error::ok);
    const auto reads = source.calls;
    for (size_t i = 1; i <= reads; ++i) {
        source.calls = 0;
        source.failAt = i;
        CHECK(loadManifest(package, manifest) == Error::io_error);
    }
}
static std::string digest(const Bytes &data) {
    Sha256 hash;
    hash.update(data);
    std::string result;
    for (const auto byte : hash.finish()) {
        result += "0123456789abcdef"[byte >> 4];
        result += "0123456789abcdef"[byte & 15];
    }
    return result;
}
static std::string diagnostic(Core &core, Session &session, std::string_view key) {
    const auto frame = core.handle({Method::diagnostics, 91, false, {}}, session);
    CHECK(frame.payload.size() <= MaxPayload);
    Reader reader{frame.payload};
    CHECK(reader.n(2) == uint16_t(Error::ok));
    const auto count = reader.n(2);
    std::string found;
    for (unsigned i = 0; i < count; ++i) {
        const auto name = reader.text(80);
        const auto value = reader.text(192);
        if (name == key)
            found = value;
    }
    CHECK(reader.done());
    return found;
}
static void checkGrantPublication(char **argv) {
    namespace fs = std::filesystem;
    const auto store = fs::path(argv[1]).parent_path() / "grants";
    const auto grants = store / "grants.bin";
    const auto blockedRef = store / "demo.thermometer-service.ref.tmp";
    const auto blockedGrants = store / "grants.bin.tmp";
    uint64_t now = 1000;
    Platform platform;
    platform.monotonic = [&] { return now; };
    platform.microseconds = [&] { return now * 1000; };
    platform.background.maxServices = 2;
    platform.background.memoryBytes = 512 * 1024;
    platform.rename_open_files = false;
    bool crowded = false;
    platform.diagnostics = [&] {
        Values values;
        if (crowded)
            for (int i = 0; i < 64; ++i)
                values["adapter_" + std::to_string(i)] = std::string(192, 'x');
        return values;
    };
    Core core(store.string(), argv[2], platform);
    CHECK(core.begin() == Error::ok);
    const auto install = [&](const char *file) {
        CHECK(writeAtomic(core.packages().staging(), load(file)));
        std::string id;
        CHECK(core.packages().commit(core.packages().staging(), id) == Error::ok);
        return id;
    };
    const auto id = install(argv[8]);
    const auto other = install(argv[10]);
    Session owner{true, true, 1}, control{true, true, 2};
    const auto grant = [&](const std::string &package) {
        Writer w;
        w.text(package);
        w.text("app.background.execute");
        w.text("");
        w.n(1, 1);
        const auto frame = core.handle({Method::permission_set, 1, false, w.data}, control);
        return Error(u16(frame.payload.data()));
    };
    CHECK(grant(id) == Error::ok && grant(other) == Error::ok);
    CHECK(core.startService(id, "worker") == Error::ok);
    const auto initial = load(grants);
    const auto update = load(argv[9]);
    const auto metadata = std::to_string(update.size()) + ":" + digest(update);
    const auto start = [&] {
        CHECK(writeAtomic(core.packages().staging(), update));
        CHECK(writeAtomic(core.packages().staging() + ".meta",
            {reinterpret_cast<const uint8_t *>(metadata.data()), metadata.size()}));
        CHECK(!core.process({Method::install_commit, 2, false, {}}, owner));
    };
    const auto tick = [&] {
        now += 10;
        core.tick();
    };
    start();
    tick();
    CHECK(diagnostic(core, control, "install_publishing") == "0");
    core.disconnect(owner);
    CHECK(diagnostic(core, control, "install_active") == "0");
    CHECK(core.startService(id, "worker") == Error::invalid_state && load(grants) == initial);
    owner = {true, true, 3};

    const auto failed = [&](const Bytes &expected) {
        for (int i = 0; i < 1000 && !core.replyReady(owner); ++i)
            tick();
        Frame reply;
        CHECK(core.takeReply(owner, reply) && u16(reply.payload.data()) == unsigned(Error::io_error));
        // startService checks the grant before rejecting a duplicate running instance.
        CHECK(core.startService(id, "worker") == Error::invalid_state);
        CHECK(load(grants) == expected);
    };
    CHECK(fs::create_directory(blockedRef));
    start();
    failed(initial);
    CHECK(fs::remove(blockedRef));
    CHECK(fs::create_directory(blockedGrants));
    start();
    failed(initial);
    CHECK(fs::remove(blockedGrants));

    const auto excludeGrants = [&] {
        start();
        for (int i = 0; i < 1000 && load(grants) == initial; ++i)
            tick();
        const auto excluded = load(grants);
        CHECK(excluded.size() > 2 && excluded.size() < initial.size() && u16(excluded.data()) == 1);
        CHECK(diagnostic(core, control, "install_publishing") == "1");
        return excluded;
    };
    const auto excluded = excludeGrants();
    CHECK(fs::create_directory(blockedRef) && fs::create_directory(blockedGrants));
    failed(excluded);
    crowded = true;
    CHECK(diagnostic(core, control, "diagnostics_truncated") == "1");
    CHECK(diagnostic(core, control, "install_grant_restore_error") ==
        std::to_string(unsigned(Error::io_error)));
    crowded = false;
    CHECK(fs::remove(blockedRef) && fs::remove(blockedGrants));
    CHECK(grant(id) == Error::ok && load(grants) == initial);

    CHECK(excludeGrants() == excluded);
    CHECK(diagnostic(core, control, "install_grant_restore_error").empty());
    CHECK(grant(id) == Error::invalid_state);
    CHECK(core.startService(id, "worker") == Error::invalid_state);
    // A service revocation can persist grants independently of permission_set.
    Writer revoke;
    revoke.n(6, 1);
    revoke.text(other);
    revoke.text("worker");
    const auto frame = core.handle({Method::service_control, 3, false, revoke.data}, control);
    CHECK(u16(frame.payload.data()) == unsigned(Error::ok));
    CHECK(load(grants) == Bytes(2));
    core.disconnect(owner);
    for (int i = 0; i < 1000 && diagnostic(core, control, "install_active") == "1"; ++i)
        tick();
    Installed installed;
    CHECK(core.packages().locate(id, installed) == Error::ok && installed.manifest.version == 2);
    CHECK(core.startService(id, "worker") == Error::permission_denied);
    CHECK(core.stopService(id) == Error::source_unavailable);
    CHECK(load(grants) == Bytes(2));
}
int main(int argc, char **argv) {
    CHECK(argc == 11);
    checkGrantPublication(argv);
    const auto bulk = load(argv[4]);
    CHECK(bulk.size() > 700000);
    Package package;
    PackageValidation validation;
    SourceState source{bulk};
    CHECK(validation.begin(package, source.source(), true) == Error::ok);
    unsigned steps = 0;
    while (!validation.done()) {
        CHECK(package.count() == 0); // Partial verification never publishes a usable package.
        const auto previous = source.readBytes;
        CHECK(validation.advance(4096) == Error::ok);
        CHECK(source.readBytes - previous <= 4096);
        ++steps;
    }
    CHECK(steps > 100 && package.count() > 0);
    // An ascending pass validates the index and computes both digests.
    CHECK(source.readBytes == bulk.size());
    Sha256 full;
    full.update(bulk);
    CHECK(full.finish() == validation.transferDigest());
    const auto readCalls = source.calls;
    for (const auto failAt :
        {size_t(1), size_t(2), size_t(package.count() + 2), readCalls / 2, readCalls}) {
        SourceState broken{bulk, 0, 0, failAt};
        auto error = validation.begin(package, broken.source());
        while (error == Error::ok && !validation.done())
            error = validation.advance(4096);
        CHECK(error == Error::io_error && package.count() == 0);
    }
    CHECK(validation.begin(package, source.source()) == Error::ok);
    package.close();
    CHECK(validation.advance(4096) == Error::stale_handle);

    uint64_t now = 1000;
    Platform platform;
    platform.build_id = "async-install-test";
    platform.memory.external_bytes = 1024;
    platform.rename_open_files = false; // Exercise close/rename/reopen as required by LittleFS.
    platform.monotonic = [&] { return now; };
    platform.free_storage = [] { return uint64_t(4 * 1024 * 1024); };
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    // POSIX rename changes ctime without changing file content. Refresh only
    // that metadata after the owner-controlled rename; keep normal checks strict.
    const auto sourcePath = (std::filesystem::path(argv[1]) / "proof-source.part").string();
    const auto movedPath = (std::filesystem::path(argv[1]) / "proof-moved.part").string();
    CHECK(writeAtomic(sourcePath, {bulk.data(), 64}));
    File proof;
    CHECK(proof.open(sourcePath) && proof.unchanged());
    std::filesystem::rename(sourcePath, movedPath);
    CHECK(proof.refreshAfterRename() && proof.unchanged());
#ifndef _WIN32
    {
        std::ofstream changed(movedPath, std::ios::binary | std::ios::trunc);
        changed << "changed";
    }
    CHECK(!proof.refreshAfterRename() && !proof.unchanged());
#endif
    proof.close();
    CHECK(std::filesystem::remove(movedPath));

    const auto counter = load(argv[3]);
    checkManifestReadErrors(counter); // UI and Lua sections.
    const auto clock = std::filesystem::path(argv[2]) / "clock.ignit";
    checkManifestReadErrors(load(clock)); // Icon sections.
    CHECK(writeAtomic(core.packages().staging(), counter));
    std::string counterId;
    CHECK(core.packages().commit(core.packages().staging(), counterId) == Error::ok);
    CHECK(core.launch(counterId, "main") == Error::ok);
    const auto generation = core.runtime().generation();
    const auto metadata = std::to_string(bulk.size()) + ":" + digest(bulk);
    CHECK(writeAtomic(core.packages().staging(), bulk));
    CHECK(writeAtomic(core.packages().staging() + ".meta",
        {reinterpret_cast<const uint8_t *>(metadata.data()), metadata.size()}));
    Session owner{true, true, 17}, control{true, true, 30};
    CHECK(!core.process({Method::install_commit, 50, false, {}}, owner));
    CHECK(core.nextWake() <= now);
    for (int i = 0; i < 5; ++i) {
        now += 100;
        core.tick();
    }
    core.disconnect(owner);
    CHECK(!core.replyReady(owner) && core.runtime().state() == State::active);
    CHECK(core.runtime().generation() == generation);
    CHECK(readText(core.packages().staging() + ".meta", 100) == metadata);
    owner = {true, true, 18};
    CHECK(!core.process({Method::install_commit, 51, false, {}}, owner));
    now += 100;
    core.tick();
    const auto closed = core.process({Method::session_close, 52, false, {}}, owner);
    CHECK(closed && u16(closed->payload.data()) == uint16_t(Error::ok));
    CHECK(!owner.compatible && !core.replyReady(owner));
    CHECK(core.runtime().state() == State::active && core.runtime().generation() == generation);
    CHECK(readText(core.packages().staging() + ".meta", 100) == metadata);
    owner = {true, true, 19};
    CHECK(!core.process({Method::install_commit, 53, false, {}}, owner));
    unsigned ticks = 0, presses = 0;
    while (!core.replyReady(owner) && ticks < 1000) {
        auto info = core.process({Method::info, 1, false, {}}, control);
        CHECK(info && u16(info->payload.data()) == uint16_t(Error::ok));
        auto mutation = core.process({Method::install_chunk, 2, false, {1}}, control);
        CHECK(mutation && u16(mutation->payload.data()) == uint16_t(Error::invalid_state));
        if (!(ticks % 10)) {
            CHECK(core.postInput({InputKind::press, 1, generation}) == Error::ok);
            ++presses;
        }
        now += 100;
        core.tick();
        CHECK(core.runtime().state() == State::active && core.runtime().generation() == generation);
        ++ticks;
    }
    CHECK(ticks > 100 && ticks < 1000 && presses > 0);
    Frame reply;
    CHECK(!core.takeReply(control, reply));
    CHECK(core.takeReply(owner, reply) && reply.id == 53 && reply.method == Method::install_commit);
    Reader result{reply.payload};
    CHECK(result.n(2) == uint16_t(Error::ok));
    CHECK(result.text(64) == "test.bulk" && result.done());
    CHECK(!core.takeReply(owner, reply));
    FlintRender::Scene scene;
    CHECK(core.scene(scene) == Error::ok);
    const std::string text(reinterpret_cast<const char *>(scene.data), scene.used);
    CHECK(text.find("Count: " + std::to_string(presses)) != std::string::npos);
    Installed installed;
    CHECK(core.packages().locate("test.bulk", installed) == Error::ok);
    CHECK(readText(core.packages().staging() + ".meta").empty());
    const auto update = load(argv[5]);
    CHECK(writeAtomic(core.packages().staging(), update));
    std::unique_ptr<PreparedInstall> prepared;
    // Garbage collection is incremental and protects both current and rollback refs.
    const auto orphan = std::filesystem::path(argv[1]) / (std::string(64, 'f') + ".ignit");
    CHECK(writeAtomic(orphan.string(), {bulk.data(), 64}));
    CHECK(core.packages().prepareCommit(prepared) == Error::ok);
    while (!prepared->ready())
        CHECK(prepared->advance(4096) == Error::ok);
    CHECK(!std::filesystem::exists(orphan));
    CHECK(!prepared->publishing());
    // Windows prevents replacement of the locked source. POSIX permits rename,
    // so publication must detect that the path names a different inode.
#ifdef _WIN32
    CHECK(!writeAtomic(core.packages().staging(), bulk));
    CHECK(
        core.packages().begin() == Error::ok); // Explicit catalog invalidation also expires proof.
#else
    CHECK(writeAtomic(core.packages().staging(), bulk));
#endif
    std::string ignored;
    CHECK(core.packages().commit(*prepared, ignored) == Error::stale_handle);
    prepared.reset();
    CHECK(core.packages().locate(counterId, installed) == Error::ok &&
        installed.manifest.version == 1);
    for (const auto suffix : {".previous.tmp", ".tmp"}) {
        CHECK(writeAtomic(core.packages().staging(), update));
        CHECK(core.packages().prepareCommit(prepared) == Error::ok);
        while (!prepared->ready())
            CHECK(prepared->advance(4096) == Error::ok);
        const auto blocked = std::filesystem::path(argv[1]) / (counterId + ".ref" + suffix);
        CHECK(std::filesystem::create_directory(blocked));
        CHECK(core.packages().commit(*prepared, ignored) == Error::io_error);
        CHECK(std::filesystem::remove(blocked));
        prepared.reset();
        CHECK(core.packages().locate(counterId, installed) == Error::ok &&
            installed.manifest.version == 1);
        CHECK(core.runtime().state() == State::active && core.runtime().generation() == generation);
    }
    // A failed durable publication must leave the running instance intact.
    CHECK(writeAtomic(core.packages().staging(), update));
    const auto failedMetadata = std::to_string(update.size()) + ":" + digest(update);
    CHECK(writeAtomic(core.packages().staging() + ".meta",
        {reinterpret_cast<const uint8_t *>(failedMetadata.data()), failedMetadata.size()}));
    const auto blockedReference = std::filesystem::path(argv[1]) / (counterId + ".ref.tmp");
    CHECK(std::filesystem::create_directory(blockedReference));
    CHECK(!core.process({Method::install_commit, 71, false, {}}, owner));
    ticks = 0;
    while (!core.replyReady(owner) && ticks++ < 2000) {
        now += 100;
        core.tick();
        CHECK(core.runtime().generation() == generation && core.runtime().state() == State::active);
    }
    CHECK(core.takeReply(owner, reply) && u16(reply.payload.data()) == uint16_t(Error::io_error));
    CHECK(std::filesystem::remove(blockedReference));
    CHECK(core.packages().locate(counterId, installed) == Error::ok &&
        installed.manifest.version == 1);
    CHECK(writeAtomic(core.packages().staging(), update));
    const auto updateMetadata = std::to_string(update.size()) + ":" + digest(update);
    CHECK(writeAtomic(core.packages().staging() + ".meta",
        {reinterpret_cast<const uint8_t *>(updateMetadata.data()), updateMetadata.size()}));
    CHECK(!core.process({Method::install_commit, 52, false, {}}, owner));
    ticks = 0;
    while (diagnostic(core, control, "install_publishing") != "1" && ticks++ < 1000) {
        now += 100;
        core.tick();
    }
    CHECK(ticks < 1000 && !core.replyReady(owner));
    CHECK(core.runtime().manifest().version == 1 && core.runtime().state() == State::active);
    const auto permission = core.process({Method::permission_set, 92, false, {}}, control);
    CHECK(permission && u16(permission->payload.data()) == uint16_t(Error::invalid_state));
    core.disconnect(owner); // Publication must finish, but never reply to a replacement session.
    CHECK(diagnostic(core, control, "install_active") == "1");
    while (diagnostic(core, control, "install_active") == "1" && ticks++ < 1000) {
        now += 100;
        core.tick();
    }
    CHECK(ticks < 1000 && !core.replyReady(owner));
    CHECK(!core.takeReply(owner, reply));
    CHECK(core.packages().locate(counterId, installed) == Error::ok &&
        installed.manifest.version == 2);
    CHECK(core.runtime().state() == State::active && core.runtime().scripted());
    CHECK(core.runtime().manifest().id == counterId && core.runtime().manifest().version == 2);
    CHECK(core.runtime().generation() != generation);
    CHECK(core.scene(scene) == Error::ok);
    CHECK(std::string(reinterpret_cast<const char *>(scene.data), scene.used)
              .find("Count: " + std::to_string(presses)) != std::string::npos);

    // An unreadable reference is not evidence that its package was uninstalled.
    // A directory at the same path fails on open or read, even in privileged tests.
    core.runtime().stop();
    const auto store = std::filesystem::path(argv[1]);
    const auto ref = store / (counterId + ".ref");
    const auto previous = store / (counterId + ".ref.previous");
    const auto backup = store / readText(previous.string());
    const auto bulkObject = store / readText((store / "test.bulk.ref").string());
    const auto unmanaged = store / "export.ignit";
    CHECK(writeAtomic(unmanaged.string(), counter));
    CHECK(std::filesystem::is_regular_file(backup));
    const auto saved = store / "saved-reference";
    std::filesystem::rename(previous, saved);
    CHECK(std::filesystem::create_directory(previous));
    CHECK(core.packages().begin() == Error::ok);
    CHECK(std::filesystem::is_regular_file(backup));
    CHECK(core.packages().remove("test.bulk") == Error::ok);
    CHECK(std::filesystem::is_regular_file(backup));
    CHECK(std::filesystem::remove(previous));
    std::filesystem::rename(saved, previous);
    std::filesystem::rename(ref, saved);
    CHECK(std::filesystem::create_directory(ref));
    CHECK(core.packages().begin() == Error::ok);
    CHECK(std::filesystem::is_regular_file(installed.path));
    CHECK(std::filesystem::remove(ref));
    std::filesystem::rename(saved, ref);
    const auto current = readText(ref.string());
    std::filesystem::rename(installed.path, saved);
    CHECK(std::filesystem::create_directory(installed.path));
    CHECK(core.packages().begin() == Error::ok);
    CHECK(readText(ref.string()) == current);
    // An inaccessible current object must not make a downgrade eligible for publication.
    CHECK(writeAtomic(core.packages().staging(), counter));
    CHECK(core.packages().commit(core.packages().staging(), ignored) == Error::io_error);
    CHECK(readText(ref.string()) == current);
    CHECK(std::filesystem::remove(installed.path));
    std::filesystem::rename(saved, installed.path);
    CHECK(
        core.packages().commit(core.packages().staging(), ignored) == Error::incompatible_contract);
    CHECK(core.packages().begin() == Error::ok);
    CHECK(!std::filesystem::exists(bulkObject));
    CHECK(std::filesystem::is_regular_file(unmanaged));
    CHECK(core.packages().locate(counterId, installed) == Error::ok &&
        installed.manifest.version == 2);
    // Only v2 needs external RAM. A boot without PSRAM must preserve both versions.
    auto internalOnly = platform.memory;
    internalOnly.external_bytes = 0;
    PackageManager limited(argv[1], argv[2], internalOnly, platform.capabilities);
    Manifest manifest;
    CHECK(limited.inspect(installed.path, manifest) == Error::resource_exhausted);
    CHECK(limited.inspect(backup.string(), manifest) == Error::ok);
    CHECK(limited.begin() == Error::ok);
    CHECK(readText(ref.string()) == current);
    CHECK(std::filesystem::is_regular_file(installed.path));
    CHECK(std::filesystem::is_regular_file(backup));
    CHECK(limited.commit(limited.staging(), ignored) == Error::incompatible_contract);
    CHECK(writeAtomic(limited.staging(), load(argv[7])));
    CHECK(limited.commit(limited.staging(), ignored) == Error::permission_denied);
    CHECK(readText(ref.string()) == current);
    CHECK(writeAtomic(limited.staging(), load(argv[6])));
    CHECK(limited.commit(limited.staging(), ignored) == Error::ok);
    CHECK(limited.locate(counterId, installed) == Error::ok && installed.manifest.version == 3);
    CHECK(readText(previous.string()) == current);
    // An actually missing object must still recover from the backup.
    CHECK(std::filesystem::remove(installed.path));
    CHECK(core.packages().begin() == Error::ok);
    CHECK(core.packages().locate(counterId, installed) == Error::ok &&
        installed.manifest.version == 2);
    // A missing or demonstrably damaged package can still be repaired by reinstalling it.
    CHECK(std::filesystem::remove(installed.path));
    CHECK(writeAtomic(core.packages().staging(), counter));
    CHECK(core.packages().commit(core.packages().staging(), ignored) == Error::ok);
    CHECK(core.packages().locate(counterId, installed) == Error::ok &&
        installed.manifest.version == 1);
    CHECK(writeAtomic(installed.path, {counter.data(), 4}));
    CHECK(writeAtomic(core.packages().staging(), counter));
    CHECK(core.packages().commit(core.packages().staging(), ignored) == Error::ok);
    CHECK(core.packages().locate(counterId, installed) == Error::ok);
    // A first install has no prior reference, which differs from a failed proof read.
    CHECK(core.packages().remove(counterId) == Error::ok);
    CHECK(writeAtomic(core.packages().staging(), counter));
    CHECK(core.packages().prepareCommit(prepared) == Error::ok);
    while (!prepared->ready())
        CHECK(prepared->advance(4096) == Error::ok);
    CHECK(std::filesystem::create_directory(ref));
    bool completed = false;
    CHECK(core.packages().advanceCommit(*prepared, ignored, completed) == Error::io_error);
    CHECK(!completed && !prepared->publishing());
    std::cout << "Resumable validation budgets, read errors, live Lua/input and disconnect "
                 "cancellation: passed\n";
}
