#include <charconv>
#include <cmath>
#include <flint/core.h>

namespace flint {
static unsigned settingNumber(const Values &values, std::string_view key, unsigned fallback) {
    const auto found = values.find(key);
    if (found == values.end())
        return fallback;
    unsigned value{};
    const auto parsed =
        std::from_chars(found->second.data(), found->second.data() + found->second.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == found->second.data() + found->second.size() &&
            value <= 100
        ? value
        : fallback;
}
bool Core::autoBrightnessAvailable() const {
    for (const auto &source : sensors_.catalog())
        if (source.channels & sensors::bit(sensors::Channel::ambient_light))
            return true;
    return false;
}
Error Core::systemSetting(std::string_view key, std::string_view value, bool manual) {
    if (key == "audio_muted") {
        if (!platform_.mute_apply)
            return Error::not_supported;
        if (value != "0" && value != "1")
            return Error::invalid_argument;
    } else {
        if (!platform_.brightness_apply)
            return Error::not_supported;
        if (key == "brightness_mode") {
            if (value != "manual" && value != "automatic")
                return Error::invalid_argument;
            if (value == "automatic" && !autoBrightnessAvailable())
                return Error::not_supported;
        } else if (key == "brightness_manual" || key == "brightness_fallback") {
            unsigned percent{};
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), percent);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                percent < 5 || percent > 100)
                return Error::invalid_argument;
        } else
            return Error::invalid_argument;
    }
    const auto previous = settings_;
    settings_[std::string(key)] = value;
    // A slider release commits mode and level together, including rollback on I/O failure.
    if (manual && key == "brightness_manual")
        settings_["brightness_mode"] = "manual";
    const auto error = persistSettings();
    if (error != Error::ok)
        settings_ = previous;
    else {
        if (key == "audio_muted") {
            quickSettingChanged(QuickAction::sound, QuickAction::none);
            if (ringing_)
                operationDirty_ = true;
            muteError_ = platform_.mute_apply(value == "1");
            const auto old = previous.find(key);
            if (old == previous.end() || old->second != value) {
                // The binding reflects the durable policy even if the adapter failed.
                bindingsDirty_ = true;
                // Successful requests and active overlays already schedule a redraw.
                if (muteError_ != Error::ok && !operationDirty_)
                    events_.post({4, 0, runtime_.generation()});
            }
            return muteError_;
        }
        bindingsDirty_ = true;
        if (key == "brightness_fallback") {
            // Editing the reserve must not reset a live ALS filter or a temporary override.
            if (brightnessAutomatic()) {
                if (brightnessEditorVisible())
                    quickSettingChanged(QuickAction::level, QuickAction::automatic);
                if (!displayOff_ && !luxValid_)
                    systemNext_ = 0;
            }
            return Error::ok;
        }
        brightnessUntil_ = 0;
        luxValid_ = false;
        systemNext_ = 0;
        quickSettingChanged(QuickAction::level, QuickAction::automatic);
    }
    return error;
}
void Core::systemTick(uint64_t at) {
    systemNext_ = UINT64_MAX;
    if (platform_.rtc_read && !rtcBootAccepted_ && !timeOrigin_) {
        uint64_t epoch{};
        if (platform_.rtc_read(epoch) == Error::ok && epoch >= 1700000000 &&
            epoch <= 4102444800ULL) {
            discardManual();
            epoch_ = epoch;
            base_ = at;
            rtcBootAccepted_ = true;
            runtime_.notifyTimeChanged();
            alarmNext_ = 0;
            rtcState_ = 2;
            nextEpochSave_ = UINT64_MAX;
        }
    }
    if (rtcState_ == 1) {
        bool complete = false;
        // The adapter supplies no completion timestamp. Only accept a result
        // observed before the deadline, including when the first tick was late.
        Error result = Error::source_unavailable;
        if (at < rtcDeadline_) {
            result = platform_.rtc_result ? platform_.rtc_result(rtcToken_, complete)
                                          : Error::not_supported;
            if (platform_.monotonic() >= rtcDeadline_)
                result = Error::source_unavailable;
        }
        if (complete || result != Error::ok) {
            rtcError_ = result;
            rtcState_ = rtcError_ == Error::ok ? 2 : 3;
            if (rtcState_ == 2) {
                rtcBootAccepted_ = true;
                nextEpochSave_ = UINT64_MAX;
                confirmTimeSync();
            }
            rtcNext_ = UINT64_MAX;
        } else {
            rtcNext_ = std::min(rtcDeadline_, at > UINT64_MAX - 50 ? UINT64_MAX : at + 50);
            systemNext_ = rtcNext_;
        }
    }
    if (quick_.page != QuickAction::light)
        brightnessTick(at);
}
void Core::brightnessTick(uint64_t at) {
    brightnessNext_ = UINT64_MAX;
    if (!platform_.brightness_apply)
        return;
    const bool automatic = brightnessAutomatic();
    const bool hadLux = luxValid_, wasWaiting = lightGrace_;
    const auto oldError = brightnessError_;
    const auto oldLevel = brightness_;
    const auto mask = sensors::bit(sensors::Channel::ambient_light);
    const auto retryAt = at > UINT64_MAX - 1000 ? UINT64_MAX : at + 1000;
    sensors::SourceId wanted{};
    uint8_t priority = UINT8_MAX;
    if (automatic && !displayOff_)
        for (const auto &source : sensors_.catalog())
            if ((source.channels & mask) &&
                (!wanted || source.priority < priority ||
                    (source.priority == priority && source.id < wanted))) {
                wanted = source.id;
                priority = source.priority;
            }
    if (wanted != lightSource_) {
        if (lightSource_)
            sensors_.systemDemand(lightSource_, mask, 0);
        lightSource_ = wanted;
        luxValid_ = false;
        if (wanted) {
            const auto demand = sensors_.systemDemand(wanted, mask, LightPeriodMs);
            if (demand != Error::ok)
                brightnessError_ = demand;
        }
    }
    if (brightnessUntil_ &&
        (at >= brightnessUntil_ || runtime_.consumerGeneration() != brightnessOwner_ ||
            authorizeApp("ui.brightness") != Error::ok))
        brightnessUntil_ = 0;
    unsigned target = savedBrightness(automatic);
    // Manual mode pauses demand without making the pre-wake sample fresh.
    if (automatic && !displayOff_) {
        const auto reading = sensors_.inspect(lightSource_, mask, false, at);
        const bool fresh = reading.sample.sampleId != lightSample_ ||
            reading.sample.generation != lightGeneration_;
        if (reading.error == Error::ok && (!awaitingLight_ || fresh)) {
            // Update the filter once per sample identity, never on cache reads.
            const auto lux = reading.sample.values[unsigned(sensors::Channel::ambient_light)].x;
            if (lux >= 0 && std::isfinite(lux)) {
                if (!luxValid_)
                    filteredLux_ = lux;
                else if (fresh)
                    filteredLux_ += (lux - filteredLux_) * 0.25;
                lightSample_ = reading.sample.sampleId;
                lightGeneration_ = reading.sample.generation;
                luxValid_ = true;
                awaitingLight_ = false;
                target =
                    unsigned(std::clamp(10.0 + 22.5 * std::log10(1.0 + filteredLux_), 10.0, 100.0));
            }
        } else
            luxValid_ = false;
        brightnessNext_ = std::min(brightnessNext_, retryAt);
    }
    // Keep the pre-wake sample excluded even after the grace period. A sensor
    // may leave a valid but frozen cache behind. Only a new identity ends it.
    lightGrace_ = false;
    if (automatic && awaitingLight_) {
        const auto deadline = lightWakeAt_ > UINT64_MAX - LightPeriodMs
            ? UINT64_MAX
            : lightWakeAt_ + LightPeriodMs;
        lightGrace_ = !displayOff_ && at < deadline;
        if (displayOff_ || lightGrace_) {
            if (policyBrightness_ <= 100)
                target = policyBrightness_;
            if (!displayOff_)
                brightnessNext_ = std::min(brightnessNext_, deadline);
        } else if (lightState_ != LightState::idle && policyBrightness_ <= 100) {
            // A delayed flashlight restore starts from the last ordinary
            // brightness, not the temporary PWM level still in the driver.
            target = unsigned(std::clamp(int(target), int(policyBrightness_) - 5,
                int(policyBrightness_) + 5));
        }
    }
    if (brightnessUntil_) {
        target = brightnessOverride_;
        brightnessNext_ = std::min(brightnessNext_, brightnessUntil_);
    }
    const unsigned cap = powerPolicy().brightnessCap;
    const unsigned light = quick_.lightDrag ? quick_.lightDrag : quick_.lightLevel;
    // Keep app expiry and ALS live beneath the panel. A temporary change and its
    // rollback bypass ALS slew, but never bypass the final profile ceiling.
    const bool firstRestore = lightState_ == LightState::active && !light;
    const bool restoring = lightState_ != LightState::idle && !light;
    if (light)
        target = light;
    target = std::min(target, cap);
    const bool retry = brightnessError_ != Error::ok ||
        lightState_ == LightState::restoring || lightState_ == LightState::waiting;
    // A newly lowered ceiling takes effect on this tick, even within the ALS
    // deadband. Keep the usual retry interval if the adapter rejects the write.
    const bool overCap = brightness_ <= 100 && brightness_ > cap;
    const bool due = firstRestore || (!retry && (light || brightness_ > 100 || overCap)) ||
        at < brightnessAt_ || at - brightnessAt_ >= 1000;
    if (!due && lightState_ != LightState::waiting && (retry || target != brightness_) &&
        brightnessAt_ <= UINT64_MAX - 1000)
        brightnessNext_ = std::min(brightnessNext_, brightnessAt_ + 1000);
    const bool filtered =
        !light && !restoring && automatic && !brightnessUntil_ && brightness_ <= 100 && !overCap;
    const auto delta = std::abs(int(target) - int(brightness_));
    if (due && (retry || delta >= (filtered ? 3 : 1))) {
        const auto value = filtered
            ? unsigned(std::clamp(int(target), int(brightness_) - 5, int(brightness_) + 5))
            : target;
        brightnessError_ = platform_.brightness_apply(value);
        // A release queued before this tick can commit removal in detailsTick(),
        // before the display owner gets a chance to report the failed frame.
        if (brightnessError_ != Error::ok &&
            (showingDetails() || quick_.page == QuickAction::manual))
            notifyFrameFailed();
        // The first ordinary frame may have been suppressed after losing the panel.
        // The editor follows the settings state changes below, including PWM recovery.
        if ((quick_.owner && !brightnessEditorVisible()) ||
            (restoring && brightnessError_ == Error::ok))
            operationDirty_ = true;
        brightnessAt_ = at;
        if (brightnessError_ == Error::ok)
            brightness_ = value;
        else if (!restoring || firstRestore)
            brightnessNext_ = std::min(brightnessNext_, retryAt);
        // After the first retry nextWake() only schedules further retries
        // for an active display. Always recompute the current policy.
        if (restoring)
            lightState_ = brightnessError_ == Error::ok ? LightState::idle
                : firstRestore                          ? LightState::restoring
                                                       : LightState::waiting;
    } else if (firstRestore && !delta && !retry)
        lightState_ = LightState::idle;
    if (light)
        lightState_ = LightState::active;
    if (runtime_.manifest().id == "system.settings" &&
        (hadLux != luxValid_ || wasWaiting != lightGrace_ || oldError != brightnessError_ ||
            oldLevel != brightness_)) {
        bindingsDirty_ = true;
        operationDirty_ = true;
    }
    if (lightState_ == LightState::idle && !brightnessUntil_ && brightnessError_ == Error::ok)
        policyBrightness_ = brightness_;
}
static const char *bleLabel(BleLinkState state, bool ru) {
    switch (state) {
    case BleLinkState::unavailable:
        return ru ? "Недоступен" : "Unavailable";
    case BleLinkState::off:
        return ru ? "Выкл." : "Off";
    case BleLinkState::starting:
        return ru ? "Запуск" : "Starting";
    case BleLinkState::advertising:
        return ru ? "В эфире" : "Advertising";
    case BleLinkState::connected:
        return ru ? "Есть связь" : "Connected";
    case BleLinkState::stopping:
        return ru ? "Остановка" : "Stopping";
    case BleLinkState::error:
        return ru ? "Ошибка" : "Error";
    }
    return ru ? "Недоступен" : "Unavailable";
}

