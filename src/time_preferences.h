#pragma once
#include <algorithm>
#include <span>
#include <string_view>

namespace flint {
struct TimePreference {
    std::string_view key;
    std::span<const std::string_view> choices;

    bool accepts(std::string_view value) const {
        return std::find(choices.begin(), choices.end(), value) != choices.end();
    }
    std::string_view next(std::string_view current) const {
        auto choice = std::find(choices.begin(), choices.end(), current);
        return choice != choices.end() && ++choice != choices.end() ? *choice : choices.front();
    }
};
inline constexpr std::string_view HourFormats[]{"24", "12"};
inline constexpr std::string_view DateFormats[]{"dmy", "mdy", "ymd"};
inline constexpr std::string_view WeekStarts[]{"monday", "sunday"};
inline constexpr TimePreference TimePreferences[]{
    {"hour_format", HourFormats}, {"date_format", DateFormats}, {"week_start", WeekStarts}};
inline const TimePreference *timePreference(std::string_view key) {
    for (const auto &preference : TimePreferences)
        if (key == preference.key)
            return &preference;
    return nullptr;
}
} // namespace flint
