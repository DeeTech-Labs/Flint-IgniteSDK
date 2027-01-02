#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <memory>

using namespace flint;
namespace fs = std::filesystem;
namespace {
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

constexpr uint64_t First = 1793592000, Second = First + 10;
enum Status : uint8_t { CoreOnly, Pending, Confirmed, Partial };

struct Device {
    fs::path root;
    std::string factory;
    uint64_t at{}, rtc{}, token{}, pollDelay{};
    bool complete{};
    Error enqueue{}, result{};
    std::unique_ptr<Core> core{};

    void boot(bool withRtc, uint64_t initial = 0, bool readOnly = false) {
        core.reset();
        at = 1000;
        rtc = initial;
        complete = false;
        pollDelay = 0;
        enqueue = result = Error::ok;
        Platform p;
        p.system_ui = true;
        p.monotonic = [&] { return at; };
        if (withRtc) {
            p.rtc_read = [&](uint64_t &utc) {
                utc = rtc;
                return rtc ? Error::ok : Error::source_unavailable;
            };
        }
        if (withRtc && !readOnly) {
            p.rtc_set = [&](uint64_t, uint64_t &id) {
                id = ++token;
                return enqueue;
            };
            p.rtc_result = [&](uint64_t id, bool &done) {
                CHECK(id == token);
                at += pollDelay;
                done = complete;
                return result;
            };
        }
        core = std::make_unique<Core>(root.string(), factory, p);
        CHECK(core->begin() == Error::ok);
        tick(0);
    }

    bool tick(uint64_t ms) {
        at += ms;
        auto dirty = core->tick();
        CHECK(core->lastLogicError() == Error::ok);
        return dirty;
    }

    Bytes call(Method method, const Writer &w = {}, Error expected = Error::ok) {
        Session session{true, true, 1};
        auto reply = core->handle({method, 1, false, w.data}, session);
        Reader in{reply.payload};
        CHECK(in.n(2) == unsigned(expected) && in.valid);
        return reply.payload;
    }

    Values values(Method method) {
        const auto bytes = call(method);
        Reader in{bytes};
        in.n(2);
        Values entries;
        for (auto n = in.n(2); n; --n) {
            auto key = in.text();
            CHECK(entries.emplace(key, in.text()).second);
        }
        CHECK(in.done());
        return entries;
    }

    void history(uint64_t last, std::string_view source, Error storage = Error::ok) {
        const auto settings = values(Method::settings_get);
        CHECK(settings.contains("last_sync_utc") &&
            settings.at("last_sync_utc") == std::to_string(last));
        CHECK(settings.contains("time_source") && settings.at("time_source") == source);
        const auto diagnostics = values(Method::diagnostics);
        CHECK(diagnostics.at("time_source") == source);
        const auto error = diagnostics.find("last_sync_storage_error");
        if (storage != Error::ok)
            CHECK(error != diagnostics.end() && error->second == std::to_string(unsigned(storage)));
        else
            CHECK(error == diagnostics.end());
    }

    void set(uint64_t utc, Error expected = Error::ok) {
        Writer w;
        w.n(utc, 8);
        call(Method::time_set, w, expected);
    }

