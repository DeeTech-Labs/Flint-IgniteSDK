#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <flint/core.h>
#include <flint/os.h>
#include <sys/stat.h>

namespace flint {
namespace {
constexpr uint32_t Magic = 0x32414c46; // FLA2
constexpr uint64_t MaxEpoch = 4102444800ULL;
constexpr uint64_t Day = 86400;
constexpr uint32_t MinDay = (1700000000 - 720 * 60) / Day;
constexpr uint32_t MaxDay = (MaxEpoch + 840 * 60) / Day;
static_assert(MaxDay + 8 < UINT16_MAX);
constexpr uint64_t Snooze = 300;
constexpr uint64_t RingMs = 30000;
constexpr unsigned SlotBits = 20;

uint64_t after(uint64_t at, uint64_t ms) {
    return at > UINT64_MAX - ms ? UINT64_MAX : at + ms;
}

bool matches(uint32_t day, uint8_t mask) {
    return !mask || (mask & (1u << ((day + 3) % 7))); // 1970-01-01 was Thursday.
}

uint32_t nextDay(uint32_t first, uint8_t mask) {
    for (unsigned d = 0; d < 7; ++d)
        if (matches(first + d, mask))
            return first + d;
    return 0;
}
} // namespace

uint32_t Core::Alarm::nextPending(uint32_t first) const {
    auto candidate = nextDay(first, days);
    // Each pass jumps beyond a whole processed range, regardless of its duration.
    for (size_t i = 0; i < processed.size(); ++i) {
        const auto range = std::find_if(processed.begin(), processed.end(),
            [&](const auto &r) { return r.first <= candidate && candidate <= r.last; });
        if (range == processed.end())
            break;
        candidate = nextDay(range->last + 1, days);
    }
    return candidate;
}

void Core::Alarm::remember(uint32_t date) {
    const auto previous = processed;
    processed = {};
    auto &current = processed.front();
    current.first = current.last = uint16_t(date);
    size_t count = 1;
    for (const auto &range : previous) {
        if (!range.first)
            break;
        if (nextDay(range.last + 1, days) == date)
            current.first = range.first;
        else if (nextDay(date + 1, days) == range.first)
            current.last = range.last;
        else if (count < processed.size())
            processed[count++] = range;
    }
}

Error Core::loadAlarms() {
    const auto path = packages_.root() + "/alarms.bin";
    struct stat info{};
    if (stat(path.c_str(), &info) != 0)
        return errno == ENOENT ? Error::ok : Error::io_error;
    const size_t length = 8 + Alarm::RecordBytes * alarms_.size();
    if (!S_ISREG(info.st_mode) || size_t(info.st_size) != length)
        return Error::invalid_package;
    const auto data = readText(path, length);
    if (data.size() != length)
        return Error::io_error;
    const std::span bytes(reinterpret_cast<const uint8_t *>(data.data()), length);
    const auto body = bytes.first(length - 4);
    if (crc32(body) != u32(bytes.data() + body.size()))
        return Error::integrity_failed;
    Reader input{body};
    if (input.n() != Magic)
        return Error::invalid_package;
    Alarms loaded{};
    for (auto &alarm : loaded) {
        alarm.minute = input.n(2);
        alarm.days = input.n(1);
        const auto present = input.n(1);
        alarm.present = present == 1;
        alarm.day = input.n();
        alarm.snoozeUtc = input.n(8);
        for (auto &range : alarm.processed) {
            range.first = input.n(2);
            range.last = input.n(2);
            if (!range.first && !range.last)
                continue;
            if (!alarm.day || range.first < MinDay || range.last > MaxDay ||
                range.first > range.last || !matches(range.first, alarm.days) ||
                !matches(range.last, alarm.days) ||
                (range.first <= alarm.day && alarm.day <= range.last))
                return Error::invalid_package;
            for (const auto &other : alarm.processed) {
                if (&other == &range)
                    break;
                if (!other.first || (other.first <= range.last && range.first <= other.last))
                    return Error::invalid_package;
            }
        }
        if (present > 1 || (!present && alarm != Alarm{}) || alarm.minute >= 1440 ||
            alarm.days > 127 ||
            (alarm.day &&
                (alarm.day < MinDay || alarm.day > MaxDay + 8 ||
                    !matches(alarm.day, alarm.days))) ||
            (alarm.snoozeUtc &&
                (alarm.snoozeUtc < 1700000000 || alarm.snoozeUtc > MaxEpoch + Snooze ||
                    (alarm.days != 0) != (alarm.day != 0))))
            return Error::invalid_package;
    }
    if (!input.done())
        return Error::invalid_package;
    alarms_ = loaded;
    return Error::ok;
}

Error Core::commitAlarms(const Alarms &next) {
    if (alarmReadOnly_)
        return alarmStorage_;
    Writer data;
    data.data.reserve(8 + Alarm::RecordBytes * next.size());
    data.n(Magic);
    for (const auto &alarm : next) {
        data.n(alarm.minute, 2);
        data.n(alarm.days, 1);
        data.n(alarm.present, 1);
        data.n(alarm.day);
        data.n(alarm.snoozeUtc, 8);
        for (const auto &range : alarm.processed) {
            data.n(range.first, 2);
            data.n(range.last, 2);
        }
    }
    data.n(crc32(data.data));
    if (!writeAtomic(packages_.root() + "/alarms.bin", data.data))
        return alarmStorage_ = Error::io_error;
    alarms_ = next;
    alarmNext_ = 0;
    return alarmStorage_ = Error::ok;
}

bool Core::alarmClock(uint64_t at, uint64_t &utc, int &offset) const {
    // A checkpoint cannot measure the interval without power.
    if ((!trustedTimeSet_ && !rtcBootAccepted_) || at < base_ || !epoch_)
        return false;
    utc = epoch_ + (at - base_) / 1000;
    const auto item = settings_.find("utc_offset");
    if (utc > MaxEpoch || item == settings_.end() || item->second.empty())
        return false;
    char *end = nullptr;
    const auto minutes = strtol(item->second.c_str(), &end, 10);
    if (end != item->second.c_str() + item->second.size() || minutes < -720 || minutes > 840)
        return false;
    offset = int(minutes * 60);
    return true;
}

Error Core::alarmRead(std::string_view key, AppReply &reply) {
    if (alarmReadOnly_)
        return alarmStorage_;
    reply.numeric = true;
    if (key == "alarm.ready") {
        uint64_t utc{};
        int offset{};
        reply.number = alarmClock(platform_.monotonic(), utc, offset);
        return Error::ok;
    }
    if (key.size() != 7 || key[6] < '0' || size_t(key[6] - '0') >= alarms_.size())
        return Error::invalid_argument;
    const auto &alarm = alarms_[key[6] - '0'];
    // Private editor fields: minute+1 in bits 0..10, weekdays 11..17, armed 18, snoozed 19.
    reply.number = alarm.present ? (alarm.minute + 1) | (alarm.days << 11) |
            ((alarm.day || alarm.snoozeUtc) << 18) | (bool(alarm.snoozeUtc) << 19)
                                 : 0;
    return Error::ok;
}

Error Core::alarmEdit(std::string_view value) {
    uint32_t bits{};
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data() + 6, end, bits);
    const auto slot = bits >> SlotBits;
    if (parsed.ec != std::errc{} || parsed.ptr != end || slot >= alarms_.size())
        return Error::invalid_argument;
    bits &= (1u << SlotBits) - 1;
    auto next = alarms_;
    auto &alarm = next[slot];
    alarm = {};
    if (bits) {
        const unsigned minute = bits & 2047;
        if (!minute || minute > 1440 || bits & (1u << 19))
            return Error::invalid_argument;
        alarm.present = true;
        alarm.minute = minute - 1;
        alarm.days = (bits >> 11) & 127;
        if (bits & (1u << 18)) {
            uint64_t utc{};
            int offset{};
            if (!alarmClock(platform_.monotonic(), utc, offset))
                return Error::source_unavailable;
            const auto local = uint64_t(int64_t(utc) + offset);
            const auto today = uint32_t(local / Day);
            const auto second = alarm.minute * 60u;
            // Saving in the target minute must not cause an immediate alert.
            if (local % Day / 60 == alarm.minute && matches(today, alarm.days))
                alarm.remember(today);
            alarm.day = nextDay(today + (local % Day >= second), alarm.days);
        }
    }
    return commitAlarms(next);
}

