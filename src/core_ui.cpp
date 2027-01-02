#include "time_preferences.h"
#include <cstdlib>
#include <flint/core.h>
#include <new>
namespace flint {
namespace {
constexpr uint64_t QuickHoldMs = 2000;
bool presentationButton(int x, int y) {
    return x >= 16 && x < 264 && y >= 180 && y < 234;
}
// Share key construction across the card, confirmation and result text bindings.
void setPanelText(Values &fields, const char *key, const char *value) {
    fields[key] = value;
}
int bodyWidth(std::string_view text) {
    return FlintRender::textWidth(
        FlintRender::Body, reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

// The confirmation replaces the name only when the full ID needs more room.
// At most 64 ASCII glyphs of 16 px fit in four lines, with 4 px for ink overhang.
unsigned confirmationId(std::string_view id, std::string &label) {
    const int width = bodyWidth(id);
    label = id;
    if (width <= 240)
        return 0;
    if (width <= 256)
        return 1;
    for (unsigned lines = 2; lines <= 4; ++lines) {
        size_t start = 0;
        for (unsigned i = 1; i <= lines; ++i) {
            const auto end = i * id.size() / lines;
            if (bodyWidth(id.substr(start, end - start)) > 256)
                break;
            start = end;
        }
        if (start != id.size())
            continue;
        if (lines == 2) {
            // Prefer a nearby segment boundary without creating a very short line.
            auto split = id.size() / 2;
            int best = std::abs(2 * bodyWidth(id.substr(0, split)) - width) + 96;
            int left = 0;
            for (size_t i = 0; i < id.size(); ++i) {
                const char c = id[i];
                left += FlintRender::metrics(FlintRender::Body, c).advance;
                const int difference = std::abs(2 * left - width);
                if ((c == '.' || c == '-' || c == '_') && left <= 256 && width - left <= 256 &&
                    difference < best) {
                    split = i + 1;
                    best = difference;
                }
            }
            label.insert(split, 1, '\n');
        } else
            for (unsigned i = lines - 1; i; --i)
                label.insert(i * id.size() / lines, 1, '\n');
        return lines;
    }
    return 5; // Fail closed if the font or identifier limits ever change.
}

// Package IDs are validated ASCII. Keep the immutable target intact and only
// abbreviate the displayed copy, reserving at least half the space for the suffix.
std::string packageLabel(std::string_view id, int width) {
    using namespace FlintRender;
    if (bodyWidth(id) <= width)
        return std::string(id);

    const int available = width - metrics(Body, U'…').advance;
    int remaining = available;
    size_t first = 0, last = id.size();
    while (first < last) {
        const int advance = metrics(Body, id[first]).advance;
        if (remaining - advance < available / 2)
            break;
        remaining -= advance;
        ++first;
    }
    while (last > first) {
        const int advance = metrics(Body, id[last - 1]).advance;
        if (advance > remaining)
            break;
        remaining -= advance;
        --last;
    }
    return std::string(id.substr(0, first)).append("…").append(id.substr(last));
}
} // namespace
Error Core::postInput(InputEvent event) {
    // A launch can precede input without an intervening tick or frame. Retire the old
    // chooser here, outside activateRole(), which the chooser itself calls on Apply.
    if (chooser_ && chooser_->owner != runtime_.consumerGeneration())
        closeChooser();
    // A raw release can arrive before the next tick refreshes a pairing code.
    // Only synchronous modal actions need this check. Quick actions already wait for tick().
    if (event.kind == InputKind::touch_up && event.generation == runtime_.generation() &&
        platform_.system_ui && platform_.pairing_prompt &&
        (((chooser_ || showingDetails()) && navigationContact_ &&
             navigationContact_->pointer == event.pointer) ||
            (presentation_ && notice_ && presentationPointer_ == event.pointer))) {
        const auto code = platform_.pairing_prompt().code;
        const bool pairing = presentation_ && notice_ && noticeKey_ == "pairing";
        if (pairing ? code != pairingShown_ : code >= 0 && code <= 999999) {
            navigationContact_.reset();
            presentationPointer_ = -1;
            operationDirty_ = true;
            return Error::ok;
        }
    }
    if (!presentation_) {
        const bool clock = runtime_.component().role == Role::clock ||
            runtime_.component().type == Component::watchface;
        const bool touch =
            event.kind >= InputKind::touch_down && event.kind <= InputKind::touch_cancel;
        if (edge_ || chooser_)
            return edgeInput(event);
        if (clock && (touch || event.kind == InputKind::focus_lost))
            return platform_.system_ui ? clockInput(event) : edgeInput(event);
        if (!clock && runtime_.component().type == Component::app &&
            (touch || event.kind == InputKind::focus_lost))
            return homeInput(event);
        return runtime_.postInput(event);
    }
    if (event.generation != runtime_.generation())
        return Error::stale_handle;
    if (inputName(event.kind).empty() || event.pointer > 15 || event.x < -320 || event.x > 640 ||
        event.y < -320 || event.y > 640)
        return Error::invalid_argument;
    if (showingDetails())
        return detailsInput(event);
    if (quick_.owner)
        return quickInput(event);
    if (event.kind == InputKind::touch_cancel || event.kind == InputKind::focus_lost) {
        if (presentationPointer_ >= 0)
            operationDirty_ = true;
        presentationPointer_ = -1;
        return Error::ok;
    }
    const bool alarm = alarmVisible();
    const auto button = [&](int x, int y) {
        if (!alarm)
            return int(presentationButton(x, y));
        if (y < 168 || y >= 222)
            return 0;
        return x >= 12 && x < 136 ? 1 : x >= 144 && x < 268 ? 2 : 0;
    };
    if (event.kind == InputKind::touch_down && presentationPointer_ == -1) {
        if (!button(event.x, event.y))
            return Error::ok;
        presentationPointer_ = event.pointer;
        operationDirty_ = true;
        presentationX_ = event.x;
        presentationY_ = event.y;
        return Error::ok;
    }
    if (event.kind == InputKind::touch_move && presentationPointer_ == event.pointer) {
        if (button(event.x, event.y) != button(presentationX_, presentationY_) ||
            std::abs(event.x - presentationX_) + std::abs(event.y - presentationY_) > 8) {
            presentationPointer_ = -1;
            operationDirty_ = true;
        }
        return Error::ok;
    }
    if (event.kind != InputKind::touch_up)
        return Error::ok;
    if (presentationPointer_ >= 0 && presentationPointer_ != event.pointer)
        return Error::ok;
    const bool tapped = presentationPointer_ == event.pointer &&
        std::abs(event.x - presentationX_) + std::abs(event.y - presentationY_) <= 8;
    if (presentationPointer_ >= 0)
        operationDirty_ = true;
    presentationPointer_ = -1;
    if (!tapped || button(event.x, event.y) != button(presentationX_, presentationY_))
        return Error::ok;
    if (alarm)
        return dismissAlarm(presentationX_ < 140);
    if (!notice_ &&
        (operationPhase_ == OperationPhase::publishing ||
            operationPhase_ == OperationPhase::removing))
        return Error::invalid_state;
    if (notice_ && noticeKey_ == "pairing" && platform_.pairing)
        platform_.pairing("reject");
    if (!notice_ &&
        (operationPhase_ == OperationPhase::receiving ||
            operationPhase_ == OperationPhase::verifying)) {
        transferCancelled_ = true;
        if (install_ && !install_->publishing()) {
            Writer payload;
            payload.n(unsigned(Error::cancelled), 2);
            installReply_ =
                Frame{installRequest_.method, installRequest_.id, true, std::move(payload.data)};
            install_.reset();
        }
        discardInvalidTransfer(Error::cancelled);
    }
    const bool clock = notice_ && noticeKey_ == "app_error";
    presentation_.reset();
    operationUntil_ = UINT64_MAX;
    operationDirty_ = true;
    if (clock)
        activateRole(Role::clock);
    return Error::ok;
}
void Core::applyUiAction() {
    const auto action = std::move(pendingUiAction_), value = std::move(pendingUiValue_);
    pendingUiAction_.clear();
    pendingUiValue_.clear();
    if (pendingUiGeneration_ != runtime_.generation())
        return;
    Error error = Error::invalid_argument;
    if (action == "system" && (value == "brightness" || value == "manual_time")) {
        if (presentation_ || install_ || ringing_ || !runtime_.focused_ ||
            runtime_.state() != State::active)
            return;
        if (!presentation("system.status", value)) {
            notice("action_error", "", "error_10");
            return;
        }
        quick_.owner = runtime_.consumerGeneration();
        if (value == "manual_time") {
            quick_.page = QuickAction::manual;
            beginManual();
            if (!quick_.owner)
                return;
        } else {
            quick_.page = QuickAction::brightness;
            quick_.automaticAvailable = autoBrightnessAvailable();
        }
        notice_ = true;
        noticeKey_ = value;
        operationUntil_ = UINT64_MAX;
        operationDirty_ = true;
        return;
    }
    if (action == "role") {
        error = activateRole(value == "clock" ? Role::clock
                : value == "launcher"         ? Role::launcher
                                              : Role::settings);
    } else if (action == "about") {
        if (presentation_ || ringing_ || install_ || details_.revision != packages_.revision())
            return;
        error = showDetails(value);
    } else if (action == "launch") {
        const auto slash = value.find('/');
        error = launch(
            std::string_view(value).substr(0, slash), std::string_view(value).substr(slash + 1));
    } else if (action == "system") {
        Writer input;
        Method method = Method::settings_set;
        if (value == "ble_toggle") {
            input.text("ble_enabled");
            input.text(settings_["ble_enabled"] == "0" ? "1" : "0");
        } else if (value == "motion" || value == "seconds") {
            const auto key = value == "motion" ? "reduce_motion" : "show_seconds";
            const auto current = settings_.find(key);
            input.text(key);
            input.text(current != settings_.end() && current->second == "1" ? "0" : "1");
        } else if (const auto *preference = timePreference(value)) {
            const auto it = settings_.find(value);
            input.text(value);
            input.text(preference->next(it == settings_.end() ? preference->choices.front()
                                                              : std::string_view(it->second)));
        } else if (value == "screen_timeout") {
            input.text("screen_timeout_s");
            input.text(std::to_string(nextScreenTimeout()));
        } else if (value.starts_with(PowerAction)) {
            input.text("power_profile");
            input.text(std::string_view(value).substr(PowerAction.size()));
        } else if (value == "language") {
            method = Method::role_set;
            input.n(unsigned(Role::locale), 1);
            const auto locale = settings_.find("role5");
            const bool russian =
                locale != settings_.end() && locale->second == "system.locale-ru/ru";
            input.text(russian ? "system.locale/en" : "system.locale-ru/ru");
        } else {
            const auto offset = strtol(settings_["utc_offset"].c_str(), nullptr, 10);
            input.text("utc_offset");
            input.text(std::to_string(
                std::clamp<long>(offset + (value == "offset_up" ? 15 : -15), -720, 840)));
        }
        // Trusted local input, validated by Runtime and factory Settings ownership before queuing.
        Session local{true, true, 0};
        const auto result = handle({method, 1, false, input.data}, local);
        error =
            result.payload.size() >= 2 ? Error(u16(result.payload.data())) : Error::invalid_state;
        if (error == Error::ok && value == "language") {
            const auto id = runtime_.manifest().id, component = runtime_.component().id;
            error = launch(id, component);
        }
    }
    if (error != Error::ok)
        notice("action_error", "", "error_" + std::to_string(unsigned(error)));
}
std::string Core::uiText(std::string text, int width) {
    if (FlintRender::textWidth(0, reinterpret_cast<const uint8_t *>(text.data()), text.size()) <=
        width)
        return text;
    while (!text.empty() &&
        FlintRender::textWidth(0, reinterpret_cast<const uint8_t *>(text.data()), text.size()) >
            width - 16) {
        auto end = text.size() - 1;
        while (end && (uint8_t(text[end]) & 0xc0) == 0x80)
            --end;
        text.resize(end);
    }
    text += "…";
    return text;
}
bool Core::frameAcknowledgementPending() const {
    return presentedAt_ == UINT64_MAX &&
        ((showingDetails() && !details_.factory) ||
            (quick_.page == QuickAction::manual && quick_.clock.confirming() && quickValid()));
}
void Core::notifyFramePresented(const FlintRender::Scene &scene) {
    checkDetails();
    if (frameAcknowledgementPending() && scene.valid && scene.resourceRevision == modalFrame_ &&
        scene.width == 280 && scene.height == 240 && scene.count)
        presentedAt_ = platform_.monotonic();
}
void Core::notifyFrameFailed() {
    discardManual();
    if (!runtime_.factoryLauncher_ && !showingDetails())
        return;
    closeDetails();
    navigationContact_.reset();
    pendingUiAction_.clear();
    pendingUiValue_.clear();
    runtime_.cancelTouches();
}
bool Core::showingDetails() const {
    return presentation_ && presentation_->manifest().id == "system.launcher";
}
void Core::closeDetails() {
    if (!showingDetails())
        return;
    presentation_.reset();
    navigationContact_.reset();
    details_ = {};
    operationDirty_ = true;
}
void Core::checkDetails() {
    if (showingDetails() &&
        (!runtime_.factoryLauncher_ || details_.generation != runtime_.generation() ||
            details_.revision != packages_.revision() || runtime_.state() != State::active ||
            install_ || displayOff_ || ringing_))
        closeDetails();
}
bool Core::detailsPage(std::string_view page) {
    if (!presentation("system.launcher", page)) {
        closeDetails();
        return false;
    }
    // Use a fresh render revision even when reopening an identical confirmation.
    ++modalFrame_;
    presentedAt_ = UINT64_MAX;
    details_.pending = DetailAction::none;
    navigationContact_.reset();
    notice_ = true;
    noticeKey_ = "details";
    operationUntil_ = UINT64_MAX;
    operationDirty_ = true;
    return true;
}
Error Core::showDetails(std::string_view target) {
    const auto slash = target.find('/');
    Installed app;
    const auto error = packages_.locate(target.substr(0, slash), app);
    if (error != Error::ok)
        return error;
    const auto component = target.substr(slash + 1);
    const auto &items = app.manifest.components;
    const auto selected = std::find_if(items.begin(), items.end(),
        [&](const auto &item) { return item.id == component && launcherApp(app, item); });
    if (!runtime_.factoryLauncher_ || selected == items.end())
        return Error::permission_denied;
    details_ = {runtime_.generation(), packages_.revision(), launcherRow(app, *selected),
        std::move(app.manifest.publisher), std::move(app.path), app.manifest.version, app.factory};
    return detailsPage(app.factory ? "details" : "removable") ? Error::ok
                                                              : Error::source_unavailable;
}
bool Core::removableTarget() const {
    const auto &d = details_;
    if (!showingDetails() || !runtime_.factoryLauncher_ || runtime_.state() != State::active ||
        d.factory || d.generation != runtime_.generation() || d.revision != packages_.revision() ||
        displayOff_ || install_ || ringing_ || platform_.safe_mode || powerPolicy().watchOnly)
        return false;
    const auto target = std::string_view(d.row.target);
    const auto slash = target.find('/');
    Installed app;
    if (packages_.locate(target.substr(0, slash), app) != Error::ok || app.factory ||
        app.path != d.path || app.manifest.publisher != d.publisher ||
        app.manifest.version != d.version)
        return false;
    return std::any_of(
        app.manifest.components.begin(), app.manifest.components.end(), [&](const auto &item) {
            return item.id == target.substr(slash + 1) && launcherApp(app, item);
        });
}
Core::DetailAction Core::detailsHit(int x, int y) const {
    const auto &page = presentation_->component().id;
    if ((page == "details" || page == "removable") && x >= 0 && x < 58 && y >= 0 && y < 56)
        return DetailAction::back;
    if (x < 14 || x >= 266)
        return DetailAction::none;
    if (page == "removable" && y >= 180 && y < 228)
        return DetailAction::request;
    if (page == "remove-confirm") {
        if (y >= 132 && y < 176)
            return DetailAction::confirm;
        if (y >= 180 && y < 228)
            return DetailAction::cancel;
    }
    if (page == "remove-result" && y >= 176 && y < 226)
        return DetailAction::close;
    return DetailAction::none;
}
Error Core::detailsInput(InputEvent event) {
    checkDetails();
    if (!showingDetails())
        return Error::ok;
    auto &d = details_;
    if (event.kind == InputKind::focus_lost) {
        closeDetails();
        return Error::ok;
    }
    if (event.kind == InputKind::touch_cancel) {
        navigationContact_.reset();
        d.pending = DetailAction::none;
        operationDirty_ = true;
        return Error::ok;
    }
    if (event.kind < InputKind::touch_down || event.kind > InputKind::touch_up)
        return Error::ok;
    if (d.pending != DetailAction::none) {
        if (event.kind == InputKind::touch_down && d.pending == DetailAction::confirm)
            d.pending = DetailAction::none;
        return Error::ok;
    }
    if (event.kind == InputKind::touch_down) {
        if (navigationContact_) {
            navigationContact_.reset();
            operationDirty_ = true;
            return Error::ok;
        }
        if (!d.factory && (event.at <= presentedAt_ || event.at > platform_.monotonic()))
            return Error::ok;
        navigationContact_ = NavigationContact{
            runtime_.consumerGeneration(), event.at, event.value, event.x, event.y, event.pointer};
        operationDirty_ = true;
        return Error::ok;
    }
    if (!navigationContact_ || navigationContact_->pointer != event.pointer)
        return Error::ok;
    auto &press = *navigationContact_;
    const int dx = event.x - press.x, up = press.y - event.y;
    const auto action = detailsHit(press.x, press.y);
    if (!d.factory && (event.at < press.at || event.at > platform_.monotonic())) {
        navigationContact_.reset();
        operationDirty_ = true;
        return Error::invalid_argument;
    }
    press.at = event.at;
    if (!press.moved && (detailsHit(event.x, event.y) != action || std::abs(dx) + std::abs(up) > 8))
        press.moved = operationDirty_ = true;
    if (event.kind != InputKind::touch_up)
        return Error::ok;
    const bool home = press.y >= 212 && up >= 48 && up * 2 >= std::abs(dx) * 3;
    const bool back = dx >= 56 && dx * 2 >= std::abs(up) * 3;
    const auto tap = press.moved ? DetailAction::none : action;
    navigationContact_.reset();
    operationDirty_ = true;
    if (home || back || tap == DetailAction::back || tap == DetailAction::close) {
        closeDetails();
        if (home) {
            pendingUiAction_ = "role";
            pendingUiValue_ = "clock";
            pendingUiGeneration_ = event.generation;
        }
    } else if (tap == DetailAction::cancel) {
        detailsPage("removable");
    } else if (tap == DetailAction::request || tap == DetailAction::confirm) {
        if (!removableTarget())
            closeDetails();
        else
            d.pending = tap;
    }
    return Error::ok;
}
void Core::detailsTick() {
    auto &d = details_;
    if (d.pending == DetailAction::none)
        return;
    if (!removableTarget()) {
        closeDetails();
        return;
    }
    if (d.pending == DetailAction::request) {
        detailsPage("remove-confirm");
        return;
    }
    if (d.pending != DetailAction::confirm || presentation_->component().id != "remove-confirm")
        return;
    d.pending = DetailAction::none;
    const auto id = d.row.target.substr(0, d.row.target.find('/'));
    d.result = removePackage(id, false);
    // On the serialized owner thread only the committed .ref rename advances revision.
    d.removed = d.revision != packages_.revision();
    d.revision = packages_.revision();
    detailsPage("remove-result");
}
bool Core::presentation(std::string_view id, std::string_view component) {
    if (!platform_.system_ui)
        return false;
    if (id != "system.status" ||
        (component != "quick" && component != "tools" && component != "light" &&
            component != "lock"))
        closeQuick();
    edge_.reset();
    chooser_.reset();
    navigationContact_.reset();
    if (presentation_ && presentation_->manifest().id == id &&
        presentation_->component().id == component)
        return true;
    presentationPointer_ = -1;
    if (!presentation_ && runtime_.scripted())
        runtime_.cancelTouches();
    Installed package;
    if (packages_.locate(id, package) != Error::ok || !package.factory)
        return false;
    // Moving between panel pages reuses its one runtime, including when unlocking.
    const bool reuseView = (quick_.owner || showingDetails()) && presentation_;
    if (!reuseView && platform_.available_memory &&
        platform_.available_memory().internal_bytes < sizeof(Runtime))
        return false;
    if (!presentation_)
        presentation_.reset(new (std::nothrow) Runtime);
    if (!presentation_)
        return false;
    if (presentation_->launch(package, component, platform_.memory, platform_.capabilities) !=
            Error::ok ||
        presentation_->scripted()) {
        presentation_.reset();
        operationUntil_ = UINT64_MAX;
        return false;
    }
    return true;
}
void Core::notice(
    std::string_view key, std::string subject, std::string detail, std::string scope) {
    if (key != "pairing" &&
        (alarmVisible() || (presentation_ && notice_ && noticeKey_ == "pairing")))
        return;
    if (install_ || (presentation_ && !notice_ && operationPhase_ == OperationPhase::receiving))
        return;
    if (!presentation("system.status", key == "pairing" ? "pairing" : "main"))
        return;
    // A fresh prompt may reuse the same component. Never reuse a press from the last one.
    presentationPointer_ = -1;
    notice_ = true;
    noticeKey_ = key;
    noticeSubject_ = uiText(std::move(subject));
    noticeDetail_ = uiText(std::move(detail));
    noticeScope_ = uiText(std::move(scope));
    const auto at = platform_.monotonic();
    operationUntil_ = at <= UINT64_MAX - 4000 ? at + 4000 : at;
    operationDirty_ = true;
}
void Core::operationUpdate(OperationPhase phase, uint32_t done, uint32_t total, Error error) {
    if (!presentation("system.operations"))
        return;
    notice_ = false;
    const auto at = platform_.monotonic();
    const bool changed = operationPhase_ != phase;
    operationPhase_ = phase;
    operationDone_ = done;
    operationTotal_ = total;
    operationError_ = error;
    const bool receiving = phase == OperationPhase::receiving;
    const bool terminal = phase == OperationPhase::complete || phase == OperationPhase::failed ||
        phase == OperationPhase::interrupted;
    const uint64_t delay = receiving ? 15000 : terminal ? 1500 : 0;
    operationUntil_ = delay && at <= UINT64_MAX - delay ? at + delay : UINT64_MAX;
    if (changed || at < operationPaintAt_ || at - operationPaintAt_ >= 100)
        operationDirty_ = true;
}
bool Core::operationTick(bool deferredBrightness) {
    checkDetails();
    if (platform_.system_ui && platform_.pairing_prompt) {
        const auto prompt = platform_.pairing_prompt();
        if (prompt.code >= 0 && prompt.code <= 999999) {
            closeDetails();
            if (pairingShown_ != prompt.code || !presentation_ || !notice_ ||
                noticeKey_ != "pairing") {
                char code[7], peer[32];
                std::snprintf(code, sizeof(code), "%06d", int(prompt.code));
                std::snprintf(peer, sizeof(peer), "%02X:%02X:%02X:%02X:%02X:%02X",
                    prompt.address[5], prompt.address[4], prompt.address[3], prompt.address[2],
                    prompt.address[1], prompt.address[0]);
                notice("pairing", code, peer);
                if (notice_ && noticeKey_ == "pairing")
                    pairingShown_ = prompt.code;
            }
            if (notice_ && noticeKey_ == "pairing")
                operationUntil_ = UINT64_MAX;
        } else if (pairingShown_ >= 0) {
            pairingShown_ = -1;
            if (notice_ && noticeKey_ == "pairing")
                operationUntil_ = platform_.monotonic();
        }
    }

    if (presentation_ && platform_.monotonic() >= operationUntil_) {
        if (!notice_ && operationPhase_ == OperationPhase::receiving)
            operationUpdate(
                OperationPhase::interrupted, operationDone_, operationTotal_, Error::cancelled);
        else {
            presentation_.reset();
            operationUntil_ = UINT64_MAX;
            operationDirty_ = true;
        }
    }
    // Resolve ownership after pairing/operation expiry. A live alarm immediately reappears,
    // and cancels even a released quick-setting action that has not yet been dispatched.
    if (ringing_) {
        closeQuick();
        const bool replaceNotice = notice_ && noticeKey_ != "pairing" && !alarmVisible();
        if ((!presentation_ || replaceNotice) && presentation("system.status", "alarm")) {
            notice_ = true;
            noticeKey_ = "alarm";
            operationUntil_ = UINT64_MAX;
            operationDirty_ = true;
        }
    } else if (showingDetails())
        detailsTick();
    else if (quick_.owner)
        quickTick();
    // Resolve a tap, pairing, alarm or owner loss before writing a flashlight target.
    if (deferredBrightness)
        brightnessTick(platform_.monotonic());
    const bool dirty = operationDirty_;
    operationDirty_ = false;
    return dirty;
}
Error Core::detailsRender(FlintRender::Scene &scene) {
    const bool ru = locale_.contains("language_code") && locale_.at("language_code") == "ru";
    const auto &d = details_;
    const auto &page = presentation_->component().id;
    const auto slash = d.row.target.find('/');
    const bool card = page == "details" || page == "removable";
    const auto id = std::string_view(d.row.target).substr(0, slash);
    Values fields;
    const bool confirm = page == "remove-confirm";
    std::string label;
    const unsigned lines = confirm ? confirmationId(id, label) : 0;
    if (lines > 4)
        return Error::quota_exceeded;
    if (!confirm)
        fields["details.id"] = packageLabel(id, card ? 234 : 240);
    fields["details.name"] = lines ? std::string{} : launcherLabel(d.row, card ? 194 : 240);
    if (card) {
        setPanelText(fields, "details.origin",
            d.factory ? (ru ? "Системное" : "System")
                      : (ru ? "Пользовательское" : "User installed"));
        fields["details.component"] = d.row.target.substr(slash);
        setPanelText(fields, "details.publisherLabel", ru ? "Издатель" : "Publisher");
        fields["details.publisher"] = d.publisher;
        fields["details.version"] = (ru ? "Версия " : "Version ") + std::to_string(d.version);
        if (!d.factory)
            setPanelText(fields, "details.request", ru ? "Удалить пакет" : "Remove package");
    } else if (confirm) {
        // Inactive bindings must be empty. Missing values render as a dash.
        const char *question = ru ? "Удалить пакет?" : "Remove package?";
        const char *warning = ru ? "Все компоненты" : "All components and";
        const char *consequence = ru ? "и данные будут удалены." : "their data will be lost.";
        setPanelText(fields, "details.question", lines < 3 ? question : "");
        setPanelText(fields, "details.ask", lines >= 3 ? question : "");
        fields["details.id"] = lines == 0 ? std::string_view(label) : "";
        fields["details.id1"] = lines == 1 ? std::string_view(label) : "";
        fields["details.id2"] = lines == 2 ? std::string_view(label) : "";
        fields["details.id34"] = lines >= 3 ? std::string_view(label) : "";
        setPanelText(fields, "details.warning", lines < 3 ? warning : "");
        setPanelText(fields, "details.consequence", lines < 3 ? consequence : "");
        auto &loss = fields["details.loss"];
        if (lines == 3)
            loss.append(warning).append("\n").append(consequence);
        else if (lines == 4)
            loss = ru ? "\nДанные пакета удалятся." : "\nAll package data will be lost.";
        setPanelText(fields, "details.remove", ru ? "Удалить" : "Remove");
        setPanelText(fields, "details.cancel", ru ? "Отмена" : "Cancel");
    } else {
        setPanelText(fields, "details.close", ru ? "Закрыть" : "Close");
        setPanelText(fields, "details.result",
            d.removed ? (ru ? "Пакет удалён" : "Package removed")
                      : (ru ? "Ошибка удаления" : "Removal failed"));
        if (!d.removed) {
            fields["details.message"] = d.result == Error::io_error
                ? (ru ? "Ошибка записи." : "Storage error.")
                : (ru ? "Код ошибки " : "Error code ") + std::to_string(unsigned(d.result));
            setPanelText(fields, "details.detail",
                ru ? "Пакет остался на часах." : "Package still installed.");
        } else if (d.result != Error::ok) {
            setPanelText(
                fields, "details.message", ru ? "Очистка продолжится" : "Cleanup will resume");
            setPanelText(fields, "details.detail", ru ? "при перезапуске." : "on restart.");
        } else {
            setPanelText(fields, "details.message", ru ? "Данные удалены." : "Data deleted.");
            setPanelText(fields, "details.detail", "");
        }
    }
    const auto error = presentation_->render(fields, scene);
    if (error != Error::ok)
        return error;
    // Never offer confirmation with a mismatched factory widget missing the full ID.
    if (lines &&
        std::string_view(reinterpret_cast<const char *>(scene.data), scene.used).find(label) ==
            std::string_view::npos)
        return Error::invalid_package;
    scene.resourceRevision = modalFrame_;
    if (navigationContact_ && !navigationContact_->moved) {
        const auto action = detailsHit(navigationContact_->x, navigationContact_->y);
        if (action != DetailAction::none) {
            for (unsigned i = 1; i < scene.count; ++i) {
                auto &op = scene.ops[i];
                if (detailsHit(op.x + op.w / 2, op.y + op.h / 2) == action)
                    op.color = op.kind == FlintRender::Rounded ? 0xfffa : 0xfffc;
            }
        }
    }
    return Error::ok;
}
Core::QuickAction Core::ManualClock::dateField(unsigned column) const {
    using A = QuickAction;
    static constexpr A order[][3]{
        {A::day, A::month, A::year}, {A::month, A::day, A::year}, {A::year, A::month, A::day}};
    return order[format][column];
}

Core::QuickAction Core::manualHit(int x, int y) const {
    using A = QuickAction;
    using Page = ManualClock::Page;
    const auto &c = quick_.clock;
    if (x < 14 || x >= 266 || c.page == Page::waiting)
        return A::none;
    if (c.page == Page::partial)
        return y >= 113 && y < 168 ? A::close : A::none;
    if (y >= 177 && y < 228)
        return x < 136 ? A::close : x >= 144 ? A::review : A::none;
    if (c.page != Page::edit)
        return c.confirming() && y >= 113 && y < 168 ? A::apply : A::none;
    if (y >= 10 && y < 50) {
        int start = 14;
        for (unsigned i = 0; i < 3; ++i) {
            const auto field = c.dateField(i);
            const int width = field == A::year ? 96 : 64;
            if (x >= start && x < start + width)
                return field;
            start += width + 14;
        }
    }
    if (y >= 56 && y < 114) {
        if (!c.twelve)
            return x < 132 ? A::hour : x >= 148 ? A::minute : A::none;
        if (x < 96 || x >= 202)
            return x < 96 ? A::hour : A::period;
        if (x >= 112 && x < 194)
            return A::minute;
    }
    if (y >= 120 && y < 169) {
        if (x < 86 && c.canStep(false))
            return A::minus;
        if (x >= 194 && c.canStep(true))
            return A::plus;
    }
    return A::none;
}

Error Core::manualRender(FlintRender::Scene &scene) {
    using A = QuickAction;
    using Page = ManualClock::Page;
    const auto &c = quick_.clock;
    const auto pressed = quick_.pressed;
    const bool ru = locale_.contains("language_code") && locale_.at("language_code") == "ru";
    const bool edit = c.page == Page::edit, waiting = c.page == Page::waiting;
    const bool partial = c.page == Page::partial, range = c.page == Page::range;
    const auto &v = c.value;
    const unsigned hour = c.twelve ? (v[3] + 11) % 12 + 1 : v[3];
    const char *period = v[3] < 12 ? "AM" : "PM";
    const char *sep = c.format == 2 ? "-" : c.format == 1 ? "/" : ".";
    Values values;
    // Inactive bindings are empty: a missing key would inject the placeholder glyph.
    static constexpr const char *keys[]{"manual.first", "manual.second", "manual.third",
        "manual.separator", "manual.hour", "manual.minute", "manual.period", "manual.field",
        "manual.cancel", "manual.next", "manual.title", "manual.date", "manual.summary",
        "manual.apply"};
    const char *labels[14]{};
    char numbers[5][6]{}, date[21]{}, summary[48]{};
    for (unsigned i = 0; i < 5; ++i)
        std::snprintf(numbers[i], sizeof(numbers[i]), "%02u",
            i < 3        ? unsigned(v[unsigned(c.dateField(i)) - unsigned(A::year)])
                : i == 3 ? hour
                         : unsigned(v[4]));
    if (!waiting && !partial) {
        labels[8] = ru ? "Отмена" : "Cancel";
        labels[9] = edit ? (ru ? "Далее" : "Next") : (ru ? "Изменить" : "Edit");
    }
    if (edit) {
        static constexpr const char *names[][2]{{"Year", "Год"}, {"Month", "Месяц"},
            {"Day", "День"}, {"Hour", "Часы"}, {"Minute", "Минуты"}, {"AM / PM", "AM / PM"}};
        for (unsigned i = 0; i < 5; ++i)
            labels[i < 3 ? i : i + 1] = numbers[i];
        labels[3] = sep;
        labels[6] = c.twelve ? period : "";
        labels[7] = c.initial ? (ru ? "Черновик" : "Draft")
                              : names[unsigned(c.field) - unsigned(A::year)][ru];
    } else {
        std::snprintf(
            date, sizeof(date), "%s%s%s%s%s", numbers[0], sep, numbers[1], sep, numbers[2]);
        const int offset = std::abs(c.offset);
        std::snprintf(summary, sizeof(summary), "%s:%s:00%s   UTC%c%02d:%02d", numbers[3],
            numbers[4], c.twelve ? (v[3] < 12 ? " AM" : " PM") : "", c.offset < 0 ? '-' : '+',
            offset / 60, offset % 60);
        labels[11] = date;
        labels[12] = summary;
        if (waiting)
            labels[10] = ru ? "Запись в RTC…" : "Writing to RTC…";
        else if (partial) {
            labels[10] = ru ? "Только в системе" : "System time only";
            labels[11] = ru ? "RTC не записан" : "RTC write failed";
            labels[13] = ru ? "Готово" : "Done";
        } else if (range)
            labels[10] = ru ? "Дата вне диапазона" : "Date out of range";
        else if (c.page == Page::retry) {
            labels[10] = c.initial ? (ru ? "Черновик не записан" : "Draft not saved")
                                   : (ru ? "Не записано" : "Save failed");
            labels[13] = ru ? "Повторить" : "Retry";
        } else {
            labels[10] = c.initial ? (ru ? "Установить черновик?" : "Set draft time?")
                                   : (ru ? "Установить время?" : "Set date and time?");
            labels[13] = ru ? "Установить" : "Set time";
        }
    }
    for (unsigned i = 0; i < std::size(keys); ++i)
        setPanelText(values, keys[i], labels[i] ? labels[i] : "");
    const auto error = presentation_->render(values, scene);
    if (error != Error::ok)
        return error;
    if (scene.count != 31)
        return Error::invalid_package;
    auto *op = scene.ops;
    const auto press = [&](int i) {
        op[i].color = 0xfffa;
        op[i + 1].color = 0xfffc;
    };
    if (pressed == A::close)
        press(partial ? 29 : 22);
    if (edit) {
        if (c.format == 2) {
            op[1].w = 96;
            op[7].w = 64;
            op[2].x = 62;
            for (int i = 3; i <= 7; ++i)
                op[i].x += 32;
            op[8].x = 234;
        }
        if (!c.twelve) {
            op[9].w = op[12].w = 118;
            op[10].x = 73;
            op[11].x = 140;
            op[12].x = 148;
            op[13].x = 207;
        }
        constexpr int cards[]{1, 4, 7, 9, 12, 14};
        for (unsigned j = 0; j < std::size(cards); ++j) {
            const int i = cards[j];
            const auto field = j < 3 ? c.dateField(j) : A(unsigned(A::hour) + j - 3);
            if (field == pressed)
                press(i);
            if (field == c.field) {
                if (pressed != field) {
                    op[i].color = 0xfffe;
                    op[i + 1].color = 0xfffd;
                }
                op[16].color = op[i + 1].color;
                op[16].x = op[i + 1].x - 10;
                op[16].y = j < 3 ? 44 : 109;
            }
        }
        if (!c.canStep(false))
            op[18].color = 0xfff9;
        if (!c.canStep(true))
            op[20].color = 0xfff9;
        if (pressed == A::minus || pressed == A::plus)
            press(pressed == A::minus ? 17 : 19);
    } else {
        op[24].color = 0xfffb;
        op[25].color = 0xfffc;
        if (pressed == A::apply)
            press(29);
        if (c.confirming()) {
            // Never acknowledge a question with a missing or stale date, time or action.
            for (int i : {26, 27, 28, 30}) {
                const auto &text = op[i];
                if (text.kind != FlintRender::Text ||
                    std::string_view(reinterpret_cast<const char *>(scene.data + text.offset),
                        text.length) != labels[i == 30 ? 13 : i - 16])
                    return Error::invalid_package;
            }
            scene.resourceRevision = modalFrame_;
        }
    }
    if (pressed == A::review)
        press(24);
    // Preserve the factory text offsets while removing all inactive operations.
    const int first = edit ? (c.twelve ? 26 : 14) : 1;
    const int from = edit ? (c.twelve ? 26 : 16) : waiting || partial ? 26 : 22;
    const int end = edit ? 26 : waiting || range ? 29 : 31;
    scene.count = first;
    for (int i = from; i < end; ++i)
        op[scene.count++] = op[i];
    return Error::ok;
}

Error Core::operationRender(FlintRender::Scene &scene) {
    if (quick_.page == QuickAction::manual)
        return manualRender(scene);
    if (quick_.owner)
        return quickRender(scene);
    if (showingDetails())
        return detailsRender(scene);
    Values values;
    for (const auto &[key, value] : locale_)
        values["locale:" + key] = value;
    const auto local = [&](const char *key, const char *fallback) -> std::string {
        const auto found = locale_.find(key);
        return found == locale_.end() ? fallback : found->second;
    };
    if (alarmVisible()) {
        alarmBindings(values);
    } else if (notice_) {
        values["status.title"] = local(noticeKey_.c_str(), "Status");
        values["status.subject"] = noticeSubject_;
        values["status.detail"] = local(noticeDetail_.c_str(), noticeDetail_.c_str());
        values["status.scope"] =
            noticeKey_ == "pairing" ? local("compare_flare", "Compare in Flare") : noticeScope_;
        values["status.button"] = noticeKey_ == "pairing" ? local("cancel", "Cancel")
            : noticeKey_ == "app_error"                   ? local("to_clock", "Clock")
                                                          : local("done", "Done");
    } else {
        values["operation.title"] =
            operationRemoving_ ? local("remove", "Removing") : local("install", "Installing");
        const char *key = operationPhase_ == OperationPhase::receiving ? "receiving"
            : operationPhase_ == OperationPhase::verifying             ? "verifying"
            : operationPhase_ == OperationPhase::publishing            ? "publishing"
            : operationPhase_ == OperationPhase::removing              ? "removing"
            : operationPhase_ == OperationPhase::complete              ? "complete"
            : operationPhase_ == OperationPhase::failed                ? "failed"
                                                                       : "interrupted";
        values["operation.phase"] = local(key, key);
        const bool measured = operationPhase_ == OperationPhase::receiving ||
            operationPhase_ == OperationPhase::verifying;
        values["operation.progress"] = measured && operationTotal_
            ? std::to_string(
                  std::min(uint64_t(operationDone_) * 100 / operationTotal_, uint64_t(100)))
            : operationPhase_ == OperationPhase::complete ? "100"
                                                          : "";
        values["operation.unit"] = values["operation.progress"].empty() ? "" : "%";
        values["operation.button"] = operationPhase_ == OperationPhase::receiving ||
                operationPhase_ == OperationPhase::verifying
            ? local("cancel", "Cancel")
            : operationPhase_ == OperationPhase::removing   ? local("wait", "Please wait")
            : operationPhase_ == OperationPhase::publishing ? local("publishing", "Saving")
                                                            : local("done", "Done");
        values["operation.detail"] = measured ? std::to_string(operationDone_ / 1024) + " / " +
                std::to_string((operationTotal_ + 1023) / 1024) + " KiB"
            : operationError_ != Error::ok
            ? local(("error_" + std::to_string(unsigned(operationError_))).c_str(), "Error")
            : "";
    }
    auto error = presentation_->render(values, scene);
    // The compact number font contains only digits and clock punctuation. Place the
    // body-font percent sign next to the actual digits, including one-digit progress.
    if (error == Error::ok && !notice_) {
        for (unsigned i = 1; i < scene.count; ++i) {
            const auto &number = scene.ops[i - 1];
            auto &unit = scene.ops[i];
            if (number.kind == FlintRender::Text && number.font == FlintRender::TimeCompact &&
                (number.extra & FlintRender::TextCentered) &&
                (number.extra & FlintRender::TextBox) && unit.kind == FlintRender::Text &&
                unit.length == 1 && scene.data[unit.offset] == '%') {
                const int width =
                    FlintRender::textWidth(number.font, scene.data + number.offset, number.length);
                unit.x = number.x + (number.w + width) / 2 + 4;
            }
        }
    }
    const bool disabled = !notice_ &&
        (operationPhase_ == OperationPhase::publishing ||
            operationPhase_ == OperationPhase::removing);
    if (error == Error::ok && (disabled || presentationPointer_ >= 0)) {
        for (unsigned i = 0; i < scene.count; ++i) {
            auto &op = scene.ops[i];
            if (alarmVisible() ? op.y < 168 || (op.x < 140) != (presentationX_ < 140) : op.y < 180)
                continue;
            if (op.kind == FlintRender::Rounded)
                op.color = disabled ? 0xfffb : 0xfffa;
            if (op.kind == FlintRender::Text)
                op.color = disabled ? 0xfff9 : 0xfffc;
        }
    }
    // System presentation deliberately uses built-in fonts/primitives only, so paint can
    // retain the foreground resource context without a second cache or image decoder.
    if (error == Error::ok)
        for (unsigned i = 0; i < scene.count; ++i)
            if (scene.ops[i].font >= 4 || scene.ops[i].kind == FlintRender::ResourceImage)
                return Error::not_supported;
    operationPaintAt_ = platform_.monotonic();
    return error;
}
bool Core::quickValid() const {
    return quick_.owner && quick_.owner == runtime_.consumerGeneration() &&
        runtime_.state() == State::active;
}

bool Core::brightnessEditorVisible() const {
    return quick_.page == QuickAction::brightness && quickValid();
}

void Core::closeQuick() {
    if (!quick_.owner)
        return;
    const bool flashlight = quick_.page == QuickAction::light;
    quick_ = {};
    navigationContact_.reset();
    presentation_.reset();
    presentationPointer_ = -1;
    operationUntil_ = UINT64_MAX;
    operationDirty_ = true;
    notice_ = false;
    if (flashlight && lightState_ == LightState::active)
        brightnessTick(platform_.monotonic());
}

void Core::discardManual() {
    if (quick_.page == QuickAction::manual)
        closeQuick();
}

void Core::notifyDisplayOff() {
    discardManual();
    closeDetails();
    displayOff_ = true;
    if (quick_.page == QuickAction::brightness)
        cancelQuickContact();
    awaitingLight_ = true;
    if (quick_.page == QuickAction::light)
        closeQuick();
    else if (quick_.pending == QuickAction::light || quick_.pressed == QuickAction::light)
        cancelQuickContact();
    if (lightSource_ || (settings_.contains("brightness_mode") &&
                            settings_.at("brightness_mode") == "automatic"))
        brightnessTick(platform_.monotonic());
}

void Core::notifyDisplayWake() {
    if (!displayOff_)
        return;
    displayOff_ = false;
    const auto at = platform_.monotonic();
    lightWakeAt_ = at;
    // A diagnostic or app may have kept the sensor running while the panel slept.
    const auto cached =
        sensors_.inspect(0, sensors::bit(sensors::Channel::ambient_light), false, at);
    lightSample_ = cached.sample.sampleId;
    lightGeneration_ = cached.sample.generation;
    brightnessTick(at);
}

bool Core::brightnessRestorePending() const {
    return lightState_ == LightState::restoring || lightState_ == LightState::waiting ||
        (lightState_ == LightState::active && (quick_.page != QuickAction::light || !quickValid()));
}

// A committed setting can replace the action under a held or just-released finger.
void Core::quickSettingChanged(QuickAction first, QuickAction second) {
    if (!quick_.owner)
        return;
    if (quick_.page == QuickAction::brightness) {
        if (first == QuickAction::level || first == QuickAction::economy) {
            cancelQuickContact();
            quick_.error = Error::ok;
        }
        return;
    }
    for (auto *action : {&quick_.pressed, &quick_.pending})
        if (*action == first || *action == second)
            *action = QuickAction::none;
    quick_.error = Error::ok;
    operationDirty_ = true;
}

void Core::cancelQuickContact() {
    quick_.lightDrag = 0;
    navigationContact_.reset();
    quick_.pending = QuickAction::none;
    quick_.pressed = QuickAction::none;
    quick_.ready = false;
    quick_.releaseAt = UINT64_MAX;
    operationDirty_ = true;
}

bool Core::consumePowerButton(DisplayState display) {
    discardManual();
    if (showingDetails()) {
        // The launcher is still active under the card. A matching release
        // would open its focused row after the card disappears.
        closeDetails();
        return display == DisplayState::active;
    }
    if (quick_.page == QuickAction::light) {
        closeQuick();
        return false; // PWR still belongs to display policy.
    }
    if (quick_.page != QuickAction::lock || !quickValid())
        return false;
    cancelQuickContact();
    if (display == DisplayState::off)
        return false;
    // Keep a hardware unlock distinct from a released touch until ownership is checked.
    quick_.pending = QuickAction::unlock;
    return true;
}

Core::QuickAction Core::quickHit(int x, int y) const {
    if (quick_.page == QuickAction::manual)
        return manualHit(x, y);
    if (quick_.page == QuickAction::brightness) {
        if (x < 14 || x >= 266 || displayOff_)
            return QuickAction::none;
        const bool automatic = brightnessAutomatic();
        if (y >= 67 && y < 126 && (automatic || quick_.automaticAvailable))
            return QuickAction::automatic;
        if (y >= 166 && y < 226) {
            const auto level = savedBrightness(automatic);
            if (x < 84 && level > 5)
                return QuickAction::darker;
            if (x >= 196 && level < 100)
                return QuickAction::brighter;
        }
        return QuickAction::none;
    }
    if (quick_.page == QuickAction::light)
        return x >= 0 && x < 280 && y >= 0 && y < 240 ? QuickAction::tools : QuickAction::none;
    if (quick_.page == QuickAction::lock)
        return x >= 24 && x < 256 && y >= 148 && y < 216 ? QuickAction::unlock : QuickAction::none;
    if (x < 0 || x >= 280 || y < 0 || y >= 232)
        return QuickAction::none;
    if (y < 56)
        return x < 58 ? QuickAction::close : QuickAction::none;
    if (x < 12 || x >= 268)
        return QuickAction::none;
    if (quick_.page == QuickAction::tools) {
        if (y >= 216)
            return QuickAction::none;
        if (x < 136)
            return QuickAction::light;
        return x >= 144 ? QuickAction::lock : QuickAction::none;
    }
    if (y < 100) {
        if (powerPolicy().watchOnly) {
            if (x < 136)
                return QuickAction::balanced;
            return x >= 144 ? QuickAction::economy : QuickAction::none;
        }
        return powerPolicy().name == "economy" ? QuickAction::balanced : QuickAction::economy;
    }
    if (y >= 106 && y < 166) {
        if (quick_.automaticAvailable && x >= 190)
            return x >= 196 ? QuickAction::automatic : QuickAction::none;
        return platform_.brightness_apply ? QuickAction::level : QuickAction::none;
    }
    if (y < 172 || y >= 226)
        return QuickAction::none;
    if (x < 136 && platform_.mute_apply)
        return QuickAction::sound;
    if (x >= 144 && quick_.settingsAvailable)
        return QuickAction::settings;
    return QuickAction::none;
}

Error Core::quickInput(InputEvent event) {
    if (!quickValid()) {
        closeQuick();
        return Error::stale_handle;
    }
    const auto now = platform_.monotonic();
    const bool manual = quick_.page == QuickAction::manual;
    if (event.at > now) {
        if (manual)
            cancelQuickContact();
        return Error::invalid_argument;
    }
    if (manual &&
        (event.kind == InputKind::touch_cancel ||
            (event.kind == InputKind::touch_down &&
                (navigationContact_ || quick_.pending != QuickAction::none)))) {
        cancelQuickContact();
        return Error::ok;
    }
    // PWR already cancelled the contact. A subsequent focus flush cannot revoke it.
    if (quick_.pending == QuickAction::unlock)
        return Error::ok;
    const bool locked = quick_.page == QuickAction::lock;
    if (locked && event.kind == InputKind::focus_lost) {
        cancelQuickContact();
        return Error::ok;
    }
    if (event.kind == InputKind::focus_lost) {
        closeQuick();
        return runtime_.scripted() ? runtime_.postInput(event) : Error::ok;
    }
    if (event.kind == InputKind::touch_cancel) {
        if (navigationContact_ && navigationContact_->pointer == event.pointer)
            cancelQuickContact();
        return Error::ok;
    }
    if (quick_.pending != QuickAction::none)
        return Error::ok;
    // A new down after a missing release must never inherit an old hold.
    const bool light = quick_.page == QuickAction::light;
    if ((locked || light || quick_.page == QuickAction::brightness) &&
        event.kind == InputKind::touch_down && navigationContact_) {
        const bool same = navigationContact_->pointer == event.pointer;
        cancelQuickContact();
        if (!same)
            return Error::ok;
    }
    const auto hit = quickHit(event.x, event.y);
    if (event.kind == InputKind::touch_down && !navigationContact_) {
        if (event.x < 0 || event.x >= 280 || event.y < 0 || event.y >= 240)
            return Error::invalid_argument;
        if (manual && hit == QuickAction::apply && event.at <= presentedAt_)
            return Error::ok;
        navigationContact_ = NavigationContact{
            quick_.owner, event.at ? event.at : now, event.value, event.x, event.y, event.pointer};
        if (light)
            quick_.lightStart = std::min(brightness_, powerPolicy().brightnessCap);
        quick_.pressed = hit;
        quick_.slider = hit == QuickAction::level;
        if (hit == QuickAction::unlock && navigationContact_->at <= UINT64_MAX - QuickHoldMs)
            quick_.releaseAt = navigationContact_->at + QuickHoldMs;
        operationDirty_ = true;
    } else if (!navigationContact_ || navigationContact_->pointer != event.pointer ||
        (event.kind != InputKind::touch_move && event.kind != InputKind::touch_up))
        return Error::ok;
    auto &contact = *navigationContact_;
    if ((event.at || (manual && quick_.pressed == QuickAction::apply)) && event.at < contact.at) {
        if (manual)
            cancelQuickContact();
        return Error::invalid_argument;
    }
    const int up = contact.y - event.y, dx = std::abs(event.x - contact.x);
    // Diagonal jitter can already disqualify a tap before either axis reaches
    // the drag threshold. Decide the axis once, independently of tap eligibility.
    if (light && !contact.moved && std::max(dx, std::abs(up)) > 8) {
        contact.moved = true;
        contact.holdCancelled = 2 * std::abs(up) < 3 * dx;
    }
    if (light && contact.moved && !contact.holdCancelled && platform_.brightness_apply &&
        brightness_ <= 100) {
        // Relative to the acknowledged level at contact, never the last move.
        const int cap = powerPolicy().brightnessCap;
        const int shift = (std::abs(up) * (cap - 5) + 76) / 152;
        const unsigned target =
            std::clamp(int(quick_.lightStart) + (up < 0 ? -shift : shift), 5, cap);
        operationDirty_ |= quick_.lightDrag != target;
        quick_.lightDrag = target;
        if (event.kind == InputKind::touch_up)
            quick_.lightLevel = target;
    }
    if (hit != quick_.pressed || (hit != QuickAction::level && dx + std::abs(up) > 8)) {
        operationDirty_ |= quick_.pressed != QuickAction::none;
        quick_.pressed = QuickAction::none;
        quick_.releaseAt = UINT64_MAX;
        quick_.ready = false;
    }
    if (quick_.pressed == QuickAction::level) {
        // Preview locally. Exactly one durable update on release, none on a cancelled drag.
        const int span = quickSliderSpan();
        const unsigned level = 5 + (std::clamp(event.x - 29, 0, span) * 95 + span / 2) / span;
        operationDirty_ |= quick_.level != level;
        quick_.level = level;
    }
    if (event.kind == InputKind::touch_up) {
        auto action = quick_.pressed;
        if (locked) {
            const auto end = event.at ? event.at : now;
            action = action == QuickAction::unlock && end >= contact.at &&
                    end - contact.at >= QuickHoldMs
                ? QuickAction::tools
                : QuickAction::none;
        } else if (manual || quick_.page == QuickAction::brightness) {
            if (contact.y >= 212 && up >= 48 && up * 2 >= dx * 3)
                action = QuickAction::home;
            else if (event.x - contact.x >= 48 && dx * 2 >= std::abs(up) * 3)
                action = manual &&
                        (quick_.clock.confirming() || quick_.clock.page == ManualClock::Page::range)
                    ? QuickAction::review
                    : QuickAction::close;
        } else if (!quick_.slider && quick_.page != QuickAction::light) {
            if (up >= 48 && up * 2 >= dx * 3)
                action = QuickAction::close;
            else if (dx >= 48 && dx * 2 >= std::abs(up) * 3) {
                if (event.x < contact.x && quick_.page == QuickAction::open)
                    action = QuickAction::tools;
                else if (event.x > contact.x && quick_.page == QuickAction::tools)
                    action = QuickAction::open;
            }
        }
        cancelQuickContact();
        quick_.pending = action;
    }
    return Error::ok;
}

void Core::quickTick() {
    if (!quickValid() || install_ || edge_) {
        closeQuick();
        return;
    }
    if (quick_.releaseAt != UINT64_MAX && platform_.monotonic() >= quick_.releaseAt) {
        quick_.ready = true;
        quick_.releaseAt = UINT64_MAX;
        operationDirty_ = true;
    }
    if (quick_.page == QuickAction::brightness &&
        quick_.automaticAvailable != autoBrightnessAvailable()) {
        quick_.automaticAvailable = !quick_.automaticAvailable;
        cancelQuickContact();
    }
    const auto action = quick_.pending == QuickAction::unlock ? QuickAction::tools : quick_.pending;
    quick_.pending = QuickAction::none;
    if (quick_.page == QuickAction::manual && action != QuickAction::home &&
        action != QuickAction::close) {
        manualTick(action);
        return;
    }
    if (action == QuickAction::light && brightnessRestorePending())
        return;
    // Sample only on entry or an existing tick of the visible tools page.
    if (platform_.ble_link_state &&
        (action == QuickAction::tools ||
            (action == QuickAction::none && quick_.page == QuickAction::tools))) {
        const auto state = platform_.ble_link_state();
        if (state != quick_.bleState) {
            quick_.bleState = state;
            operationDirty_ = true;
        }
    }
    if (action == QuickAction::open || action == QuickAction::tools ||
        action == QuickAction::light || action == QuickAction::lock) {
        const auto component = action == QuickAction::open ? "quick"
            : action == QuickAction::tools                 ? "tools"
            : action == QuickAction::light                 ? "light"
                                                           : "lock";
        if (!presentation("system.status", component)) {
            closeQuick();
            return;
        }
        notice_ = true;
        noticeKey_ = "quick";
        quick_.lightLevel = 0;
        quick_.page = action;
        if (action != QuickAction::open)
            return;
        operationUntil_ = UINT64_MAX;
        quick_.automaticAvailable = platform_.brightness_apply && autoBrightnessAvailable();
        Installed settings;
        quick_.settingsAvailable = (platform_.safe_mode || !powerPolicy().watchOnly) &&
            (platform_.capabilities & CapLua) &&
            packages_.locate("system.settings", settings) == Error::ok && settings.factory &&
            (settings.manifest.capabilities & ~platform_.capabilities) == 0 &&
            fits(settings.manifest.budget, platform_.memory) &&
            std::any_of(settings.manifest.components.begin(), settings.manifest.components.end(),
                [](const ComponentInfo &component) {
                    return component.id == "main" && component.role == Role::settings;
                });
    } else if (action == QuickAction::home) {
        closeQuick();
        activateRole(Role::clock);
    } else if (action == QuickAction::brighter || action == QuickAction::darker) {
        const bool automatic = brightnessAutomatic();
        const int level =
            int(savedBrightness(automatic)) + (action == QuickAction::brighter ? 5 : -5);
        quick_.error = systemSetting(automatic ? "brightness_fallback" : "brightness_manual",
            std::to_string(std::clamp(level, 5, 100)));
    } else if (action == QuickAction::close) {
        closeQuick();
    } else if (action == QuickAction::balanced || action == QuickAction::economy) {
        const auto error = setPowerProfile(action == QuickAction::economy ? "economy" : "balanced");
        if (quick_.owner)
            quick_.error = error;
    } else if (action == QuickAction::settings) {
        closeQuick();
        const auto error = launch("system.settings", "main");
        if (error != Error::ok && !presentation_)
            notice("action_error", "", "error_" + std::to_string(unsigned(error)));
    } else if (action == QuickAction::level) {
        quick_.error = systemSetting("brightness_manual", std::to_string(quick_.level), true);
    } else if (action == QuickAction::automatic) {
        quick_.error =
            systemSetting("brightness_mode", brightnessAutomatic() ? "manual" : "automatic");
    } else if (action == QuickAction::sound) {
        const bool muted = settings_.contains("audio_muted") && settings_.at("audio_muted") == "1";
        // A failed acknowledgement leaves a durable policy. Retry it before toggling again.
        const bool target = muteError_ == Error::ok ? !muted : muted;
        quick_.error = systemSetting("audio_muted", target ? "1" : "0");
    }
}
} // namespace flint
