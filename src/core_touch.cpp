#include <cstdlib>
#include <flint/core.h>
#include <new>
namespace flint {
namespace {
constexpr int TapSlop = 8; // Same Manhattan distance as the built-in list controls.
// Logical coordinates of the track in the factory launcher's four-row list.
constexpr bool onLauncherTrack(int x, int y) {
    return x >= 269 && x < 272 && y >= 43 && y < 197;
}
enum class FaceAction { none, back, previous, next, preview, stock, apply };
FaceAction faceAction(int x, int y) {
    if (x < 0 || x >= 280 || y < 0 || y >= 240)
        return FaceAction::none;
    if (y < 56)
        return x < 58 ? FaceAction::back : FaceAction::none;
    if (y < 124)
        return x < 56 ? FaceAction::previous : x >= 224 ? FaceAction::next : FaceAction::none;
    if (x < 8 || x >= 272 || y >= 232)
        return FaceAction::none;
    if (y < 176)
        return FaceAction::preview;
    return x < 138 ? FaceAction::stock : x >= 142 ? FaceAction::apply : FaceAction::none;
}
bool clockFace(const ComponentInfo &component) {
    return component.type == Component::watchface && component.role == Role::clock;
}
} // namespace
uint64_t Core::clockHoldDeadline() const {
    constexpr uint64_t delay = 600;
    if (platform_.safe_mode || powerPolicy().watchOnly || !navigationContact_ ||
        navigationContact_->moved || navigationContact_->holdCancelled || chooser_ ||
        presentation_ || quick_.owner || !(platform_.capabilities & CapTouchEvents) ||
        (runtime_.scripted() && navigationContact_->x < 244) ||
        navigationContact_->owner != runtime_.consumerGeneration() ||
        runtime_.state() != State::active || runtime_.component().type != Component::watchface ||
        navigationContact_->at > UINT64_MAX - delay)
        return UINT64_MAX;
    return navigationContact_->at + delay;
}
bool Core::chooserValid() const {
    return chooser_ && chooser_->owner == runtime_.consumerGeneration() &&
        chooser_->revision == packages_.revision() && runtime_.state() == State::active;
}
bool Core::chooserDone() const {
    const auto &c = *chooser_;
    return c.selected() && (!settings_.contains("role1") || settings_.at("role1") == c.current) &&
        c.current == runtime_.manifest().id + "/" + runtime_.component().id;
}
std::string Core::chooserError() const {
    if (chooser_->error == Error::ok)
        return {};
    const auto key = "error_" + std::to_string(unsigned(chooser_->error));
    if (auto it = locale_.find(key); it != locale_.end())
        return uiText(it->second);
    return locale_.contains("language_code") && locale_.at("language_code") == "ru"
        ? "Недоступно"
        : "Unavailable";
}
std::optional<ClockChooserState> Core::clockChooserState() const {
    if (presentation_ || !chooserValid())
        return std::nullopt;
    const auto &c = *chooser_;
    if (c.index >= c.count || c.index < c.first || c.index - c.first >= c.page.size())
        return std::nullopt;
    return ClockChooserState{c.face().target, c.name(), chooserError(), c.index + 1, c.count,
        c.selected(), chooserDone(), c.preview};
}
void Core::closeChooser() {
    navigationContact_.reset();
    chooser_.reset();
    bindingsDirty_ = true;
    events_.post({4, 0, runtime_.generation()});
}
Error Core::loadChooserApp() {
    auto &c = *chooser_;
    c.preview = false;
    c.view.stop();
    c.view.host({});
    Installed app;
    File file;
    Package package;
    auto error = packages_.locate("system.watchfaces", app, file, package);
    if (error != Error::ok)
        return error;
    if (!app.factory ||
        !std::any_of(app.manifest.components.begin(), app.manifest.components.end(),
            [](const auto &component) {
                return component.type == Component::app && component.id == "main" &&
                    !component.logicSection;
            }))
        return Error::source_unavailable;
    return c.view.launchValidated(
        file, package, std::move(app.manifest), "main", platform_.memory, platform_.capabilities);
}
bool Core::chooserPage(size_t index) {
    auto &c = *chooser_;
    if (index < c.count && index >= c.first && index - c.first < c.page.size()) {
        c.index = index;
        return true;
    }
    // Keep names and component IDs for one page. No manifests, files or decoded images.
    const bool opening = index == SIZE_MAX;
    c.first = opening ? 0 : index / c.page.size() * c.page.size();
    size_t count = 0, selected = SIZE_MAX;
    c.stock = SIZE_MAX;
    packages_.visit([&](const Installed &p) {
        for (const auto &component : p.manifest.components) {
            if (!clockFace(component))
                continue;
            const auto target = p.manifest.id + "/" + component.id;
            if (p.factory && c.stock == SIZE_MAX)
                c.stock = count;
            if (target == c.current)
                selected = count;
            if (count >= c.first && count - c.first < c.page.size())
                c.page[count - c.first] = {target, p.manifest.name};
            ++count;
        }
        return true;
    });
    c.count = count;
    if (!count || !chooserValid())
        return false;
    if (opening) {
        if (selected == SIZE_MAX) {
            if (c.stock == SIZE_MAX)
                return false;
            selected = c.stock;
            c.current.clear();
        }
        if (!chooserPage(selected))
            return false;
        if (c.current.empty())
            c.current = c.face().target;
    } else {
        if (index >= count)
            return false;
        c.index = index;
    }
    return true;
}
Error Core::openChooser() {
    if (platform_.safe_mode || powerPolicy().watchOnly)
        return Error::permission_denied;
    if (!(platform_.capabilities & CapTouchEvents))
        return Error::not_supported;
    if (presentation_ || runtime_.state() != State::active)
        return Error::invalid_state;
    navigationContact_.reset();
    launcherPreview_.reset();
    if (platform_.available_memory &&
        platform_.available_memory().internal_bytes < sizeof(ClockChooser))
        return Error::resource_exhausted;
    chooser_.reset(new (std::nothrow) ClockChooser);
    if (!chooser_)
        return Error::resource_exhausted;
    auto &c = *chooser_;
    c.owner = runtime_.consumerGeneration();
    c.revision = packages_.revision();
    c.view.availableMemory(platform_.available_memory);
    const auto saved = settings_.find("role1");
    if (saved != settings_.end())
        c.current = saved->second;
    auto error = loadChooserApp();
    if (error == Error::ok && !chooserPage(SIZE_MAX))
        error = Error::source_unavailable;
    if (error != Error::ok)
        closeChooser();
    return error;
}
Error Core::previewClock() {
    auto &c = *chooser_;
    const auto &target = c.face().target;
    const auto split = target.find('/');
    const auto id = std::string_view(target).substr(split + 1);
    Installed face;
    File file;
    Package package;
    const auto error =
        packages_.locate(std::string_view(target).substr(0, split), face, file, package);
    if (error != Error::ok)
        return error;
    if (!std::any_of(face.manifest.components.begin(), face.manifest.components.end(),
            [&](const auto &component) { return component.id == id && clockFace(component); }))
        return Error::source_unavailable;
    // The isolated initial update and its text bindings share one clock sample.
    // Runtime still enforces the candidate's own declarations. The snapshot has
    // no foreground host, storage, input, output or live platform callbacks.
    c.view.stop();
    c.previewEpoch = now();
    int offset{};
    c.previewOffset = utcOffset(offset) == Error::ok ? std::optional<int>(offset) : std::nullopt;
    c.view.host({&c,
        [](void *context, AppService service, std::string_view key, std::string_view,
            AppReply &reply) {
            const auto &snapshot = *static_cast<const ClockChooser *>(context);
            if (service == AppService::time && key.empty()) {
                if (!snapshot.previewEpoch || snapshot.previewEpoch > uint64_t(INT64_MAX))
                    return Error::source_unavailable;
                reply.number = int64_t(snapshot.previewEpoch);
            } else if (service == AppService::settings && key == "utc_offset_minutes") {
                if (!snapshot.previewOffset)
                    return Error::source_unavailable;
                reply.number = *snapshot.previewOffset;
            } else
                return Error::not_supported;
            reply.numeric = true;
            return Error::ok;
        },
        nullptr, true});
    return c.view.launchValidated(
        file, package, std::move(face.manifest), id, platform_.memory, platform_.capabilities);
}
Error Core::chooserInput(InputEvent event) {
    if (!chooserValid()) {
        closeChooser();
        return Error::stale_handle;
    }
    auto &c = *chooser_;
    if (event.kind == InputKind::focus_lost) {
        closeChooser();
        return Error::ok;
    }
    if (event.kind == InputKind::touch_cancel) {
        navigationContact_.reset();
        c.dirty = true;
        return Error::ok;
    }
    if (event.kind == InputKind::touch_down && !navigationContact_) {
        navigationContact_ =
            NavigationContact{c.owner, event.at, event.value, event.x, event.y, event.pointer};
        c.dirty = true;
        return Error::ok;
    }
    if (!navigationContact_ || navigationContact_->pointer != event.pointer ||
        (event.kind != InputKind::touch_up && event.kind != InputKind::touch_move))
        return Error::ok;
    auto &press = *navigationContact_;
    if (event.at < press.at) {
        navigationContact_.reset();
        c.dirty = true;
        return Error::invalid_argument;
    }
    const int dx = event.x - press.x, dy = event.y - press.y;
    if (!press.moved && std::abs(dx) + std::abs(dy) > TapSlop)
        press.moved = c.dirty = true;
    if (event.kind != InputKind::touch_up)
        return Error::ok;
    auto action = faceAction(press.x, press.y);
    const bool tap = !press.moved && (c.preview || action == faceAction(event.x, event.y));
    navigationContact_.reset();
    c.dirty = true;
    if (c.preview) {
        if (tap && loadChooserApp() != Error::ok)
            closeChooser();
        return Error::ok;
    }
    if (std::abs(dx) >= 44 && std::abs(dx) > 2 * std::abs(dy))
        action = dx < 0 ? FaceAction::next : FaceAction::previous;
    else if (!tap)
        return Error::ok;
    c.error = Error::ok;
    size_t index = c.index;
    switch (action) {
    case FaceAction::back:
        closeChooser();
        return Error::ok;
    case FaceAction::previous:
        index = index ? index - 1 : c.count - 1;
        break;
    case FaceAction::next:
        index = (index + 1) % c.count;
        break;
    case FaceAction::stock:
        index = c.stock;
        break;
    case FaceAction::preview:
        c.error = previewClock();
        c.preview = c.error == Error::ok;
        if (!c.preview && loadChooserApp() != Error::ok)
            closeChooser();
        return Error::ok;
    case FaceAction::apply: {
        if (chooserDone()) {
            closeChooser();
            return Error::ok;
        }
        const auto result = selectForegroundRole(Role::clock, c.face().target);
        if (result == Error::ok) {
            closeChooser();
            return Error::ok;
        }
        c.error = result;
        c.owner = runtime_.consumerGeneration();
        return Error::ok;
    }
    default:
        return Error::ok;
    }
    if (!chooserPage(index))
        closeChooser();
    return Error::ok;
}
Error Core::chooserRender(FlintRender::Scene &scene) {
    auto &c = *chooser_;
    if (c.preview) {
        Values values;
        fillBindings(values, c.view, c.view.scripted() ? c.previewEpoch : now(), false);
        c.error = c.view.render(values, scene);
        if (c.error == Error::ok)
            return Error::ok;
        if (loadChooserApp() != Error::ok) {
            closeChooser();
            return runtime_.render(bindings(), scene);
        }
    }
    const bool ru = locale_.contains("language_code") && locale_.at("language_code") == "ru";
    const auto &face = c.face();
    const auto split = face.target.find('/');
    const auto detail = c.selected() ? (ru ? "Текущий" : "Current")
        : c.index == c.stock
        ? (ru ? "Штатный" : "Default")
        : uiText(face.target.ends_with("/main") ? face.target.substr(0, split)
                                                : face.target.substr(split + 1),
              166);
    const auto preview = c.error == Error::ok ? (ru ? "Посмотреть" : "Preview") : chooserError();
    auto page = std::to_string(c.index + 1);
    if (c.count < 100)
        page += "/" + std::to_string(c.count);
    Values labels{{"chooser.title", ru ? "Циферблаты" : "Watch faces"},
        {"chooser.page", std::move(page)},
        {"chooser.name", c.name()},
        {"chooser.detail", detail}, {"chooser.preview", preview},
        {"chooser.default", ru ? "Штатный" : "Default"},
        {"chooser.apply",
            chooserDone() ? (ru ? "Готово" : "Done") : (ru ? "Выбрать" : "Apply")}};
    if (c.view.render(labels, scene) != Error::ok) {
        closeChooser();
        return runtime_.render(bindings(), scene);
    }
    for (unsigned i = 0; i < scene.count; ++i) {
        auto &op = scene.ops[i];
        const auto button = faceAction(op.x + op.w / 2, op.y + op.h / 2);
        if (c.count == 1 && (button == FaceAction::previous || button == FaceAction::next) &&
            op.kind == FlintRender::Bitmap)
            op.color = 0xfff9;
        if (navigationContact_ && !navigationContact_->moved &&
            button == faceAction(navigationContact_->x, navigationContact_->y)) {
            if (op.kind == FlintRender::Rounded)
                op.color = 0xfffa;
            else if (op.kind == FlintRender::Text && button == FaceAction::apply)
                op.color = 0xfffc;
        }
    }
    return Error::ok;
}
void Core::launchPreview(
    Installed &launcher, File &file, Package &package, Runtime::LauncherCode *prepare) {
    edge_->preview.reset(new (std::nothrow) Runtime);
    if (!edge_->preview)
        return;
    edge_->preview->availableMemory(platform_.available_memory);
    edge_->host = {this, {2, runtime_.consumerGeneration() + 1}, 0, false, false, true};
    edge_->preview->host({&edge_->host,
        [](void *context, AppService service, std::string_view key, std::string_view value,
            AppReply &reply) {
            if (service != AppService::packages && service != AppService::locale &&
                service != AppService::theme && service != AppService::settings &&
                service != AppService::timer)
                return Error::not_supported;
            auto &host = *static_cast<HostBinding *>(context);
            return host.core->appCall(host, service, key, value, reply);
        },
        [](void *context) {
            return static_cast<HostBinding *>(context)->core->platform_.monotonic();
        },
        true});
    const auto position = launcherStart(launcher);
    if (edge_->preview->launchValidated(file, package, std::move(launcher.manifest), "main",
            platform_.memory, platform_.capabilities, prepare, position) != Error::ok) {
        edge_->preview.reset();
        return;
    }
    edge_->target.digest = edge_->preview->package_.digest();
    edge_->target.catalog = packages_.revision();
}
void Core::loadPreview() {
    edge_->target.catalog = packages_.revision();
    // The snapshot only supplies drawing commands. finishEdge still selects and validates
    // the actual launcher and checks its digest before transferring a tap.
    if (launcherPreview_ && launcherPreview_->target.catalog == packages_.revision() &&
        packages_.catalogIndexed() && isSystemClock()) {
        edge_->target = launcherPreview_->target;
        edge_->targetRendered = true;
        return;
    }
    Installed launcher;
    File file;
    Package package;
    if (packages_.locate("system.launcher", launcher, file, package) == Error::ok &&
        launcher.factory)
        launchPreview(launcher, file, package);
}
// Reserve only the top 28 pixels. Until intent is clear, keep a single down sample.
// Horizontal drags and taps take the normal Apps / scripted watchface path.
Error Core::clockInput(InputEvent event) {
    if (event.generation != runtime_.generation())
        return Error::stale_handle;
    const auto owner = runtime_.consumerGeneration();
    if (navigationContact_ && navigationContact_->owner != owner)
        navigationContact_.reset();
    if (quick_.pending == QuickAction::open) {
        if (event.kind == InputKind::focus_lost || event.kind == InputKind::touch_cancel)
            closeQuick();
        if (event.kind != InputKind::focus_lost || !runtime_.scripted())
            return Error::ok;
        return runtime_.postInput(event);
    }
    if (event.kind == InputKind::touch_down && !navigationContact_ && event.y >= 0 &&
        event.y < 28 && event.x >= 0 && event.x < 280 && runtime_.state() == State::active) {
        const auto now = platform_.monotonic();
        if (event.pointer > 15 || event.at > now)
            return Error::invalid_argument;
        navigationContact_ = NavigationContact{
            owner, event.at ? event.at : now, event.value, event.x, event.y, event.pointer};
        return Error::ok;
    }
    if (!navigationContact_ || navigationContact_->y >= 28)
        return edgeInput(event);
    const auto down = navigationContact_->down(event.generation);
    if (event.kind == InputKind::focus_lost) {
        navigationContact_.reset();
        return runtime_.scripted() ? runtime_.postInput(event) : Error::ok;
    }
    const auto now = platform_.monotonic();
    if (event.pointer > 15 || event.x < -320 || event.x > 640 || event.y < -320 || event.y > 640 ||
        (event.at && (event.at < down.at || event.at > now)))
        return Error::invalid_argument;
    if (event.pointer != down.pointer || event.kind == InputKind::touch_down)
        return Error::ok;
    if (event.kind == InputKind::touch_cancel) {
        navigationContact_.reset();
        return Error::ok;
    }
    // A batch may span the hold deadline. Only earlier samples can cancel an
    // elapsed hold, even when the host drains the batch before the next tick.
    if (!event.at)
        event.at = now;
    const auto deadline = clockHoldDeadline();
    if (deadline != UINT64_MAX && event.at >= deadline)
        return openChooser();
    const int dy = event.y - down.y, dx = std::abs(event.x - down.x);
    navigationContact_->holdCancelled |= dx + std::abs(dy) > TapSlop;
    if (dy >= 12 && dy > dx)
        navigationContact_->moved = true;
    if (navigationContact_->moved) {
        if (event.kind == InputKind::touch_up) {
            navigationContact_.reset();
            if (dy >= 48 && dy * 2 >= dx * 3) {
                quick_.owner = owner;
                quick_.pending = QuickAction::open;
                operationDirty_ = true;
            }
        }
        return Error::ok;
    }
    if (event.kind == InputKind::touch_move && dx < 12 && std::abs(dy) < 12)
        return Error::ok;
    const auto holdCancelled = navigationContact_->holdCancelled;
    navigationContact_.reset();
    if (!(platform_.capabilities & CapTouchEvents))
        return Error::ok;
    // A scripted watchface must receive both samples or neither.
    if (runtime_.scripted() && down.x < 244 && runtime_.inputs_.size() - runtime_.inputSize_ < 2)
        return Error::quota_exceeded;
    const auto error = edgeInput(down);
    if (navigationContact_)
        navigationContact_->holdCancelled = holdCancelled;
    return error == Error::ok ? edgeInput(event) : error;
}
Error Core::edgeInput(InputEvent event) {
    if (platform_.safe_mode || powerPolicy().watchOnly)
        return event.generation == runtime_.generation() ? Error::ok : Error::stale_handle;
    if (navigationContact_ && navigationContact_->owner != runtime_.consumerGeneration())
        navigationContact_.reset();
    // Scripted faces own their controls outside the reserved right edge.
    if (!edge_ && !chooser_ && !navigationContact_ && runtime_.scripted() &&
        (event.kind != InputKind::touch_down || event.x < 244))
        return runtime_.postInput(event);
    if (event.generation != runtime_.generation())
        return Error::stale_handle;
    if (!(platform_.capabilities & CapTouchEvents))
        return Error::not_supported;
    if (event.pointer > 15 || event.x < -320 || event.x > 640 || event.y < -320 || event.y > 640 ||
        inputName(event.kind).empty())
        return Error::invalid_argument;
    const auto current = platform_.monotonic();
    if (event.at > current)
        return Error::invalid_argument;
    const auto at = event.at ? event.at : current;
    if (!edge_ && event.kind == InputKind::touch_down &&
        (event.x < 0 || event.x >= 280 || event.y < 0 || event.y >= 240))
        return Error::invalid_argument;
    if (chooser_) {
        event.at = at;
        return chooserInput(event);
    }
    auto start = event;
    if (!edge_) {
        // Resolve the same press as a hold or a swipe before loading either screen.
        if (event.kind == InputKind::touch_cancel || event.kind == InputKind::focus_lost) {
            navigationContact_.reset();
            return Error::ok;
        }
        if (event.kind == InputKind::touch_down && !navigationContact_) {
            navigationContact_ = NavigationContact{
                runtime_.consumerGeneration(), at, event.value, event.x, event.y, event.pointer};
            return Error::ok;
        }
        if (!navigationContact_ || navigationContact_->pointer != event.pointer ||
            event.kind == InputKind::touch_down)
            return Error::ok;
        constexpr int threshold = 12;
        const int left = navigationContact_->x - event.x;
        const int vertical = std::abs(event.y - navigationContact_->y);
        if (at < navigationContact_->at) {
            navigationContact_.reset();
            return Error::invalid_argument;
        }
        const auto deadline = clockHoldDeadline();
        if (deadline != UINT64_MAX && at >= deadline)
            return openChooser();
        navigationContact_->moved |= std::abs(left) + vertical > TapSlop;
        if (left < threshold || left <= vertical) {
            // Keep a reserved-edge press paired until release on a scripted face.
            // Otherwise its controls would receive a release with no matching down.
            if (event.kind == InputKind::touch_up ||
                (!runtime_.scripted() && (vertical >= threshold || left <= -threshold)))
                navigationContact_.reset();
            return Error::ok;
        }
        start = navigationContact_->down(event.generation);
        navigationContact_.reset();
    }
    if (!edge_) {
        edge_.reset(new (std::nothrow) EdgeNavigation);
        if (!edge_)
            return Error::resource_exhausted;
        if (event.kind != InputKind::touch_down) {
            edge_->pointer = start.pointer;
            edge_->startX = edge_->lastX = start.x;
            edge_->at = edge_->sampleAt = start.at;
        }
        edge_->generation = runtime_.generation();
        edge_->previewCatalog = packages_.revision();
        edge_->owner = runtime_.consumerGeneration();
        // Keep gesture recognition, but skip loading and moving the preview in this mode.
        edge_->instant = reducedMotion();
        if (!edge_->instant)
            loadPreview();
    }
    auto &edge = *edge_;
    if (event.kind == InputKind::touch_cancel || event.kind == InputKind::focus_lost) {
        edge.tap.reset();
        edge.pointer = -1;
        edge.settling = true;
        edge.from = edge.offset;
        edge.targetX = 280;
        edge.commit = false;
        edge.started = at;
        edge.integratedAt = at;
        edge.position = int64_t(edge.offset) * 1000;
        edge.springVelocity = int64_t(edge.velocity) * 1000;
        edge.nextFrame = at;
        edge.dirty = true;
        return Error::ok;
    }
    if (edge.tap && edge.tap->up.kind == InputKind::touch_up)
        return Error::ok; // Preserve the first complete tap until the next tick.
    if (edge.tap && edge.pointer == event.pointer &&
        (event.kind == InputKind::touch_move || event.kind == InputKind::touch_up)) {
        const auto &down = edge.tap->down;
        const auto distance = [&](const InputEvent &point) {
            return std::abs(point.x - down.x) + std::abs(point.y - down.y);
        };
        if (at < down.at || at > uint64_t(INT64_MAX) || event.x < edge.origin || event.x >= 280 ||
            event.y < 0 || event.y >= 240 || distance(event) > TapSlop)
            edge.tap.reset();
        else {
            event.at = at;
            // Replay the full excursion, including smaller moves across row edges.
            const auto x = int16_t(event.x - edge.origin);
            edge.tap->bounds.include({x, event.y});
            edge.tap->visitedTrack |= onLauncherTrack(x, event.y);
            if (event.kind == InputKind::touch_move)
                return Error::ok;
            edge.tap->up = event;
        }
    }
    if (event.kind == InputKind::touch_down) {
        if (edge.pointer >= 0)
            return Error::ok;
        edge.tap.reset();
        if (edge.settling && edge.commit && edge.targetRendered && at <= uint64_t(INT64_MAX) &&
            edge.offset <= TapSlop && edge.shownOffset == edge.offset &&
            edge.previewCatalog == packages_.revision() && event.x >= edge.offset &&
            event.x < 280 && event.y >= 0 && event.y < 240) {
            event.at = at;
            edge.tap = PreviewTap{event, {}, {int16_t(event.x - edge.offset), event.y}};
        }
        edge.pointer = event.pointer;
        edge.startX = event.x;
        edge.lastX = event.x;
        edge.origin = edge.offset;
        edge.at = edge.sampleAt = at;
        edge.velocity = 0;
        edge.settling = false;
        edge.dirty = true;
    } else if (event.kind == InputKind::touch_move && edge.pointer == event.pointer) {
        edge.offset = std::clamp(edge.origin + int(event.x) - edge.startX, 0, 280);
        if (at > edge.at && at - edge.at <= 1000) {
            edge.velocity = std::clamp(
                int((int64_t(event.x) - edge.lastX) * 1000 / int64_t(at - edge.at)), -1800, 1800);
            if (event.x != edge.lastX)
                edge.sampleAt = at;
        }
        edge.lastX = event.x;
        edge.at = at;
        edge.dirty = true;
    } else if (event.kind == InputKind::touch_up && edge.pointer == event.pointer) {
        edge.offset = edge.tap ? 0 : std::clamp(edge.origin + int(event.x) - edge.startX, 0, 280);
        const bool fresh = at >= edge.sampleAt && at - edge.sampleAt < 80;
        edge.commit = !(fresh && edge.velocity > 250) &&
            (edge.offset < 232 || (fresh && edge.velocity < -250));
        edge.pointer = -1;
        edge.settling = true;
        edge.from = edge.offset;
        edge.targetX = edge.commit ? 0 : 280;
        edge.started = at;
        edge.integratedAt = at;
        edge.position = int64_t(edge.offset) * 1000;
        edge.springVelocity = int64_t(edge.velocity) * 1000;
        edge.nextFrame = at;
        edge.dirty = true;
    }
    return Error::ok;
}
bool Core::continuesLauncherTouch(uint64_t previous, uint64_t at) const {
    return launcherHandoff_.owner && launcherHandoff_.owner == runtime_.consumerGeneration() &&
        launcherHandoff_.previous == previous && at >= launcherHandoff_.since && !presentation_ &&
        runtime_.state() == State::active;
}
void Core::finishEdge(uint64_t at) {
    const auto &edge = *edge_;
    if (!edge.commit) {
        edge_.reset();
        return;
    }
    const auto previous = edge.generation;
    const bool previewed = edge.targetRendered && edge.previewCatalog == packages_.revision() &&
        edge.target.catalog == packages_.revision();
    const auto digest = edge.target.digest;
    const bool aligned = edge.shownOffset == 0;
    const auto origin = edge.origin;
    const auto tap = edge.tap;
    edge_.reset();
    const auto error = activateRole(Role::launcher);
    if (error != Error::ok) {
        notice("action_error", "", "error_" + std::to_string(unsigned(error)));
        return;
    }
    if (!previewed || runtime_.manifest().id != "system.launcher" ||
        runtime_.component().id != "main" || runtime_.package_.digest() != digest)
        return;
    const auto current = runtime_.generation();
    if (platform_.read_only_factory) {
        icons_.commitPreview(previous, current);
        if (aligned)
            launcherHandoff_ = {previous, runtime_.consumerGeneration(), at};
    }
    // Only a complete tap on this preview may become a new launcher action.
    // Never forward an old release or leave a half contact in the input queue.
    if (!tap || tap->up.kind != InputKind::touch_up ||
        (tap->visitedTrack && runtime_.factoryLauncher_ && launcherCount_ > 4))
        return;
    const auto post = [&](InputEvent event) {
        event.x -= origin;
        event.generation = current;
        return (event.kind == InputKind::touch_up ? runtime_.queueInput(event, tap->bounds)
                                                  : runtime_.postInput(event)) == Error::ok;
    };
    const auto queued = runtime_.inputSize_;
    if (!post(tap->down) || !post(tap->up))
        runtime_.inputSize_ = queued;
}
bool Core::edgeTick() {
    launcherHandoff_ = {};
    if (chooser_) {
        if (!chooserValid()) {
            closeChooser();
            return true;
        }
        const bool dirty = chooser_->dirty;
        chooser_->dirty = false;
        return dirty;
    }
    const auto deadline = clockHoldDeadline();
    if (deadline != UINT64_MAX && platform_.monotonic() >= deadline)
        return openChooser() == Error::ok;
    if (!edge_)
        return false;
    if (runtime_.consumerGeneration() != edge_->owner || runtime_.state() != State::active) {
        edge_.reset();
        return true;
    }
    auto &edge = *edge_;
    const auto at = platform_.monotonic();
    if (edge.settling && at >= edge.nextFrame) {
        const auto elapsed = at >= edge.started ? at - edge.started : 0;
        auto remaining = !edge.instant && at >= edge.integratedAt
            ? std::min<uint64_t>(at - edge.integratedAt, 96)
            : 0;
        edge.integratedAt = at;
        // Catch up after a slow paint without a large, unstable integration step.
        // Critical damping, 220 ms response. Coefficients are 1000 * w² and
        // 1000 * 2w for w = 2*pi/0.22. At most 12 substeps per frame.
        while (remaining) {
            const int64_t step = std::min<uint64_t>(remaining, 8);
            remaining -= step;
            const auto acceleration = (-815670 * (edge.position - int64_t(edge.targetX) * 1000) -
                                          57120 * edge.springVelocity) /
                1000;
            edge.springVelocity += acceleration * step / 1000;
            edge.position += edge.springVelocity * step / 1000;
        }
        if (edge.position < 0 || edge.position > 280000) {
            edge.position = std::clamp<int64_t>(edge.position, 0, 280000);
            edge.springVelocity = 0;
        }
        edge.offset = int(edge.position / 1000);
        edge.dirty = true;
        const uint64_t frameMs = powerPolicy().performance ? 16 : 18;
        edge.nextFrame = at <= UINT64_MAX - frameMs ? at + frameMs : UINT64_MAX;
        // Finish the last pixel in the preview. Starting the launcher can take
        // longer than a frame, so schedule that work after this paint.
        if (!edge.instant && edge.commit && edge.targetRendered && edge.offset == 1 &&
            edge.springVelocity <= 0 && elapsed < 1000) {
            edge.offset = 0;
            edge.position = edge.springVelocity = 0;
            edge.nextFrame = at;
            edge.dirty = false;
            return true;
        }
        const bool settled = std::abs(edge.position - int64_t(edge.targetX) * 1000) < 1000;
        if (edge.instant || settled || elapsed >= 1000) {
            finishEdge(at);
            return true;
        }
    }
    const bool dirty = !edge.instant && edge.dirty;
    edge.dirty = false;
    return dirty;
}
Error Core::edgeRender(FlintRender::Scene &scene) {
    auto &edge = *edge_;
    const auto &values = bindings();
    if (edge.instant)
        return runtime_.render(values, scene);
    auto error = runtime_.render(values, edge.source);
    if (error != Error::ok)
        return error;
    if (edge.target.catalog != packages_.revision()) {
        // Refresh labels after locale or catalog changes, keeping the original tap generation.
        edge.tap.reset();
        edge.preview.reset();
        edge.targetRendered = false;
        loadPreview();
    }
    auto &target = edge.target.scene;
    if (edge.preview && !edge.targetRendered)
        edge.targetRendered = edge.preview->render(values, target) == Error::ok;
    if (!edge.targetRendered) {
        target = {};
        FlintRender::rect(target, 0, 0, 280, 240, 0xfffd);
        const auto title = locale_.find("launcher");
        FlintRender::text(target, 140, 40, title == locale_.end() ? "Apps" : title->second.c_str(),
            0xfffc, FlintRender::Body, true);
    }
    scene = {};
    scene.resourceRevision = std::max(edge.source.resourceRevision, target.resourceRevision);
    bool sourceFits = edge.source.count + target.count <= FlintRender::MaxOps &&
        edge.source.used + target.used <= FlintRender::MaxData;
    for (unsigned i = 1; i < edge.source.count; ++i) {
        const auto x = int(edge.source.ops[i].x) + edge.offset - 280;
        sourceFits &= x >= -320 && x <= 640;
    }
    for (unsigned i = 0; i < edge.source.count; ++i) {
        if (i && !sourceFits)
            continue;
        auto op = edge.source.ops[i];
        if (i)
            op.x += edge.offset - 280;
        if (!scene.add(op, edge.source.data + op.offset, op.length))
            return Error::quota_exceeded;
    }
    for (unsigned i = 0; i < target.count; ++i) {
        auto op = target.ops[i];
        op.x += edge.offset;
        if (!scene.add(op, target.data + op.offset, op.length))
            return Error::quota_exceeded;
    }
    edge.shownOffset = edge.offset;
    return Error::ok;
}
void Core::NavigationContact::trackTap(const InputEvent &event) {
    // Home defers small movements. The calendar editor also needs the
    // Euclidean tap radius across the whole contact, not just this batch.
    const int dx = event.x - x, dy = event.y - y;
    if (left == Outside || dx * dx + dy * dy > TapSlop * TapSlop) {
        left = Outside;
        return;
    }
    left = std::max<int>(left, -dx);
    right = std::max<int>(right, dx);
    above = std::max<int>(above, -dy);
    below = std::max<int>(below, dy);
    sumLow = std::max<int>(sumLow, -dx - dy);
    sumHigh = std::max<int>(sumHigh, dx + dy);
    diffLow = std::max<int>(diffLow, dy - dx);
    diffHigh = std::max<int>(diffHigh, dx - dy);
}
Error Core::homeInput(InputEvent event) {
    if (event.generation != runtime_.generation())
        return Error::stale_handle;
    const auto owner = runtime_.consumerGeneration();
    if (navigationContact_ && navigationContact_->owner != owner)
        navigationContact_.reset();
    if (event.kind == InputKind::focus_lost) {
        navigationContact_.reset();
        return runtime_.postInput(event);
    }
    if (event.pointer > 15 || event.x < -320 || event.x > 640 || event.y < -320 || event.y > 640 ||
        event.at > uint64_t(INT64_MAX))
        return Error::invalid_argument;
    if (runtime_.factoryLauncher_ && event.at) {
        // Only the adapter's monotonic samples can establish a hold. A delayed tick
        // must never lengthen an ordinary tap.
        const bool same = navigationContact_ && navigationContact_->pointer == event.pointer;
        if (event.at > platform_.monotonic() || (same && event.at < navigationContact_->at)) {
            if (same) {
                navigationContact_.reset();
                runtime_.cancelTouches();
            }
            return Error::invalid_argument;
        }
    }
    if (navigationContact_ && navigationContact_->pointer == event.pointer &&
        (event.kind == InputKind::touch_move || event.kind == InputKind::touch_up) &&
        runtime_.manifest().id == "system.calendar" && runtime_.component().id == "edit" &&
        caller(foregroundBinding_).system) {
        if (!navigationContact_->forwarded && event.at && event.at < navigationContact_->at)
            return Error::invalid_argument;
        auto &contact = *navigationContact_;
        contact.trackTap(event);
        // The editor reads four unsigned distances, one nibble each.
        event.value = contact.left == NavigationContact::Outside
            ? -1
            : contact.left | (contact.right << 4) | (contact.above << 8) | (contact.below << 12);
    }
    // Once the app owns the contact, a second pointer cannot take over navigation.
    if (navigationContact_ && navigationContact_->forwarded) {
        auto &contact = *navigationContact_;
        if (contact.pointer == event.pointer) {
            // A batch can coalesce a move out and back before the list receives it.
            // Do not let a cancelled press turn into a launch on release.
            if (runtime_.manifest().id == "system.launcher") {
                const bool outside =
                    std::abs(event.x - contact.x) + std::abs(event.y - contact.y) > TapSlop;
                if (event.kind == InputKind::touch_move) {
                    // A row minus the visible track is not rectangular. Remember actual
                    // track visits before the runtime combines moves into bounds.
                    const bool onTrack = runtime_.factoryLauncher_ && launcherCount_ > 4 &&
                        onLauncherTrack(event.x, event.y);
                    contact.moved |= outside || onTrack;
                }
                if (event.kind == InputKind::touch_up && contact.moved && !outside)
                    event.kind = InputKind::touch_cancel;
            }
            if (event.kind == InputKind::touch_cancel || event.kind == InputKind::touch_up)
                navigationContact_.reset();
        }
        return runtime_.postInput(event);
    }
    if (!navigationContact_) {
        const auto &id = runtime_.manifest().id;
        if (event.kind != InputKind::touch_down || !(platform_.capabilities & CapTouchEvents) ||
            runtime_.state() != State::active || id == "system.boot" || id == "system.status" ||
            id == "system.operations")
            return runtime_.postInput(event);
        // Input may be batched. Runtime only applies queued focus changes on its next tick.
        bool focused = runtime_.focused_;
        for (size_t i = runtime_.inputSize_; i; --i) {
            const auto &input =
                runtime_.inputs_[(runtime_.inputHead_ + i - 1) % runtime_.inputs_.size()].event;
            if (input.kind == InputKind::focus_lost || input.kind == InputKind::focus_gained) {
                focused = input.kind == InputKind::focus_gained;
                break;
            }
        }
        if (!focused)
            return runtime_.postInput(event);
        // The full-height launcher reserves just the lower bezel for Home. Its last
        // row is a regular scrolling target, and a right swipe also returns home.
        const int band = id == "system.launcher" ? 8 : 28;
        const bool inBand = event.y >= 240 - band && event.y < 240 && event.x >= 0 && event.x < 280;
        if (!inBand) {
            const auto error = runtime_.postInput(event);
            if (error != Error::ok)
                return error;
        }
        navigationContact_ =
            NavigationContact{owner, event.at, event.value, event.x, event.y, event.pointer};
        navigationContact_->forwarded = !inBand;
        return Error::ok;
    }
    auto contact = *navigationContact_;
    if (contact.pointer != event.pointer || event.kind == InputKind::touch_down)
        return Error::ok;
    if (event.kind == InputKind::touch_cancel) {
        navigationContact_.reset();
        return Error::ok;
    }
    if (event.at && event.at < contact.at)
        return Error::invalid_argument;
    const int up = contact.y - event.y, across = std::abs(contact.x - event.x);
    const bool tap = !contact.moved && across + std::abs(up) <= TapSlop;
    if (event.kind == InputKind::touch_move && (tap || contact.moved || up > across)) {
        if (tap)
            navigationContact_->trackTap(event);
        navigationContact_->moved = !tap;
        return Error::ok;
    }
    navigationContact_.reset();
    if (event.kind == InputKind::touch_up && !tap) {
        // Commit by displacement on release, even if no intermediate move was delivered.
        if (up >= 48 && up * 2 >= across * 3) {
            if (!pendingUiAction_.empty())
                return Error::invalid_state;
            pendingUiAction_ = "role";
            pendingUiValue_ = "clock";
            pendingUiGeneration_ = event.generation;
        }
        return Error::ok;
    }
    // Replay a tap or hand a sideways/downward drag to the app. Never queue half a tap.
    if (!runtime_.scripted() || !(runtime_.component().capabilities & CapTouchEvents))
        return Error::ok;
    if (runtime_.inputs_.size() - runtime_.inputSize_ < 2)
        return Error::quota_exceeded;
    const auto error = runtime_.postInput(contact.down(event.generation));
    if (error != Error::ok)
        return error;
    if (event.kind == InputKind::touch_move) {
        contact.forwarded = true;
        navigationContact_ = contact;
    }
    // A small out-and-back gesture may cross a button edge even when it
    // stays inside the Home tap threshold. Replay its bounds with the sample.
    MoveBounds moves{event.x, event.y};
    if (contact.left != NavigationContact::Outside) {
        MoveBounds deferred{contact.x, contact.y};
        deferred.minX -= contact.left;
        deferred.maxX += contact.right;
        deferred.minY -= contact.above;
        deferred.maxY += contact.below;
        deferred.minSum -= contact.sumLow;
        deferred.maxSum += contact.sumHigh;
        deferred.minDiff -= contact.diffLow;
        deferred.maxDiff += contact.diffHigh;
        moves.include(deferred);
    }
    return runtime_.queueInput(event, moves);
}
} // namespace flint