bool Core::alarmVisible() const {
    return presentation_ && presentation_->manifest().id == "system.status" &&
        presentation_->component().id == "alarm";
}

Error Core::dismissAlarm(bool snooze) {
    if (ringing_ == TimerRing) {
        if (snooze) {
            const auto result = timer_.run(platform_.monotonic(), timer_.duration);
            if (result != Error::ok) {
                snoozeFailed_ = operationDirty_ = true;
                return result;
            }
        } else {
            timer_.state = Countdown::State::ready;
            timer_.remaining = timer_.duration;
        }
        if (runtime_.manifest().id == "system.timer")
            runtime_.postInput({InputKind::touch_cancel, 0, runtime_.generation()});
    } else if (snooze) {
        auto next = alarms_;
        uint64_t utc{};
        int offset{};
        Error error = Error::source_unavailable;
        if (alarmClock(platform_.monotonic(), utc, offset)) {
            for (size_t i = 0; i < next.size(); ++i)
                if (ringing_ & (1u << i))
                    next[i].snoozeUtc = utc + Snooze;
            error = commitAlarms(next);
        }
        if (error != Error::ok) {
            snoozeFailed_ = operationDirty_ = true;
            return error;
        }
    }
    ringing_ = 0;
    if (alarmVisible()) {
        presentation_.reset();
        presentationPointer_ = -1;
        operationUntil_ = UINT64_MAX;
        operationDirty_ = true;
    }
    alarmNext_ = 0;
    return Error::ok;
}

