#include <cstdlib>
#include <flint/core.h>
#include <new>
namespace flint {
Error Core::edgeInput(InputEvent event) {
    // Scripted faces own their controls outside the reserved right edge.
    if (!edge_ && runtime_.scripted() && (event.kind != InputKind::touch_down || event.x < 244))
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
    auto start = event;
    if (!edge_ && !runtime_.scripted()) {
        // A static face has no conflicting controls. Wait for intent before loading Apps.
        if (clockContact_ && clockContact_->generation != event.generation)
            clockContact_.reset();
        if (event.kind == InputKind::touch_cancel || event.kind == InputKind::focus_lost) {
            clockContact_.reset();
            return Error::ok;
        }
        if (event.kind == InputKind::touch_down && !clockContact_) {
            event.at = at;
            clockContact_ = event;
            return Error::ok;
        }
        if (!clockContact_ || clockContact_->pointer != event.pointer ||
            event.kind == InputKind::touch_down)
            return Error::ok;
        constexpr int threshold = 12;
        const int left = clockContact_->x - event.x;
        const int vertical = std::abs(event.y - clockContact_->y);
        if (left < threshold || left <= vertical) {
            if (event.kind == InputKind::touch_up || vertical >= threshold || left <= -threshold)
                clockContact_.reset();
            return Error::ok;
        }
        start = *clockContact_;
        clockContact_.reset();
        if (at < start.at)
            return Error::invalid_argument;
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
        Installed launcher;
        File file;
        Package package;
        if (packages_.locate("system.launcher", launcher, file, package) == Error::ok &&
            launcher.factory) {
            edge_->preview.availableMemory(platform_.available_memory);
            edge_->host = {this, {2, runtime_.consumerGeneration() + 1}, 0, false, false, true};
            edge_->preview.host({&edge_->host,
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
            edge_->ready =
                edge_->preview.launchValidated(file, package, std::move(launcher.manifest), "main",
                    platform_.memory, platform_.capabilities) == Error::ok;
        }
    }
    auto &edge = *edge_;
    if (event.kind == InputKind::touch_cancel || event.kind == InputKind::focus_lost) {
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
    if (event.kind == InputKind::touch_down) {
        if (edge.pointer >= 0)
            return Error::ok;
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
        edge.offset = std::clamp(edge.origin + int(event.x) - edge.startX, 0, 280);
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
bool Core::edgeTick() {
    if (!edge_)
        return false;
    if (runtime_.generation() != edge_->generation) {
        edge_.reset();
        return true;
    }
    auto &edge = *edge_;
    const auto at = platform_.monotonic();
    if (edge.settling && at >= edge.nextFrame) {
        const auto motion = settings_.find("reduce_motion");
        const bool reduced = motion != settings_.end() && motion->second == "1";
        const auto elapsed = at >= edge.started ? at - edge.started : 0;
        auto remaining =
            at >= edge.integratedAt ? std::min<uint64_t>(at - edge.integratedAt, 96) : 0;
        edge.integratedAt = at;
        // Catch up after a slow paint without a large, unstable integration step.
        // Critical spring with a 0.3 s response. At most 12 substeps per frame.
        while (remaining) {
            const int64_t step = std::min<uint64_t>(remaining, 8);
            remaining -= step;
            const auto acceleration = (-438649 * (edge.position - int64_t(edge.targetX) * 1000) -
                                          41888 * edge.springVelocity) /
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
        edge.nextFrame = at <= UINT64_MAX - 24 ? at + 24 : UINT64_MAX;
        const bool settled = std::abs(edge.position - int64_t(edge.targetX) * 1000) < 1000;
        if (reduced || settled || elapsed >= 1000) {
            const bool commit = edge.commit;
            const bool previewed = edge.targetRendered && platform_.read_only_factory;
            const auto previous = edge.generation;
            edge_.reset();
            if (commit) {
                const auto error = activateRole(Role::launcher);
                if (error != Error::ok)
                    notice("action_error", "", "error_" + std::to_string(unsigned(error)));
                else if (previewed && runtime_.manifest().id == "system.launcher" &&
                    runtime_.component().id == "main")
                    icons_.commitPreview(previous, runtime_.generation());
            }
            return true;
        }
    }
    const bool dirty = edge.dirty;
    edge.dirty = false;
    return dirty;
}
Error Core::edgeRender(FlintRender::Scene &scene) {
    auto &edge = *edge_;
    const auto &values = bindings();
    auto error = runtime_.render(values, edge.source);
    if (error != Error::ok)
        return error;
    // The preview never ticks. Only a change to its bindings requires another render.
    if (edge.ready && !edge.targetRendered)
        edge.targetRendered = edge.preview.render(values, edge.target) == Error::ok;
    if (!edge.targetRendered) {
        edge.target = {};
        FlintRender::rect(edge.target, 0, 0, 280, 240, 0xfffd);
        const auto title = locale_.find("launcher");
        FlintRender::text(edge.target, 140, 40,
            title == locale_.end() ? "Apps" : title->second.c_str(), 0xfffc, FlintRender::Body,
            true);
    }
    scene = {};
    scene.resourceRevision = std::max(edge.source.resourceRevision, edge.target.resourceRevision);
    bool sourceFits = edge.source.count + edge.target.count <= FlintRender::MaxOps &&
        edge.source.used + edge.target.used <= FlintRender::MaxData;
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
    for (unsigned i = 0; i < edge.target.count; ++i) {
        auto op = edge.target.ops[i];
        op.x += edge.offset;
        if (!scene.add(op, edge.target.data + op.offset, op.length))
            return Error::quota_exceeded;
    }
    return Error::ok;
}
} // namespace flint
