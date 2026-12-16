#include <algorithm>
#include <array>
#include <cstdlib>
#include <flint/resources.h>
#include <iostream>
#include <string_view>
#include <vector>
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
struct MemorySource {
    Bytes bytes;
    size_t reads{}, readBytes{}, bitmapReads{};
    uint32_t bitmapBegin{}, bitmapEnd{};
    Source source() {
        return {this, uint32_t(bytes.size()),
            [](void *context, uint32_t offset, std::span<uint8_t> out) {
                auto &s = *static_cast<MemorySource *>(context);
                if (offset > s.bytes.size() || out.size() > s.bytes.size() - offset)
                    return false;
                ++s.reads;
                s.readBytes += out.size();
                if (offset < s.bitmapEnd && offset + out.size() > s.bitmapBegin)
                    ++s.bitmapReads;
                std::copy_n(s.bytes.data() + offset, out.size(), out.data());
                return true;
            }};
    }
    void reset() {
        reads = readBytes = bitmapReads = 0;
    }
};
static void checkRoundedFill() {
    using namespace FlintRender;
    constexpr int width = 29, height = 21;
    constexpr uint16_t ink = 0x1da7, background = 0x745e;
    constexpr Bounds shapes[] = {{0, 0, 28, 20}, {1, 2, 17, 17}, {-5, -6, 23, 21},
        {8, 4, 25, 24}, {5, 8, 1, 6}, {9, 2, 8, 0}, {0, 0, 640, 640}};
    constexpr Bounds clips[] = {{0, 0, width, height}, {-2, 2, 14, 16}, {10, 8, 9, 5},
        {19, 15, 17, 12}, {0, 0, 1, 1}, {27, 0, 1, 19}, {20, 14, 0, 2}};
    std::array<uint16_t, width * height> pixels;
    for (const bool swapped : {false, true})
        for (const auto &box : shapes)
            for (const auto &clip : clips)
                for (int radius : {0, 1, 2, 3, 5, 8, 10, 65535}) {
                    pixels.fill(background);
                    Canvas canvas(pixels.data(), width, height, swapped);
                    canvas.clip = clip;
                    canvas.fill(box.x, box.y, box.w, box.h, ink, radius);
                    const int r = std::min({radius, box.w / 2, box.h / 2});
                    for (int y = 0; y < height; ++y)
                        for (int x = 0; x < width; ++x) {
                            const int u = x - box.x, v = y - box.y;
                            const int dx = std::max(0, r - 1 - std::min(u, box.w - 1 - u));
                            const int dy = std::max(0, r - 1 - std::min(v, box.h - 1 - v));
                            const bool covered = x >= clip.x && x < clip.x + clip.w &&
                                y >= clip.y && y < clip.y + clip.h && u >= 0 && u < box.w &&
                                v >= 0 && v < box.h && (!r || dx * dx + dy * dy < r * r);
                            CHECK(pixels[y * width + x] ==
                                (covered ? (swapped ? swap(ink) : ink) : background));
                        }
                }
}
static void checkGlyphSpans() {
    using namespace FlintRender;
    constexpr int width = 85, height = 70;
    constexpr uint16_t ink = 0x953a;
    constexpr Bounds clips[] = {{0, 0, width, height}, {-5, 1, 17, 65}, {1, 24, 65, 1},
        {12, 14, 24, 22}, {78, 60, 26, 26}, {21, 10, 0, 14}};
    struct Label {
        std::string_view text;
        Font font;
        int x, baseline;
        bool center;
    };
    constexpr Label labels[] = {{"FlinT", Brand, 34, 35, true},
        {"Длинный текст", Body, -7, 23, false}, {"18:29", TimeLarge, 43, 66, true},
        {"23.5 °C", TimeCompact, 30, 47, false}, {"Hidden", Body, 0, -4, false}};
    std::vector<uint16_t> actual(width * height), expected(width * height);
    const auto reference = [&](Canvas &canvas, const Label &label, const uint8_t *data) {
        int x = label.x;
        if (label.center)
            x -= textWidth(label.font, data, label.text.size()) / 2;
        for (size_t i = 0; i < label.text.size();) {
            const auto character = glyph(label.font, nextCodepoint(data, label.text.size(), i));
            for (int yy = 0; yy < character.height; ++yy)
                for (int xx = 0; xx < character.width; ++xx) {
                    const int px = x + character.left + xx;
                    const int py = label.baseline - character.ascent + yy;
                    if (px < 0 || py < 0 || px >= width || py >= height)
                        continue;
                    const unsigned a = character.alpha[yy * character.width + xx];
                    const auto background = canvas.get(px, py);
                    const auto blend = [&](unsigned shift, unsigned mask) {
                        return ((((ink >> shift) & mask) * a +
                                    ((background >> shift) & mask) * (255 - a) + 127) /
                                   255)
                            << shift;
                    };
                    canvas.pixel(px, py, uint16_t(blend(11, 31) | blend(5, 63) | blend(0, 31)));
                }
            x += character.advance;
        }
    };
    for (const bool swapped : {false, true})
        for (const auto &clip : clips)
            for (const auto &label : labels) {
                for (size_t i = 0; i < actual.size(); ++i)
                    actual[i] = expected[i] = uint16_t(i * 313u);
                Canvas canvas(actual.data(), width, height, swapped);
                Canvas sample(expected.data(), width, height, swapped);
                canvas.clip = sample.clip = clip;
                const auto *data = reinterpret_cast<const uint8_t *>(label.text.data());
                canvas.label(label.x, label.baseline, data, label.text.size(), ink, label.font,
                    label.center);
                reference(sample, label, data);
                CHECK(actual == expected);
            }
}
int main() {
    checkRoundedFill();
    checkGlyphSpans();
    Writer font;
    font.n(0x46474c46);
    font.n(2, 2);
    font.n(0, 2);
    font.n(0);
    for (const char cp : {'A', 'B'}) {
        font.n(cp);
        font.n(2, 2);
        font.n(3, 2);
        font.n(uint16_t(-1), 2);
        font.n(3, 2);
        font.n(3, 2);
        font.n(0, 2);
        font.n(cp == 'A' ? 60 : 66);
        font.n(6);
    }
    for (int i = 0; i < 12; ++i)
        font.n(255, 1);
    Writer image;
    image.n(0x4d494c46);
    image.n(2, 1);
    image.n(3, 1);
    image.n(8, 2);
    image.n(8, 2);
    image.n(0, 2);
    image.n(0);
    for (unsigned i = 0; i < 64; ++i) {
        image.n(i + 1, 2);
        image.n(255, 1);
    }
    struct SectionData {
        uint32_t id;
        Section type;
        Bytes data;
    };
    std::vector<SectionData> sections{{1, Section::manifest, {0}},
        {4, Section::resource, font.data}, {5, Section::resource, image.data}};
    for (unsigned id = 6; id < 50; ++id)
        sections.push_back({id, Section::resource, {uint8_t(id)}});
    Writer packageBytes;
    packageBytes.raw(PackageMagic);
    packageBytes.n(PackageVersion, 2);
    packageBytes.n(HeaderSize, 2);
    packageBytes.n(ContractRevision);
    uint32_t offset = HeaderSize + sections.size() * EntrySize;
    uint32_t total = offset;
    for (const auto &s : sections)
        total += s.data.size();
    packageBytes.n(total);
    packageBytes.n(sections.size());
    packageBytes.n(HeaderSize);
    packageBytes.n(0);
    for (int i = 0; i < 32; ++i)
        packageBytes.n(0, 1);
    MemorySource source;
    for (const auto &s : sections) {
        packageBytes.n(s.id);
        packageBytes.n(uint16_t(s.type), 2);
        packageBytes.n(0, 2);
        packageBytes.n(offset);
        packageBytes.n(s.data.size());
        packageBytes.n(0);
        packageBytes.n(0);
        if (s.id == 4) {
            source.bitmapBegin = offset + 60;
            source.bitmapEnd = offset + 72;
        }
        offset += s.data.size();
    }
    for (const auto &s : sections)
        packageBytes.raw(s.data);
    Sha256 hash;
    hash.update(packageBytes.data);
    const auto digest = hash.finish();
    std::copy(digest.begin(), digest.end(), packageBytes.data.begin() + 32);
    source.bytes = std::move(packageBytes.data);
    Package package;
    CHECK(package.open(source.source()) == Error::ok);
    ResourceManager resources;
    resources.bind(&package);
    // More than 32 distinct sections must remain accessible after cache eviction.
    const auto firstHandle = resources.handle(4);
    for (const auto &s : sections) {
        Entry e;
        CHECK(resources.find(s.id, e) == Error::ok);
    }
    std::array<uint8_t, 4> header{};
    CHECK(resources.read(firstHandle, 0, header) == Error::ok);
    CHECK(u32(header.data()) == 0x46474c46);
    Entry e;
    CHECK(resources.find(5, e) == Error::ok);
    std::vector<uint16_t> pixels(8 * 8, 0xbeef);
    FlintRender::Canvas canvas(pixels.data(), 8, 8);
    FlintRender::Op op;
    op.kind = FlintRender::ResourceImage;
    op.extra = 5;
    op.w = op.h = 8;
    canvas.clip = {2, 3, 3, 2};
    source.reset();
    resources.image(canvas, op);
    CHECK(resources.decoder().validate() == Error::invalid_state);
    CHECK(source.readBytes == 16 + 3 * 2 * 3 && source.reads == 3);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
            CHECK(
                pixels[y * 8 + x] == (x >= 2 && x < 5 && y >= 3 && y < 5 ? y * 8 + x + 1 : 0xbeef));
    // Clipping also respects negative image origins and the framebuffer edges.
    std::fill(pixels.begin(), pixels.end(), 0xbeef);
    canvas.clip = {-3, -3, 5, 5};
    op.x = op.y = -2;
    resources.image(canvas, op);
    CHECK(pixels[0] == 19 && pixels[9] == 28 && pixels[2] == 0xbeef);
    // Catalog indices must never be interpreted as foreground resource IDs.
    op.kind = FlintRender::CatalogIcon;
    op.x = op.y = 0;
    op.color = 0x1234;
    resources.image(canvas, op);
    CHECK(pixels[0] == 0x1234);
    // Layout and centering must not read glyph bitmaps.
    source.reset();
    CHECK(resources.metrics(4, 'A').valid);
    CHECK(source.bitmapReads == 0);
    source.reset();
    CHECK(resources.metrics(4, 'A').advance == 3 && source.reads == 0);
    CHECK(resources.glyph(4, 'A').alpha != nullptr);
    CHECK(source.bitmapReads == 1 && source.readBytes == 6);
    FlintRender::resourceContext = &resources;
    FlintRender::resourceMetrics = [](void *p, unsigned f, uint32_t cp) {
        return static_cast<ResourceManager *>(p)->metrics(f, cp);
    };
    FlintRender::resourceGlyph = [](void *p, unsigned f, uint32_t cp) {
        return static_cast<ResourceManager *>(p)->glyph(f, cp);
    };
    FlintRender::Scene before;
    FlintRender::rect(before, 0, 0, 280, 240, 0);
    op = {};
    op.kind = FlintRender::Text;
    op.font = 4;
    op.x = 10;
    op.y = 10;
    op.extra = 1;
    resources.textBounds(op, reinterpret_cast<const uint8_t *>("A"), 1);
    before.add(op, "A", 1);
    auto after = before;
    after.data[0] = 'B';
    resources.textBounds(after.ops[1], after.data, 1);
    const auto dirty = FlintRender::dirty(before, after);
    CHECK(dirty.x == 8 && dirty.y == 7 && dirty.w == 2 && dirty.h == 3);
    source.reset();
    canvas.clip = {0, 0, 8, 8};
    canvas.label(4, 4, reinterpret_cast<const uint8_t *>("AAA"), 3, 0xffff, 4, true);
    CHECK(source.bitmapReads == 3); // One bitmap per drawn character, none for measuring.
    CHECK(FlintRender::textWidth(4, reinterpret_cast<const uint8_t *>("?"), 1) > 0);
    FlintRender::resourceContext = nullptr;
    FlintRender::resourceMetrics = nullptr;
    FlintRender::resourceGlyph = nullptr;
    resources.bind(&package);
    CHECK(resources.read(firstHandle, 0, header) == Error::stale_handle);
    source.reset();
    CHECK(resources.metrics(4, 'A').valid && source.reads > 0);
    std::cout << "Resource clipping, bounded cache eviction, glyph I/O and text bounds: passed\n";
}