void Core::alarmTick(uint64_t at) {
    if (at < alarmNext_ && at < timer_.deadline)
        return;
    if (timer_.state == Countdown::State::running && at >= timer_.deadline) {
        timer_.state = Countdown::State::elapsed;
        timer_.remaining = 0;
        timer_.deadline = UINT64_MAX;
        timer_.alertBudget = RingMs;
    }
    if (ringing_ && at >= ringUntil_)
        dismissAlarm(false);
    alarmNext_ = UINT64_MAX;
    uint64_t utc{};
    int offset{};
    const bool trusted = alarmClock(at, utc, offset);
    auto next = alarms_;
    uint8_t due = 0;
    uint64_t wake = UINT64_MAX;
    if (trusted) {
        const auto local = uint64_t(int64_t(utc) + offset);
        const auto today = uint32_t(local / Day);
        for (size_t i = 0; i < next.size(); ++i) {
            auto &alarm = next[i];
            if (alarm.snoozeUtc && alarm.snoozeUtc <= utc) {
                if (utc - alarm.snoozeUtc < 60)
                    due |= 1u << i;
                alarm.snoozeUtc = 0;
            }
            if (alarm.snoozeUtc)
                wake = std::min(wake, alarm.snoozeUtc);
            if (!alarm.day)
                continue;
            const auto second = alarm.minute * 60u;
            const bool past = local % Day >= second + 60;
            // A forward jump can expire a one-shot. A pending future date is never
            // evidence that an earlier local occurrence was already processed.
            if (!alarm.days && (alarm.day < today || (alarm.day == today && past))) {
                alarm.day = 0;
                alarm.processed = {};
                continue;
            }
            if (past && alarm.day <= today && alarm.nextPending(today) == today)
                alarm.remember(today);
            alarm.day = alarm.nextPending(today + past);
            if (alarm.day == today && local % Day >= second) {
                due |= 1u << i;
                if (alarm.days) {
                    alarm.remember(today);
                    alarm.day = alarm.nextPending(today + 1);
                } else {
                    alarm.day = 0;
                    alarm.processed = {};
                }
            }
            if (alarm.day)
                wake = std::min(wake, uint64_t(int64_t(alarm.day * Day + second) - offset));
        }
    } else if (platform_.rtc_read && !rtcBootAccepted_ && !trustedTimeSet_ &&
        std::any_of(
            alarms_.begin(), alarms_.end(), [](const auto &a) { return a.day || a.snoozeUtc; })) {
        alarmNext_ = after(at, 1000);
    }
    if (next != alarms_ && (install_ || commitAlarms(next) != Error::ok)) {
        // A restart must see the consumed occurrence before any tone is emitted.
        alarmNext_ = after(at, install_ ? 100 : 5000);
    } else {
        if (trusted)
            alarmNext_ = wake == UINT64_MAX ? UINT64_MAX
                                            : after(at, (wake - utc) * 1000 - (at - base_) % 1000);
        if (due) {
            if (ringing_ == TimerRing) {
                // Give the alarm priority. Preserve the unspent countdown alert budget
                // and cancel the contact so Repeat cannot turn into Snooze on release.
                timer_.alertBudget = uint32_t(ringUntil_ - at);
                presentationPointer_ = -1;
                ringing_ = 0;
            }
            ringing_ |= due;
            ringMinute_ = uint16_t((int64_t(utc) + offset) % Day / 60);
            ringUntil_ = after(at, RingMs);
            beepAt_ = at;
            snoozeFailed_ = false;
            alarmAudio_ = Error::ok;
            operationDirty_ = true;
        }
    }
    if (!ringing_ && timer_.state == Countdown::State::elapsed) {
        ringing_ = TimerRing;
        ringUntil_ = after(at, timer_.alertBudget);
        beepAt_ = at;
        snoozeFailed_ = false;
        alarmAudio_ = Error::ok;
        operationDirty_ = true;
    }
    if (!ringing_)
        return;
    // Pairing and install prompts retain input ownership. Resume the alarm only while live.
    if (!presentation_ && presentation("system.status", "alarm")) {
        notice_ = true;
        noticeKey_ = "alarm";
        operationUntil_ = UINT64_MAX;
        operationDirty_ = true;
    }
    if (at >= beepAt_ && at < ringUntil_) {
        const auto muted = settings_.find("audio_muted");
        if (muted == settings_.end() || muted->second != "1") {
            const auto previous = alarmAudio_;
            alarmAudio_ = platform_.beep
                ? platform_.beep(1760, unsigned(std::min<uint64_t>(180, ringUntil_ - at)))
                : Error::not_supported;
            if (alarmAudio_ != previous)
                operationDirty_ = true;
        }
        beepAt_ = after(at, 1500);
    }
    alarmNext_ = std::min({alarmNext_, ringUntil_, beepAt_});
}

void Core::alarmBindings(Values &values) const {
    const auto language = locale_.find("language_code");
    const bool ru = language != locale_.end() && language->second == "ru";
    char clock[8];
    std::snprintf(
        clock, sizeof(clock), "%02u:%02u", unsigned(ringMinute_ / 60), unsigned(ringMinute_ % 60));
    const bool timer = ringing_ == TimerRing;
    values["alarm.time"] = timer ? "00:00" : clock;
    values["alarm.title"] = timer ? (ru ? "Таймер" : "Timer") : (ru ? "Будильник" : "Alarm");
    values["alarm.snooze"] = timer ? (ru ? "Повтор" : "Repeat") : (ru ? "Ещё 5 мин" : "Snooze 5m");
    values["alarm.stop"] = ru ? "Стоп" : "Stop";
    const auto muted = settings_.find("audio_muted");
    values["alarm.note"] = snoozeFailed_ && timer ? (ru ? "Повтор недоступен" : "Repeat failed")
        : snoozeFailed_                           ? (ru ? "Не удалось отложить" : "Snooze failed")
        : (muted != settings_.end() && muted->second == "1") || alarmAudio_ != Error::ok
        ? (ru ? "Без звука" : "Silent")
        : "";
}
} // namespace flint