bool Core::brightnessAutomatic() const {
    const auto mode = settings_.find("brightness_mode");
    return mode != settings_.end() && mode->second == "automatic";
}

unsigned Core::savedBrightness(bool automatic) const {
    return automatic ? settingNumber(settings_, "brightness_fallback", 50)
                     : settingNumber(settings_, "brightness_manual", 100);
}

std::string Core::brightnessNow() const {
    return brightnessError_ == Error::ok && brightness_ <= 100 ? std::to_string(brightness_) + "%"
                                                               : "—";
}

std::string Core::brightnessHint(bool ru) const {
    if (brightnessError_ != Error::ok)
        return ru ? "Не удалось применить" : "Apply failed";
    const unsigned cap = powerPolicy().brightnessCap;
    const bool automatic = brightnessAutomatic();
    if (automatic && !luxValid_) {
        std::string hint = lightGrace_ && lightSource_ ? (ru ? "Ждём датчик" : "Waiting")
                                                          : (ru ? "Резерв" : "Fallback");
        if (cap < 100)
            hint += (ru ? " · до " : " · max ") + std::to_string(cap) + "%";
        return hint;
    }
    if (cap < 100)
        return (ru ? "Профиль до " : "Profile max ") + std::to_string(cap) + "%";
    if (automatic)
        return ru ? "Автоматически" : "Automatic";
    return ru ? "Вручную" : "Manual";
}

