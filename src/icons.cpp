#include <flint/icons.h>
namespace flint {
namespace {
// Batch adjacent rows, including the gaps between horizontally clipped spans.
// The decoder owns the row and palette. No pixels survive the draw call.
struct IconRows {
    const Package::View &view;
    std::array<uint8_t, IconSize * 3 * 4> bytes; // 4 RGB565+A8, 12 INDEX8 or 24 A4 rows
    uint32_t stride{}, limit{}, begin{}, end{};
    explicit IconRows(const Package::View &source) : view(source) {}
    bool read(uint32_t offset, std::span<uint8_t> output) {
        if (!stride || output.size() > stride || output.size() > bytes.size())
            return view.read(offset, output) == Error::ok;
        if (offset > limit || output.size() > limit - offset)
            return false;
        if (offset < begin || offset + output.size() > end) {
            begin = offset;
            end = begin + std::min<uint32_t>(limit - begin, bytes.size());
            // Stop at the last complete span, never fetching the next row's prefix.
            if (output.size() < stride)
                end -= (end - begin - output.size()) % stride;
            if (view.read(begin, std::span(bytes).first(end - begin)) != Error::ok)
                return false;
        }
        std::copy_n(bytes.data() + (offset - begin), output.size(), output.data());
        return true;
    }
    Source source() {
        return {this, view.info().size, [](void *context, uint32_t offset, std::span<uint8_t> out) {
                    return static_cast<IconRows *>(context)->read(offset, out);
                }};
    }
};
} // namespace
void drawDefaultIcon(FlintRender::Canvas &canvas, const FlintRender::Op &op) {
    canvas.fill(op.x, op.y, op.w, op.h, op.color);
    const uint16_t ink = ((op.color >> 5) & 63) > 32 ? 0 : 0xffff;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            canvas.fill(op.x + 10 + x * 16, op.y + 10 + y * 16, 12, 12, ink, 2);
}
void IconCache::clearSlots(bool keepFactory) {
    bool invalidate = !keepFactory;
    for (auto &slot : slots_) {
        if (keepFactory && (slot.index == UINT32_MAX || (slot.factory && slot.valid)))
            continue;
        invalidate = true;
        slot.package.close();
        slot.file.close();
        slot.view = {};
        slot.index = UINT32_MAX;
        slot.valid = false;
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
bool IconCache::draw(PackageManager &packages, FlimDecoder &decoder, FlintRender::Canvas &canvas,
    const FlintRender::Op &op, uint64_t owner, bool themed, bool dark) {
    synchronize(packages.revision(), owner, themed, dark);
    if (!op.extra) {
        decoder.close();
        drawDefaultIcon(canvas, op);
        return false;
    }
    const uint32_t index = uint32_t(op.extra) - 1;
    Slot *found = nullptr;
    for (auto &slot : slots_)
        if (slot.index == index) {
            found = &slot;
            break;
        }
    bool mask = false;
    bool ready;
    if (found)
        ready = found->valid && found->file.unchanged();
    else {
        // A runtime change may leave holes between validated factory entries.
        for (unsigned i = 0; i < slots_.size(); ++i) {
            const auto candidate = (next_ + i) % slots_.size();
            if (slots_[candidate].index == UINT32_MAX) {
                next_ = candidate;
                break;
            }
        }
        found = &slots_[next_];
        next_ = (next_ + 1) % slots_.size();
        found->package.close();
        found->file.close();
        found->view = {};
        found->index = index;
        found->valid = false;
        const auto &location = resolve(packages, index);
        found->factory = location.factory;
        const auto id = selectIcon(location.icons, themed, dark);
        mask = themed && location.icons.mask;
        ready = id && found->file.open(location.path, false) &&
            found->package.open(found->file.source()) == Error::ok &&
            found->package.view(id, found->view) == Error::ok &&
            found->view.info().type == Section::resource;
    }
    IconRows rows(found->view);
    bool drawn = false;
    if (ready && decoder.open(rows.source()) == Error::ok) {
        const auto &info = decoder.info();
        if (info.width == IconSize && info.height == IconSize) {
            rows.stride = info.stride;
            rows.limit = found->view.info().size;
            if (!found->valid)
                found->valid =
                    (mask ? info.format == ImageFormat::a4 : info.format != ImageFormat::a4) &&
                    decoder.validate() == Error::ok && found->file.unchanged();
            const int bottom = std::min(canvas.height, canvas.clip.y + canvas.clip.h);
            const auto count = std::clamp(bottom - op.y, 0, int(IconSize));
            rows.limit = info.dataOffset + count * info.stride;
            drawn = found->valid && decoder.draw(canvas, op) == Error::ok;
        }
    }
    decoder.close();
    if (drawn)
        return false;
    const bool failed = found->valid;
    found->valid = false;
    found->package.close();
    found->file.close();
    // Opaque standard app tile also covers any partially rendered resource after an I/O error.
    drawDefaultIcon(canvas, op);
    if (failed)
        ++generation_;
    return failed;
}
} // namespace flint
