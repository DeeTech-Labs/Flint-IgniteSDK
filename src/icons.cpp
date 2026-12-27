#include <flint/icons.h>
namespace flint {
// Batch adjacent rows, including the gaps between horizontally clipped spans.
// The decoder owns the row and palette. No pixels survive the draw call.
struct IconCache::IconRows {
    Slot &slot;
    FlimDecoder &decoder;
    std::array<uint8_t, IconSize * 3 * 4> bytes; // 4 RGB565+A8, 12 INDEX8 or 24 A4 rows
    uint32_t stride{}, limit{}, begin{}, end{};
    IconRows(Slot &source, FlimDecoder &decoder) : slot(source), decoder(decoder) {}
    ~IconRows() {
        decoder.close();
    }
    bool read(uint32_t offset, std::span<uint8_t> output) {
        if (!stride || output.size() > stride || output.size() > bytes.size())
            return slot.view.read(offset, output) == Error::ok;
        if (offset > limit || output.size() > limit - offset)
            return false;
        if (offset < begin || offset + output.size() > end) {
            begin = offset;
            end = begin + std::min<uint32_t>(limit - begin, bytes.size());
            // Stop at the last complete span, never fetching the next row's prefix.
            if (output.size() < stride)
                end -= (end - begin - output.size()) % stride;
            if (slot.view.read(begin, std::span(bytes).first(end - begin)) != Error::ok)
                return false;
        }
        std::copy_n(bytes.data() + (offset - begin), output.size(), output.data());
        return true;
    }
    bool open() {
        limit = slot.view.info().size;
        const Source source{
            this, limit, [](void *context, uint32_t offset, std::span<uint8_t> out) {
                return static_cast<IconRows *>(context)->read(offset, out);
            }};
        if (decoder.open(source) != Error::ok)
            return false;
        const auto &info = decoder.info();
        stride = info.stride;
        return info.width == IconSize && info.height == IconSize;
    }
    bool load(uint32_t index, const Location &location, bool themed, bool dark,
        uint32_t maxBytes = MaxPackageBytes) {
        slot.index = index;
        slot.factory = location.factory;
        const auto id = selectIcon(location.icons, themed, dark);
        const bool mask = themed && location.icons.mask;
        slot.valid = id && slot.file.open(location.path, false) && slot.file.size <= maxBytes &&
            slot.package.open(slot.file.source()) == Error::ok &&
            slot.package.view(id, slot.view) == Error::ok &&
            slot.view.info().type == Section::resource && open() &&
            (decoder.info().format == ImageFormat::a4) == mask && decoder.validate() == Error::ok &&
            slot.file.unchanged();
        return slot.valid;
    }
};
void drawDefaultIcon(FlintRender::Canvas &canvas, const FlintRender::Op &op) {
    canvas.fill(op.x, op.y, op.w, op.h, op.color);
    const uint16_t ink = ((op.color >> 5) & 63) > 32 ? 0 : 0xffff;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            canvas.fill(op.x + 10 + x * 16, op.y + 10 + y * 16, 12, 12, ink, 2);
}
void IconCache::Slot::reset() {
    package.close();
    file.close();
    view = {};
    index = UINT32_MAX;
    valid = factory = false;
}
void IconCache::clearSlots(bool keepFactory) {
    bool invalidate = !keepFactory;
    for (auto &slot : slots_) {
        if (keepFactory && (slot.index == UINT32_MAX || (slot.factory && slot.valid)))
            continue;
        invalidate = true;
        slot.reset();
    }
    if (invalidate) {
        ++generation_;
        next_ = 0;
    }
}
void IconCache::clear() {
    clearSlots();
    locations_ = {};
    revision_ = UINT64_MAX;
}
void IconCache::remember(uint64_t revision, uint32_t index, const Installed &installed) {
    if (revision_ != revision) {
        clear();
        revision_ = revision;
    }
    auto &location = locations_[index % locations_.size()];
    location.path = installed.path;
    location.icons = installed.manifest.icons;
    location.index = index;
    location.factory = installed.factory;
}
const IconCache::Location &IconCache::resolve(PackageManager &packages, uint32_t index) {
    auto &location = locations_[index % locations_.size()];
    if (location.index != index) {
        // A direct renderer or a cold catalog may not have populated this window.
        // Resolve adjacent cells in the same visit, opening icon files only on draw.
        location = {};
        uint32_t current = 0;
        packages.visit([&](const Installed &installed) {
            for (const auto &component : installed.manifest.components) {
                if (!launcherApp(installed, component))
                    continue;
                if (current >= index)
                    remember(packages.revision(), current, installed);
                if (++current == index + locations_.size())
                    return false;
            }
            return true;
        });
    }
    return location;
}
void IconCache::commitPreview(uint64_t previousOwner, uint64_t launcherOwner) {
    if (owner_ != previousOwner)
        return;
    for (const auto &slot : slots_)
        if (slot.index != UINT32_MAX && !slot.valid)
            return; // Retry failed and missing resources on the normal cold path.
    owner_ = launcherOwner;
}
void IconCache::synchronize(uint64_t revision, uint64_t owner, bool themed, bool dark) {
    const unsigned mode = unsigned(themed) | (unsigned(dark) << 1);
    if (revision_ != revision) {
        clear();
        revision_ = revision;
    } else if (mode_ != mode)
        clearSlots();
    else if (owner_ != owner)
        clearSlots(readOnlyFactory_);
    mode_ = mode;
    owner_ = owner;
}
IconCache::Slot *IconCache::acquire(uint32_t index, bool allowEviction) {
    for (auto &slot : slots_)
        if (slot.index == index)
            return &slot;
    // A runtime change may leave holes between validated factory entries.
    unsigned chosen = next_;
    for (unsigned i = 0; i < slots_.size(); ++i) {
        const auto candidate = (next_ + i) % slots_.size();
        if (slots_[candidate].index == UINT32_MAX) {
            chosen = candidate;
            break;
        }
    }
    auto &slot = slots_[chosen];
    if (slot.index != UINT32_MAX) {
        if (!allowEviction)
            return nullptr;
        slot.reset();
    }
    next_ = (chosen + 1) % slots_.size();
    return &slot;
}
bool IconCache::prewarm(uint64_t revision, FlimDecoder &decoder, uint32_t index, uint64_t owner,
    bool themed, bool dark) {
    if (!readOnlyFactory_ || revision != revision_ || index == UINT32_MAX)
        return false;
    const auto &location = locations_[index % locations_.size()];
    if (location.index != index || !location.factory || !selectIcon(location.icons, themed, dark))
        return false;
    synchronize(revision, owner, themed, dark);
    auto *slot = acquire(index, false);
    if (!slot || slot->index == index)
        return slot && slot->valid && slot->factory;
    IconRows rows(*slot, decoder);
    // Bound the package digest work on the idle path. Draw uses the normal package limit.
    if (rows.load(index, location, themed, dark, 16 * 1024))
        return true;
    slot->reset(); // A transient failure must not prevent a later draw from retrying.
    return false;
}
bool IconCache::draw(PackageManager &packages, FlimDecoder &decoder, FlintRender::Canvas &canvas,
    const FlintRender::Op &op, uint64_t owner, bool themed, bool dark) {
    synchronize(packages.revision(), owner, themed, dark);
    if (!op.extra) {
        decoder.close();
        drawDefaultIcon(canvas, op);
        return false;
    }
    const uint32_t index = uint32_t(op.extra) - 1;
    auto &slot = *acquire(index, true);
    IconRows rows(slot, decoder);
    const bool ready = slot.index == index
        ? slot.valid && slot.file.unchanged() && rows.open()
        : rows.load(index, resolve(packages, index), themed, dark);
    if (ready) {
        const int bottom = std::min(canvas.height, canvas.clip.y + canvas.clip.h);
        const auto count = std::clamp(bottom - op.y, 0, int(IconSize));
        rows.limit = decoder.info().dataOffset + count * rows.stride;
        if (decoder.draw(canvas, op) == Error::ok)
            return false;
    }
    const bool failed = slot.valid;
    slot.reset();
    slot.index = index; // Cache a draw failure until the next invalidation.
    // Opaque standard app tile also covers any partially rendered resource after an I/O error.
    drawDefaultIcon(canvas, op);
    if (failed)
        ++generation_;
    return failed;
}
} // namespace flint