    void status(uint64_t now, Status state, Error error = Error::ok) {
        const auto bytes = call(Method::time_status);
        Reader in{bytes};
        in.n(2);
        CHECK(in.n(8) == now && core->now() == now);
        const auto actual = in.n(1);
        if (actual != state)
            std::cerr << root << ": time_status " << actual << ", expected " << unsigned(state)
                      << '\n';
        CHECK(actual == state && in.n(2) == unsigned(error) && in.done());
    }
};

void coreOnly(Device d) {
    d.boot(false);
    d.history(0, "unset");
    d.set(First);
    d.status(First, CoreOnly);
    d.history(First, "companion");
    for (const auto key : {"last_sync_utc", "time_source"}) {
        Writer w;
        w.text(key);
        w.text(std::string_view(key) == "time_source" ? "rtc" : std::to_string(Second));
        d.call(Method::settings_set, w, Error::invalid_argument);
    }
    d.tick(60000);
    d.history(First, "companion");
    d.boot(false);
    d.status(First + 60, CoreOnly);
    d.history(First, "checkpoint");
    d.set(0, Error::invalid_argument);
    const auto block = d.root / "epoch.tmp";
    CHECK(fs::create_directory(block));
    d.set(Second, Error::io_error);
    CHECK(fs::remove(block));
    d.status(First + 60, CoreOnly);
    d.history(First, "checkpoint");
    // An RTC device must not use either persisted timestamp as live UTC.
    d.boot(true);
    d.status(0, CoreOnly);
    d.history(First, "unset");
    d.rtc = First + 120;
    d.tick(1000);
    d.status(d.rtc, Confirmed);
    d.history(First, "rtc");
}

void explicitUtc(Device d) {
    constexpr uint64_t minimum = 1700000000, maximum = 4102444800;
    d.boot(true);
    Writer request;
    request.n(minimum, 8);
    request.n(0, 1); // Trailing bytes cannot select a different origin.
    d.call(Method::time_set, request, Error::invalid_argument);
    request.data.resize(7);
    d.call(Method::time_set, request, Error::invalid_argument);
    d.set(minimum - 1, Error::invalid_argument);
    d.set(maximum + 1, Error::invalid_argument);
    d.status(0, CoreOnly);
    d.history(0, "unset");
    CHECK(!d.token && !fs::exists(d.root / "epoch"));

    d.set(minimum);
    d.rtc = First; // A late startup sample cannot overwrite an explicit adjustment.
    d.tick(1000);
    d.set(maximum + 1, Error::invalid_argument);
    d.set(maximum, Error::invalid_state);
    d.status(minimum + 1, Pending);
    d.history(0, "companion");
    CHECK(d.token == 1);
    d.complete = true;
    d.tick(50);
    d.history(minimum, "companion");

    // Failure before publication preserves the running clock, RTC result and history.
    CHECK(fs::create_directory(d.root / "epoch.tmp"));
    d.set(maximum, Error::io_error);
    CHECK(fs::remove(d.root / "epoch.tmp"));
    d.tick(950);
    d.status(minimum + 2, Confirmed);
    d.history(minimum, "companion");
    CHECK(d.token == 1 && readText((d.root / "epoch").string()) == std::to_string(minimum));
    d.set(maximum);
    d.tick(50);
    d.status(maximum, Confirmed);
    d.history(maximum, "companion");
    CHECK(d.token == 2);
}

void checkpointLimit(Device d) {
    constexpr uint64_t last = 4102444800;
    const auto saved = [&] { return readText((d.root / "epoch").string()); };
    const auto wake = [&] { return d.core->nextWake(DisplayState::off); };
    d.boot(false);
    d.set(last - 60);
    d.tick(0);
    CHECK(wake() == d.at + 60000);
    d.tick(60000);
    CHECK(saved() == std::to_string(last));
    d.tick(60000);
    d.status(last + 60, CoreOnly); // The running clock is not clamped.
    CHECK(saved() == std::to_string(last) && wake() == UINT64_MAX);
    const auto counters = d.values(Method::diagnostics);
    CHECK(counters.at("epoch_durable_writes") == "2" && counters.at("epoch_write_errors") == "0" &&
        counters.at("epoch_checkpoint_disabled") == "1");

    d.boot(false);
    d.status(last, CoreOnly);
    d.history(last - 60, "checkpoint");
    CHECK(wake() == UINT64_MAX);
    const auto shows = [&](std::string_view label) {
        FlintRender::Scene scene;
        CHECK(d.core->scene(scene) == Error::ok && scene.valid);
        const std::string_view text(reinterpret_cast<const char *>(scene.data), scene.used);
        return text.find(label) != std::string_view::npos;
    };
    CHECK(shows("Time approximate"));
#ifdef FLINT_ENABLE_LUA
    CHECK(d.core->launch("system.alarms", "main") == Error::ok);
    d.tick(0);
    CHECK(shows("Set time first"));
#endif

    d.boot(true); // An RTC profile never treats this file as a boot reading.
    d.status(0, CoreOnly);
    d.history(last - 60, "unset");
    d.rtc = First;
    d.tick(0);
    d.status(First, Confirmed);
    d.history(last - 60, "rtc");

    d.boot(false);
    d.set(last - 59);
    d.tick(0);
    CHECK(wake() == UINT64_MAX);
    d.set(last - 60);
    d.tick(61000); // The deadline was in range, but the actual tick was late.
    CHECK(saved() == std::to_string(last - 60) && wake() == UINT64_MAX);
    const auto block = d.root / "epoch.tmp";
    CHECK(fs::create_directory(block));
    d.set(First, Error::io_error);
    d.tick(0);
    CHECK(wake() == UINT64_MAX);
    CHECK(fs::remove(block));

    d.set(last - 180);
    CHECK(fs::create_directory(block));
    d.tick(60000);
    d.tick(60000);
    CHECK(wake() == UINT64_MAX); // A second retry after 120 seconds would be too late.
    CHECK(fs::remove(block));

    d.set(last - 120);
    CHECK(fs::create_directory(block));
    d.tick(60000);
    CHECK(wake() == d.at + 60000); // One retry still fits.
    CHECK(fs::remove(block));
    d.tick(60000);
    CHECK(saved() == std::to_string(last) && wake() == UINT64_MAX);
    d.set(First);
    d.tick(0);
    CHECK(wake() == d.at + 60000);
    d.tick(60000);
    CHECK(saved() == std::to_string(First + 60));
}

void withRtc(Device d) {
    d.boot(true, First - 60);
    d.status(d.rtc, Confirmed);
    d.history(0, "rtc");
#ifdef FLINT_ENABLE_LUA
    CHECK(d.core->launch("system.settings", "main") == Error::ok);
    d.tick(0);
#endif
    d.set(First);
    d.tick(50);
    d.status(First, Pending);
    d.set(Second, Error::invalid_state);
    d.history(0, "companion");
    CHECK(!d.tick(50));
    d.complete = true;
    // Delayed acknowledgement stores the requested UTC, not the current clock.
    [[maybe_unused]] const bool dirty = d.tick(1100);
#ifdef FLINT_ENABLE_LUA
    CHECK(dirty && d.core->runtime().manifest().id == "system.settings");
#endif
    d.status(First + 1, Confirmed);
    d.history(First, "companion");
    d.boot(true, First + 5);
    d.history(First, "rtc");

    d.enqueue = Error::io_error;
    d.set(Second);
    d.status(Second, Partial, Error::io_error);
    d.history(First, "companion");
    d.enqueue = Error::ok;
    d.set(Second);
    d.tick(4999);
    d.status(Second + 4, Pending);
    d.tick(1);
    d.status(Second + 5, Partial, Error::source_unavailable);
    d.complete = true;
    d.tick(50);
    d.history(First, "companion");
    d.result = Error::io_error;
    d.set(Second);
    d.tick(50);
    d.status(Second, Partial, Error::io_error);
    d.history(First, "companion");
    d.boot(true);
    d.history(First, "unset");
    d.set(Second);
    d.boot(true, Second);
    d.history(First, "rtc"); // Power lost before polling the pending operation.
    d.set(Second);
    d.complete = true;
    d.tick(50);
    d.history(Second, "companion");
    d.boot(true, Second + 15);
    d.history(Second, "rtc");
}

void invalidRtcReboots(Device d) {
    // Keep the last confirmed sync distinct from the newer, unconfirmed checkpoint.
    d.boot(true);
    d.complete = true;
    d.set(First);
    d.tick(50);
    d.status(First, Confirmed);
    d.history(First, "companion");
    const auto path = (d.root / "last-sync.bin").string();
    const auto record = readText(path);
    CHECK(record.size() == 16);
    d.result = Error::io_error;
    d.set(Second);
    d.tick(50);
    d.status(Second, Partial, Error::io_error);
    CHECK(readText((d.root / "epoch").string()) == std::to_string(Second));
    const auto token = d.token;
    const auto checkHistory = [&](std::string_view source) {
        d.history(First, source);
        CHECK(d.token == token && readText(path) == record);
        FlintRender::Scene scene;
        CHECK(d.core->scene(scene) == Error::ok && scene.valid);
        const std::string_view text(reinterpret_cast<const char *>(scene.data), scene.used);
        CHECK((text.find("--:--") != std::string_view::npos) == (source == "unset"));
    };
    checkHistory("companion");

    // Five restarts on the same storage. Zero simulates a missing sample, while
    // nonzero readings succeed at the adapter but fall outside Core's UTC range.
    for (const auto sample : {0ULL, 1699999999ULL, 4102444801ULL, 946684800ULL, 0ULL}) {
        d.boot(true, sample);
        d.status(0, CoreOnly);
        checkHistory("unset");
        d.tick(60000);
        d.status(0, CoreOnly);
        checkHistory("unset");
    }

    // A late valid read restores the running clock without a new Companion sync.
    d.rtc = First + 86400;
    d.tick(50);
    d.status(d.rtc, Confirmed);
    checkHistory("rtc");
    d.tick(1000);
    d.status(d.rtc + 1, Confirmed);
    checkHistory("rtc");
}

void deadline(Device d) {
    d.boot(true);
    d.complete = true;
    d.set(First);
    d.tick(4999);
    d.status(First + 4, Confirmed);
    d.history(First, "companion");
    // Even a successful result is stale when first polled at or after the deadline.
    for (const auto delay : {5001, 5000}) {
        d.set(Second);
        d.tick(delay);
        d.status(Second + 5, Partial, Error::source_unavailable);
        d.history(First, "companion");
    }
    // The callback itself can cross the boundary before Core sees its result.
    d.pollDelay = 1;
    d.set(Second);
    d.tick(4999);
    d.status(Second + 5, Partial, Error::source_unavailable);
    d.boot(true);
    d.history(First, "unset");
}

void storage(Device d, bool withRtc) {
    d.boot(withRtc);
    d.complete = true;
    d.set(First);
    d.tick(50);
    d.history(First, "companion");

    // The clock update succeeded. Only the independent history write failed.
    const auto block = d.root / "last-sync.bin.tmp";
    CHECK(fs::create_directory(block));
    d.set(First); // Repeating the same successful UTC needs no new history write.
    d.tick(50);
    d.history(First, "companion");
    d.set(Second);
    d.tick(50);
    d.status(Second, withRtc ? Confirmed : CoreOnly);
    d.history(Second, "companion", Error::io_error);
    CHECK(fs::remove(block));
    d.boot(withRtc);
    d.history(First, withRtc ? "unset" : "checkpoint");
    d.status(withRtc ? 0 : Second, CoreOnly);

    const auto file = d.root / "last-sync.bin";
    d.core.reset();
    if (withRtc) {
        // Keep the record length intact while corrupting its checksum.
        std::fstream record(file, std::ios::binary | std::ios::in | std::ios::out);
        char byte{};
        CHECK(record.seekg(-1, std::ios::end).get(byte));
        CHECK(record.seekp(-1, std::ios::end).put(char(byte ^ 1)));
        record.close();
        CHECK(record);
    } else
        fs::resize_file(file, 1);
    d.boot(withRtc);
    d.history(0, withRtc ? "unset" : "checkpoint",
        withRtc ? Error::integrity_failed : Error::invalid_package);
    d.complete = true;
    d.set(Second);
    d.tick(50);
    d.history(Second, "companion");
    d.boot(withRtc);
    d.history(Second, withRtc ? "unset" : "checkpoint");
}

void readOnlyRtc(Device d) {
    d.boot(true, First, true);
    d.status(First, Confirmed);
    d.history(0, "rtc");
    d.set(Second);
    d.status(Second, CoreOnly);
    d.history(Second, "companion");
    d.boot(true, First, true);
    d.history(Second, "rtc");
}

void damagedCheckpoint(Device d) {
    d.boot(false);
    d.set(First);
    d.core.reset();
    // A valid prefix followed by an embedded NUL is not a saved instant.
    std::ofstream file(d.root / "epoch", std::ios::binary);
    file << First << '\0' << "broken";
    file.close();
    CHECK(file);
    d.boot(false);
    d.status(0, CoreOnly);
    d.history(First, "unset");
}

} // namespace
int main(int argc, char **argv) {
    CHECK(argc == 3);
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root = fs::path(argv[2]) / ("sync-history-" + std::to_string(unique));
    CHECK(fs::create_directories(root));
    coreOnly({root / "core", argv[1]});
    explicitUtc({root / "explicit", argv[1]});
    checkpointLimit({root / "checkpoint-limit", argv[1]});
    withRtc({root / "rtc", argv[1]});
    invalidRtcReboots({root / "rtc-reboots", argv[1]});
    storage({root / "storage-core", argv[1]}, false);
    storage({root / "storage-rtc", argv[1]}, true);
    readOnlyRtc({root / "read-only", argv[1]});
    damagedCheckpoint({root / "broken-epoch", argv[1]});
    deadline({root / "deadline", argv[1]});
    fs::remove_all(root);
}
