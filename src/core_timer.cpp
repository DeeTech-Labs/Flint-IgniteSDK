#include <algorithm>
#include <charconv>
#include <flint/core.h>

namespace flint {
// The foreground VM is replaceable. Only Core owns the monotonic deadline.
uint32_t Core::Countdown::left(uint64_t at) const {
    if (state != State::running)
        return remaining;
    return at < deadline ? uint32_t(std::min<uint64_t>(remaining, deadline - at)) : 0;
}

Error Core::Countdown::run(uint64_t at, uint32_t ms) {
    if (!ms || at >= UINT64_MAX - ms) // UINT64_MAX is the idle wake sentinel.
        return Error::invalid_state;
    state = State::running;
    remaining = ms;
    deadline = at + ms;
    return Error::ok;
}

Error Core::timerRead(std::string_view key, AppReply &reply) {
    reply.numeric = true;
    if (key == "timer.state")
        reply.number = unsigned(timer_.state);
    else if (key == "timer.duration")
        reply.number = timer_.duration / 1000;
    else if (key == "timer.left")
        reply.number = timer_.left(platform_.monotonic());
    else
        return Error::invalid_argument;
    return Error::ok;
}

Error Core::timerEdit(std::string_view value) {
    using State = Countdown::State;
    const auto at = platform_.monotonic();
    // A release at or after expiry must not swallow the pending system alert.
    if (timer_.state == State::elapsed || (timer_.state == State::running && at >= timer_.deadline))
        return Error::invalid_state;
    if (value == "timer.pause") {
        if (timer_.state != State::running)
            return Error::invalid_state;
        timer_.remaining = timer_.left(at);
        timer_.state = State::paused;
        timer_.deadline = UINT64_MAX;
        return Error::ok;
    }
    if (value == "timer.resume")
        return timer_.state == State::paused ? timer_.run(at, timer_.remaining)
                                             : Error::invalid_state;
    if (value == "timer.reset") {
        timer_.state = State::ready;
        timer_.remaining = timer_.duration;
        timer_.deadline = UINT64_MAX;
        return Error::ok;
    }
    if (timer_.state != State::ready)
        return Error::invalid_state;
    constexpr std::string_view Start = "timer.start.", Set = "timer.set.";
    const bool start = value.starts_with(Start);
    if (!start && !value.starts_with(Set))
        return Error::invalid_argument;
    value.remove_prefix(start ? Start.size() : Set.size());
    uint32_t seconds{};
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, seconds);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !seconds || seconds >= 86400)
        return Error::invalid_argument;
    const auto ms = seconds * 1000;
    if (start) {
        const auto error = timer_.run(at, ms);
        if (error != Error::ok)
            return error;
    }
    timer_.duration = timer_.remaining = ms;
    return Error::ok;
}
} // namespace flint