Error Core::brightnessRender(FlintRender::Scene &scene) {
    const bool ru = locale_.contains("language_code") && locale_.at("language_code") == "ru";
    const bool automatic = brightnessAutomatic();
    const bool available = automatic || quick_.automaticAvailable;
    const auto level = savedBrightness(automatic);
    Values values;
    values["display.now"] = (ru ? "Сейчас " : "Current ") + brightnessNow();
    values["display.hint"] =
        quick_.error != Error::ok ? (ru ? "Ошибка записи" : "Save failed") : brightnessHint(ru);
    values["display.auto"] = ru ? "Автояркость" : "Auto brightness";
    values["display.state"] = !available ? (ru ? "Нет" : "N/A")
        : automatic                      ? (ru ? "Вкл" : "On")
                                         : (ru ? "Выкл" : "Off");
    values["display.manual"] = automatic ? (ru ? "Если нет показаний" : "Without sensor data")
                                         : (ru ? "Ручная яркость" : "Manual brightness");
    values["display.level"] = std::to_string(level) + "%";
    const auto error = presentation_->render(values, scene);
    if (error != Error::ok)
        return error;
    if (scene.count != 13)
        return Error::invalid_package;
    constexpr uint16_t pressed = 0xfffa, muted = 0xfff9;
    if (!available)
        scene.ops[4].color = scene.ops[5].color = muted;
    if (level <= 5)
        scene.ops[10].color = muted;
    if (level >= 100)
        scene.ops[12].color = muted;
    if (quick_.pressed == QuickAction::automatic)
        scene.ops[3].color = pressed;
    if (quick_.pressed == QuickAction::darker)
        scene.ops[9].color = pressed;
    if (quick_.pressed == QuickAction::brighter)
        scene.ops[11].color = pressed;
    return Error::ok;
}

