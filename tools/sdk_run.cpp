#include "doctor.h"
#include "scenario_clock.h"
#include "sdk_profile.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <flint/sensor_simulation.h>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;

bool stateFile(std::string_view name) {
    // Core retires or restores these two files after a replacement upload.
    if (name == "incoming.part.old" || name == "incoming.part.meta.old")
        return true;
    if (name.ends_with(".removing"))
        return flint::identifier(name.substr(0, name.size() - 9));
    const bool stagedPrevious = name.ends_with(".r.tmp");
    if (!stagedPrevious && name.ends_with(".tmp"))
        name.remove_suffix(4);
    if (name == "epoch" || name == "last-sync.bin" || name == "alarms.bin" ||
        name == "settings.bin" || name == "grants.bin" || name == "incoming.part" ||
        name == "incoming.part.meta")
        return true;
    if (name.ends_with(".ref.previous"))
        name.remove_suffix(9);
    if (name.ends_with(".ref"))
        return flint::identifier(name.substr(0, name.size() - 4));
    if (name.starts_with("app-") && name.ends_with(".kv"))
        return flint::identifier(name.substr(4, name.size() - 7));
    if (name.starts_with("shared-") && name.ends_with(".bin"))
        return flint::identifier(name.substr(7, name.size() - 11));
    return name.size() == 70 && (name.ends_with(".ignit") || stagedPrevious) &&
        std::all_of(name.begin(), name.begin() + 64, [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
}

bool regularEntry(const fs::path &path, fs::file_type type) {
    if (fs::symlink_status(path).type() != type)
        return false;
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
#endif
    return type == fs::file_type::directory || fs::hard_link_count(path) == 1;
}

class SimulatorStorage {
#ifdef _WIN32
    HANDLE marker = INVALID_HANDLE_VALUE;
#else
    int marker = -1;
#endif

    bool claim(const fs::path &path, bool created) {
        constexpr std::string_view signature = "Flint Ignite simulator v1\n";
        std::array<char, signature.size() + 1> data{};
#ifdef _WIN32
        marker = CreateFileW(path.c_str(), GENERIC_READ | (created ? GENERIC_WRITE : 0),
            0, nullptr, created ? CREATE_NEW : OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (marker == INVALID_HANDLE_VALUE)
            return false;
        DWORD count{};
        if (created)
            return WriteFile(marker, signature.data(), DWORD(signature.size()), &count, nullptr) &&
                count == signature.size();
        if (!ReadFile(marker, data.data(), DWORD(data.size()), &count, nullptr))
            return false;
#else
        const int flags = created ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY;
        marker = open(path.c_str(), O_NOFOLLOW | flags, 0600);
        if (marker < 0 || flock(marker, LOCK_EX | LOCK_NB) != 0)
            return false;
        if (created)
            return write(marker, signature.data(), signature.size()) == ssize_t(signature.size());
        const auto count = read(marker, data.data(), data.size());
#endif
        return count == signature.size() && std::string_view(data.data(), signature.size()) == signature;
    }

  public:
    ~SimulatorStorage() {
#ifdef _WIN32
        if (marker != INVALID_HANDLE_VALUE)
            CloseHandle(marker);
#else
        if (marker >= 0)
            close(marker);
#endif
    }

    bool prepare(const fs::path &base, const fs::path &image, std::string &storage) {
        if (base.empty())
            return false;
        const auto absolute = fs::absolute(base);
        fs::path parent = absolute.root_path();
        if (!regularEntry(parent, fs::file_type::directory))
            return false;
        for (const auto &part : absolute.relative_path()) {
            parent /= part;
            if (fs::symlink_status(parent).type() == fs::file_type::not_found)
                fs::create_directory(parent);
            if (!regularEntry(parent, fs::file_type::directory))
                return false;
        }
        const auto directory = parent / ".ignite-simulator";
        const auto owner = directory / ".owner";
#ifdef _WIN32
        const bool created = fs::create_directory(directory);
#else
        const bool created = mkdir(directory.c_str(), 0700) == 0;
        struct stat info{};
        if ((!created && errno != EEXIST) || lstat(directory.c_str(), &info) != 0 ||
            info.st_uid != geteuid() || (info.st_mode & 0077))
            return false;
#endif
        if (!regularEntry(directory, fs::file_type::directory) ||
            (!created && !regularEntry(owner, fs::file_type::regular)) || !claim(owner, created))
            return false;
        for (const auto &entry : fs::directory_iterator(directory)) {
            // The marker was checked before acquiring its exclusive handle.
            if (entry.path() == owner)
                continue;
            if (!regularEntry(entry.path(), fs::file_type::regular) ||
                !stateFile(entry.path().filename().string()))
                return false;
        }
        const auto outputParent = image.parent_path().empty() ? fs::path(".") : image.parent_path();
        if (fs::equivalent(directory, outputParent))
            return false;
        storage = directory.string();
        return true;
    }
};

bool number(std::string_view text, uint64_t &out) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), out);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

struct RunOptions {
    std::string_view component, locale;
    std::optional<uint64_t> localSeconds;
    bool profile{}, timings{};
    const char *storage{}, *factory{};
};

bool parseOptions(int argc, char **argv, RunOptions &options) {
    for (int i = 5; i < argc;) {
        const std::string_view key = argv[i++];
        if (key == "--profile" || key == "--profile-timings") {
            if (options.profile || std::string_view(argv[4]) != "-")
                return false;
            options.profile = true;
            options.timings = key == "--profile-timings";
            continue;
        }
        if (i == argc)
            return false;
        const std::string_view value = argv[i++];
        if (key == "--scenario" && !options.storage && i < argc && !value.empty()) {
            options.storage = argv[i - 1];
            options.factory = argv[i++];
        } else if (key == "--component" && options.component.empty() && flint::identifier(value)) {
            options.component = value;
        } else if (key == "--locale" && options.locale.empty() &&
            (value == "en" || value == "ru")) {
            options.locale = value;
        } else if (key == "--time" && !options.localSeconds) {
            uint64_t hour{}, minute{}, second{};
            if ((value.size() != 5 && value.size() != 8) || value[2] != ':' ||
                !number(value.substr(0, 2), hour) || hour >= 24 ||
                !number(value.substr(3, 2), minute) || minute >= 60 ||
                (value.size() == 8 &&
                    (value[5] != ':' || !number(value.substr(6), second) || second >= 60)))
                return false;
            options.localSeconds = hour * 3600 + minute * 60 + second;
        } else
            return false;
    }
    return !(options.profile && options.storage);
}

const flint::ComponentInfo *selectUI(const flint::Manifest &manifest, std::string_view id) {
    const flint::ComponentInfo *first = nullptr;
    for (const auto &component : manifest.components) {
        if (component.type != flint::Component::app &&
            component.type != flint::Component::watchface)
            continue;
        if (!id.empty()) {
            if (component.id == id)
                return &component;
            continue;
        }
        // Preserve the simulator's first scripted UI in mixed packages.
        if (component.logicSection)
            return &component;
        if (!first)
            first = &component;
    }
    return first;
}

// Direct PATH invocations can pass a bare argv[0]. Resolve the executable before
// looking up bundled providers, including when a launcher is a symbolic link.
fs::path previewProviders(const fs::path &program) {
    std::error_code error;
    fs::path executable = program;
    if (!program.has_parent_path()) {
#ifdef _WIN32
        std::vector<wchar_t> path(32768);
        const auto size = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (!size || size >= path.size())
            return {};
        executable = fs::path(path.data(), path.data() + size);
#else
        const auto *path = std::getenv("PATH");
        if (!path)
            return {};
        std::string_view remaining(path);
        for (;;) {
            const auto end = remaining.find(':');
            executable = fs::path(remaining.substr(0, end)) / program;
            if (fs::is_regular_file(executable, error) && access(executable.c_str(), X_OK) == 0)
                break;
            if (end == std::string_view::npos)
                return {};
            remaining.remove_prefix(end + 1);
        }
#endif
    }
    const auto runner = fs::canonical(executable, error);
    return error ? fs::path{} : runner.parent_path() / "ignite-preview";
}

bool selectLocale(flint::Core &core, std::string_view locale) {
    flint::Writer request;
    request.n(unsigned(flint::Role::locale), 1);
    request.text(locale == "ru" ? "system.locale-ru/ru" : "system.locale/en");
    flint::Session session{true, true, 1};
    const auto response = core.handle({flint::Method::role_set, 1, false, request.data}, session);
    flint::Reader reader{response.payload};
    return flint::Error(reader.n(2)) == flint::Error::ok && reader.done();
}

bool real(std::string_view text, double &out) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), out);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
        std::isfinite(out) && std::abs(out) <= 1e12;
}
bool hex(std::string_view text, std::string &out) {
    if (text == "-") {
        out.clear();
        return true;
    }
    if (text.size() > 384 || text.size() % 2)
        return false;
    out.clear();
    for (size_t i = 0; i < text.size(); i += 2) {
        unsigned value{};
        const auto result = std::from_chars(text.data() + i, text.data() + i + 2, value, 16);
        if (result.ec != std::errc{} || result.ptr != text.data() + i + 2)
            return false;
        out.push_back(char(value));
    }
    return flint::appText(out);
}
flint::Error expectService(flint::Core &core, std::string_view package, std::string_view component,
    uint64_t state, uint64_t reason, std::string &mismatch) {
    const auto expected = [&] {
        return std::string(package) + "/" + std::string(component) +
            " expected state=" + std::to_string(state) +
            " reason=" + (reason == 255 ? "any" : std::to_string(reason));
    };
    bool found = false;
    for (unsigned offset = 0; offset < 256; offset += 8) {
        flint::Writer request;
        request.n(offset, 2);
        request.n(8, 1);
        flint::Session session{true, true, 1};
        const auto response =
            core.handle({flint::Method::services, 1, false, request.data}, session);
        flint::Reader reader{response.payload};
        const auto error = flint::Error(reader.n(2));
        if (error != flint::Error::ok)
            return error;
        const auto count = reader.n(1), more = reader.n(1);
        reader.n(1); // Model max-services and four u32 policy fields.
        for (unsigned i = 0; i < 4; ++i)
            reader.n();
        reader.n(1); // Low-energy flag.
        if (count > 8 || more > 1 || (more && !count))
            return flint::Error::invalid_argument;
        for (unsigned i = 0; i < count; ++i) {
            const auto id = reader.text(64), target = reader.text(64);
            (void)reader.text(64); // Display label, not application state.
            const auto actualState = reader.n(1), actualReason = reader.n(1);
            const auto status = reader.n(2);
            if (actualState > 4 || actualReason > 8 || status > unsigned(flint::Error::conflict))
                return flint::Error::invalid_argument;
            reader.n(8);
            reader.n(8); // Instance identity.
            for (unsigned j = 0; j < 3; ++j)
                reader.n();
            for (unsigned j = 0; j < 7; ++j)
                reader.n(8);
            for (unsigned j = 0; j < 3; ++j)
                if (reader.n(1) > 1)
                    return flint::Error::invalid_argument;
            if (id == package && target == component) {
                found = true;
                if (actualState != state || (reason != 255 && actualReason != reason))
                    mismatch = expected() + ", actual state=" + std::to_string(actualState) +
                        " reason=" + std::to_string(actualReason) +
                        " status=" + std::to_string(status);
            }
        }
        if (!reader.done())
            return flint::Error::invalid_argument;
        if (!more) {
            if (!found)
                mismatch = expected() + ", service not found";
            return flint::Error::ok;
        }
    }
    return flint::Error::quota_exceeded;
}
struct Temporary {
    std::filesystem::path path;
    ~Temporary() {
        if (!path.empty()) {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    }
};
} // namespace
int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--doctor") {
        ignite::reportTool("ignite-run", true);
        return 0;
    }
    RunOptions options;
    if (argc < 5 || !parseOptions(argc, argv, options)) {
        std::cerr << "Usage: ignite-run package.ignit frames press-every output.ppm "
                     "[--component id] [--time HH:MM[:SS]] [--locale en|ru] "
                     "[--scenario storage factory]\n"
                     "       ignite-run package.ignit frames press-every - --profile[-timings] "
                     "[--component id] [--time HH:MM[:SS]] [--locale en|ru]\n";
        return 2;
    }
    const bool profile = options.profile;
    const bool scenario = options.storage != nullptr;
    uint64_t frames{}, interval{};
    if (!number(argv[2], frames) || !number(argv[3], interval) || !frames || frames > 3600 ||
        interval > 3600)
        return 2;
    std::error_code fsError;
    try {
        if (!profile && fs::symlink_status(argv[4]).type() != fs::file_type::not_found &&
            (!regularEntry(argv[4], fs::file_type::regular) || fs::equivalent(argv[1], argv[4]) ||
                fs::equivalent(argv[0], argv[4], fsError)))
            return 2;
    } catch (const fs::filesystem_error &error) {
        std::cerr << "Cannot validate image destination: " << error.what() << '\n';
        return 2;
    }
    flint::File file;
    flint::Package package;
    flint::Manifest manifest;
    constexpr auto max = std::numeric_limits<uint32_t>::max();
    flint::Platform platform;
    platform.build_id = "ignite-simulator";
    platform.memory = {max, max, max};
    platform.background.maxServices = 2;
    platform.background.memoryBytes = 131072;
    platform.capabilities |= flint::CapBackground | flint::CapComponentIpc;
    platform.background_available_memory = [] {
        return flint::MemoryBudget{1024 * 1024, 1024 * 1024, 100000};
    };
    bool lowEnergy = false, simulationControl = false;
    platform.background_low_energy = [&] { return lowEnergy; };
    platform.microseconds = ignite::simulatorClock(scenario);
    constexpr uint64_t start = 1000;
    uint64_t now = start;
    platform.monotonic = [&] { return now; };
    if (!file.open(argv[1]) || file.size > flint::MaxPackageBytes ||
        package.open(file.source()) != flint::Error::ok ||
        flint::validateApplication(package, manifest, platform.memory, platform.capabilities) !=
            flint::Error::ok) {
        std::cerr << "Cannot open or validate Ignite package\n";
        return 1;
    }
    const auto *foreground = selectUI(manifest, options.component);
    const bool hasService = std::any_of(manifest.components.begin(), manifest.components.end(),
        [](const auto &component) { return component.type == flint::Component::service; });
    if (!foreground && (!options.component.empty() || !scenario || !hasService)) {
        std::cerr << "No matching app or watchface component in " << manifest.id << '\n';
        return 1;
    }
    const bool declarative = foreground && !foreground->logicSection;
    if (!scenario && declarative && interval) {
        std::cerr << "--press-every requires a Lua component with input.focused\n";
        return 2;
    }
    if (declarative && !options.localSeconds)
        options.localSeconds = 10 * 3600 + 9 * 60;
    if (options.localSeconds) {
        // 2025-01-01 local midnight at Core's default UTC+03:00. Reboot preserves
        // simulated elapsed time without creating an epoch file in persistent storage.
        constexpr uint64_t midnight = 1735689600 - 3 * 3600;
        const auto initial = midnight + *options.localSeconds;
        platform.rtc_read = [initial, &now](uint64_t &epoch) {
            epoch = initial + (now - start) / 1000;
            return flint::Error::ok;
        };
    }
    flint::sensors::Simulation sensors;
    if (manifest.capabilities & flint::sensors::Capability) {
        using namespace flint::sensors;
        Source source;
        source.id = 1;
        source.channels = 7;
        source.temperature = TemperatureKind::ambient;
        std::array<Vector3, 6> values{};
        values[0].x = 23.5;
        values[1].x = 101325;
        values[2].x = 45;
        if (sensors.add(source, values) != flint::Error::ok)
            return 1;
        source = {};
        source.id = 2;
        source.channels = bit(Channel::ambient_light);
        values = {};
        values[3].x = 100;
        if (sensors.add(source, values) != flint::Error::ok)
            return 1;
        source = {};
        source.id = 3;
        source.channels = bit(Channel::acceleration) | bit(Channel::angular_velocity);
        source.coordinates = Coordinates::device;
        values = {};
        values[4].z = 9.80665;
        if (sensors.add(source, values) != flint::Error::ok)
            return 1;
        source = {};
        source.id = 4;
        source.channels = bit(Channel::temperature);
        source.temperature = TemperatureKind::die;
        source.priority = 10;
        values = {};
        values[0].x = 35;
        if (sensors.add(source, values) != flint::Error::ok)
            return 1;
        platform.sensors = &sensors;
    }
    Temporary temporary;
    std::string storage, factory;
    SimulatorStorage persistent;
    if (scenario) {
        try {
            if (!persistent.prepare(options.storage, argv[4], storage)) {
                std::cerr << "Unsafe or busy simulator storage\n";
                return 1;
            }
        } catch (const fs::filesystem_error &error) {
            std::cerr << "Simulator storage: " << error.what() << '\n';
            return 1;
        }
        factory = options.factory;
    } else {
        auto base = std::filesystem::temp_directory_path(fsError);
        if (fsError)
            return 1;
        for (unsigned attempt = 0; attempt < 16; ++attempt) {
            auto candidate = base /
                ("ignite-sim-" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                    "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate, fsError)) {
                temporary.path = candidate;
                break;
            }
        }
        if (temporary.path.empty())
            return 1;
        storage = temporary.path.string();
    }
    const auto providers = previewProviders(argv[0]);
    if (factory.empty()) {
        if (declarative || !options.locale.empty()) {
            if (providers.empty()) {
                std::cerr << "Cannot locate preview providers. Pass the path to ignite-run.\n";
                return 2;
            }
            factory = providers.string();
            if (options.locale.empty())
                options.locale = "en";
        } else
            factory = (fs::path(storage) / "factory").string();
    }
    if (!profile) {
        const auto imageParent = fs::absolute(argv[4], fsError).parent_path();
        if (fsError || (!providers.empty() && fs::equivalent(providers, imageParent, fsError)) ||
            fs::equivalent(factory, imageParent, fsError)) {
            std::cerr << "Image must be outside the factory package directory\n";
            return 2;
        }
    }
    std::unique_ptr<flint::Core> core;
    const auto begin = [&] {
        core = std::make_unique<flint::Core>(storage, factory, platform);
        const auto error = core->begin();
        if (error != flint::Error::ok && error != flint::Error::source_unavailable)
            return false;
        if (!options.locale.empty() && !selectLocale(*core, options.locale)) {
            std::cerr << "Cannot load locale " << options.locale << " from " << factory << '\n';
            return false;
        }
        return true;
    };
    if (!begin())
        return 1;
    flint::Installed installed;
    const auto found = core->packages().locate(manifest.id, installed);
    if (found == flint::Error::ok && installed.manifest.version == manifest.version) {
        flint::File previous;
        flint::Package previousPackage;
        std::array<uint8_t, 64> previousHeader{}, currentHeader{};
        if (!previous.open(installed.path) ||
            previousPackage.open(previous.source()) != flint::Error::ok ||
            !previous.source().read(&previous, 0, previousHeader) ||
            !file.source().read(&file, 0, currentHeader) || previousHeader != currentHeader)
            return 1;
    } else {
        if (!std::filesystem::copy_file(argv[1], core->packages().staging(),
                std::filesystem::copy_options::overwrite_existing, fsError) ||
            fsError)
            return 1;
        std::string id;
        if (core->packages().commit(core->packages().staging(), id) != flint::Error::ok)
            return 1;
    }
    // Installing or showing UI never starts a service. Service-only packages may use the
    // factory clock already selected by this same Core, if the caller supplied factory packages.
    const auto launch = [&] {
        if (foreground)
            return core->launch(manifest.id, foreground->id);
        return core->runtime().state() == flint::State::active ? flint::Error::ok
                                                               : flint::Error::not_supported;
    };
    if (const auto error = launch(); error != flint::Error::ok) {
        std::cerr << "Cannot launch " << manifest.id << ", error " << unsigned(error) << '\n';
        return 1;
    }
    FlintRender::Scene scene;
    size_t steps = 0;
    if (scenario) {
        // Host-only scenario transport. The public CLI validates JSON and emits bounded tokens.
        std::array<char, 1026> line{};
        while (std::cin.getline(line.data(), line.size())) {
            if (++steps > 4096)
                return 2;
            std::istringstream input(line.data());
            std::string op, a, b, c, d, trailing;
            input >> op;
            flint::Error error = flint::Error::ok;
            bool valid = true;
            uint64_t value{}, expected{};
            if (op == "advance") {
                input >> a;
                valid = number(a, value) && value <= 86400000 && value <= UINT64_MAX - now;
                if (valid) {
                    now += value;
                    core->tick();
                }
            } else if (op == "input") {
                input >> a >> b >> c;
                int32_t amount{};
                const auto parsed = std::from_chars(b.data(), b.data() + b.size(), amount);
                valid = parsed.ec == std::errc{} && parsed.ptr == b.data() + b.size() &&
                    number(c, expected);
                bool known = false;
                for (unsigned kind = 0; kind <= unsigned(flint::InputKind::focus_gained); ++kind) {
                    if (flint::inputName(flint::InputKind(kind)) != a)
                        continue;
                    known = true;
                    if (valid)
                        error = core->postInput(
                            {flint::InputKind(kind), amount, core->runtime().generation()});
                }
                valid &= known;
                if (error == flint::Error::ok && valid)
                    core->tick();
            } else if (op == "suspend")
                error = core->runtime().suspend();
            else if (op == "resume")
                error = core->runtime().resume();
            else if (op == "restart")
                error = launch();
            else if (op == "reboot") {
                core.reset();
                if (!begin())
                    return 1;
                error = launch();
            } else if (op == "expect_text") {
                input >> a;
                std::string text;
                valid = hex(a, text);
                error = core->scene(scene);
                if (error == flint::Error::ok) {
                    bool foundText = false;
                    for (unsigned i = 0; i < scene.count; ++i) {
                        const auto &node = scene.ops[i];
                        if (node.kind == FlintRender::Text &&
                            std::string_view(
                                reinterpret_cast<const char *>(scene.data + node.offset),
                                node.length)
                                    .find(text) != std::string_view::npos)
                            foundText = true;
                    }
                    valid &= foundText;
                }
            } else if (op == "expect_state") {
                input >> a;
                valid = a == "active" ? core->runtime().state() == flint::State::active
                    : a == "suspended"
                    ? core->runtime().state() == flint::State::suspended
                    : a == "empty" && core->runtime().state() == flint::State::empty;
            } else if (op == "expect_error") {
                input >> a;
                valid = number(a, value) && value == uint16_t(core->lastLogicError());
            } else if (op == "permission") {
                input >> a >> b >> c;
                std::string scope;
                valid = hex(b, scope) && (c == "0" || c == "1");
                flint::Writer writer;
                writer.text(manifest.id);
                writer.text(a);
                writer.text(scope);
                writer.n(c == "1", 1);
                flint::Session session{true, true, 1};
                const auto response = core->handle(
                    {flint::Method::permission_set, uint32_t(steps), false, writer.data}, session);
                flint::Reader reader{response.payload};
                error = flint::Error(reader.n(2));
            } else if (op == "service_start" || op == "service_stop" || op == "service_pause" ||
                op == "service_resume" || op == "service_auto" || op == "service_revoke") {
                input >> a >> b;
                std::string targetPackage, targetComponent;
                valid = hex(a, targetPackage) && hex(b, targetComponent);
                if (targetPackage.empty())
                    targetPackage = manifest.id;
                valid &= flint::identifier(targetPackage) && flint::identifier(targetComponent);
                unsigned action = op == "service_start" ? 0
                    : op == "service_stop"              ? 1
                    : op == "service_pause"             ? 2
                    : op == "service_resume"            ? 3
                                                        : 6;
                if (op == "service_auto") {
                    input >> c;
                    valid &= c == "0" || c == "1";
                    action = c == "1" ? 4 : 5;
                }
                input >> d;
                valid &= number(d, expected) && expected <= unsigned(flint::Error::conflict);
                if (input >> trailing)
                    valid = false;
                if (valid) {
                    flint::Writer writer;
                    writer.n(action, 1);
                    writer.text(targetPackage);
                    writer.text(targetComponent);
                    flint::Session session{true, true, 1};
                    const auto response = core->handle(
                        {flint::Method::service_control, uint32_t(steps), false, writer.data},
                        session);
                    flint::Reader reader{response.payload};
                    error = flint::Error(reader.n(2));
                    valid &= reader.done();
                }
            } else if (op == "expect_service") {
                input >> a >> b >> c >> d;
                std::string targetPackage, targetComponent;
                uint64_t state{}, reason{};
                valid = hex(a, targetPackage) && hex(b, targetComponent) && number(c, state) &&
                    state <= 4 && number(d, reason) && (reason <= 8 || reason == 255);
                if (targetPackage.empty())
                    targetPackage = manifest.id;
                valid &= flint::identifier(targetPackage) && flint::identifier(targetComponent);
                if (valid) {
                    std::string mismatch;
                    error = expectService(
                        *core, targetPackage, targetComponent, state, reason, mismatch);
                    if (error == flint::Error::ok && !mismatch.empty()) {
                        std::cerr << "Scenario failed at step " << steps << " (expect_service), "
                                  << mismatch << '\n';
                        return 1;
                    }
                }
            } else if (op == "low_energy") {
                input >> a;
                valid = a == "0" || a == "1";
                if (valid) {
                    lowEnergy = a == "1";
                    simulationControl = true;
                    core->tick();
                }
            } else if (op == "sensor_value") {
                std::string x, y, z;
                input >> a >> b >> x >> y >> z;
                uint64_t channel{};
                flint::sensors::Vector3 vector;
                valid = number(a, value) && value && value <= UINT16_MAX && number(b, channel) &&
                    channel < 6 && real(x, vector.x) && real(y, vector.y) && real(z, vector.z);
                if (valid)
                    error = sensors.setValue(
                        flint::sensors::SourceId(value), flint::sensors::Channel(channel), vector);
            } else if (op == "sensor_state") {
                input >> a >> b >> c;
                uint64_t status{}, reason{};
                valid = number(a, value) && value && value <= UINT16_MAX && number(b, status) &&
                    status <= 5 && number(c, reason) &&
                    reason <= uint16_t(flint::Error::execution_limit);
                if (valid)
                    error = sensors.status(flint::sensors::SourceId(value),
                        flint::sensors::Status(status), flint::Error(reason));
            } else if (op == "sensor_reset") {
                input >> a;
                valid = number(a, value) && value && value <= UINT16_MAX;
                bool present = false;
                std::array<flint::sensors::Source, flint::sensors::MaxSources> catalog{};
                const auto count = sensors.catalog(catalog);
                for (size_t i = 0; i < count; ++i)
                    present |= catalog[i].id == value;
                valid &= present;
                if (valid)
                    sensors.reset(flint::sensors::SourceId(value));
            } else
                valid = false;
            if (input >> trailing)
                valid = false;
            if (!valid || uint16_t(error) != expected) {
                std::cerr << "Scenario failed at step " << steps << " (" << op << "), error "
                          << uint16_t(error) << '\n';
                return 1;
            }
        }
        if (!std::cin.eof())
            return 2;
    } else {
        constexpr uint64_t stepMs = 33;
        std::optional<ignite::UiProfile> profiler;
        if (profile)
            profiler.emplace();
        for (uint64_t i = 0; i < frames; ++i) {
            if (core->runtime().scripted() && interval && i % interval == 0 &&
                core->postInput({flint::InputKind::press, 1, core->runtime().generation()}) !=
                    flint::Error::ok) {
                std::cerr << "Press rejected at frame " << i
                          << " (check input.focused on the selected component or use --press-every 0)\n";
                return 1;
            }
            now += stepMs;
            const bool invalidated = core->tick();
            if (core->lastLogicError() != flint::Error::ok) {
                std::cerr << "Lua application failed at frame " << i << '\n';
                return 1;
            }
            if (profiler && !profiler->sample(*core, invalidated)) {
                std::cerr << "Cannot profile scene at frame " << i << '\n';
                return 1;
            }
        }
        if (profiler)
            return profiler->report(*core, interval, stepMs, options.timings,
                       options.localSeconds, options.locale)
                ? 0
                : 1;
    }
    if (core->scene(scene) != flint::Error::ok)
        return 1;
    std::vector<uint16_t> pixels(scene.width * scene.height);
    FlintRender::Canvas canvas(pixels.data(), scene.width, scene.height);
    core->paint(scene, canvas);
    std::ofstream image(argv[4], std::ios::binary);
    image << "P6\n" << scene.width << ' ' << scene.height << "\n255\n";
    for (auto pixel : pixels) {
        char rgb[3]{char(((pixel >> 11) & 31) * 255 / 31), char(((pixel >> 5) & 63) * 255 / 63),
            char((pixel & 31) * 255 / 31)};
        image.write(rgb, 3);
    }
    image.close();
    if (!image)
        return 1;
    const bool background = core->platform().capabilities & flint::CapBackground;
    std::cout << "{\"frames\":" << (scenario ? steps : frames)
              << ",\"sensor_simulation\":" << (platform.sensors ? "true" : "false")
              << ",\"background_simulation\":" << (background ? "true" : "false")
              << ",\"background_max_services\":"
              << (background ? unsigned(platform.background.maxServices) : 0)
              << ",\"simulation_control\":" << (simulationControl ? "true" : "false")
              << ",\"background_low_energy\":" << (lowEnergy ? "true" : "false")
              << ",\"pixel_hash\":" << FlintRender::pixelHash(canvas)
              << ",\"lua_peak_bytes\":" << core->runtime().logicPeak() << "}\n";
}
