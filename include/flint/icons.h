#pragma once
#include "flim.h"
#include "storage.h"
namespace flint {
void drawDefaultIcon(FlintRender::Canvas &canvas, const FlintRender::Op &op);
inline bool launcherApp(const Installed &installed, const ComponentInfo &component) {
    return (component.type == Component::app || component.type == Component::watchface) &&
        !(installed.factory && installed.manifest.id == "system.clock") &&
        !(installed.factory && installed.manifest.id == "system.calendar" && component.id != "main") &&
        component.role != Role::launcher && installed.manifest.id != "system.boot" &&
        installed.manifest.id != "system.operations" && installed.manifest.id != "system.status";
}
// Six visible/recycled launcher cells. No decoded images or whole packages are cached.
class IconCache {
    struct Location {
        std::string path;
        IconResources icons;
        uint32_t index{UINT32_MAX};
        bool factory{};
    };
    struct Slot {
        File file;
        Package package;
        Package::View view;
        uint32_t index{UINT32_MAX};
        bool valid{}, factory{};
        void reset();
    };
    struct IconRows;
    std::array<Slot, 6> slots_;
    std::array<Location, 8> locations_;
    uint64_t revision_{UINT64_MAX}, owner_{}, generation_{};
    unsigned mode_{}, next_{};
    bool readOnlyFactory_{};
    void clearSlots(bool keepFactory = false);
    Slot *acquire(uint32_t index, bool allowEviction);
    const Location &resolve(PackageManager &packages, uint32_t index);

public:
    IconCache() = default;
    explicit IconCache(bool readOnlyFactory) : readOnlyFactory_(readOnlyFactory) {}
    void clear();
    // Zero-based launcherApp index from a visit of this catalog revision.
    void remember(uint64_t revision, uint32_t index, const Installed &installed);
    // Only for a committed preview of the same launcher. The next draw still
    // checks catalog revision, theme and open file metadata.
    void commitPreview(uint64_t previousOwner, uint64_t launcherOwner);
    void synchronize(uint64_t revision, uint64_t owner, bool themed, bool dark);
    // Attempt one remembered read-only factory icon (package <= 16 KiB). No walk, eviction or
    // negative cache entry on failure. Draw still checks file metadata on a hit.
    bool prewarm(uint64_t revision, FlimDecoder &decoder, uint32_t index, uint64_t owner,
        bool themed, bool dark);
    uint64_t generation() const {
        return generation_;
    }
    // True if a previously usable resource failed: request another scene so
    // its new generation forces a complete redraw after a clipped fallback.
    bool draw(PackageManager &packages, FlimDecoder &decoder, FlintRender::Canvas &canvas,
        const FlintRender::Op &op, uint64_t owner, bool themed, bool dark);
};
} // namespace flint