Error Core::quickRender(FlintRender::Scene &scene) {
    if (quick_.page == QuickAction::brightness)
        return brightnessRender(scene);
    const auto local = [&](const char *key, const char *fallback) {
        const auto it = locale_.find(key);
        return it == locale_.end() ? std::string(fallback) : uiText(it->second, 192);
    };
    constexpr uint16_t accent = 0xfffe, background = 0xfffd, pressed = 0xfffa, mutedInk = 0xfff9;
    const bool ru = locale_.contains("language_code") && locale_.at("language_code") == "ru";
    Values values;
    if (quick_.page == QuickAction::light) {
        const unsigned cap = powerPolicy().brightnessCap;
        const unsigned target = std::min<unsigned>(quick_.lightDrag, cap);
        const bool failed = brightnessError_ != Error::ok && (target || quick_.lightLevel);
        if (target) {
            values["light.level"] = std::to_string(target);
            values["light.limit"] =
                (target == brightness_ ? std::string{} : (ru ? "Цель · " : "Target · ")) +
                (ru ? "До " : "Max ") + std::to_string(cap) + "%";
        }
        if (failed)
            values["light.limit"] = ru ? "Ошибка яркости" : "Brightness error";
        const auto result = presentation_->render(values, scene);
        if (result != Error::ok)
            return result;
        if (scene.count != 6)
            return Error::invalid_package;
        if (failed) {
            scene.ops[1] = scene.ops[3];
            scene.count = 2;
        } else if (!target) {
            scene.count = 1;
        } else {
            const auto &digits = scene.ops[1];
            const int width =
                FlintRender::textWidth(digits.font, scene.data + digits.offset, digits.length);
            scene.ops[2].x = digits.x + (digits.w + width) / 2 + 6;
            const auto &track = scene.ops[4];
            auto &thumb = scene.ops[5];
            const int span = track.h - track.w;
            thumb.y = track.y + (track.w - thumb.h) / 2 + span * (cap - target) / (cap - 5);
        }
        return Error::ok;
    }
    if (quick_.page == QuickAction::lock) {
        values["quick.locked"] = ru ? "Касания заблокированы" : "Touch locked";
        values["quick.hint"] = ru ? "Удержите 2 с и отпустите" : "Hold for 2 s and release";
        values["quick.hold"] = quick_.ready         ? (ru ? "Отпустите" : "Release")
            : quick_.pressed == QuickAction::unlock ? (ru ? "Держите…" : "Keep holding…")
                                                    : (ru ? "Разблокировать" : "Unlock");
        const auto result = presentation_->render(values, scene);
        if (result != Error::ok)
            return result;
        if (scene.count != 6)
            return Error::invalid_package;
        if (quick_.ready) {
            scene.ops[4].color = accent;
            scene.ops[5].color = background;
        } else if (quick_.pressed == QuickAction::unlock)
            scene.ops[4].color = pressed;
        return Error::ok;
    }
    if (quick_.page == QuickAction::tools) {
        const bool enabled =
            settings_.contains("ble_enabled") && settings_.at("ble_enabled") == "1";
        if (platform_.ble_link_state) {
            // A failed startup check leaves the adapter off. Keep any live GAP state visible.
            const bool failedStart = quick_.bleState == BleLinkState::off && enabled &&
                lastBlePolicyError_ != Error::ok;
            values["quick.ble"] = bleLabel(failedStart ? BleLinkState::error : quick_.bleState, ru);
        } else {
            const bool available = (platform_.capabilities & CapBlePolicy) && platform_.ble_check &&
                platform_.ble_apply;
            values["quick.ble"] = !available       ? (ru ? "Недоступен" : "Unavailable")
                : lastBlePolicyError_ != Error::ok ? (ru ? "Ошибка" : "Error")
                : enabled                          ? (ru ? "Вкл." : "On")
                                                   : (ru ? "Выкл." : "Off");
        }
        values["quick.light"] = ru ? "Фонарик" : "Flashlight";
        values["quick.lock"] = ru ? "Блокировка" : "Lock";
        values["quick.touch"] = ru ? "касаний" : "touch input";
        const auto result = presentation_->render(values, scene);
        if (result != Error::ok)
            return result;
        if (scene.count != 14)
            return Error::invalid_package;
        if (quick_.pressed == QuickAction::close)
            scene.ops[1].color = pressed;
        if (quick_.pressed == QuickAction::light)
            scene.ops[5].color = pressed;
        if (quick_.pressed == QuickAction::lock)
            scene.ops[6].color = pressed;
        return Error::ok;
    }
    const bool automatic =
        settings_.contains("brightness_mode") && settings_.at("brightness_mode") == "automatic";
    const bool muted = settings_.contains("audio_muted") && settings_.at("audio_muted") == "1";
    const bool dragging = quick_.pressed == QuickAction::level;
    const unsigned level = dragging ? quick_.level : brightness_;
    const unsigned cap = powerPolicy().brightnessCap;
    const bool valid = platform_.brightness_apply && level >= 5 && level <= 100 &&
        (dragging || brightnessError_ == Error::ok);
    const auto &policy = powerPolicy();
    const bool economy = policy.name == "economy";
    static constexpr struct {
        const char *key, *en, *ru;
    } names[] = {{"balanced", "Balanced", "Сбалансированный"},
        {"performance", "Performance", "Производительный"}, {"economy", "Economy", "Экономичный"},
        {"watch_only", "Watch only", "Только часы"}, {"night", "Night", "Ночной"}};
    for (const auto &name : names)
        if (policy.name == name.key)
            values["quick.profile"] = local(name.key, ru ? name.ru : name.en);
    const bool failed = quick_.error != Error::ok || brightnessError_ != Error::ok;
    values["quick.error"] =
        failed ? local("action_error", ru ? "Не удалось" : "Action failed") : "";
    values["quick.action"] = policy.watchOnly ? local("exit", ru ? "Выйти" : "Exit")
        : economy ? local("economy_off", ru ? "Выключить экономию" : "Turn economy off")
                  : local("economy_on", ru ? "Включить экономию" : "Use Economy");
    if (platform_.safe_mode && policy.watchOnly)
        values["quick.action"] = ru ? "Баланс" : "Balance";
    values["quick.economy"] =
        policy.watchOnly ? local("economy_short", ru ? "Экономия" : "Economy") : "";
    values["quick.level"] = valid ? std::to_string(level) + "%" : "—";
    if (cap < 100)
        values["quick.level"] += (ru ? " · до " : " · max ") + std::to_string(cap) + "%";
    values["quick.auto"] = quick_.automaticAvailable ? local("auto", ru ? "Авто" : "Auto") : "";
    values["quick.sound"] = !platform_.mute_apply ? local("no_audio", ru ? "Нет звука" : "No audio")
        : muteError_ != Error::ok                 ? local("quick_error", ru ? "Ошибка" : "Error")
        : muted                                   ? local("silent", ru ? "Без звука" : "Silent")
        : policy.quietApps ? local("alerts_on", ru ? "Сигнал вкл." : "Alerts on")
                           : local("sound_on", ru ? "Со звуком" : "Sound on");
    values["quick.settings"] = local("settings", ru ? "Настройки" : "Settings");
    const auto result = presentation_->render(values, scene);
    if (result != Error::ok)
        return result;
    // Factory system.status/quick uses only theme tokens, bitmaps and the built-in font.
    enum Slot {
        Back = 1,
        Profile = 3,
        ErrorLabel,
        ActionButton,
        Leaf,
        ExitIcon,
        ActionLabel,
        EconomyButton,
        EconomyLabel,
        LevelButton,
        Sun,
        Percent,
        Track,
        Fill,
        Thumb,
        AutoButton,
        AutoCheck,
        AutoLabel,
        SoundButton,
        Bell,
        SoundLabel,
        SettingsButton,
        Gear,
        SettingsLabel,
        PageOne,
        PageTwo,
        Count
    };
    if (scene.count != Count)
        return Error::invalid_package;
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto &op = scene.ops[i];
        if (op.kind != FlintRender::Rect && op.kind != FlintRender::Rounded &&
            op.kind != FlintRender::Bitmap && !(op.kind == FlintRender::Text && op.font == 0))
            return Error::invalid_package;
    }
    auto &ops = scene.ops;
    if (quick_.pressed == QuickAction::close)
        ops[Back].color = pressed;
    constexpr uint16_t text = 0xfffc;
    if (failed)
        ops[Profile].y = 7;
    ops[policy.watchOnly ? Leaf : ExitIcon].x = scene.width;
    if (policy.watchOnly) {
        ops[ActionButton].w = 124;
        ops[ActionLabel].w = 82;
    } else
        ops[EconomyButton].w = 0;
    if (quick_.pressed == QuickAction::balanced ||
        (quick_.pressed == QuickAction::economy && !policy.watchOnly)) {
        ops[ActionButton].color = pressed;
        ops[Leaf].color = ops[ExitIcon].color = ops[ActionLabel].color = text;
    } else if (quick_.pressed == QuickAction::economy) {
        ops[EconomyButton].color = pressed;
        ops[EconomyLabel].color = text;
    }
    const bool checked = quick_.automaticAvailable && automatic && !dragging;
    if (!checked)
        ops[AutoCheck].x = scene.width;
    else
        ops[AutoLabel].y = 133;
    if (!quick_.automaticAvailable) {
        ops[AutoButton].w = 0;
        ops[LevelButton].w = 256;
    } else if (quick_.pressed == QuickAction::automatic) {
        ops[AutoButton].color = pressed;
        ops[AutoCheck].color = text;
    } else if (checked) {
        ops[AutoButton].color = accent;
        ops[AutoLabel].color = background;
    }
    const int span = quickSliderSpan();
    ops[Track].w = int16_t(span + 1);
    if (valid) {
        const int dx = (int(level - 5) * span + 47) / 95;
        ops[Fill].w = int16_t(dx + 1);
        ops[Thumb].x = int16_t(ops[Track].x + dx - ops[Thumb].w / 2);
        if (dragging)
            ops[Thumb].color = accent;
    } else {
        ops[Fill].w = ops[Thumb].w = 0;
        ops[Sun].color = ops[Percent].color = mutedInk;
    }
    if (!platform_.mute_apply)
        ops[Bell].color = ops[SoundLabel].color = mutedInk;
    else if (quick_.pressed == QuickAction::sound)
        ops[SoundButton].color = pressed;
    else if (muted && muteError_ == Error::ok) {
        ops[SoundButton].color = accent;
        ops[Bell].color = ops[SoundLabel].color = background;
    }
    if (!quick_.settingsAvailable)
        ops[Gear].color = ops[SettingsLabel].color = mutedInk;
    else if (quick_.pressed == QuickAction::settings)
        ops[SettingsButton].color = pressed;
    return Error::ok;
}
} // namespace flint
