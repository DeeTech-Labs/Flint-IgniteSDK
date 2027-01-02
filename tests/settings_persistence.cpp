#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <memory>

using namespace flint;
namespace fs = std::filesystem;

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

namespace {
std::string readFile(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
void writeFile(const fs::path &path, std::string_view bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), bytes.size());
    file.close();
    CHECK(file);
}
std::string encoded(const Values &values) {
    Writer out;
    out.n(values.size(), 2);
    for (const auto &[key, value] : values) {
        out.text(key);
        out.text(value);
    }
    return {out.data.begin(), out.data.end()};
}
struct Device {
    fs::path root;
    std::string factory;
    std::unique_ptr<Core> core;
    Session owner{true, true, 1};

    fs::path file() const {
        return root / "settings.bin";
    }
    fs::path temporary() const {
        return root / "settings.bin.tmp";
    }
    void boot() {
        core.reset();
        Platform platform;
        platform.monotonic = [] { return uint64_t(1000); };
        core = std::make_unique<Core>(root.string(), factory, platform);
        CHECK(core->begin() == Error::ok);
        core->tick();
    }
    Bytes snapshot() {
        const auto frame = core->handle({Method::settings_get, 1, false, {}}, owner);
        Reader in{frame.payload};
        CHECK(in.n(2) == unsigned(Error::ok));
        const auto count = in.n(2);
        CHECK(count <= 128);
        for (unsigned i = 0; i < count; ++i) {
            CHECK(!in.text(64).starts_with("bg."));
            in.text(192);
        }
        CHECK(in.done());
        return frame.payload;
    }
    void set(const char *key, const char *value, Error expected = Error::ok) {
        Writer out;
        out.text(key);
        out.text(value);
        const auto reply = core->handle({Method::settings_set, 2, false, out.data}, owner);
        Reader in{reply.payload};
        CHECK(in.n(2) == unsigned(expected) && in.done());
    }
    void verify(const Bytes &expected, const std::string &disk) {
        CHECK(snapshot() == expected && readFile(file()) == disk);
        CHECK(!fs::exists(temporary()));
    }
    void restart(const Bytes &expected, const std::string &disk) {
        boot();
        verify(expected, disk);
    }
};

void limits(Device &device, bool countLimit) {
    Values values{{"utc_offset", "180"}, {"reduce_motion", "0"}, {"show_seconds", "0"},
        {"screen_timeout_s", "15"}};
    // Internal autostart records count toward disk capacity but stay out of settings_get.
    const size_t count = countLimit ? 128 : 64;
    for (size_t i = values.size(); i < count; ++i)
        values.emplace("bg." + std::to_string(i), "1:0");
    if (!countLimit) {
        // Fill exactly 8192 bytes with individually bounded values.
        size_t remaining = 8192 - encoded(values).size();
        for (auto &[key, value] : values) {
            if (!key.starts_with("bg."))
                continue;
            const auto extra = std::min(remaining, size_t(192) - value.size());
            value.append(extra, '0');
            remaining -= extra;
        }
        CHECK(!remaining);
    }
    const auto original = encoded(values);
    CHECK(
        values.size() == count && (countLimit ? original.size() < 8192 : original.size() == 8192));
    writeFile(device.file(), original);
    device.boot();
    const auto before = device.snapshot();
    auto candidate = values;
    candidate.emplace("hour_format", "12");
    CHECK(countLimit ? candidate.size() == 129 : encoded(candidate).size() > 8192);
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        device.set("hour_format", "12", Error::resource_exhausted);
        device.verify(before, original);
        device.restart(before, original);
    }
    // An in-place update still fits and must survive a cold restart.
    device.set("show_seconds", "1");
    values["show_seconds"] = "1";
    const auto after = device.snapshot();
    CHECK(after != before);
    device.restart(after, encoded(values));
}

void interrupted(Device &device) {
    device.boot();
    const auto defaults = device.snapshot();
    device.set("utc_offset", "-345");
    const auto before = device.snapshot();
    const auto original = readFile(device.file());
    device.set("utc_offset", "330");
    const auto after = device.snapshot();
    const auto candidate = readFile(device.file());
    CHECK(before != after && original != candidate);
    device.core.reset();
    for (size_t length : {size_t(0), candidate.size() / 2, candidate.size()}) {
        writeFile(device.file(), original);
        writeFile(device.temporary(), std::string_view(candidate).substr(0, length));
        device.restart(before, original);
        device.set("utc_offset", "330");
        device.verify(after, candidate);
        device.restart(after, candidate);
        device.core.reset();
        CHECK(fs::remove(device.file()));
        writeFile(device.temporary(), std::string_view(candidate).substr(0, length));
        device.boot();
        CHECK(device.snapshot() == defaults && !fs::exists(device.file()));
        CHECK(!fs::exists(device.temporary()));
        device.set("utc_offset", "330");
        device.restart(after, candidate);
        device.core.reset();
    }
}

#ifdef FLINT_WRAP_RENAME
struct PublishFailure {
    fs::path target;
    std::string original, candidate;
    unsigned calls{};
} failure;

void publish(Device &device) {
    device.boot();
    device.set("screen_timeout_s", "15");
    const auto before = device.snapshot();
    const auto original = readFile(device.file());
    device.set("screen_timeout_s", "60");
    const auto after = device.snapshot();
    const auto candidate = readFile(device.file());
    CHECK(after != before && candidate != original);
    device.core.reset();
    writeFile(device.file(), original);
    device.restart(before, original);
    failure = {device.file(), original, candidate};
    device.set("screen_timeout_s", "60", Error::io_error);
    CHECK(failure.calls == 1 && device.core->screenTimeoutSeconds() == 15);
    device.verify(before, original);
    device.set("screen_timeout_s", "60");
    device.verify(after, candidate);
    device.restart(after, candidate);
    failure = {device.file(), candidate, original};
    device.set("screen_timeout_s", "15", Error::io_error);
    CHECK(failure.calls == 1 && device.core->screenTimeoutSeconds() == 60);
    device.verify(after, candidate);
    device.restart(after, candidate);
    device.set("screen_timeout_s", "15");
    device.restart(before, original);
}
#endif
} // namespace

#ifdef FLINT_WRAP_RENAME
extern "C" int __real_rename(const char *, const char *);
extern "C" int __wrap_rename(const char *source, const char *target) {
    if (!failure.target.empty() && failure.target == target && !failure.calls) {
        CHECK(fs::path(source) == failure.target.string() + ".tmp");
        CHECK(readFile(source) == failure.candidate && readFile(target) == failure.original);
        ++failure.calls;
        errno = EIO;
        return -1;
    }
    return __real_rename(source, target);
}
#endif

int main(int argc, char **argv) {
    CHECK(argc == 4);
    const std::string_view scenario(argv[3]);
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root =
        fs::path(argv[2]) / ("settings-" + std::string(scenario) + "-" + std::to_string(unique));
    CHECK(fs::create_directories(root));
    Device device{root, argv[1], {}};
    if (scenario == "count" || scenario == "bytes")
        limits(device, scenario == "count");
    else if (scenario == "interrupted")
        interrupted(device);
#ifdef FLINT_WRAP_RENAME
    else if (scenario == "publish")
        publish(device);
#endif
    else
        CHECK(false);
    device.core.reset();
    fs::remove_all(root);
}
