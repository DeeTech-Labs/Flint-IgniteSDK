#pragma once

#include <algorithm>
#include <charconv>
#include <flint/core.h>
#include <iostream>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace ignite {
// Host-only incremental rendering. Keep one previous scene and a persistent RGB565 surface.
class UiProfile {
    FlintRender::Scene previous_;
    std::vector<uint16_t> pixels_;
    uint64_t frames_{}, invalidations_{}, painted_{}, full_{}, dirtyPixels_{}, maxUpdatePixels_{};
    uint64_t sceneOps_{}, paintOps_{}, maxSceneOps_{};

    using Counters = std::map<std::string, uint64_t>;
    bool diagnostics(flint::Core &core, Counters &counters) const {
        flint::Session session{true, true, 1};
        const auto reply = core.handle({flint::Method::diagnostics, 1, false, {}}, session);
        flint::Reader reader{reply.payload};
        if (reader.n(2) != uint16_t(flint::Error::ok))
            return false;
        const auto count = reader.n(2);
        for (uint64_t i = 0; i < count && reader.valid; ++i) {
            const auto key = reader.text(80);
            const auto value = reader.text();
            if (!counters.contains(key))
                continue;
            uint64_t number{};
            const auto end = value.data() + value.size();
            const auto result = std::from_chars(value.data(), end, number);
            if (result.ec != std::errc{} || result.ptr != end)
                return false;
            counters.at(key) = number;
        }
        return reader.done() && counters.at("diagnostics_truncated") == 0 &&
            counters.at("scene_count") == frames_ && counters.at("paint_count") == painted_ &&
            std::none_of(counters.begin(), counters.end(),
                [](const auto &entry) { return entry.second == UINT64_MAX; });
    }

public:
    bool sample(flint::Core &core, bool invalidated) {
        FlintRender::Scene scene;
        if (core.scene(scene) != flint::Error::ok)
            return false;
        const FlintRender::Bounds screen{0, 0, scene.width, scene.height};
        if (!frames_)
            pixels_.resize(size_t(scene.width) * scene.height);
        else if (scene.width != previous_.width || scene.height != previous_.height)
            return false;
        const auto dirty = frames_ ? FlintRender::dirty(previous_, scene) : screen;
        const auto area = uint64_t(dirty.w) * dirty.h;
        if (frames_)
            maxUpdatePixels_ = std::max(maxUpdatePixels_, area);
        ++frames_;
        invalidations_ += invalidated;
        sceneOps_ += scene.count;
        maxSceneOps_ = std::max<uint64_t>(maxSceneOps_, scene.count);
        if (area) {
            FlintRender::Canvas canvas(pixels_.data(), scene.width, scene.height);
            canvas.clip = dirty;
            core.paint(scene, canvas);
            ++painted_;
            full_ += area == pixels_.size();
            dirtyPixels_ += area;
            // Count scene primitives intersecting the paint clip, not glyphs or pixel writes.
            for (unsigned i = 0; i < scene.count; ++i) {
                const auto b = FlintRender::bounds(scene, scene.ops[i]);
                if (b.x + b.w > dirty.x && b.y + b.h > dirty.y && b.x < dirty.x + dirty.w &&
                    b.y < dirty.y + dirty.h)
                    ++paintOps_;
            }
        }
        previous_ = scene;
        return true;
    }

    bool report(flint::Core &core, uint64_t interval, uint64_t stepMs, bool timings,
        std::optional<uint64_t> localSeconds, std::string_view locale) {
        Counters counters;
        for (const auto key :
            {"diagnostics_truncated", "scene_count", "paint_count", "logic_count", "scene_total_us",
                "scene_max_us", "paint_total_us", "paint_max_us", "logic_total_us", "logic_max_us",
                "runtime_resident_bytes", "runtime_native_heap_estimate",
                "runtime_native_peak_estimate", "lua_used_bytes", "lua_peak_bytes",
                "resource_read_count", "resource_read_bytes", "resource_read_errors"})
            counters.emplace(key, UINT64_MAX);
        if (!diagnostics(core, counters)) {
            std::cerr << "Incomplete or inconsistent Core profile diagnostics\n";
            return false;
        }
        counters.erase("diagnostics_truncated");
        const auto &runtime = core.runtime();
        FlintRender::Canvas canvas(pixels_.data(), previous_.width, previous_.height);
        // Both IDs are validated package identifiers (ASCII, no quotes or escapes).
        std::cout << "{\"id\":\"" << runtime.manifest().id << "\",\"component\":\""
                  << runtime.component().id << "\",\"version\":" << runtime.manifest().version
                  << ",\"scripted\":" << (runtime.scripted() ? "true" : "false")
                  << ",\"pixel_hash\":" << FlintRender::pixelHash(canvas)
                  << ",\"simulation\":{\"contract_revision\":" << flint::ContractRevision
                  << ",\"pointer_bytes\":" << sizeof(void *) << ",\"width\":" << canvas.width
                  << ",\"height\":" << canvas.height << ",\"frames\":" << frames_
                  << ",\"step_ms\":" << stepMs << ",\"press_every\":" << interval
                  << ",\"local_seconds\":"
                  << (localSeconds ? std::to_string(*localSeconds) : "null") << ",\"locale\":";
        if (locale.empty())
            std::cout << "null";
        else
            std::cout << '"' << locale << '"';
        std::cout << "},\"metrics\":{\"invalidated_frames\":" << invalidations_
                  << ",\"unchanged_frames\":" << frames_ - painted_ << ",\"full_frames\":" << full_
                  << ",\"dirty_pixels\":" << dirtyPixels_
                  << ",\"max_update_pixels\":" << maxUpdatePixels_ << ",\"scene_ops\":" << sceneOps_
                  << ",\"max_scene_ops\":" << maxSceneOps_ << ",\"paint_ops\":" << paintOps_;
        for (const auto &[key, value] : counters)
            if (timings || !key.ends_with("_us"))
                std::cout << ",\"" << key << "\":" << value;
        std::cout << "}}\n";
        return bool(std::cout);
    }
};
} // namespace ignite
