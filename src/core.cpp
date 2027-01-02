#include "core_background_state.h"
#include "private_storage.h"
#include "time_preferences.h"
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <flint/core.h>
#include <flint/os.h>
#include <flint/registry.h>
#include <flint/services.h>
#include <new>
#include <sys/stat.h>
namespace flint {
namespace {
constexpr uint32_t SyncMagic = 0x31535446; // FTS1
constexpr size_t SyncRecordSize = 4 + 8 + 4;
constexpr uint64_t LastUtc = 4102444800ULL;
constexpr bool validUtc(uint64_t value) {
    return value >= 1700000000 && value <= LastUtc;
}
constexpr uint64_t checkpointDeadline(uint64_t at, uint64_t utc, uint32_t failures = 0) {
    // Retry after 60 then 120 seconds. Reboot or an explicit adjustment resets the failures.
    const uint64_t seconds = failures < 2 ? 60 : 120;
    if (failures >= 3 || utc > LastUtc - seconds || at > UINT64_MAX - seconds * 1000)
        return UINT64_MAX;
    return at + seconds * 1000;
}
std::string formattedDate(const tm &day, const Values &settings) {
    const auto format = settings.find("date_format");
    char date[40]{};
    if (format != settings.end() && format->second == "ymd")
        std::snprintf(
            date, sizeof(date), "%04d-%02d-%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
    else if (format != settings.end() && format->second == "mdy")
        std::snprintf(
            date, sizeof(date), "%02d/%02d/%04d", day.tm_mon + 1, day.tm_mday, day.tm_year + 1900);
    else
        std::snprintf(
            date, sizeof(date), "%02d.%02d.%04d", day.tm_mday, day.tm_mon + 1, day.tm_year + 1900);
    return date;
}
} // namespace
static Bytes valuesBytes(const Values &values) {
    Writer w;
    w.n(values.size(), 2);
    for (auto &[key, value] : values) {
        w.text(key);
        w.text(value);
    }
    return w.data;
}
// A missing file is normal on first use. Never acknowledge a removal if the current
// configuration could not be read completely: a subsequent boot might read it again.
template <typename Load>
static bool readRecords(const std::string &path, size_t limit, Load load) {
    File file;
    if (!file.open(path)) {
        struct stat st{};
        return stat(path.c_str(), &st) != 0 && errno == ENOENT;
    }
    if (file.size < 2 || file.size > limit)
        return false;
    Bytes data(file.size);
    if (!file.source().read(&file, 0, data))
        return false;
    Reader r{data};
    const auto count = r.n(2);
    if (count > 128)
        return false;
    for (unsigned i = 0; i < count && r.valid; ++i)
        load(r);
    return r.done();
}
static uint64_t generation(const Installed &p) {
    File file;
    if (!file.open(p.path))
        return 0;
    std::array<uint8_t, 64> h{};
    if (!file.source().read(&file, 0, h))
        return 0;
    Reader r{std::span(h).subspan(32)};
    return r.n(8);
}
static Platform normalizePlatform(Platform platform) {
#ifdef FLINT_ENABLE_LUA
    if (platform.background.maxServices && platform.microseconds)
        platform.capabilities |= CapBackground | CapComponentIpc;
    else
#endif
        platform.capabilities &= ~(CapBackground | CapComponentIpc);
    return platform;
}
Core::Core(std::string root, std::string factory, Platform platform)
    : platform_(normalizePlatform(std::move(platform))),
      packages_(std::move(root), std::move(factory), platform_.memory, platform_.capabilities,
          platform_.require_factory, platform_.rename_open_files, platform_.read_only_factory) {
    foregroundBinding_ = {this, {1, 1}, 0, false, false};
    runtime_.host(instanceHost(foregroundBinding_));
    sensors_.attach(platform_.sensors);
    sensors_.authorization(
        [](void *context, InstanceKey owner, sensors::Mask channels) {
            auto &core = *static_cast<Core *>(context);
            auto *host = core.binding(owner);
            if (!host)
                return Error::permission_denied;
            for (unsigned i = 0; i < 6; ++i)
                if (channels & (1u << i)) {
                    const auto result =
                        core.authorize(*host, sensors::permission(sensors::Channel(i)));
                    if (result != Error::ok)
                        return result;
                }
            return Error::ok;
        },
        this);
    runtime_.resources().profilingClock(platform_.microseconds);
    runtime_.availableMemory(platform_.available_memory);
}
const Runtime::LauncherPosition *Core::launcherStart(const Installed &app) {
    if (!app.factory || app.manifest.id != "system.launcher")
        return nullptr;
    if (launcherCatalog_ != packages_.revision())
        launcherPosition_ = {};
    return &launcherPosition_;
}
void Core::rememberLauncher() {
    // Read only the foreground's published row numbers. Never retain a target,
    // a pressed pointer, a Lua closure or any state from a speculative preview.
    if (!runtime_.factoryLauncher_ || launcherCatalog_ != packages_.revision())
        return;
    Runtime::LauncherPosition next;
    for (const auto &value : runtime_.lua_.values()) {
        if (!value.string && std::string_view(value.key) == "first")
            next.first = value.value;
        if (!value.string && std::string_view(value.key) == "focus")
            next.focus = value.value;
    }
    if (next.first < 0 || uint32_t(next.first) > (launcherCount_ > 4 ? launcherCount_ - 4 : 0) ||
        (next.focus != -1 &&
            (next.focus < next.first || next.focus - next.first >= 4 ||
                uint32_t(next.focus) >= launcherCount_)) ||
        next == launcherPosition_)
        return;
    launcherPosition_ = next;
    // Once invalidated, scrolling should not rebuild bindings on every row.
    if (previewAttempt_ != UINT64_MAX)
        invalidateLauncherPreview();
}
Core::LauncherRow Core::launcherRow(const Installed &installed, const ComponentInfo &component) {
    const auto &manifest = installed.manifest;
    LauncherRow item{manifest.name, manifest.id + "/" + component.id};
    if (installed.factory) {
        if (manifest.id == "system.watchfaces")
            item.label = "watchfaces";
        else if (component.role == Role::settings)
            item.label = "settings";
        else if (manifest.id == "system.calendar")
            item.label = "events";
        else if (manifest.id == "system.timer")
            item.label = "countdown";
        else if (manifest.id == "system.alarms")
            item.label = "alarms";
        else if (manifest.id == "system.services")
            item.label = "services";
    }
    return item;
}
std::string Core::launcherLabel(const LauncherRow &item, int width) const {
    std::string result = item.name;
    if (item.label) {
        const auto label = locale_.find(item.label);
        if (label != locale_.end())
            result = label->second;
        else if (std::string_view(item.label) == "countdown" ||
            std::string_view(item.label) == "events") {
            const auto code = locale_.find("language_code");
            if (code != locale_.end() && code->second == "ru")
                result = std::string_view(item.label) == "events" ? "События" : "Отсчёт";
        }
    }
    // Body returns the '?' bitmap for missing glyphs. Preserve literal question
    // marks and mixed names, but do not count spaces or an added ellipsis as ink.
    const auto *missing = FlintRender::glyph(FlintRender::Body, '?').alpha;
    const auto *bytes = reinterpret_cast<const uint8_t *>(result.data());
    bool readable = false;
    for (size_t cursor = 0; cursor < result.size();) {
        const auto cp = FlintRender::nextCodepoint(bytes, result.size(), cursor);
        const auto glyph = FlintRender::glyph(FlintRender::Body, cp);
        if (cp == '?' || (glyph.height && glyph.alpha != missing)) {
            readable = true;
            break;
        }
    }
    if (!readable)
        result = item.target.substr(0, item.target.find('/'));
    return uiText(std::move(result), width);
}
void Core::prepareLauncher(
    uint32_t first, const std::function<void(const Installed &)> &onPackage) {
    const auto revision = packages_.revision();
    if (launcherCatalog_ != revision)
        launcherPosition_ = {};
    const bool rebuild = onPackage || launcherCatalog_ != revision;
    if (rebuild)
        launcher_.clear();
    else if (first > launcherFirst_ && first - launcherFirst_ == launcherRows_.size())
        first -= 4; // Keep the previous two rows visible when scrolling one row forward.
    launcherFirst_ = first;
    for (auto &item : launcherRows_)
        item.target.clear();
    uint32_t index{};
    bool summaryFull{};
    packages_.visit([&](const Installed &installed) {
        if (onPackage)
            onPackage(installed);
        const auto &manifest = installed.manifest;
        for (const auto &component : manifest.components) {
            if (!launcherApp(installed, component))
                continue;
            if (rebuild && !summaryFull) {
                summaryFull = launcher_.size() + manifest.name.size() >= 170;
                if (!summaryFull)
                    launcher_ += manifest.name + "  ";
            }
            if (index >= first && index - first < launcherRows_.size()) {
                launcherRows_[index - first] = launcherRow(installed, component);
                icons_.remember(revision, index, installed);
            }
            ++index;
            if (!rebuild && index >= first && index - first == launcherRows_.size())
                return false;
        }
        return true;
    });
    if (rebuild) {
        launcherCount_ = index;
        launcherCatalog_ = revision;
    }
}
Error Core::utcOffset(int &offset) const {
    const auto found = settings_.find("utc_offset");
    if (found == settings_.end())
        return Error::source_unavailable;
    char *end{};
    const auto minutes = strtol(found->second.c_str(), &end, 10);
    if (found->second.empty() || end != found->second.data() + found->second.size() ||
        minutes < -720 || minutes > 840)
        return Error::invalid_argument;
    offset = int(minutes);
    return Error::ok;
}

static unsigned monthLength(unsigned year, unsigned month) {
    constexpr unsigned lengths[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return lengths[month - 1] + (month == 2 && leap);
}
void Core::beginManual() {
    int offset{};
    const auto epoch = now();
    if (rtcState_ == 1 || utcOffset(offset) != Error::ok || epoch > LastUtc + 364 * 86400) {
        closeQuick();
        notice("action_error", "", "error_13");
        return;
    }
    auto &c = quick_.clock;
    c.offset = int16_t(offset);
    c.initial = !epoch;
    const auto hour = settings_.find("hour_format"), date = settings_.find("date_format");
    c.twelve = hour != settings_.end() && hour->second == "12";
    if (date != settings_.end())
        c.format = date->second == "ymd" ? 2 : date->second == "mdy" ? 1 : 0;

    // An unset clock starts from a labelled local draft, independent of the PC's time zone.
    // Let a clock ticking past the final UTC minute be corrected, never silently clamp it.
    // Use bounded arithmetic even with a 32-bit time_t. The draft is 2026-01-01 if unset.
    const auto local = epoch ? int64_t(epoch) + offset * 60 : 1767225600;
    unsigned minutes = uint32_t(local) / 60;
    unsigned days = minutes / 1440;
    auto &[year, month, day, hours, minute] = c.value;
    year = 1970;
    while (days >= 337 + monthLength(year, 2)) {
        days -= 337 + monthLength(year, 2);
        ++year;
    }
    month = 1;
    while (days >= monthLength(year, month)) {
        days -= monthLength(year, month);
        ++month;
    }
    day = days + 1;
    hours = minutes / 60 % 24;
    minute = minutes % 60;
}

uint64_t Core::ManualClock::utc() const {
    const auto &[year, month, day, hours, minute] = value;
    // Only Gregorian years 2023..2100. Accumulate complete years and months before this day.
    int days = day - 1;
    for (unsigned y = 1970; y < year; ++y)
        days += 337 + monthLength(y, 2);
    for (unsigned m = 1; m < month; ++m)
        days += monthLength(year, m);
    const int64_t seconds = (int64_t(days) * 1440 + hours * 60 + minute - offset) * 60;
    return uint64_t(seconds);
}

bool Core::ManualClock::canStep(bool plus) const {
    if (field == QuickAction::period)
        return true;
    const auto i = unsigned(field) - unsigned(QuickAction::year);
    constexpr unsigned minimum[]{2023, 1, 1, 0, 0};
    const unsigned maximum[]{2100, 12, monthLength(value[0], value[1]), 23, 59};
    return plus ? value[i] < maximum[i] : value[i] > minimum[i];
}

void Core::manualTick(QuickAction action) {
    using Page = ManualClock::Page;
    using A = QuickAction;
    auto &c = quick_.clock;
    if (action >= A::year && action <= A::period)
        c.field = action;
    else if ((action == A::minus || action == A::plus) && c.canStep(action == A::plus)) {
        // Selecting a field or reviewing the placeholder does not make it user-entered.
        c.initial = false;
        auto &[year, month, day, hour, minute] = c.value;
        if (c.field == A::period)
            hour = (hour + 12) % 24;
        else {
            c.value[unsigned(c.field) - unsigned(A::year)] += action == A::plus ? 1 : -1;
            day = std::min<unsigned>(day, monthLength(year, month));
        }
    } else if (action == A::review) {
        c.page = c.page != Page::edit ? Page::edit
            : validUtc(c.utc())       ? Page::confirm
                                      : Page::range;
    } else if (action == A::apply && c.confirming() && presentedAt_ != UINT64_MAX) {
        // Caller identity was checked at entry. Recheck before the only durable action.
        if (!runtime_.focused_ || !caller(foregroundBinding_).system || displayOff_) {
            closeQuick();
            return;
        }
        c.page = setUtc(c.utc(), TimeOrigin::manual) == Error::ok ? Page::waiting : Page::retry;
    } else if (c.page != Page::waiting || rtcState_ == 1)
        return;

    if (c.page == Page::waiting && rtcState_ != 1) {
        if (rtcState_ != 3) {
            closeQuick();
            return;
        }
        c.page = Page::partial;
    }
    if (c.confirming()) {
        ++modalFrame_;
        presentedAt_ = UINT64_MAX;
    }
    operationDirty_ = true;
}

static bool calendarDay(uint32_t date) {
    const auto year = date / 10000, month = date / 100 % 100, day = date % 100;
    return year >= 1970 && year <= 2100 && month >= 1 && month <= 12 && day >= 1 &&
        day <= monthLength(year, month);
}

static bool calendarTitle(std::string_view name) {
    // Both callers have already validated UTF-8 (app action or private storage).
    return !name.empty() && name.size() <= 16 &&
        std::count_if(
            name.begin(), name.end(), [](unsigned char c) { return (c & 0xc0) != 0x80; }) <= 8;
}

Error Core::calendarCall(bool read, std::string_view key, AppReply &reply) {
    const auto &component = runtime_.component();
    auto number = [&](int64_t n) {
        reply.numeric = true;
        reply.number = n;
        return Error::ok;
    };
    auto parse = [](std::string_view text, auto &n) {
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, n);
        return parsed.ec == std::errc{} && parsed.ptr == end;
    };
    if (!read) {
        if (runtime_.state() != State::active || presentation_ || install_ ||
            !pendingUiAction_.empty())
            return Error::invalid_state;
        unsigned n{};
        if (component.id == "main" && key.starts_with("day.")) {
            if (!parse(key.substr(4), n) || !calendarDay(n))
                return Error::invalid_argument;
            calendar_ = {};
            calendar_.date = n;
            pendingUiValue_ = "system.calendar/day";
        } else if (component.id == "day" && calendar_.date && key.starts_with("edit.")) {
            if (!parse(key.substr(5), n) || n < 1 || n > 16)
                return Error::invalid_argument;
            calendar_.slot = n;
            calendar_.minute = -1;
            calendar_.title.clear();
            pendingUiValue_ = "system.calendar/edit";
        } else if (component.id == "edit" && calendar_.slot && key.starts_with("keys.")) {
            if (!parse(key.substr(5), n) || n >= 1440)
                return Error::invalid_argument;
            calendar_.minute = n;
            pendingUiValue_ = "system.calendar/keys";
        } else if (component.id == "keys" && calendar_.slot && key.starts_with("title.")) {
            if (!calendarTitle(key.substr(6)))
                return Error::invalid_argument;
            calendar_.title = key.substr(6);
            pendingUiValue_ = "system.calendar/edit";
        } else
            return Error::invalid_argument;
        pendingUiAction_ = "launch";
        pendingUiGeneration_ = runtime_.generation();
        return Error::ok;
    }
    if (key == "selection")
        return calendar_.date ? number(calendar_.date) : Error::source_unavailable;
    if (key == "slot")
        return calendar_.slot ? number(calendar_.slot) : Error::source_unavailable;
    if (key == "minute")
        return calendar_.minute < 0 ? Error::source_unavailable : number(calendar_.minute);
    if (key == "draft")
        return calendar_.title.empty() ? Error::source_unavailable : reply.assign(calendar_.title);
    const bool date = key == "today" || key == "day_delay";
    if (std::none_of(
            component.permissions.begin(), component.permissions.end(), [date](const auto &p) {
                return p.permission == (date ? "time.read" : "storage.private") && p.scope.empty();
            }))
        return Error::permission_denied;
    if (date) {
        uint64_t utc{};
        int offset{};
        const auto at = platform_.monotonic();
        if (!alarmClock(at, utc, offset))
            return Error::source_unavailable;
        const time_t local = int64_t(utc) + offset;
        if (key == "day_delay") {
            // Wake at local midnight or when the trusted UTC range ends, whichever comes first.
            const auto seconds = std::min<uint64_t>(86400 - local % 86400, LastUtc - utc + 1);
            return number(seconds * 1000 - (at - base_) % 1000);
        }
        struct tm tm{};
        if (!gmtime_r(&local, &tm))
            return Error::source_unavailable;
        return number((tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday);
    }

    // The sandbox has no string library. Project fields from one atomic private record.
    const bool title = key.starts_with("name.");
    unsigned slot{};
    if ((!title && !key.starts_with("when.")) || !parse(key.substr(5), slot) || slot < 1 ||
        slot > 16)
        return Error::invalid_argument;
    // Read and validate the file once, even when the grid asks for all 16 slots.
    if (!calendarRecords_) {
        auto records = std::unique_ptr<Values>(new (std::nothrow) Values);
        if (!records)
            return Error::resource_exhausted;
        const auto error = readPrivateRecords(packages_.root(), runtime_.manifest(), *records);
        if (error != Error::ok)
            return error;
        calendarRecords_ = std::move(records);
    }
    const auto found = calendarRecords_->find("event" + std::to_string(slot));
    if (found == calendarRecords_->end())
        return Error::source_unavailable;
    const std::string_view record(found->second);
    // Local YYYYMMDDHHMM, a space, then up to eight UTF-8 characters.
    int64_t stamp{};
    if (record.size() < 14 || record.size() > 29 || record[12] != ' ' ||
        !parse(record.substr(0, 12), stamp) || stamp < 0 || !calendarDay(stamp / 10000) ||
        stamp % 100 >= 60 || stamp / 100 % 100 >= 24)
        return Error::invalid_package;
    const auto name = record.substr(13);
    if (!calendarTitle(name))
        return Error::invalid_package;
    return title ? reply.assign(name) : number(stamp);
}

Error Core::appCall(HostBinding &host, AppService service, std::string_view key,
    std::string_view value, AppReply &reply) {
    // Runtime has checked the canonical declaration; this bridge never accepts app-supplied
    // identity.
    // The foreground manifest is already owned by Runtime. Principal resolution is
    // needed by authorize(), not for reading labels or catalog rows during launch.
    const auto *source =
        &host == &foregroundBinding_ ? &runtime_.manifest() : caller(host).manifest;
    if (!source || host.closing)
        return Error::invalid_state;
    const auto &manifest = *source;
    if (host.service) {
        if (service != AppService::time && service != AppService::monotonic &&
            service != AppService::beep && service != AppService::timer)
            return Error::not_supported;
        const auto allowed = authorize(host, servicePermission(service));
        if (allowed != Error::ok)
            return allowed;
        if (service == AppService::beep && authorize(host, "audio.background") != Error::ok)
            return Error::permission_denied;
    }
    const bool read = service == AppService::settings;
    const auto request = read ? key : value;
    if ((read || service == AppService::system_action) && request.starts_with("calendar.")) {
        if (&host != &foregroundBinding_ || manifest.id != "system.calendar" ||
            !caller(host).system)
            return Error::permission_denied;
        return calendarCall(read, request.substr(9), reply);
    }
    const bool manual = service == AppService::system_action && value == "manual_time";
    if (manual || (read && key == "brightness_supported") ||
        (service == AppService::system_action && value == "brightness")) {
        if (&host != &foregroundBinding_ || manifest.id != "system.settings" ||
            runtime_.component().id != "main" || runtime_.component().role != Role::settings ||
            !caller(host).system)
            return Error::permission_denied;
        const bool available = platform_.system_ui && (manual || platform_.brightness_apply);
        if (read)
            return reply.assign(available ? "1" : "0");
        if (!available || !caller(host).active || presentation_ || install_ || ringing_ ||
            (manual && displayOff_))
            return Error::invalid_state;
    }
    const bool timer = request.starts_with("timer.");
    if ((read || service == AppService::system_action) &&
        (timer || request.starts_with("alarm."))) {
        if (&host != &foregroundBinding_ ||
            manifest.id != (timer ? "system.timer" : "system.alarms") ||
            runtime_.component().id != "main")
            return Error::permission_denied;
        const auto owner = caller(host);
        if (!owner.system || (!read && !owner.active))
            return Error::permission_denied;
        if (read)
            return timer ? timerRead(key, reply) : alarmRead(key, reply);
        // Runtime already checked ui.navigation and focused release. Only the trusted
        // local editor can change its own schedule.
        if (presentation_ || install_ || !pendingUiAction_.empty() || ringing_)
            return Error::invalid_state;
        return timer ? timerEdit(value) : alarmEdit(value);
    }
    if (service == AppService::beep || service == AppService::brightness) {
        unsigned first{}, second{};
        const auto a = std::from_chars(key.data(), key.data() + key.size(), first);
        const auto b = std::from_chars(value.data(), value.data() + value.size(), second);
        if (a.ec != std::errc{} || a.ptr != key.data() + key.size() || b.ec != std::errc{} ||
            b.ptr != value.data() + value.size())
            return Error::invalid_argument;
        if (service == AppService::beep) {
            if (!platform_.beep)
                return Error::not_supported;
            if (first < 100 || first > 10000 || !second || second > 5000)
                return Error::invalid_argument;
            if (powerPolicy().quietApps ||
                (settings_.contains("audio_muted") && settings_.at("audio_muted") == "1"))
                return Error::source_unavailable;
            return platform_.beep(first, second);
        }
        if (!platform_.brightness_apply)
            return Error::not_supported;
        if (first < 5 || first > 100 || !second || second > 5000)
            return Error::invalid_argument;
        const auto error = authorizeApp("ui.brightness");
        if (error != Error::ok)
            return error;
        const auto at = platform_.monotonic();
        if (at > UINT64_MAX - second)
            return Error::invalid_argument;
        brightnessOverride_ = first;
        brightnessUntil_ = at + second;
        brightnessOwner_ = runtime_.consumerGeneration();
        systemNext_ = 0;
        return Error::ok;
    }
    if (service == AppService::packages) {
        if (key == "revision") {
            reply.numeric = true;
            reply.number = int64_t(packages_.revision());
            return Error::ok;
        }
        const bool target = key.starts_with("target");
        const bool row = key.starts_with("row");
        const bool countOnly = key == "count";
        const auto indexText = target ? key.substr(6) : row ? key.substr(3) : key;
        uint32_t wanted{};
        if (!countOnly) {
            const auto parsed =
                std::from_chars(indexText.data(), indexText.data() + indexText.size(), wanted);
            if (parsed.ec != std::errc{} || parsed.ptr != indexText.data() + indexText.size())
                return Error::invalid_argument;
        }
        if (launcherCatalog_ != packages_.revision() ||
            (!countOnly && wanted < launcherCount_ &&
                (wanted < launcherFirst_ || wanted - launcherFirst_ >= launcherRows_.size())))
            prepareLauncher(wanted);
        if (countOnly) {
            reply.numeric = true;
            reply.number = launcherCount_;
            return Error::ok;
        }
        if (wanted >= launcherCount_)
            return Error::source_unavailable;
        const auto &item = launcherRows_[wanted - launcherFirst_];
        if (item.target.empty())
            return Error::source_unavailable;
        if (target)
            return reply.assign(item.target);
        auto result = launcherLabel(item, 164);
        if (row) {
            const auto limit = MaxAppString - item.target.size() - 4;
            if (result.size() > limit) {
                auto end = limit;
                while (end && (uint8_t(result[end]) & 0xc0) == 0x80)
                    --end;
                result.resize(end);
                result += "…";
            }
            result += "\n" + item.target;
        }
        return result.empty() ? Error::source_unavailable : reply.assign(result);
    }
    if (service == AppService::navigate || service == AppService::system_action) {
        if (!pendingUiAction_.empty())
            return Error::invalid_state;
        if (service == AppService::system_action) {
            Installed owner;
            if (packages_.locate(manifest.id, owner) != Error::ok || !owner.factory ||
                runtime_.component().role != Role::settings)
                return Error::permission_denied;
            if (value.starts_with(PowerAction)) {
                if (!findPowerProfile(value.substr(PowerAction.size())))
                    return Error::invalid_argument;
            } else if (value != "ble_toggle" && value != "offset_up" && value != "offset_down" &&
                value != "language" && value != "motion" && value != "seconds" &&
                value != "screen_timeout" && value != "brightness" && !manual &&
                !timePreference(value))
                return Error::invalid_argument;
        } else if (key == "role") {
            if (value != "clock" && value != "launcher" && value != "settings")
                return Error::invalid_argument;
        } else if (key == "launch" || key == "about") {
            if (key == "about") {
                if (&host != &foregroundBinding_ || !runtime_.factoryLauncher_)
                    return Error::permission_denied;
                details_.revision = packages_.revision();
            }
            const auto slash = value.find('/');
            if (slash == std::string_view::npos || !identifier(value.substr(0, slash)) ||
                !identifier(value.substr(slash + 1)))
                return Error::invalid_argument;
        } else
            return Error::invalid_argument;
        // A later focus loss cancels this release even if focus returns in the same batch.
        if (manual || key == "about")
            for (size_t i = 0; i < runtime_.inputSize_; ++i) {
                const auto &input =
                    runtime_.inputs_[(runtime_.inputHead_ + i) % runtime_.inputs_.size()].event;
                if (input.kind == InputKind::focus_lost)
                    return Error::ok;
            }
        pendingUiAction_ = key;
        pendingUiValue_ = value;
        pendingUiGeneration_ = runtime_.generation();
        return Error::ok;
    }
    if (service == AppService::storage_get || service == AppService::storage_set ||
        service == AppService::storage_delete) {
        const bool write = service != AppService::storage_get;
        const auto at = platform_.monotonic();
        if (write && privateWritten_ && (at < privateWriteAt_ || at - privateWriteAt_ < 1000))
            return Error::quota_exceeded;
        const auto error = privateStorage(packages_.root(), manifest, service, key, value, reply);
        if (error == Error::ok && write) {
            privateWriteAt_ = at;
            privateWritten_ = true;
        }
        return error;
    }
    if (service == AppService::time || service == AppService::monotonic) {
        if (!key.empty())
            return Error::invalid_argument;
        const auto number = service == AppService::time ? now() : platform_.monotonic();
        if (number > uint64_t(INT64_MAX))
            return Error::resource_exhausted;
        if (service == AppService::time && !number)
            return Error::source_unavailable;
        reply.number = int64_t(number);
        reply.numeric = true;
        return Error::ok;
    }
    if (service == AppService::info) {
        if (key.empty() || key == "profile")
            return reply.assign(DeviceProfile);
        if (key == "build_id")
            return reply.assign(platform_.build_id);
        return Error::source_unavailable;
    }
    if (service == AppService::power)
        return platform_.power ? platform_.power(key, reply) : Error::not_supported;
    if (service == AppService::settings && !settings_.contains(key)) {
        if (const auto *preference = timePreference(key))
            return reply.assign(preference->choices.front());
    }
    const auto observe = [&](Runtime::Watch watch, Error error) {
        // An authorized language read also watches for a missing code to appear.
        const bool missingCode =
            watch == Runtime::LanguageCode && error == Error::source_unavailable;
        if (&host == &foregroundBinding_ && (error == Error::ok || missingCode))
            runtime_.watched_ |= watch;
        return error;
    };
    if (service == AppService::settings && key == "time_source")
        return observe(Runtime::TimeSource, reply.assign(timeSource()));
    if (service == AppService::settings && key == "power_profile")
        return observe(Runtime::PowerProfile, reply.assign(powerPolicy().name));
    if (service == AppService::settings && key == "motion_reduced") {
        reply.numeric = true;
        reply.number = reducedMotion() ? 1 : 0;
        return Error::ok;
    }
    if (service == AppService::settings && key == "utc_offset_minutes") {
        int offset{};
        if (auto error = utcOffset(offset); error != Error::ok)
            return error;
        reply.numeric = true;
        reply.number = offset;
        return Error::ok;
    }
    if (service == AppService::settings && key == "ble_available") {
        reply.numeric = true;
        reply.number = (platform_.capabilities & CapBlePolicy) ? 1 : 0;
        return Error::ok;
    }
    const Values *values = service == AppService::locale ? &locale_
        : service == AppService::theme                   ? &theme_
        : service == AppService::settings                ? &settings_
                                                         : nullptr;
    if (!values)
        return Error::not_supported;
    const auto found = values->find(key);
    const auto result =
        found == values->end() ? Error::source_unavailable : reply.assign(found->second);
    return service == AppService::locale && key == "language_code"
        ? observe(Runtime::LanguageCode, result)
        : result;
}
static bool systemClock(const Runtime &source) {
    return source.component().type == Component::watchface &&
        source.component().role == Role::clock && source.manifest().id == "system.clock" &&
        source.component().id == "main";
}
bool Core::isSystemClock() const {
    return systemClock(runtime_);
}
// The first policy is the default. Only a validated name is persisted.
const std::array<Core::PowerPolicy, 5> Core::PowerProfiles{{
    {.name = "balanced", .brightnessCap = 100},
    {.name = "performance", .brightnessCap = 100, .performance = true},
    {.name = "economy", .brightnessCap = 40, .pauseBackground = true, .simplifyUi = true},
    {.name = "watch_only",
        .brightnessCap = 20,
        .pauseBackground = true,
        .watchOnly = true,
        .quietApps = true,
        .simplifyUi = true},
    {.name = "night",
        .brightnessCap = 10,
        .pauseBackground = true,
        .quietApps = true,
        .simplifyUi = true},
}};
const Core::PowerPolicy *Core::findPowerProfile(std::string_view name) {
    for (const auto &profile : PowerProfiles)
        if (profile.name == name)
            return &profile;
    return nullptr;
}
Error Core::showWatchOnlyClock(bool keepSettings) {
    // Only the factory clock guarantees a native path back to Quick Settings.
    Installed clock;
    File file;
    Package package;
    const auto error = packages_.locate("system.clock", clock, file, package);
    if (error != Error::ok)
        return error;
    if (!clock.factory ||
        !std::any_of(clock.manifest.components.begin(), clock.manifest.components.end(),
            [](const auto &component) {
                return component.id == "main" && component.type == Component::watchface &&
                    component.role == Role::clock && !component.logicSection;
            }))
        return Error::permission_denied;
    if ((keepSettings || platform_.safe_mode) && platform_.system_ui) {
        Installed status;
        const auto result = packages_.locate("system.status", status);
        if (result != Error::ok)
            return result;
        if (!status.factory ||
            !std::any_of(status.manifest.components.begin(), status.manifest.components.end(),
                [](const auto &component) {
                    return component.id == "quick" && component.type == Component::app &&
                        !component.logicSection;
                }))
            return Error::permission_denied;
    }
    if (keepSettings && runtime_.manifest().id == "system.settings" &&
        runtime_.component().id == "main") {
        Installed settings;
        if (packages_.locate("system.settings", settings) == Error::ok && settings.factory)
            return Error::ok;
    }
    return runtime_.launchValidated(file, package, std::move(clock.manifest), "main",
        platform_.memory, platform_.capabilities);
}
Error Core::setPowerProfile(std::string_view name) {
    const auto *next = findPowerProfile(name);
    if (!next)
        return Error::invalid_argument;
    if (next == power_) {
        // Acknowledge the latest choice without letting an earlier touch override it.
        quickSettingChanged(QuickAction::economy, QuickAction::balanced);
        return Error::ok;
    }
    auto [entry, inserted] = settings_.try_emplace("power_profile");
    std::string previous(name);
    entry->second.swap(previous);
    const auto generation = runtime_.generation();
    const bool splash = startupGeneration_ && startupGeneration_ == generation;
    const auto id = runtime_.manifest().id;
    const auto component = runtime_.component().id;
    PendingWrite write;
    auto error = prepareSettings(write);
    if (error == Error::ok && next->watchOnly)
        error = showWatchOnlyClock(true);
    if (error == Error::ok)
        error = write.publish();
    if (error != Error::ok) {
        if (inserted)
            settings_.erase(entry);
        else
            entry->second.swap(previous);
        if (runtime_.generation() != generation)
            restoreForeground(id, component, splash);
        return error;
    }
    const bool leaving = powerPolicy().watchOnly;
    power_ = next;
    runtime_.notifyChange(Runtime::PowerProfile);
    quickSettingChanged(QuickAction::economy, QuickAction::balanced);
    if (leaving || next->watchOnly) {
        startupGeneration_ = 0;
        startupUntil_ = UINT64_MAX;
        closeQuick();
        if (chooser_)
            closeChooser();
        navigationContact_.reset();
        edge_.reset();
        launcherHandoff_ = {};
        pendingUiAction_.clear();
        if (leaving && isSystemClock() && settings_.contains("role1"))
            activateRole(Role::clock);
    }
    systemNext_ = 0;
    invalidateLauncherPreview();
    return Error::ok;
}
static constexpr std::array<unsigned, 5> ScreenTimeouts{5, 10, 15, 30, 60};
static constexpr unsigned DefaultScreenTimeout = 15;
static unsigned parseScreenTimeout(std::string_view text) {
    if (text.empty() || text.front() == '0')
        return 0;
    unsigned seconds{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, seconds);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        std::find(ScreenTimeouts.begin(), ScreenTimeouts.end(), seconds) == ScreenTimeouts.end())
        return 0;
    return seconds;
}
unsigned Core::screenTimeoutSeconds() const {
    const auto it = settings_.find("screen_timeout_s");
    const auto seconds = it == settings_.end() ? 0 : parseScreenTimeout(it->second);
    return seconds ? seconds : DefaultScreenTimeout;
}
bool Core::reducedMotion() const {
    if (powerPolicy().simplifyUi)
        return true;
    const auto it = settings_.find("reduce_motion");
    return it != settings_.end() && it->second == "1";
}
unsigned Core::nextScreenTimeout() const {
    const auto current = screenTimeoutSeconds();
    for (const auto seconds : ScreenTimeouts)
        if (seconds > current)
            return seconds;
    return ScreenTimeouts.front();
}
bool Core::clockShowsSeconds() const {
    if (powerPolicy().simplifyUi || presentation_ || runtime_.state() != State::active)
        return false;
    if (!systemClock(chooser_ ? chooser_->view : runtime_))
        return false;
    const auto it = settings_.find("show_seconds");
    return it != settings_.end() && it->second == "1";
}
uint64_t Core::clockRedrawDeadline(uint64_t at, DisplayState display) const {
    if (!epoch_ || at < base_ || brightnessEditorVisible() || quick_.page == QuickAction::manual)
        return UINT64_MAX;
    if (display == DisplayState::off && !presentation_ && !chooser_ && !edge_ &&
        !navigationContact_ && !quick_.owner && runtime_.state() == State::active &&
        !runtime_.scripted() && runtime_.component().type == Component::watchface &&
        runtime_.component().role == Role::clock)
        return UINT64_MAX;
    const auto elapsed = at - base_;
    const auto period = clockShowsSeconds() ? 1u : 60u;
    const auto delay = (period - (epoch_ + elapsed / 1000) % period) * 1000 - elapsed % 1000;
    return delay <= UINT64_MAX - at ? at + delay : UINT64_MAX;
}
uint64_t Core::nextWake(DisplayState display) const {
    const auto at = platform_.monotonic();
    if ((quick_.page == QuickAction::light && !quickValid()) ||
        (chooser_ && chooser_->dirty) || !pendingUiAction_.empty() || install_ || operationDirty_ ||
        (edge_ && edge_->dirty) || !events_.empty())
        return at;
    auto next = std::min({clockRedrawDeadline(at, display), clockHoldDeadline(),
        runtime_.nextWake(), sensors_.nextWake(foregroundBinding_.key), backgroundNextWake(),
        systemNext_, brightnessNext_, alarmNext_, timer_.deadline, nextEpochSave_, startupUntil_,
        operationUntil_, quick_.releaseAt});
    // While the OS needs a visible frame, keep a rate-limited restore deadline.
    // A sleeping panel gets one scheduled retry, then waits for an independent wake.
    if (display == DisplayState::active && lightState_ == LightState::waiting &&
        brightnessAt_ <= UINT64_MAX - 1000)
        next = std::min(next, brightnessAt_ + 1000);
    // Backend conversion/sampling deadlines must wake an otherwise idle Core. Do not use
    // Broker's combined wake here: a throttled service's pending event must wait for tokens.
    if (platform_.sensors)
        next = std::min(next, platform_.sensors->nextWake());
    if (sensorDiagnostic_.session)
        next = std::min(next, sensorDiagnostic_.expires);
    if (edge_ && edge_->settling)
        next = std::min(next, edge_->nextFrame);
    if (boundProvider_ && boundAt_ <= UINT64_MAX - CompanionTtlMs)
        next = std::min(next, boundAt_ + CompanionTtlMs);
    if (companion_.valid && companion_.at <= UINT64_MAX - 10000)
        next = std::min(next, companion_.at + 10000);
    return next;
}
void Core::publishProvider(Values &target, Values &&candidate) {
    discardManual();
    if (quick_.page == QuickAction::brightness)
        cancelQuickContact();
    if (&target == &locale_) {
        const auto language = [](const Values &values) -> std::optional<std::string_view> {
            const auto it = values.find("language_code");
            if (it == values.end())
                return std::nullopt;
            return it->second;
        };
        if (language(target) != language(candidate))
            runtime_.notifyChange(Runtime::LanguageCode);
    }
    target = std::move(candidate);
    invalidateLauncherPreview();
}
void Core::invalidateLauncherPreview() {
    // Launcher labels can be published by Lua at load time as well as bound at render time.
    bindingsDirty_ = true;
    launcherPreview_.reset();
    previewAttempt_ = UINT64_MAX;
    if (edge_) {
        edge_->target.catalog = UINT64_MAX;
        edge_->tap.reset();
    }
    previewRetry_ = false;
}
Error Core::prepareSettings(PendingWrite &write) const {
    const auto bytes = valuesBytes(settings_);
    if (settings_.size() > 128 || bytes.size() > 8192)
        return Error::resource_exhausted;
    return write.prepare(packages_.root() + "/settings.bin", bytes);
}
Error Core::persistSettings() {
    PendingWrite write;
    const auto result = prepareSettings(write);
    return result == Error::ok ? write.publish() : result;
}
static Bytes grantsBytes(const std::vector<PermissionRecord> &grants, std::string_view exclude) {
    const auto keep = [&](const auto &g) { return g.enabled && g.package != exclude; };
    Writer w;
    w.n(std::count_if(grants.begin(), grants.end(), keep), 2);
    for (const auto &g : grants) {
        if (!keep(g))
            continue;
        w.text(g.package);
        w.text(g.permission);
        w.text(g.scope);
        w.n(g.generation, 8);
        w.n(g.expires, 8);
        w.n(g.session, 8);
        w.n(g.action, 8);
        w.n(g.enabled, 1);
    }
    return std::move(w.data);
}
Error Core::persistGrants(std::string_view exclude) {
    // A service can revoke its own grant while installation is publishing.
    // Never write the retiring package's live grants back during that window.
    if (installGrantsExcluded_)
        exclude = install_->manifest().id;
    const auto bytes = grantsBytes(grants_, exclude);
    if (bytes.size() > 16384)
        return Error::quota_exceeded;
    if (!writeAtomic(packages_.root() + "/grants.bin", bytes))
        return Error::io_error;
    std::erase_if(grants_, [](const auto &g) { return !g.enabled; });
    return Error::ok;
}
void Core::retirePackage(std::string_view id) {
    std::erase_if(grants_, [&](const auto &grant) { return grant.package == id; });
    if (runtime_.manifest().id == id)
        sensors_.cancelOwner(foregroundBinding_.key);
    stopPackageServices(id, ServiceReason::update);
    companion_.valid = false;
}
Error Core::removePackage(std::string_view id, bool recovering) {
    // Keep the live configuration and running instances untouched until .ref is renamed.
    auto next = settings_;
    const auto prefix = std::string(id) + "/";
    clearPackageAutostart(next, id);
    for (auto role : {Role::clock, Role::launcher, Role::settings, Role::theme, Role::locale}) {
        const auto selected = next.find("role" + std::to_string(unsigned(role)));
        if (selected != next.end() && selected->second.starts_with(prefix))
            next.erase(selected);
    }
    PendingWrite settings, grants;
    if (next.size() != settings_.size()) {
        const auto bytes = valuesBytes(next);
        if (next.size() > 128 || bytes.size() > 8192)
            return Error::resource_exhausted;
        if (settings.prepare(packages_.root() + "/settings.bin", bytes) != Error::ok)
            return Error::io_error;
    }
    const auto owned = [&](const auto &grant) { return grant.package == id; };
    if (std::any_of(grants_.begin(), grants_.end(), owned)) {
        const auto bytes = grantsBytes(grants_, id);
        if (bytes.size() > 16384)
            return Error::quota_exceeded;
        if (grants.prepare(packages_.root() + "/grants.bin", bytes) != Error::ok)
            return Error::io_error;
    }
    const auto committed = [&] {
        // The marker stays until both replacements and private data cleanup succeed.
        // Even on failure, the removed package is no longer usable in this process.
        const auto result = settings.publish() == Error::ok ? grants.publish() : Error::io_error;
        settings_.swap(next);
        if (recovering) {
            std::erase_if(grants_, owned);
            return result;
        }
        retirePackage(id);
        const bool active = runtime_.manifest().id == id;
        if (active)
            runtime_.stop();
        forgetPackageServices(id);
        icons_.clear();
        bindingsDirty_ = true;
        for (auto role : {Role::theme, Role::locale}) {
            const auto key = "role" + std::to_string(unsigned(role));
            if (next.contains(key) && !settings_.contains(key))
                activateRole(role);
        }
        if (active)
            activateRole(Role::clock);
        return result;
    };
    return recovering ? committed() : packages_.remove(id, committed);
}
void Core::refreshProviders(std::string_view id, PreparedInstall *prepared) {
    bindingsDirty_ = true;
    if (platform_.safe_mode)
        return; // A published update must not re-enable a saved user provider.
    for (const auto role : {Role::theme, Role::locale}) {
        const auto key = "role" + std::to_string(unsigned(role));
        const auto selected = settings_.find(key);
        if (selected == settings_.end() || !selected->second.starts_with(std::string(id) + "/")) {
            continue;
        }
        if (prepared) {
            bool loaded = false;
            Values candidate;
            const auto componentId = std::string_view(selected->second).substr(id.size() + 1);
            for (const auto &component : prepared->manifest().components)
                if (component.id == componentId) {
                    loaded = loadValues(prepared->package(), component, candidate) == Error::ok;
                    break;
                }
            if (loaded) {
                publishProvider(role == Role::theme ? theme_ : locale_, std::move(candidate));
                continue;
            }
        }
        activateRole(role);
    }
}
static bool transferDigest(std::string_view digest) {
    return digest.size() == 64 && std::all_of(digest.begin(), digest.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

struct TransferInfo {
    uint32_t size{};
    std::string digest;
};

// A failed or short read must never turn a resume into a fresh upload. Only
// install_begin may treat a missing record as a new transfer.
static Error readTransfer(const std::string &path, TransferInfo &info, bool optional = false) {
    const auto meta = path + ".meta";
    struct stat st{};
    if (stat(meta.c_str(), &st)) {
        if (errno == ENOENT)
            return optional ? Error::ok : Error::invalid_state;
        return Error::io_error;
    }
    if (!S_ISREG(st.st_mode) || st.st_size < 0)
        return Error::io_error;
    // At most ten decimal digits, a colon, and a lowercase SHA-256 digest.
    std::array<char, 76> bytes{};
    FILE *file = fopen(meta.c_str(), "rb");
    if (!file)
        return Error::io_error;
    const auto count = fread(bytes.data(), 1, bytes.size(), file);
    const bool failed = ferror(file) || count != std::min<uint64_t>(st.st_size, bytes.size());
    if (fclose(file) || failed)
        return Error::io_error;
    if (count == bytes.size())
        return Error::invalid_state;
    const std::string_view record(bytes.data(), count);
    const auto colon = record.find(':');
    if (colon == std::string_view::npos || record.front() == '0' ||
        !transferDigest(record.substr(colon + 1)))
        return Error::invalid_state;
    const auto end = record.data() + colon;
    const auto parsed = std::from_chars(record.data(), end, info.size);
    if (parsed.ec != std::errc{} || parsed.ptr != end || info.size < 64 ||
        info.size > MaxPackageBytes)
        return Error::invalid_state;
    info.digest = record.substr(colon + 1);
    return Error::ok;
}

// Publishing incoming.part.meta is the commit point. Until then the previous
// metadata is held separately so no chunk or commit can use the provisional part.
static bool recoverTransfer(const std::string &path) {
    const auto meta = path + ".meta";
    const auto saved = meta + ".old";
    const auto data = path + ".old";
    struct stat st{};
    if (stat(saved.c_str(), &st)) {
        if (errno != ENOENT)
            return false;
        // Without the rollback marker any leftover payload is obsolete.
        if (stat(data.c_str(), &st) == 0 && S_ISREG(st.st_mode))
            unlink(data.c_str());
        return true;
    }
    if (!S_ISREG(st.st_mode))
        return false;
    if (stat(meta.c_str(), &st) == 0) {
        // Retire the rollback marker before attempting payload cleanup. A
        // subsequent cancellation must never make the old upload current.
        if (!S_ISREG(st.st_mode) || unlink(saved.c_str()))
            return false;
        unlink(data.c_str());
        return true;
    }
    if (errno != ENOENT)
        return false;
    if (stat(data.c_str(), &st) == 0) {
        // Remove only the provisional empty file. A restart during rollback
        // repeats this step or finds the restored bytes already in place.
        if (!S_ISREG(st.st_mode))
            return false;
        if (stat(path.c_str(), &st) == 0) {
            if (!S_ISREG(st.st_mode) || st.st_size || unlink(path.c_str()))
                return false;
        } else if (errno != ENOENT)
            return false;
        if (rename(data.c_str(), path.c_str()))
            return false;
    } else if (errno != ENOENT)
        return false;
    return rename(saved.c_str(), meta.c_str()) == 0;
}

static bool replaceTransfer(const std::string &path, std::string_view identity, bool paired) {
    const auto meta = path + ".meta";
    const auto bytes =
        std::span(reinterpret_cast<const uint8_t *>(identity.data()), identity.size());
    PendingWrite metadata, empty;
    if (metadata.prepare(meta, bytes) != Error::ok ||
        empty.prepare(path, bytes.first(0)) != Error::ok)
        return false;

    // Only a pair can be resumed. Keep both files on the same filesystem and
    // move the potentially large payload without copying it.
    if (paired) {
        struct stat st{};
        const auto backup = path + ".old";
        if (stat(backup.c_str(), &st) == 0 || errno != ENOENT)
            return false;
        if (rename(meta.c_str(), (meta + ".old").c_str()))
            return false;
        if (rename(path.c_str(), backup.c_str())) {
            recoverTransfer(path);
            return false;
        }
    }

    const bool published = empty.publish() == Error::ok && metadata.publish() == Error::ok;
    if (paired)
        recoverTransfer(path); // Cleanup or rollback is retryable after an I/O error.
    return published;
}

Error Core::begin() {
    bool loaded = false;
    const auto load = [&] {
        loaded = true;
        settings_.clear();
        grants_.clear();
        const bool settings = readRecords(packages_.root() + "/settings.bin", 8192, [&](Reader &r) {
            auto key = r.text(64);
            settings_[key] = r.text(192);
        });
        if (!settings)
            settings_.clear();
        const bool grants = readRecords(packages_.root() + "/grants.bin", 16384, [&](Reader &r) {
            PermissionRecord g;
            g.package = r.text(64);
            g.permission = r.text(80);
            g.scope = r.text(192);
            g.generation = r.n(8);
            g.expires = r.n(8);
            g.session = r.n(8);
            g.action = r.n(8);
            g.enabled = r.n(1);
            if (g.enabled && !g.session && !g.action)
                grants_.push_back(std::move(g));
        });
        if (!grants)
            grants_.clear();
        return settings && grants;
    };
    auto error = packages_.begin([&](std::string_view id) {
        if (!loaded && !load())
            return Error::io_error;
        return removePackage(id, true);
    });
    if (error != Error::ok)
        return error;
    if (!recoverTransfer(packages_.staging()))
        return Error::io_error;
    if (const auto sensorsError = sensors_.begin(); sensorsError != Error::ok)
        return sensorsError;
    base_ = platform_.monotonic();
    if (!loaded)
        load();
    for (const auto &preference : TimePreferences) {
        const auto it = settings_.find(preference.key);
        if (it != settings_.end() && !preference.accepts(it->second))
            settings_.erase(it);
    }
    // Do not consume an extra settings record for an implicit default.
    power_ = &PowerProfiles.front();
    if (const auto stored = settings_.find("power_profile"); stored != settings_.end()) {
        if (const auto *profile = findPowerProfile(stored->second))
            power_ = profile;
        else
            settings_.erase(stored);
    }
    if (!settings_.contains("utc_offset")) {
        settings_["utc_offset"] = "180";
    }
    if (!settings_.contains("reduce_motion"))
        settings_["reduce_motion"] = "0";
    auto &timeout = settings_["screen_timeout_s"];
    if (!parseScreenTimeout(timeout))
        timeout = std::to_string(DefaultScreenTimeout);
    if (!settings_.contains("show_seconds"))
        settings_["show_seconds"] = "0";
    if ((platform_.capabilities & CapBlePolicy) && platform_.ble_check && platform_.ble_apply) {
        if (settings_["ble_enabled"] != "0")
            settings_["ble_enabled"] = "1";
        const bool enabled = settings_["ble_enabled"] != "0";
        // A radio failure must not prevent autonomous local startup or USB recovery.
        lastBlePolicyError_ = platform_.ble_check(enabled);
        if (lastBlePolicyError_ == Error::ok)
            platform_.ble_apply(enabled);
    }
    lastSyncStorage_ = loadLastSync();
    // A saved instant cannot account for time spent without power. RTC profiles
    // must wait for a valid reading or an explicit time sync.
    if (!platform_.rtc_read) {
        const auto epoch = readText(packages_.root() + "/epoch", 24);
        uint64_t value{};
        const auto end = epoch.data() + epoch.size();
        const auto parsed = std::from_chars(epoch.data(), end, value);
        if (parsed.ec == std::errc{} && parsed.ptr == end && validUtc(value))
            epoch_ = value;
    }
    if (!platform_.rtc_read && epoch_)
        nextEpochSave_ = checkpointDeadline(base_, epoch_);
    if (platform_.mute_apply)
        muteError_ = platform_.mute_apply(
            settings_.contains("audio_muted") && settings_.at("audio_muted") == "1");
    systemTick(platform_.monotonic());
    alarmStorage_ = loadAlarms();
    alarmReadOnly_ = alarmStorage_ != Error::ok;
    if (std::any_of(
            alarms_.begin(), alarms_.end(), [](const auto &a) { return a.day || a.snoozeUtc; }))
        alarmNext_ = 0;
    if (platform_.safe_mode) {
        // Keep the persistent selections intact and avoid even a speculative launcher VM.
        for (auto role : {Role::theme, Role::locale, Role::clock}) {
            error = activateRole(role);
            if (error != Error::ok)
                return error;
        }
        return Error::ok;
    }
    backgroundBegin();
    // Use the launcher's full pass to index factory providers before choosing the
    // initial roles. Configured services still share the first tick's catalog pass.
    if (platform_.read_only_factory && platform_.system_ui && background_ &&
        !autostartConfigured()) {
        prepareLauncher(0);
        // If preloading was incomplete, let the normal first tick retry once.
        if (!packages_.catalogIndexed()) {
            launcherCatalog_ = UINT64_MAX;
            icons_.clear();
        }
    }
    activateRole(Role::theme);
    activateRole(Role::locale);
    if (platform_.power_on && !powerPolicy().watchOnly) {
        // A splash must not mask the absence of a usable clock during initial recovery checks.
        error = activateRole(Role::clock);
        if (error != Error::ok)
            return error;
        Installed boot;
        File file;
        Package package;
        if (packages_.locate("system.boot", boot, file, package) == Error::ok && boot.factory &&
            runtime_.launchValidated(file, package, std::move(boot.manifest), "main",
                platform_.memory, platform_.capabilities) == Error::ok) {
            startupGeneration_ = runtime_.generation();
            return Error::ok;
        }
    }
    return activateRole(Role::clock);
}
uint64_t Core::now() const {
    return epoch_ ? epoch_ + (platform_.monotonic() - base_) / 1000 : 0;
}
Error Core::checkForegroundFrame() {
    std::unique_ptr<FlintRender::Scene> frame(new (std::nothrow) FlintRender::Scene);
    return frame ? runtime_.render(bindings(), *frame) : Error::resource_exhausted;
}
Error Core::recoverRoles() {
    // Detach only the affected entries. Rollback needs no new settings nodes.
    Values previous;
    const auto *profile = power_;
    if (profile->watchOnly)
        previous.insert(settings_.extract("power_profile"));
    for (auto role : {Role::clock, Role::launcher, Role::settings, Role::theme, Role::locale})
        previous.insert(settings_.extract("role" + std::to_string(unsigned(role))));
    PendingWrite write;
    auto result = prepareSettings(write);
    if (result != Error::ok) {
        settings_.merge(previous);
        return result;
    }

    // Use the foreground runtime and the normal role checks, including safe mode.
    // Keep the old providers in memory so a missing package cannot prevent rollback.
    const auto owner = runtime_.consumerGeneration();
    const auto pending = runtime_.pendingChanges_;
    const bool splash = startupGeneration_ && startupGeneration_ == runtime_.generation();
    const auto id = runtime_.manifest().id;
    const auto component = runtime_.component().id;
    auto theme = std::move(theme_);
    auto locale = std::move(locale_);
    if (profile->watchOnly)
        power_ = &PowerProfiles.front();
    for (auto role : {Role::theme, Role::locale, Role::clock}) {
        result = activateRole(role);
        if (result != Error::ok)
            break;
    }
    if (result == Error::ok)
        result = checkForegroundFrame();
    if (result == Error::ok)
        result = write.publish();
    if (result != Error::ok) {
        settings_.merge(previous);
        power_ = profile;
        theme_ = std::move(theme);
        locale_ = std::move(locale);
        bindingsDirty_ = true;
        if (runtime_.consumerGeneration() != owner)
            restoreForeground(id, component, splash);
        else
            runtime_.pendingChanges_ = pending; // Discard speculative locale notifications.
    } else if (profile->watchOnly) {
        systemNext_ = 0;
        closeQuick();
    }
    return result;
}
Error Core::selectForegroundRole(Role role, std::string_view selection) {
    // The caller can differ from the saved role. Keep only its identity and
    // reuse the foreground runtime for both launch and recovery.
    const auto owner = runtime_.consumerGeneration();
    const bool splash = startupGeneration_ && startupGeneration_ == runtime_.generation();
    const auto previous = runtime_.manifest().id;
    const auto component = runtime_.component().id;
    const auto result = activateRole(role, selection);
    if (result == Error::ok || runtime_.consumerGeneration() == owner)
        return result;
    restoreForeground(previous, component, splash);
    return result;
}
void Core::restoreForeground(const std::string &previous, const std::string &component, bool splash) {
    // Release the rejected candidate before checking memory for the previous app.
    runtime_.stop();
    // Relaunching the splash would orphan its generation-bound handoff. Complete
    // it now, but never displace an app that already replaced the splash.
    if (splash) {
        startupGeneration_ = 0;
        startupUntil_ = UINT64_MAX;
    }
    Installed old;
    if (splash || packages_.locate(previous, old) != Error::ok ||
        runtime_.launchInstalled(old, component, platform_.memory, platform_.capabilities,
            launcherStart(old)) != Error::ok)
        activateRole(Role::clock);
    // Failed Companion requests do not normally schedule a repaint.
    events_.post({4, 0, runtime_.generation()});
}
Error Core::activateRole(Role role, std::string_view selection) {
    if ((platform_.safe_mode || powerPolicy().watchOnly) && role != Role::theme &&
        role != Role::locale) {
        if (!selection.empty() || role == Role::launcher)
            return Error::permission_denied;
        if (role == Role::clock)
            return showWatchOnlyClock();
        return launch("system.settings", "main");
    }
    const auto key = "role" + std::to_string(unsigned(role));
    std::string selected(selection);
    if (selected.empty()) {
        auto i = settings_.find(key);
        if (i != settings_.end())
            selected = i->second;
    }
    if (platform_.safe_mode) {
        // Only an explicit factory locale selection may replace a saved role.
        const bool builtin = role == Role::locale &&
            (selected == "system.locale-ru/ru" || selected == "system.locale/en");
        if (!selection.empty() && !builtin)
            return Error::permission_denied;
        if (!builtin)
            selected.clear();
    }
    auto *providerValues = role == Role::theme ? &theme_
        : role == Role::locale                 ? &locale_
                                               : nullptr;
    Error result = Error::source_unavailable;
    std::string triedPath, triedComponent;
    if (selected.empty()) {
        Installed provider;
        File file;
        Package package;
        if (packages_.openKnownFactory({}, role, provider, file, package)) {
            const auto &components = provider.manifest.components;
            const auto &component = *std::find_if(components.begin(), components.end(),
                [&](const auto &item) { return item.role == role; });
            triedPath = std::move(provider.path);
            triedComponent = component.id;
            if (providerValues) {
                Values candidate;
                result = loadValues(package, component, candidate);
                if (result == Error::ok)
                    publishProvider(*providerValues, std::move(candidate));
            } else {
                // The idle preview compiled this exact factory component. Always revalidate
                // the package and create a fresh VM with the foreground host.
                const bool prepared = role == Role::launcher && component.id == "main" &&
                    component.type == Component::app && provider.manifest.id == "system.launcher" &&
                    launcherPreview_ && launcherPreview_->code &&
                    launcherPreview_->target.digest == package.digest();
                const auto position = launcherStart(provider);
                result = runtime_.launchValidated(file, package, std::move(provider.manifest),
                    triedComponent, platform_.memory, platform_.capabilities,
                    prepared ? &launcherPreview_->code : nullptr, position);
            }
            if (result == Error::ok)
                return result;
        }
    }
    for (unsigned pass = selected.empty() ? 1u : 0u; pass < (selection.empty() ? 2u : 1u); ++pass) {
        packages_.visit([&](const Installed &installed) {
            for (const auto &component : installed.manifest.components) {
                const auto full = installed.manifest.id + "/" + component.id;
                const bool choose = pass == 0 ? !selected.empty() && full == selected
                                              : installed.factory && component.role == role;
                if (!choose ||
                    (installed.manifest.id == "system.launcher" &&
                        component.type == Component::widget) ||
                    (platform_.safe_mode && !installed.factory) ||
                    (role == Role::clock &&
                        (component.role != role || component.type != Component::watchface)) ||
                    (installed.path == triedPath && component.id == triedComponent)) {
                    continue;
                }
                Values candidate;
                if (providerValues) {
                    result = loadValues(installed, component, candidate);
                } else {
                    result = runtime_.launchInstalled(installed, component.id, platform_.memory,
                        platform_.capabilities, launcherStart(installed));
                }
                if (result == Error::ok && !providerValues && !selection.empty())
                    result = checkForegroundFrame();
                if (result == Error::ok) {
                    if (!selection.empty()) {
                        const auto previous = settings_;
                        settings_[key] = full;
                        result = persistSettings();
                        if (result != Error::ok) {
                            settings_ = previous;
                            return false;
                        }
                    }
                    if (providerValues)
                        publishProvider(*providerValues, std::move(candidate));
                    return false;
                }
            }
            return true;
        });
        if (result == Error::ok) {
            return result;
        }
    }
    return result;
}

Error Core::launch(std::string_view id, std::string_view component) {
    // Internal presentations require an active factory owner and a matching frame.
    if ((id == "system.launcher" && component != "main") ||
        (id == "system.status" && component == "manual_time"))
        return Error::permission_denied;
    if (platform_.safe_mode || powerPolicy().watchOnly) {
        if (id == "system.clock" && component == "main")
            return showWatchOnlyClock();
        if (id != "system.settings" || component != "main")
            return Error::permission_denied;
    }
    // The factory chooser uses a separate view so Back restores the caller and its scroll
    // position. A hold on a face enters the very same view.
    if (id == "system.watchfaces" && component == "main")
        return openChooser();
    Installed p;
    File file;
    Package package;
    auto error = packages_.locate(id, p, file, package);
    if (error != Error::ok)
        return error;
    if ((platform_.safe_mode || powerPolicy().watchOnly) && !p.factory)
        return Error::permission_denied;
    if (id != "system.calendar" || runtime_.manifest().id != id)
        calendar_ = {};
    const auto position = launcherStart(p);
    auto result = runtime_.launchValidated(file, package, std::move(p.manifest), component,
        platform_.memory, platform_.capabilities, nullptr, position);
    calendarRecords_.reset();
    if (result != Error::ok) {
        lastLogicError_ = result;
        lastDiagnostic_ = runtime_.diagnostic();
        lastLogicPackage_ = id;
        lastLogicComponent_ = component;
        if (runtime_.state() == State::empty) {
            const auto failed = std::string(id) + "/" + std::string(component);
            const auto selected = settings_.find("role1");
            if (!platform_.safe_mode && selected != settings_.end() && selected->second == failed) {
                settings_.erase(selected);
                persistSettings();
            }
            activateRole(Role::clock);
        }
        notice("app_error", std::string(id), "error_" + std::to_string(unsigned(result)));
    }
    if (result == Error::ok) {
        closeQuick();
        if (notice_ && noticeKey_ != "pairing" && !alarmVisible()) {
            presentation_.reset();
            operationUntil_ = UINT64_MAX;
            operationDirty_ = true;
        }
        companion_.valid = false;
        events_.post({3, 0, runtime_.generation()});
    }
    return result;
}
bool Core::canReceiveMetrics(uint64_t providerSession) {
    return authorizeApp("companion.pc.metrics", "cpu,ram", providerSession) == Error::ok;
}
void Core::refreshCompanionDemand() {
    const auto at = platform_.monotonic();
    if (boundProvider_ && (at < boundAt_ || at - boundAt_ >= CompanionTtlMs)) {
        boundProvider_ = boundGeneration_ = 0;
        sampleReceived_ = false;
        companion_.valid = false;
        bindingsDirty_ = true;
        ++demandGeneration_;
        events_.post({2, 0, runtime_.generation()});
    }
    bool declared = false;
    if (runtime_.state() == State::active)
        for (const auto &permission : runtime_.component().permissions)
            declared |=
                permission.permission == "companion.pc.metrics" && permission.scope == "cpu,ram";
    const auto state = !declared ? CompanionDemand::no_consumer
        : canReceiveMetrics()    ? CompanionDemand::active
                                 : CompanionDemand::permission_denied;
    if (demandRuntime_ == runtime_.consumerGeneration() && demandCatalog_ == packages_.revision() &&
        demand_ == state)
        return;
    demandRuntime_ = runtime_.consumerGeneration();
    demandCatalog_ = packages_.revision();
    demand_ = state;
    ++demandGeneration_;
    boundProvider_ = boundGeneration_ = 0;
    sampleReceived_ = false;
    if (companion_.valid) {
        companion_.valid = false;
        bindingsDirty_ = true;
        events_.post({2, 0, runtime_.generation()});
    }
}
uint64_t Core::companionNextWake(const Session &session) {
    refreshCompanionDemand();
    if (!session.id || !session.authenticated || !session.compatible)
        return UINT64_MAX;
    for (const auto &subscriber : companionSubscribers_)
        if (subscriber.session == session.id && subscriber.sentGeneration != demandGeneration_)
            return subscriber.sent && subscriber.sentAt <= UINT64_MAX - 100
                ? subscriber.sentAt + 100
                : platform_.monotonic();
    return UINT64_MAX;
}
bool Core::takeCompanionEvent(const Session &session, Frame &event) {
    refreshCompanionDemand();
    if (!session.id || !session.authenticated || !session.compatible)
        return false;
    for (auto &subscriber : companionSubscribers_) {
        if (subscriber.session != session.id || subscriber.sentGeneration == demandGeneration_)
            continue;
        const auto at = platform_.monotonic();
        if (subscriber.sent && (at < subscriber.sentAt || at - subscriber.sentAt < 100))
            return false;
        Writer payload;
        payload.n(CompanionDemandVersion, 2);
        payload.n(1, 1);
        payload.n(demandGeneration_, 8);
        payload.n(uint8_t(demand_), 1);
        payload.n(runtime_.consumerGeneration(), 8);
        payload.n(CompanionSampleIntervalMs);
        payload.n(CompanionTtlMs);
        event = {Method::companion_state, 0, false, std::move(payload.data)};
        subscriber.sent = true;
        subscriber.sentGeneration = demandGeneration_;
        subscriber.sentAt = at;
        return true;
    }
    return false;
}
Error Core::handleCompanion(Method method, Reader &in, Session &session) {
    if (!(platform_.capabilities & CapCompanionDemand))
        return Error::not_supported;
    if (!session.id)
        return Error::permission_denied;
    const auto version = in.n(2);
    const auto kind = in.n(1);
    if (!in.valid || version != CompanionDemandVersion)
        return Error::invalid_argument;
    auto subscriber = std::find_if(companionSubscribers_.begin(), companionSubscribers_.end(),
        [&](const auto &item) { return item.session == session.id; });
    if (method == Method::companion_subscribe) {
        if (!in.done() || kind > 1)
            return Error::invalid_argument;
        if (!kind) {
            if (subscriber != companionSubscribers_.end())
                *subscriber = {};
            if (boundProvider_ == session.id) {
                boundProvider_ = boundGeneration_ = 0;
                ++demandGeneration_;
                sampleReceived_ = false;
                if (companion_.providerSession == session.id) {
                    companion_.valid = false;
                    bindingsDirty_ = true;
                    events_.post({2, 0, runtime_.generation()});
                }
            }
            return Error::ok;
        }
        if (subscriber == companionSubscribers_.end())
            subscriber = std::find_if(companionSubscribers_.begin(), companionSubscribers_.end(),
                [](const auto &item) { return !item.session; });
        if (subscriber == companionSubscribers_.end())
            return Error::quota_exceeded;
        *subscriber = {session.id, 0, 0, false};
        return Error::ok;
    }
    const auto generation = in.n(8);
    if (!in.valid || kind != 1 || (method == Method::companion_bind && !in.done()))
        return Error::invalid_argument;
    if (subscriber == companionSubscribers_.end())
        return Error::permission_denied;
    if (generation != demandGeneration_)
        return Error::stale_handle;
    if (demand_ != CompanionDemand::active || !canReceiveMetrics(session.id))
        return Error::permission_denied;
    if (boundProvider_ && boundProvider_ != session.id)
        return Error::invalid_state;
    if (method == Method::companion_bind) {
        if (!boundProvider_ || boundGeneration_ != generation)
            boundAt_ = platform_.monotonic();
        boundProvider_ = session.id;
        boundGeneration_ = generation;
        return Error::ok;
    }
    if (boundProvider_ != session.id || boundGeneration_ != generation)
        return Error::invalid_state;
    const auto at = platform_.monotonic();
    if (sampleReceived_ && (at < sampleAt_ || at - sampleAt_ < 1000))
        return Error::quota_exceeded;
    const auto error = receiveMetrics(in, session);
    if (error == Error::ok) {
        sampleReceived_ = true;
        sampleAt_ = at;
    }
    return error;
}
Error Core::receiveMetrics(Reader &in, const Session &session) {
    if (boundProvider_ && boundProvider_ != session.id)
        return Error::invalid_state;
    if (!session.id || !canReceiveMetrics(session.id))
        return Error::permission_denied;
    const auto cpu = in.n(), ram = in.n();
    if (!in.done() || cpu > 10000 || ram > 10000)
        return Error::invalid_argument;
    const auto at = platform_.monotonic();
    if (sampleReceived_ && (at < sampleAt_ || at - sampleAt_ < 1000))
        return Error::quota_exceeded;
    companion_ = {cpu / 100.0, ram / 100.0, at, session.id, runtime_.consumerGeneration(), true};
    boundProvider_ = session.id;
    boundAt_ = at;
    sampleReceived_ = true;
    sampleAt_ = at;
    return Error::ok;
}
Error Core::setUtc(uint64_t epoch, TimeOrigin origin) {
    if (!validUtc(epoch))
        return Error::invalid_argument;
    if (rtcState_ == 1)
        return Error::invalid_state;
    const auto at = platform_.monotonic();
    const auto text = std::to_string(epoch);
    if (!writeAtomic(packages_.root() + "/epoch",
            {reinterpret_cast<const uint8_t *>(text.data()), text.size()})) {
        ++epochWriteErrors_;
        return Error::io_error;
    }
    ++epochWrites_;
    epochFailures_ = 0;
    epoch_ = epoch;
    base_ = lastSave_ = at;
    timeOrigin_ = origin;
    if (origin == TimeOrigin::companion)
        discardManual();
    runtime_.notifyTimeChanged();
    alarmNext_ = 0;
    bindingsDirty_ = true;
    nextEpochSave_ = platform_.rtc_read ? UINT64_MAX : checkpointDeadline(at, epoch);
    if (platform_.rtc_set) {
        rtcError_ = platform_.rtc_set(epoch, rtcToken_);
        rtcState_ = rtcError_ == Error::ok ? 1 : 3;
        rtcDeadline_ = at > UINT64_MAX - 5000 ? UINT64_MAX : at + 5000;
        systemNext_ = 0;
    } else {
        // A boot reading from a read-only RTC does not confirm this write.
        rtcState_ = 0;
        rtcError_ = Error::ok;
        confirmTimeSync();
    }
    return Error::ok;
}
const char *Core::timeSource() const {
    if (timeOrigin_)
        return *timeOrigin_ == TimeOrigin::manual ? "manual" : "companion";
    return rtcBootAccepted_ ? "rtc" : epoch_ ? "checkpoint" : "unset";
}
Error Core::loadLastSync() {
    lastSyncUtc_ = 0;
    const auto path = packages_.root() + "/last-sync.bin";
    struct stat info{};
    if (stat(path.c_str(), &info) != 0)
        return errno == ENOENT ? Error::ok : Error::io_error;
    if (!S_ISREG(info.st_mode) || size_t(info.st_size) != SyncRecordSize)
        return Error::invalid_package;
    const auto record = readText(path, SyncRecordSize);
    if (record.size() != SyncRecordSize)
        return Error::io_error;
    const std::span bytes(reinterpret_cast<const uint8_t *>(record.data()), record.size());
    Reader input{bytes};
    const auto magic = input.n();
    const auto utc = input.n(8);
    if (input.n() != crc32(bytes.first(SyncRecordSize - 4)))
        return Error::integrity_failed;
    if (magic != SyncMagic || !validUtc(utc))
        return Error::invalid_package;
    lastSyncUtc_ = utc;
    return Error::ok;
}
void Core::confirmTimeSync() {
    // While an RTC write is pending, setUtc keeps its origin and requested UTC intact.
    if (timeOrigin_ != TimeOrigin::companion)
        return;
    if (lastSyncUtc_ == epoch_ && lastSyncStorage_ == Error::ok)
        return;
    lastSyncUtc_ = epoch_;
    Writer record;
    record.data.reserve(SyncRecordSize);
    record.n(SyncMagic);
    record.n(lastSyncUtc_, 8);
    record.n(crc32(record.data));
    lastSyncStorage_ =
        writeAtomic(packages_.root() + "/last-sync.bin", record.data) ? Error::ok : Error::io_error;
    bindingsDirty_ = true;
    // Only an asynchronous acknowledgement needs a second redraw.
    if (platform_.rtc_set && runtime_.component().role == Role::settings)
        events_.post({4, 0, runtime_.generation()});
}
std::string Core::lastSyncDate() const {
    int offset{};
    if (!lastSyncUtc_ || utcOffset(offset) != Error::ok)
        return "—";
    const time_t local = int64_t(lastSyncUtc_) + offset * 60;
    struct tm date{};
    return gmtime_r(&local, &date) ? formattedDate(date, settings_) : "—";
}
void Core::checkpointEpoch() {
    const auto at = platform_.monotonic();
    if (!epoch_ || nextEpochSave_ == UINT64_MAX || at < nextEpochSave_)
        return;
    // A late tick can miss the last storable second. Keep the previous checkpoint.
    const auto utc = now();
    if (!validUtc(utc)) {
        nextEpochSave_ = UINT64_MAX;
        return;
    }
    const auto text = std::to_string(utc);
    const auto saved = writeAtomic(
        packages_.root() + "/epoch", {reinterpret_cast<const uint8_t *>(text.data()), text.size()});
    if (saved) {
        ++epochWrites_;
        lastSave_ = at;
        epochFailures_ = 0;
    } else {
        ++epochWriteErrors_;
        ++epochFailures_;
    }
    nextEpochSave_ = checkpointDeadline(at, utc, epochFailures_);
}
bool Core::tick() {
    // Do not stack an unrelated durable checkpoint on an installation I/O step.
    if (!install_)
        checkpointEpoch();
    advanceInstall();
    sensorOwner();
    const bool deferredBrightness = quick_.page == QuickAction::light;
    systemTick(platform_.monotonic());
    if (sensorDiagnostic_.session && platform_.monotonic() >= sensorDiagnostic_.expires)
        stopSensorDiagnostic();
    sensors_.maintain(platform_.monotonic());
    refreshCompanionDemand();
    const auto at = platform_.monotonic();
    bool logicDirty = false;
    if (runtime_.scripted() && notifiedCatalog_ != packages_.revision()) {
        for (const auto &permission : runtime_.component().permissions)
            if (permission.permission == "packages.list") {
                if (runtime_.postInput({InputKind::catalog_changed, 0, runtime_.generation()}) ==
                    Error::ok)
                    notifiedCatalog_ = packages_.revision();
                break;
            }
    }
    if (startupGeneration_) {
        if (runtime_.generation() != startupGeneration_) {
            // An explicit launch/role selection must never be overridden by the splash.
            startupGeneration_ = 0;
            startupUntil_ = UINT64_MAX;
        } else if (at >= startupUntil_) {
            startupGeneration_ = 0;
            startupUntil_ = UINT64_MAX;
            lastLogicError_ = activateRole(Role::clock);
            logicDirty = true;
        }
    }
    if (runtime_.scripted() && runtime_.state() == State::active &&
        (runtime_.nextWake() <= at || sensors_.nextWake(foregroundBinding_.key) <= at ||
            foregroundEventsPending())) {
        // Failure is handled by the same factory recovery path as render errors.
        const auto selected = settings_.find("role1");
        const std::string_view selection =
            selected == settings_.end() ? std::string_view{} : selected->second;
        const auto &id = runtime_.manifest().id;
        const bool selectedActive =
            selection.size() == id.size() + 1 + runtime_.component().id.size() &&
            selection.starts_with(id) && selection[id.size()] == '/' &&
            selection.substr(id.size() + 1) == runtime_.component().id;
        std::array<char, 65> packageId{}, componentId{};
        std::copy(runtime_.manifest().id.begin(), runtime_.manifest().id.end(), packageId.begin());
        std::copy(
            runtime_.component().id.begin(), runtime_.component().id.end(), componentId.begin());
        const auto logicError = [&] {
            TimingScope timing(platform_.microseconds, logicTiming_);
            return runtime_.tick(at);
        }();
        if (logicError != Error::ok) {
            lastLogicError_ = logicError;
            lastDiagnostic_ = runtime_.diagnostic();
            lastLogicPackage_ = packageId.data();
            lastLogicComponent_ = componentId.data();
            runtime_.stop();
            if (!platform_.safe_mode && selectedActive) {
                settings_.erase(selected);
                persistSettings();
            }
            activateRole(Role::clock);
            notice("app_error", packageId.data(), "error_" + std::to_string(unsigned(logicError)));
        } else
            rememberLauncher();
        logicDirty = logicError != Error::ok || runtime_.visualChanged();
    }
    if (!pendingUiAction_.empty()) {
        applyUiAction();
        logicDirty = true;
    }
    backgroundTick(platform_.monotonic());
    const auto time = now() / (clockShowsSeconds() ? 1 : 60);
    if (time != renderedTime_) {
        renderedTime_ = time;
        // The editor has no clock binding. Closing it already requests a fresh frame.
        if (!brightnessEditorVisible() && quick_.page != QuickAction::manual)
            events_.post({1, time, runtime_.generation()});
    }
    if (companion_.valid &&
        (companion_.consumerGeneration != runtime_.consumerGeneration() ||
            !canReceiveMetrics(companion_.providerSession) ||
            platform_.monotonic() - companion_.at >= 10000)) {
        companion_.valid = false;
        events_.post({2, 0, runtime_.generation()});
    }
    alarmTick(platform_.monotonic());
    const bool operationDirty = operationTick(deferredBrightness);
    const bool edgeDirty = edgeTick();
    bool dirty = logicDirty || operationDirty || edgeDirty;
    Event event;
    while (events_.poll(event))
        if (event.generation == runtime_.generation()) {
            dirty = true;
        }
    return dirty;
}
const Values &Core::bindings() {
    const auto epoch = now();
    const auto minute = epoch / 60;
    const bool metrics = companion_.valid &&
        companion_.consumerGeneration == runtime_.consumerGeneration() &&
        platform_.monotonic() - companion_.at < 10000 &&
        canReceiveMetrics(companion_.providerSession);
    if (!bindingsDirty_ && bindingsRuntime_ == runtime_.generation() && bindingsMinute_ == minute &&
        bindingsCatalog_ == packages_.revision() && bindingsMetrics_ == metrics) {
        // Keep all minute-scoped bindings, including the locale, across second ticks.
        if (epoch && clockShowsSeconds()) {
            auto seconds = bindings_.find("clock.seconds");
            if (seconds != bindings_.end() && seconds->second.size() == 8) {
                seconds->second[6] = char('0' + epoch % 60 / 10);
                seconds->second[7] = char('0' + epoch % 10);
            }
        }
        return bindings_;
    }
    if (edge_ && edge_->preview)
        edge_->targetRendered = false;
    bindingsDirty_ = false;
    bindingsRuntime_ = runtime_.generation();
    bindingsMinute_ = minute;
    bindingsCatalog_ = packages_.revision();
    bindingsMetrics_ = metrics;
    bindings_.clear();
    fillBindings(bindings_, runtime_, epoch, metrics);
    return bindings_;
}
void Core::fillBindings(Values &values, const Runtime &source, uint64_t epoch, bool metrics) {
    const auto &permissions = source.component().permissions;
    const auto declares = [&](std::string_view permission) {
        return std::any_of(permissions.begin(), permissions.end(),
            [&](const Declaration &d) { return d.permission == permission; });
    };
    // The isolated Lua update and its declarative clock fields share one sample.
    const auto *snapshot =
        chooser_ && &source == &chooser_->view && source.scripted() ? chooser_.get() : nullptr;
    if (declares("time.read")) {
        struct tm tm{};
        if (epoch) {
            int offset{};
            if (snapshot)
                offset = snapshot->previewOffset.value_or(0);
            else if (utcOffset(offset) != Error::ok)
                offset = 0;
            const time_t local = epoch + offset * 60;
            gmtime_r(&local, &tm);
            char time[32], date[40];
            std::snprintf(time, sizeof(time), "%02d:%02d", tm.tm_hour, tm.tm_min);
            std::snprintf(
                date, sizeof(date), "%02d.%02d.%04d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900);
            values.emplace("time.read", time);
            values.emplace("time.date", date);
        } else {
            const auto localized = locale_.find("sync_time");
            values.emplace("time.read", "--:--");
            values.emplace("time.date",
                localized == locale_.end() ? std::string_view("Sync time in Flare")
                                           : std::string_view(localized->second));
        }
        if (systemClock(source)) {
            const auto hourFormat = settings_.find("hour_format");
            const bool twelve =
                epoch && hourFormat != settings_.end() && hourFormat->second == "12";
            const bool seconds = clockShowsSeconds();
            auto time = values.at("time.read");
            if (twelve) {
                const int hour = (tm.tm_hour + 11) % 12 + 1;
                time[0] = char('0' + hour / 10);
                time[1] = char('0' + hour % 10);
            }
            values.emplace("clock.period", twelve ? (tm.tm_hour < 12 ? "AM" : "PM") : "");
            values.emplace("clock.minutes", seconds ? "" : time);
            char full[9]{};
            if (seconds)
                std::snprintf(full, sizeof(full), "%.5s:%02u", time.c_str(), unsigned(epoch % 60));
            values.emplace("clock.seconds", seconds && !epoch ? "--:--:--" : full);
            const auto language = locale_.find("language_code");
            const bool ru = language != locale_.end() && language->second == "ru";
            if (platform_.safe_mode)
                values.emplace("clock.date", ru ? "Безопасный режим" : "Safe mode");
            else
                values.emplace(
                    "clock.date", epoch ? formattedDate(tm, settings_) : values.at("time.date"));
            const bool approximate = epoch && !timeOrigin_ && !rtcBootAccepted_;
            if (platform_.safe_mode && !epoch)
                values.emplace("clock.warning", ru ? "Сверьте с Flare" : "Sync time in Flare");
            else
                values.emplace("clock.warning",
                    approximate ? (ru ? "Время неточное" : "Time approximate") : "");
        }
    }
    if (declares("system.info"))
        values.emplace("system.info", DeviceProfile);
    if (declares("system.locale.read"))
        for (const auto &[key, value] : locale_)
            values.emplace("locale:" + key, value);
    if (declares("system.settings.read")) {
        if (source.component().role == Role::settings)
            values.emplace("settings:last_sync_date", lastSyncDate());
        if (source.manifest().id == "system.settings" && source.component().id == "main" &&
            source.component().role == Role::settings) {
            const bool ru =
                locale_.contains("language_code") && locale_.at("language_code") == "ru";
            const bool enabled = platform_.system_ui && platform_.brightness_apply;
            values.emplace("settings:brightness_now", enabled ? brightnessNow() + "  →" : "—");
            values.emplace("settings:brightness_hint",
                enabled  ? brightnessHint(ru)
                    : ru ? "Недоступно"
                         : "Unavailable");
        }
        for (const auto &preference : TimePreferences)
            if (!settings_.contains(preference.key))
                values.emplace(
                    "settings:" + std::string(preference.key), preference.choices.front());
        if (!settings_.contains("power_profile"))
            values.emplace("settings:power_profile", powerPolicy().name);
        for (const auto &[key, value] : settings_) {
            if (snapshot && key == "utc_offset") {
                if (snapshot->previewOffset)
                    values.emplace("settings:utc_offset", std::to_string(*snapshot->previewOffset));
            } else
                values.emplace("settings:" + key, value);
        }
    }
    const bool needsPackages = declares("packages.list");
    if (needsPackages && launcherCatalog_ != packages_.revision())
        prepareLauncher(0);
    if (needsPackages)
        values.emplace("packages.list", launcher_);
    if (metrics && declares("companion.pc.metrics")) {
        char b[48];
        snprintf(b, sizeof(b), "CPU %.1f%%  RAM %.1f%%", companion_.cpu, companion_.ram);
        values.emplace("companion.pc.metrics", b);
    }
}
struct IconStyle {
    bool themed, dark;
};
static IconStyle iconStyle(const Values &theme) {
    const auto mode = theme.find("icons"), appearance = theme.find("appearance");
    return {mode != theme.end() && mode->second == "themed",
        appearance != theme.end() && appearance->second == "dark"};
}
bool Core::launcherIdle() const {
    if (platform_.safe_mode || powerPolicy().watchOnly)
        return false;
    // Speculative work must not walk the catalog to fetch the restored page.
    const auto first = uint32_t(launcherPosition_.first);
    if (first < launcherFirst_ || first - launcherFirst_ > launcherRows_.size() - 4 ||
        !platform_.read_only_factory || !platform_.system_ui || !packages_.catalogIndexed() ||
        launcherCatalog_ != packages_.revision() || presentation_ || install_ || edge_ ||
        chooser_ || navigationContact_ || !events_.empty() || !pendingUiAction_.empty() ||
        runtime_.state() != State::active || bindingsRuntime_ != runtime_.generation() ||
        !isSystemClock())
        return false;
    return !platform_.available_memory ||
        platform_.available_memory().internal_bytes >= platform_.memory.internal_bytes;
}
bool Core::prewarmLauncherIcon() {
    const auto index = uint32_t(launcherPosition_.first) + nextLauncherIcon_;
    if (nextLauncherIcon_ >= 2 || index >= launcherCount_ || !launcherIdle())
        return false;
    const auto style = iconStyle(theme_);
    ++nextLauncherIcon_;
    icons_.prewarm(launcherCatalog_, runtime_.resources().decoder(), index, runtime_.generation(),
        style.themed, style.dark);
    return true;
}
bool Core::prewarmLauncherPreview(bool (*inputPending)()) {
    if ((previewAttempt_ == packages_.revision() && !previewRetry_) || bindingsDirty_ ||
        bindingsCatalog_ != packages_.revision())
        return false;
    if (reducedMotion() || !launcherIdle())
        return false;
    const bool firstAttempt = previewAttempt_ != packages_.revision();
    previewAttempt_ = packages_.revision();
    previewRetry_ = false;
    launcherPreview_.reset();
    Installed launcher;
    File file;
    Package package;
    // Never walk the catalog or run a user-selected provider speculatively.
    if (!packages_.openKnownFactory("system.launcher", Role::launcher, launcher, file, package) ||
        std::none_of(launcher.manifest.components.begin(), launcher.manifest.components.end(),
            [](const auto &component) {
                return component.role == Role::launcher && component.id == "main" &&
                    component.type == Component::app;
            }))
        return true;
    if (inputPending && inputPending()) {
        previewRetry_ = firstAttempt; // Bound repeated interruptions to one retry per snapshot.
        return true;
    }
    // Use the same restricted host as the live preview, without publishing a new runtime.
    edge_.reset(new (std::nothrow) EdgeNavigation);
    if (!edge_)
        return true;
    Runtime::LauncherCode code;
    launchPreview(launcher, file, package, &code);
    auto &edge = *edge_;
    if (edge.preview && edge.preview->render(bindings_, edge.target.scene) == Error::ok) {
        // Only self-contained operations can outlive the temporary preview runtime.
        const auto &s = edge.target.scene;
        if (std::none_of(s.ops, s.ops + s.count, [](const auto &op) {
                return op.kind == FlintRender::ResourceImage ||
                    (op.kind == FlintRender::Text && op.font >= 4);
            }))
            launcherPreview_.reset(
                new (std::nothrow) PreparedLauncher{edge.target, std::move(code)});
    }
    edge_.reset();
    return true;
}
Error Core::scene(FlintRender::Scene &scene) {
    TimingScope timing(platform_.microseconds, sceneTiming_);
    checkDetails();
    if (chooser_ && !chooserValid())
        closeChooser();
    if (quick_.owner && !quickValid())
        closeQuick();
    auto error = presentation_ ? operationRender(scene)
        : chooser_             ? chooserRender(scene)
        : edge_                ? edgeRender(scene)
                               : runtime_.render(bindings(), scene);
    if (error != Error::ok && presentation_) {
        closeQuick();
        presentation_.reset();
        operationUntil_ = UINT64_MAX;
        error = runtime_.render(bindings(), scene);
    }
    if (error != Error::ok) {
        const auto failed = runtime_.manifest().id + "/" + runtime_.component().id;
        const auto failure = error;
        runtime_.stop();
        const auto selected = settings_.find("role1");
        if (!platform_.safe_mode && selected != settings_.end() && selected->second == failed) {
            settings_.erase(selected);
            persistSettings();
        }
        if (activateRole(Role::clock) != Error::ok) {
            return error;
        }
        error = runtime_.render(bindings(), scene);
        if (error != Error::ok) {
            return error;
        }
        notice("app_error", failed, "error_" + std::to_string(unsigned(failure)));
        if (presentation_)
            error = operationRender(scene);
    }
    bool iconsPrepared = false;
    for (int i = 0; i < scene.count; ++i) {
        if (scene.ops[i].kind == FlintRender::CatalogIcon) {
            if (!iconsPrepared) {
                const auto style = iconStyle(theme_);
                icons_.synchronize(
                    packages_.revision(), runtime_.generation(), style.themed, style.dark);
                iconsPrepared = true;
            }
            scene.resourceRevision = icons_.generation();
        } else if (!iconsPrepared &&
            (scene.ops[i].kind == FlintRender::ResourceImage ||
                (scene.ops[i].kind == FlintRender::Text && scene.ops[i].font >= 4))) {
            // Temporary previews own a separate generation sequence from the foreground.
            scene.resourceRevision =
                chooser_ ? ~chooser_->view.generation() : runtime_.generation();
        }
        auto &color = scene.ops[i].color;
        const char *key = color == 0xfffd ? "background"
            : color == 0xfffc             ? "text"
            : color == 0xfffe             ? "accent"
            : color == 0xfffb             ? "surface"
            : color == 0xfffa             ? "pressed"
            : color == 0xfff9             ? "muted"
                                          : nullptr;
        if (key) {
            auto it = theme_.find(key);
            if (it != theme_.end())
                color = strtoul(it->second.c_str(), nullptr, 16);
            else
                color = color == 0xfffb ? 0x2105
                    : color == 0xfffa   ? 0x39e9
                    : color == 0xfff9   ? 0xa536
                    : color == 0xfffd   ? 0x1082
                    : color == 0xfffc   ? 0xf7bf
                                        : 0x8f3d;
        }
    }
    if (!presentation_ && startupGeneration_ && runtime_.generation() == startupGeneration_ &&
        startupUntil_ == UINT64_MAX) {
        // Begin the short brand presentation only after its first successful scene.
        const auto at = platform_.monotonic();
        startupUntil_ = at <= UINT64_MAX - 700 ? at + 700 : at;
    }
    return Error::ok;
}
Runtime &Core::drawingRuntime() {
    return chooser_ && chooser_->preview ? chooser_->view : runtime_;
}
void Core::paint(const FlintRender::Scene &scene, FlintRender::Canvas &canvas) {
    TimingScope timing(platform_.microseconds, paintTiming_);
    FlintRender::resourceContext = this;
    FlintRender::resourceMetrics = [](void *context, unsigned font, uint32_t cp) {
        return static_cast<Core *>(context)->drawingRuntime().resources().metrics(font, cp);
    };
    FlintRender::resourceGlyph = [](void *context, unsigned font, uint32_t cp) {
        return static_cast<Core *>(context)->drawingRuntime().resources().glyph(font, cp);
    };
    FlintRender::resourceImage = [](void *context, FlintRender::Canvas &c,
                                     const FlintRender::Op &op) {
        auto &core = *static_cast<Core *>(context);
        if (op.kind == FlintRender::CatalogIcon) {
            const auto style = iconStyle(core.theme_);
            if (core.icons_.draw(core.packages_, core.runtime_.resources().decoder(), c, op,
                    core.runtime_.generation(), style.themed, style.dark))
                core.events_.post({4, 0, core.runtime_.generation()});
        } else
            core.drawingRuntime().resources().image(c, op);
    };
    FlintRender::render(scene, canvas);
    FlintRender::resourceContext = nullptr;
    FlintRender::resourceGlyph = nullptr;
    FlintRender::resourceMetrics = nullptr;
    FlintRender::resourceImage = nullptr;
}
void Core::disconnect(Session &session) {
    if (sensorDiagnostic_.session == session.id)
        stopSensorDiagnostic();
    if (operationOwner_ == session.id && presentation_ && !notice_ &&
        (operationPhase_ == OperationPhase::receiving ||
            operationPhase_ == OperationPhase::verifying) &&
        (!install_ || !install_->publishing())) {
        operationUpdate(
            OperationPhase::interrupted, operationDone_, operationTotal_, Error::cancelled);
        operationOwner_ = 0;
    }
    if (installOwner_ == session.id) {
        // Publication owns durable changes; a lost transport only discards its reply.
        if (!install_ || !install_->publishing())
            install_.reset();
        installReply_.reset();
        installOwner_ = 0;
    }
    for (auto &g : grants_)
        if (g.session == session.id && g.session)
            g.enabled = false;
    session.compatible = false;
    for (auto &subscriber : companionSubscribers_)
        if (subscriber.session == session.id)
            subscriber = {};
    if (boundProvider_ == session.id) {
        boundProvider_ = boundGeneration_ = 0;
        ++demandGeneration_;
        sampleReceived_ = false;
    }
    if (companion_.valid && companion_.providerSession == session.id) {
        companion_.valid = false;
        bindingsDirty_ = true;
        events_.post({4, 0, runtime_.generation()});
    }
}
static Frame errorReply(const Frame &request, Error error) {
    Writer payload;
    payload.n(uint16_t(error), 2);
    return {request.method, request.id, true, std::move(payload.data)};
}
void Core::discardInvalidTransfer(Error error) {
    if (error == Error::integrity_failed || error == Error::invalid_package ||
        error == Error::cancelled) {
        const auto path = packages_.staging();
        if (!recoverTransfer(path))
            return;
        unlink((path + ".meta").c_str());
        unlink(path.c_str());
    }
}
Error Core::beginInstall(const Frame &request, const Session &session) {
    icons_.clear();
    if (transferCancelled_)
        return Error::cancelled;
    if (install_ || installReply_)
        return Error::invalid_state;
    if (!session.id)
        return Error::permission_denied;
    if (!request.payload.empty())
        return Error::invalid_argument;
    const auto path = packages_.staging();
    TransferInfo transfer;
    if (const auto status = readTransfer(path, transfer); status != Error::ok)
        return status;
    // Installation may move incoming.part out of the active pair.
    if (!recoverTransfer(path))
        return Error::io_error;
    const auto total = transfer.size;
    const auto error = packages_.prepareCommit(install_, transfer.digest, total);
    discardInvalidTransfer(error);
    if (error != Error::ok)
        return error;
    installGrantRestoreError_ = Error::ok;
    installOwner_ = session.id;
    installRequest_ = {request.method, request.id, false, {}};
    operationRemoving_ = false;
    operationOwner_ = session.id;
    operationUpdate(OperationPhase::verifying, 0, total);
    return Error::ok;
}
void Core::advanceInstall() {
    if (!install_)
        return;
    TimingScope timing(platform_.microseconds, installTiming_);
    ++installSteps_;
    auto error = install_->ready() ? Error::ok : install_->advance(4096);
    operationUpdate(install_->ready() ? OperationPhase::publishing : OperationPhase::verifying,
        install_->verifiedBytes(), install_->size());
    if (error == Error::ok && !install_->ready())
        return;
    std::string installedId;
    if (error == Error::ok) {
        const auto candidateId = install_->manifest().id;
        // The first publication step checks the proof. Until it succeeds a
        // disconnect can still abandon the install without any grant changes.
        if (install_->publishing() && !installGrantsExcluded_ &&
            std::any_of(grants_.begin(), grants_.end(),
                [&](const auto &grant) { return grant.enabled && grant.package == candidateId; })) {
            error = persistGrants(candidateId);
            if (error == Error::ok) {
                installGrantsExcluded_ = true;
                return;
            }
        }
        if (error == Error::ok) {
            const bool active = runtime_.manifest().id == candidateId;
            const auto component = runtime_.component().id;
            bool completed = false;
            {
                TimingScope publication(platform_.microseconds, installPublishTiming_);
                error = packages_.advanceCommit(*install_, installedId, completed);
            }
            if (error == Error::ok && !completed)
                return;
            if (installGrantsExcluded_) {
                installGrantsExcluded_ = false;
                if (error != Error::ok) {
                    installGrantRestoreError_ = persistGrants();
                    if (installGrantRestoreError_ != Error::ok)
                        error = installGrantRestoreError_;
                }
            }
            if (error == Error::ok) {
                retirePackage(installedId);
                unlink((packages_.staging() + ".meta").c_str());
                refreshProviders(installedId, install_.get());
            }
            if (active && error == Error::ok && !platform_.safe_mode && !powerPolicy().watchOnly) {
                const auto launchError = runtime_.launchPrepared(
                    *install_, component, platform_.memory, platform_.capabilities);
                if (launchError != Error::ok) {
                    lastLogicError_ = launchError;
                    lastDiagnostic_ = runtime_.diagnostic();
                    lastLogicPackage_ = candidateId;
                    lastLogicComponent_ = component;
                    // Temporary heap pressure never invalidates a verified installed object.
                    if (launchError != Error::resource_exhausted) {
                        const auto rollback = packages_.rollback(candidateId);
                        if (rollback == Error::ok)
                            refreshProviders(candidateId);
                        if (rollback != Error::ok || launch(candidateId, component) != Error::ok)
                            activateRole(Role::clock);
                    } else {
                        activateRole(Role::clock, "system.clock/main");
                    }
                    if (error == Error::ok)
                        error = launchError;
                }
            }
        }
    }
    operationUpdate(error == Error::ok ? OperationPhase::complete : OperationPhase::failed,
        install_->size(), install_->size(), error);
    auto reply = errorReply(installRequest_, error);
    if (error == Error::ok) {
        Writer payload;
        payload.raw(reply.payload);
        payload.text(installedId);
        reply.payload = std::move(payload.data);
        bindingsDirty_ = true;
        events_.post({4, 0, runtime_.generation()});
    } else
        ++requestErrors_;
    if (installOwner_)
        installReply_ = std::move(reply);
    const bool verifying = !install_->ready();
    install_.reset();
    if (verifying)
        discardInvalidTransfer(error);
    refreshCompanionDemand();
}
std::optional<Frame> Core::process(const Frame &request, Session &session) {
    if (request.method != Method::install_commit)
        return handle(request, session);
    TimingScope timing(platform_.microseconds, requestTiming_);
    ++requests_;
    Error error = Error::ok;
    if (request.reply || !request.id || !request.payload.empty())
        error = Error::invalid_argument;
    else if (!session.authenticated)
        error = Error::permission_denied;
    else if (!session.compatible)
        error = Error::incompatible_contract;
    else if ((install_ || installReply_) && installOwner_ == session.id &&
        installRequest_.id == request.id) {
        Frame reply;
        return takeReply(session, reply) ? std::optional<Frame>(std::move(reply)) : std::nullopt;
    } else
        error = beginInstall(request, session);
    if (error == Error::ok)
        return std::nullopt;
    ++requestErrors_;
    return errorReply(request, error);
}
bool Core::replyReady(const Session &session) const {
    return installReply_ && session.id && session.authenticated && session.compatible &&
        session.id == installOwner_;
}
bool Core::takeReply(const Session &session, Frame &reply) {
    if (!replyReady(session))
        return false;
    reply = std::move(*installReply_);
    installReply_.reset();
    installOwner_ = 0;
    return true;
}
Frame Core::handle(const Frame &request, Session &session) {
    refreshCompanionDemand();
    TimingScope timing(platform_.microseconds, requestTiming_);
    ++requests_;
    if (request.method == Method::metrics || request.method == Method::companion_sample)
        ++metricRequests_;
    Frame reply{request.method, request.id, true, {}};
    Writer out;
    Reader in{request.payload};
    Error error = Error::ok;
    auto fail = [&](Error e) { error = e; };
    if (request.reply || !request.id)
        fail(Error::invalid_argument);
    else if (request.method == Method::hello) {
        auto protocol = in.n(2), revision = in.n();
        auto build = in.text(96);
        auto required = in.n(8);
        if (!in.done())
            fail(Error::invalid_argument);
        else {
            error = compatible(
                {uint16_t(protocol), uint32_t(revision), build, platform_.capabilities}, required);
            session.compatible = error == Error::ok;
            if (session.compatible) {
                out.n(ProtocolVersion, 2);
                out.n(ContractRevision);
                out.text(platform_.build_id);
                out.text(DeviceProfile);
                out.n(platform_.capabilities, 8);
            }
        }
    } else if (!session.authenticated)
        fail(Error::permission_denied);
    else if (!session.compatible)
        fail(Error::incompatible_contract);
    else if (install_ &&
        (request.method == Method::install_begin || request.method == Method::install_chunk ||
            request.method == Method::install_commit || request.method == Method::remove ||
            request.method == Method::rollback || request.method == Method::recover ||
            (install_->publishing() && request.method == Method::permission_set)))
        fail(Error::invalid_state);
    else
        switch (request.method) {
        case Method::session_close:
            if (!(platform_.capabilities & CapSessionClose))
                error = Error::not_supported;
            else if (!in.done())
                error = Error::invalid_argument;
            else
                disconnect(session);
            break;
        case Method::companion_subscribe:
        case Method::companion_bind:
        case Method::companion_sample:
            error = handleCompanion(request.method, in, session);
            break;
        case Method::services:
        case Method::service_control:
            error = handleBackground(request.method, in, out, session);
            break;
        case Method::sensor_catalog:
        case Method::sensor_diagnostic:
            error = handleSensor(request.method, in, out, session);
            break;
        case Method::diagnostics: {
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            auto values = platform_.diagnostics ? platform_.diagnostics() : Values{};
            values["last_ble_policy_error"] = std::to_string(uint16_t(lastBlePolicyError_));
            values["last_logic_error"] = std::to_string(uint16_t(lastLogicError_));
            values["sensor_broker_bytes"] = std::to_string(sizeof(sensors::Broker));
            values["mute_apply_error"] = std::to_string(uint16_t(muteError_));
            values["brightness_apply_error"] = std::to_string(uint16_t(brightnessError_));
            values["sensor_sources"] = std::to_string(sensors_.catalog().size());
            values["runtime_resident_bytes"] = std::to_string(sizeof(Runtime));
            values["runtime_native_heap_estimate"] = std::to_string(runtime_.nativeHeapEstimate());
            values["runtime_native_peak_estimate"] = std::to_string(runtime_.nativePeakEstimate());
            values["lua_impl_bytes"] = std::to_string(LuaApp::nativeBytes());
            values["lua_used_bytes"] = std::to_string(runtime_.logicUsed());
            values["lua_peak_bytes"] = std::to_string(runtime_.logicPeak());
            values["requests"] = std::to_string(requests_);
            values["request_errors"] = std::to_string(requestErrors_);
            values["metrics_requests"] = std::to_string(metricRequests_);
            values["install_steps"] = std::to_string(installSteps_);
            values["install_active"] = install_ ? "1" : "0";
            values["install_publishing"] = install_ && install_->publishing() ? "1" : "0";
            if (installGrantRestoreError_ != Error::ok)
                values["install_grant_restore_error"] =
                    std::to_string(unsigned(installGrantRestoreError_));
            values["alarm_storage_error"] = std::to_string(unsigned(alarmStorage_));
            values["alarm_audio_error"] = std::to_string(unsigned(alarmAudio_));
            values["epoch_durable_writes"] = std::to_string(epochWrites_);
            values["epoch_write_errors"] = std::to_string(epochWriteErrors_);
            values["time_source"] = timeSource();
            if (lastSyncStorage_ != Error::ok)
                values["last_sync_storage_error"] = std::to_string(unsigned(lastSyncStorage_));
            values["epoch_checkpoint_disabled"] =
                epoch_ && nextEpochSave_ == UINT64_MAX ? "1" : "0";
            values["event_queue_peak"] = std::to_string(events_.peak());
            values["event_queue_overflows"] = std::to_string(events_.overflows());
            const auto addTiming = [&](const char *name, const Timing &sample) {
                values[std::string(name) + "_count"] = std::to_string(sample.count);
                values[std::string(name) + "_total_us"] = std::to_string(sample.totalUs);
                values[std::string(name) + "_max_us"] = std::to_string(sample.maxUs);
            };
            if (platform_.microseconds) {
                addTiming("request", requestTiming_);
                addTiming("install_step", installTiming_);
                addTiming("install_publish", installPublishTiming_);
                addTiming("logic", logicTiming_);
                addTiming("scene", sceneTiming_);
                addTiming("paint", paintTiming_);
                addTiming("resource_read", runtime_.resources().readTiming());
            }
            values["resource_read_bytes"] = std::to_string(runtime_.resources().readBytes());
            values["resource_read_errors"] = std::to_string(runtime_.resources().readErrors());
            const auto &diagnostic =
                lastLogicError_ != Error::ok ? lastDiagnostic_ : runtime_.diagnostic();
            if (diagnostic.error != Error::ok || diagnostic.logCount) {
                values["logic_package"] =
                    lastLogicError_ != Error::ok ? lastLogicPackage_ : runtime_.manifest().id;
                values["logic_component"] =
                    lastLogicError_ != Error::ok ? lastLogicComponent_ : runtime_.component().id;
                values["logic_phase"] = diagnostic.phase.data();
                values["logic_message"] = diagnostic.message.data();
                values["logic_instructions"] = std::to_string(diagnostic.instructions);
                values["logic_fault_peak_bytes"] = std::to_string(diagnostic.peak);
                for (size_t i = 0; sensorDiagnostic_.session == session.id &&
                    platform_.monotonic() < sensorDiagnostic_.expires && i < diagnostic.logCount;
                    ++i)
                    values["logic_log_" + std::to_string(i)] = diagnostic.log[i].data();
            }
            // Fault details must remain readable even with many adapter counters.
            // This map is extensible; report truncation instead of losing the whole reply.
            constexpr std::string_view truncatedKey = "diagnostics_truncated";
            constexpr size_t limit = MaxPayload - 4 - 4 - truncatedKey.size() - 1;
            Writer rows;
            uint16_t count = 0;
            bool truncated = false;
            for (int pass = 0; pass < 2; ++pass)
                for (const auto &[key, value] : values) {
                    const bool fault = key.starts_with("logic_") || key == "last_logic_error" ||
                        key == "install_grant_restore_error" || key == "last_sync_storage_error";
                    if (fault != (pass == 0) || key == truncatedKey)
                        continue;
                    const auto size = key.size() + value.size() + 4;
                    if (count == 127 || key.size() > 80 || value.size() > 192 ||
                        size > limit - rows.data.size()) {
                        truncated = true;
                        continue;
                    }
                    rows.text(key);
                    rows.text(value);
                    ++count;
                }
            out.n(count + 1, 2);
            out.raw(rows.data);
            out.text(truncatedKey);
            out.text(truncated ? "1" : "0");
            break;
        }
        case Method::info: {
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            out.text(DeviceProfile);
            out.text(platform_.build_id);
            out.n(platform_.memory.internal_bytes);
            out.n(platform_.memory.external_bytes);
            out.n(platform_.free_storage ? platform_.free_storage() : 0, 8);
            out.text(runtime_.manifest().id);
            out.text(runtime_.component().id);
            out.n(now(), 8);
            out.n(runtime_.generation(), 8);
            break;
        }
        case Method::packages: {
            const auto page = in.n();
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            Writer rows;
            uint32_t total = 0;
            unsigned count = 0;
            bool full = false;
            packages_.visit([&](const Installed &installed) {
                const auto index = total++;
                if (index < page || full) {
                    return true;
                }
                Writer row;
                row.text(installed.manifest.id);
                row.text(installed.manifest.name);
                row.text(installed.manifest.publisher);
                row.n(installed.manifest.version);
                row.n(installed.factory, 1);
                row.n(installed.manifest.components.size(), 2);
                for (const auto &component : installed.manifest.components) {
                    row.text(component.id);
                    row.n(uint16_t(component.type), 2);
                    row.n(uint8_t(component.role), 1);
                }
                if (rows.data.size() + row.data.size() > MaxPayload - 16) {
                    full = true;
                } else {
                    rows.raw(row.data);
                    ++count;
                }
                return true;
            });
            if (page > total) {
                fail(Error::invalid_argument);
                break;
            }
            out.n(total);
            out.n(count, 2);
            out.raw(rows.data);
            break;
        }
        case Method::install_begin: {
            auto total = in.n();
            auto digest = in.text(64);
            if (!in.done() || total < 64 || total > MaxPackageBytes || !transferDigest(digest)) {
                fail(Error::invalid_argument);
                break;
            }
            auto meta = std::to_string(total) + ":" + digest;
            auto path = packages_.staging();
            if (!recoverTransfer(path)) {
                fail(Error::io_error);
                break;
            }
            struct stat st{};
            const bool hasData = stat(path.c_str(), &st) == 0;
            if (hasData ? !S_ISREG(st.st_mode) : errno != ENOENT) {
                fail(Error::io_error);
                break;
            }
            TransferInfo previous;
            const auto status = hasData ? readTransfer(path, previous, true) : Error::ok;
            if (status != Error::ok && status != Error::invalid_state) {
                fail(status);
                break;
            }
            // A malformed record can be replaced atomically, never resumed.
            const bool paired = status == Error::invalid_state || previous.size != 0;
            const bool resume = status == Error::ok && previous.size == total &&
                previous.digest == digest && st.st_size >= 0 && uint64_t(st.st_size) <= total;
            if (!resume) {
                if (platform_.free_storage && platform_.free_storage() < total + 8192) {
                    fail(Error::quota_exceeded);
                    break;
                }
                if (!replaceTransfer(path, meta, paired)) {
                    fail(Error::io_error);
                    break;
                }
            }
            out.n(resume ? st.st_size : 0);
            transferCancelled_ = false;
            operationRemoving_ = false;
            operationOwner_ = session.id;
            operationUpdate(OperationPhase::receiving, resume ? uint32_t(st.st_size) : 0, total);
            break;
        }
        case Method::install_chunk: {
            if (transferCancelled_) {
                fail(Error::cancelled);
                break;
            }
            auto offset = in.n();
            if (!in.valid || in.pos == in.data.size()) {
                fail(Error::invalid_argument);
                break;
            }
            auto path = packages_.staging();
            TransferInfo transfer;
            if (const auto status = readTransfer(path, transfer); status != Error::ok) {
                fail(status);
                break;
            }
            const auto total = transfer.size;
            auto count = in.data.size() - in.pos;
            FILE *f = fopen(path.c_str(), "r+b");
            if (!f) {
                fail(Error::io_error);
                break;
            }
            fseek(f, 0, SEEK_END);
            auto size = ftell(f);
            if (size < 0 || offset > uint64_t(size) || offset + count > total) {
                fclose(f);
                fail(Error::invalid_argument);
                break;
            }
            if (offset < uint64_t(size)) {
                if (offset + count > uint64_t(size)) {
                    fclose(f);
                    fail(Error::invalid_argument);
                    break;
                }
                Bytes old(count);
                fseek(f, offset, SEEK_SET);
                if (fread(old.data(), 1, count, f) != count ||
                    !std::equal(old.begin(), old.end(), in.data.begin() + in.pos))
                    fail(Error::integrity_failed);
            } else if (fwrite(in.data.data() + in.pos, 1, count, f) != count || fflush(f) ||
                fsync(fileno(f)))
                fail(Error::io_error);
            fclose(f);
            if (error == Error::ok) {
                out.n(std::max<uint64_t>(size, offset + count));
                operationUpdate(
                    OperationPhase::receiving, std::max<uint64_t>(size, offset + count), total);
            } else
                operationUpdate(OperationPhase::failed, 0, total, error);
            break;
        }
        case Method::install_commit: {
            error = beginInstall(request, session);
            if (error == Error::ok) {
                while (install_)
                    advanceInstall();
                Frame result;
                if (takeReply(session, result))
                    return result;
                error = Error::invalid_state;
            }
            break;
        }
        case Method::remove: {
            auto id = in.text(64);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            Installed target;
            error = packages_.locate(id, target);
            if (error != Error::ok || target.factory) {
                if (target.factory)
                    error = Error::permission_denied;
                break;
            }
            operationRemoving_ = true;
            operationOwner_ = session.id;
            operationUpdate(OperationPhase::removing, 0, 0);
            if (platform_.present && presentation_ && !notice_ &&
                operationPhase_ == OperationPhase::removing) {
                FlintRender::Scene status;
                if (scene(status) == Error::ok && !brightnessRestorePending())
                    platform_.present(status);
            }
            error = removePackage(id, false);
            operationRemoving_ = true;
            operationOwner_ = session.id;
            operationUpdate(error == Error::ok ? OperationPhase::complete : OperationPhase::failed,
                0, 0, error);
            break;
        }
        case Method::launch: {
            auto id = in.text(64), component = in.text(64);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            error = launch(id, component);
            break;
        }
        case Method::scene: {
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            FlintRender::Scene scene;
            error = this->scene(scene);
            if (error == Error::ok) {
                std::array<uint8_t, FlintRender::MaxEncoded> bytes{};
                auto size = FlintRender::encode(scene, bytes.data(), bytes.size());
                out.raw(std::span(bytes).first(size));
            }
            break;
        }
        case Method::time_status:
            if (!in.done()) {
                error = Error::invalid_argument;
                break;
            }
            out.n(now(), 8);
            out.n(rtcState_, 1);
            out.n(uint16_t(rtcError_), 2);
            break;
        case Method::time_set: {
            const auto epoch = in.n(8);
            error = in.done() ? setUtc(epoch, TimeOrigin::companion) : Error::invalid_argument;
            break;
        }
        case Method::role_set: {
            auto role = Role(in.n(1));
            auto selection = in.text(130);
            if (!in.done() || role == Role::none || uint8_t(role) > 5) {
                fail(Error::invalid_argument);
                break;
            }
            const bool foreground =
                role == Role::clock || role == Role::launcher || role == Role::settings;
            error = foreground && !selection.empty() ? selectForegroundRole(role, selection)
                                                     : activateRole(role, selection);
            break;
        }
        case Method::settings_get: {
            if (!in.done())
                fail(Error::invalid_argument);
            else {
                Values values;
                for (const auto &entry : settings_) {
                    if (!entry.first.starts_with("bg."))
                        values.insert(values.end(), entry);
                }
                for (const auto &preference : TimePreferences)
                    values.try_emplace(std::string(preference.key), preference.choices.front());
                values["power_profile"] = powerPolicy().name;
                values["safe_mode"] = platform_.safe_mode ? "1" : "0";
                values["last_sync_utc"] = std::to_string(lastSyncUtc_);
                values["time_source"] = timeSource();
                values["brightness_supported"] = platform_.brightness_apply ? "1" : "0";
                values["mute_supported"] = platform_.mute_apply ? "1" : "0";
                if (!values.contains("brightness_mode"))
                    values["brightness_mode"] = "manual";
                if (!values.contains("brightness_manual"))
                    values["brightness_manual"] = "100";
                if (!values.contains("brightness_fallback"))
                    values["brightness_fallback"] = "50";
                if (!values.contains("audio_muted"))
                    values["audio_muted"] = "0";
                out.raw(valuesBytes(values));
            }
            break;
        }
        case Method::settings_set: {
            auto key = in.text(64), value = in.text(192);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            if (key == "power_profile") {
                error = setPowerProfile(value);
                break;
            }
            if (key == "brightness_mode" || key == "brightness_manual" ||
                key == "brightness_fallback" || key == "audio_muted") {
                error = systemSetting(key, value);
                break;
            }
            const auto *preference = timePreference(key);
            if (preference || key == "reduce_motion" || key == "show_seconds" ||
                key == "screen_timeout_s") {
                const bool valid = preference   ? preference->accepts(value)
                    : key == "screen_timeout_s" ? parseScreenTimeout(value) != 0
                                                : value == "0" || value == "1";
                if (!valid) {
                    fail(Error::invalid_argument);
                    break;
                }
                auto [entry, inserted] = settings_.try_emplace(key);
                const bool formatChanged = preference &&
                    (inserted ? value != preference->choices.front() : value != entry->second);
                entry->second.swap(value);
                error = persistSettings();
                if (error != Error::ok) {
                    if (inserted)
                        settings_.erase(entry);
                    else
                        entry->second.swap(value);
                    break;
                }
                if (!formatChanged)
                    break;
                if (key != "week_start")
                    discardManual();
                runtime_.notifyTimeChanged();
                if (session.id && runtime_.manifest().id == "system.calendar") {
                    const auto &page = runtime_.component().id;
                    const bool showsPreference =
                        key == "week_start" ? page == "main" : page == "day" || page == "edit";
                    if (showsPreference && caller(foregroundBinding_).system)
                        runtime_.requestUpdate();
                }
                break;
            }
            if (key == "ble_enabled") {
                if (!(platform_.capabilities & CapBlePolicy) || !platform_.ble_check ||
                    !platform_.ble_apply) {
                    fail(Error::not_supported);
                    break;
                }
                if (value != "0" && value != "1") {
                    fail(Error::invalid_argument);
                    break;
                }
                if (quick_.page == QuickAction::tools)
                    operationDirty_ = true;
                error = lastBlePolicyError_ = platform_.ble_check(value == "1");
                if (error != Error::ok)
                    break;
                const auto old = settings_;
                settings_[key] = value;
                error = persistSettings();
                if (error != Error::ok)
                    settings_ = old;
                else
                    platform_.ble_apply(value == "1");
                break;
            }
            if (key != "utc_offset") {
                fail(Error::invalid_argument);
                break;
            }
            char *tail{};
            auto offset = strtol(value.c_str(), &tail, 10);
            if (value.empty() || !tail || *tail || offset < -720 || offset > 840) {
                fail(Error::invalid_argument);
                break;
            }
            int previousOffset{};
            const bool offsetChanged =
                utcOffset(previousOffset) != Error::ok || previousOffset != offset;
            auto old = settings_;
            settings_[key] = value;
            error = persistSettings();
            if (error != Error::ok)
                settings_ = std::move(old);
            else {
                if (offsetChanged) {
                    discardManual();
                    runtime_.notifyTimeChanged();
                }
                alarmNext_ = 0;
                bindingsDirty_ = true;
            }
            break;
        }
        case Method::permissions_get: {
            auto id = in.text(64);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            Installed p;
            error = packages_.locate(id, p);
            if (error != Error::ok)
                break;
            out.n(p.manifest.permissions.size(), 2);
            auto gen = generation(p);
            for (auto &d : p.manifest.permissions) {
                auto *spec = permission(d.permission);
                out.text(d.permission);
                out.text(d.scope);
                out.n(spec ? uint8_t(spec->access) : 255, 1);
                bool enabled = spec && spec->access == Access::automatic;
                for (auto &g : grants_)
                    if (g.package == id && g.permission == d.permission && g.scope == d.scope &&
                        g.generation == gen && g.enabled &&
                        (!g.session || g.session == session.id) &&
                        (!g.expires || platform_.monotonic() < g.expires))
                        enabled = true;
                out.n(enabled, 1);
            }
            break;
        }
        case Method::permission_set: {
            auto id = in.text(64), name = in.text(80), scope = in.text(192);
            bool enabled = in.n(1);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            auto *spec = permission(name);
            if (!spec || spec->access == Access::restricted || spec->access == Access::automatic) {
                fail(Error::permission_denied);
                break;
            }
            Installed p;
            error = packages_.locate(id, p);
            if (error != Error::ok)
                break;
            bool declared = false;
            for (auto &d : p.manifest.permissions)
                if (d.permission == name && d.scope == scope)
                    declared = true;
            if (!declared) {
                fail(Error::permission_denied);
                break;
            }
            if (spec->access == Access::explicit_action) {
                fail(Error::not_supported);
                break;
            }
            auto old = grants_;
            auto it = std::find_if(grants_.begin(), grants_.end(), [&](auto &g) {
                return g.package == id && g.permission == name && g.scope == scope;
            });
            if (it == grants_.end()) {
                std::erase_if(grants_, [](const auto &g) { return !g.enabled; });
                if (grants_.size() >= 128) {
                    fail(Error::quota_exceeded);
                    break;
                }
                grants_.push_back({});
                it = grants_.end() - 1;
            }
            *it = {id, name, scope, generation(p), 0,
                spec->access == Access::session ? session.id : 0, 0, enabled};
            error = persistGrants();
            if (error != Error::ok && enabled)
                grants_ = std::move(old);
            // Failed durable revocation still blocks access in RAM. It must never look saved.
            sensorOwner();
            sensors_.maintain(platform_.monotonic());
            reconcileServices();
            if (error == Error::ok)
                notice(enabled ? "access_allowed" : "access_revoked", p.manifest.name, name, scope);
            break;
        }
        case Method::metrics:
            error = boundGeneration_ ? Error::invalid_state : receiveMetrics(in, session);
            break;
        case Method::pairing: {
            auto action = in.text(64);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            if (!platform_.pairing) {
                fail(Error::not_supported);
                break;
            }
            out.raw(platform_.pairing(action));
            if (out.data.empty())
                fail(Error::permission_denied);
            else if (action == "open")
                notice("pairing_window", "Bluetooth", "pairing_wait");
            break;
        }
        case Method::rollback: {
            auto id = in.text(64);
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            bool active = runtime_.manifest().id == id;
            auto component = runtime_.component().id;
            // Publish revocation before the old object becomes visible. Keep live grants,
            // foreground and service state intact until the reference rename succeeds.
            bool revoked = false;
            error = packages_.rollback(id, [&] {
                if (std::none_of(grants_.begin(), grants_.end(),
                        [&](const auto &grant) { return grant.package == id; }))
                    return Error::ok;
                const auto result = persistGrants(id);
                revoked = result == Error::ok;
                return result;
            });
            if (error != Error::ok) {
                if (revoked && persistGrants() != Error::ok)
                    error = Error::io_error;
                break;
            }
            retirePackage(id);
            icons_.clear();
            refreshProviders(id);
            if (active) {
                runtime_.stop();
                if (launch(id, component) != Error::ok)
                    error = activateRole(Role::clock);
            }
            break;
        }
        case Method::package_read: {
            auto id = in.text(64);
            auto offset = in.n();
            if (!in.done()) {
                fail(Error::invalid_argument);
                break;
            }
            Installed p;
            File file;
            Package package;
            error = packages_.locate(id, p, file, package);
            if (error != Error::ok)
                break;
            if (offset > file.size) {
                fail(Error::invalid_argument);
                break;
            }
            auto count = std::min<uint32_t>(MaxPayload - 6, file.size - offset);
            Bytes data(count);
            if (!file.source().read(&file, offset, data)) {
                fail(Error::io_error);
                break;
            }
            out.n(file.size);
            out.raw(data);
            break;
        }
        case Method::recover:
            error = in.done() ? recoverRoles() : Error::invalid_argument;
            break;
        default:
            fail(Error::not_supported);
            break;
        }
    // A Companion role change can replace the owner before either scene() or tick().
    if (quick_.page == QuickAction::light && !quickValid())
        closeQuick();
    if (error == Error::ok && request.method != Method::scene && request.method != Method::info &&
        request.method != Method::packages && request.method != Method::package_read &&
        request.method != Method::permissions_get && request.method != Method::settings_get &&
        request.method != Method::diagnostics && request.method != Method::sensor_catalog &&
        request.method != Method::sensor_diagnostic && request.method != Method::services &&
        request.method != Method::service_control && request.method != Method::time_status &&
        request.method != Method::companion_subscribe && request.method != Method::companion_bind &&
        request.method != Method::hello && request.method != Method::install_chunk &&
        request.method != Method::install_begin && request.method != Method::session_close) {
        // Session zero is the factory UI, which schedules its own updates.
        // Coalesce Companion writes without resetting the page or its contact.
        if (request.method == Method::settings_set && session.id &&
            runtime_.manifest().id == "system.settings" &&
            runtime_.component().role == Role::settings)
            runtime_.requestUpdate();
        bindingsDirty_ = true;
        events_.post({4, 0, runtime_.generation()});
    }
    Writer result;
    result.n(uint16_t(error), 2);
    if (error == Error::ok)
        result.raw(out.data);
    if (result.data.size() > MaxPayload) {
        error = Error::quota_exceeded;
        result.data.clear();
        result.n(uint16_t(Error::quota_exceeded), 2);
    }
    reply.payload = std::move(result.data);
    if (error != Error::ok)
        ++requestErrors_;
    refreshCompanionDemand();
    return reply;
}
} // namespace flint
