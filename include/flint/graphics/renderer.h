#pragma once
#include "scene.h"

namespace FlintRender {
inline int32_t be32(const uint8_t *p) {
    return int32_t((uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]);
}
struct Glyph {
    int width = 0, height = 0, advance = 0, ascent = 0, left = 0;
    const uint8_t *alpha = nullptr;
};
struct GlyphMetrics {
    int width{}, height{}, advance{}, ascent{}, left{};
    bool valid{};
};
using MetricsResolver = GlyphMetrics (*)(void *, unsigned, uint32_t);
inline thread_local MetricsResolver resourceMetrics = nullptr;
const uint8_t *fontData(unsigned font);
uint32_t fontPixelOffset(unsigned font, unsigned index);
using GlyphResolver = Glyph (*)(void *, unsigned, uint32_t);
inline thread_local GlyphResolver resourceGlyph = nullptr;
inline thread_local void *resourceContext = nullptr;
inline Glyph glyph(unsigned font, uint32_t cp) {
    if (font >= 4) {
        auto result = resourceGlyph ? resourceGlyph(resourceContext, font, cp) : Glyph{};
        return result.alpha ? result : glyph(Body, '?');
    }
    const auto *data = fontData(font);
    const int n = be32(data);
    // Glyph metadata is sorted by codepoint; bitmap offsets live in flash.
    // No linear scan of all preceding glyphs and no heap/cache allocation.
    int low = 0, high = n;
    while (low < high) {
        const int mid = low + (high - low) / 2;
        const auto *p = data + 24 + mid * 28;
        const auto code = uint32_t(be32(p));
        if (code < cp)
            low = mid + 1;
        else if (code > cp)
            high = mid;
        else
            return Glyph{be32(p + 8), be32(p + 4), be32(p + 12), be32(p + 16), be32(p + 20),
                data + fontPixelOffset(font, mid)};
    }
    if (cp != '?')
        return glyph(Body, '?');
    return {};
}
inline uint32_t nextCodepoint(const uint8_t *text, size_t n, size_t &cursor) {
    const auto first = text[cursor++];
    if (first < 128)
        return first;
    const unsigned count = (first & 0xe0) == 0xc0 ? 2
        : (first & 0xf0) == 0xe0                  ? 3
        : (first & 0xf8) == 0xf0                  ? 4
                                                  : 0;
    if (!count || cursor + count - 1 > n)
        return '?';
    uint32_t cp = first & ((1u << (7 - count)) - 1);
    for (unsigned i = 1; i < count; ++i) {
        const auto c = text[cursor];
        if ((c & 0xc0) != 0x80)
            return '?';
        ++cursor;
        cp = (cp << 6) | (c & 63);
    }
    return cp;
}
inline GlyphMetrics metrics(unsigned font, uint32_t cp) {
    if (font >= 4 && resourceMetrics) {
        const auto result = resourceMetrics(resourceContext, font, cp);
        if (result.valid)
            return result;
        font = Body;
        cp = '?';
    }
    const auto g = glyph(font, cp);
    return {g.width, g.height, g.advance, g.ascent, g.left, g.alpha != nullptr};
}
inline int textWidth(unsigned font, const uint8_t *text, size_t n) {
    int w = 0;
    size_t i = 0;
    while (i < n)
        w += metrics(font, nextCodepoint(text, n, i)).advance;
    return w;
}
struct Bounds {
    int x = 0, y = 0, w = 0, h = 0;
};
inline Bounds bounds(const Scene &s, const Op &op) {
    if (op.kind == Text && (op.extra & TextBox))
        return {op.x, op.y, op.w, op.h};
    if (op.kind == Text && op.font >= 4) {
        if (op.inkW >= 0)
            return {op.x + op.inkX, op.y + op.inkY, op.inkW, op.inkH};
        return {0, 0, s.width, s.height};
    }
    if (op.kind == Text) {
        const int w = textWidth(op.font, s.data + op.offset, op.length);
        const auto *f = fontData(op.font);
        return {op.x - ((op.extra & TextCentered) ? w / 2 : 0) - 4, op.y - be32(f + 16) - 2, w + 8,
            be32(f + 16) + be32(f + 20) + 4};
    }
    return {op.x, op.y, op.w, op.h};
}
inline Bounds dirty(const Scene &a, const Scene &b) {
    if (a.width != b.width || a.height != b.height || a.count != b.count ||
        a.resourceRevision != b.resourceRevision)
        return {0, 0, b.width, b.height};
    Bounds result;
    bool any = false;
    for (int i = 0; i < b.count; ++i) {
        auto x = a.ops[i], y = b.ops[i];
        x.offset = y.offset = 0;
        if (x.kind == y.kind && x.font == y.font && x.x == y.x && x.y == y.y && x.w == y.w &&
            x.h == y.h && x.color == y.color && x.length == y.length && x.extra == y.extra &&
            x.inkX == y.inkX && x.inkY == y.inkY && x.inkW == y.inkW && x.inkH == y.inkH &&
            !memcmp(a.data + a.ops[i].offset, b.data + b.ops[i].offset, b.ops[i].length))
            continue;
        for (const auto r : {bounds(a, a.ops[i]), bounds(b, b.ops[i])}) {
            if (!any) {
                result = r;
                any = true;
            } else {
                const int endX = std::max(result.x + result.w, r.x + r.w),
                          endY = std::max(result.y + result.h, r.y + r.h);
                result.x = std::min(result.x, r.x);
                result.y = std::min(result.y, r.y);
                result.w = endX - result.x;
                result.h = endY - result.y;
            }
        }
    }
    const int endX = std::min(int(b.width), result.x + result.w),
              endY = std::min(int(b.height), result.y + result.h);
    result.x = std::max(0, result.x);
    result.y = std::max(0, result.y);
    result.w = std::max(0, endX - result.x);
    result.h = std::max(0, endY - result.y);
    return result;
}
class Canvas {
public:
    uint16_t *pixels;
    int width, height;
    bool swapped;
    Bounds clip;
    Canvas(uint16_t *p, int w, int h, bool byteSwapped = false)
        : pixels(p), width(w), height(h), swapped(byteSwapped), clip{0, 0, w, h} {}
    uint16_t get(int x, int y) const {
        auto c = pixels[y * width + x];
        return swapped ? swap(c) : c;
    }
    void pixel(int x, int y, uint16_t c) {
        if (x >= clip.x && y >= clip.y && x < clip.x + clip.w && y < clip.y + clip.h && x >= 0 &&
            y >= 0 && x < width && y < height)
            pixels[y * width + x] = swapped ? swap(c) : c;
    }
    void fill(int x, int y, int w, int h, uint16_t c, int r = 0) {
        const int startX = std::max({0, x, clip.x}),
                  endX = std::min({width, x + w, clip.x + clip.w});
        const int startY = std::max({0, y, clip.y}),
                  endY = std::min({height, y + h, clip.y + clip.h});
        if (startX >= endX || startY >= endY)
            return;
        const auto color = swapped ? swap(c) : c;
        r = std::min(r, std::min(w, h) / 2);
        if (r <= 1) {
            for (int yy = startY; yy < endY; ++yy)
                std::fill(pixels + yy * width + startX, pixels + yy * width + endX, color);
            return;
        }
        // Each row is one symmetric span. Ignore corner insets hidden by the clip
        // or so large that the entire visible row is outside the shape.
        const int minInset = std::min({r - 1, startX - x, x + w - endX});
        const int maxInset = std::min({r - 1, endX - x, x + w - startX});
        const auto square = [](int value) { return int64_t(value) * value; };
        int inset = minInset;
        for (int yy = startY; yy < endY; ++yy) {
            const int dy = std::max(y + r - 1 - yy, yy - (y + h - r));
            if (dy > 0) {
                // Follow the arc from the previous row, keeping dx^2 + dy^2 < r^2.
                const auto limit = square(r) - square(dy);
                while (inset < maxInset && square(r - 1 - inset) >= limit)
                    ++inset;
                while (inset > minInset && square(r - inset) < limit)
                    --inset;
            } else {
                inset = minInset;
            }
            const int left = std::max(startX, x + inset);
            const int right = std::min(endX, x + w - inset);
            if (left < right)
                std::fill(pixels + yy * width + left, pixels + yy * width + right, color);
        }
    }
    void label(int x, int baseline, const uint8_t *value, size_t n, uint16_t c, unsigned font,
        bool center) {
        const int left = std::max(0, clip.x), right = std::min(width, clip.x + clip.w);
        const int top = std::max(0, clip.y), bottom = std::min(height, clip.y + clip.h);
        if (left >= right || top >= bottom)
            return;
        if (center)
            x -= textWidth(font, value, n) / 2;
        const unsigned red = (c >> 11) & 31, green = (c >> 5) & 63, blue = c & 31;
        const auto color = swapped ? swap(c) : c;
        size_t i = 0;
        while (i < n) {
            const auto g = glyph(font, nextCodepoint(value, n, i));
            const int gx = x + g.left, gy = baseline - g.ascent;
            x += g.advance;
            const int startX = std::max(left, gx), endX = std::min(right, gx + g.width);
            const int startY = std::max(top, gy), endY = std::min(bottom, gy + g.height);
            if (startX >= endX)
                continue;
            for (int yy = startY; yy < endY; ++yy) {
                auto *pixel = pixels + yy * width + startX;
                const auto *alpha = g.alpha + (yy - gy) * g.width + (startX - gx);
                for (int xx = startX; xx < endX; ++xx, ++pixel, ++alpha) {
                    const unsigned a = *alpha;
                    if (a == 255) {
                        *pixel = color;
                    } else if (a) {
                        const auto bg = swapped ? swap(*pixel) : *pixel;
                        const unsigned inverse = 255 - a;
                        const unsigned r = (red * a + ((bg >> 11) & 31) * inverse + 127) / 255;
                        const unsigned mid = (green * a + ((bg >> 5) & 63) * inverse + 127) / 255;
                        const unsigned b = (blue * a + (bg & 31) * inverse + 127) / 255;
                        const uint16_t blended = uint16_t((r << 11) | (mid << 5) | b);
                        *pixel = swapped ? swap(blended) : blended;
                    }
                }
            }
        }
    }
};
using ImageResolver = void (*)(void *, Canvas &, const Op &);
inline thread_local ImageResolver resourceImage = nullptr;
// Opt-in text boxes use top-left coordinates. Free text retains its baseline API.
// Work and storage are bounded by MaxData; no allocation or extra scene ops.
inline void textBox(const Scene &s, Canvas &canvas, const Op &op) {
    const auto *value = s.data + op.offset;
    const size_t n = op.length;
    int ascent = 0, descent = 0;
    if (op.font < 4) {
        const auto *font = fontData(op.font);
        ascent = be32(font + 16);
        descent = be32(font + 20);
    } else {
        for (size_t i = 0; i < n;) {
            const auto cp = nextCodepoint(value, n, i);
            if (cp == '\n')
                continue;
            const auto m = metrics(op.font, cp);
            ascent = std::max(ascent, m.ascent);
            descent = std::max(descent, m.height - m.ascent);
        }
    }
    const int lineHeight = std::max(1, ascent + descent);
    const auto saved = canvas.clip;
    const int left = std::max(saved.x, int(op.x)), top = std::max(saved.y, int(op.y));
    const int right = std::min(saved.x + saved.w, int(op.x) + op.w);
    const int bottom = std::min(saved.y + saved.h, int(op.y) + op.h);
    canvas.clip = {left, top, std::max(0, right - left), std::max(0, bottom - top)};
    const bool wrap = op.extra & TextWrap, ellipsis = op.extra & TextEllipsis;
    size_t start = 0;
    for (int y = op.y; start < n && y + lineHeight <= int(op.y) + op.h; y += lineHeight) {
        size_t end = start, next = start, space = n;
        int width = 0;
        while (next < n) {
            const auto before = next;
            const auto cp = nextCodepoint(value, n, next);
            if (cp == '\n') {
                end = before;
                break;
            }
            const auto advance = metrics(op.font, cp).advance;
            if (wrap && width + advance > op.w) {
                if (before == start)
                    end = next; // One wide glyph: clip and still make progress.
                else if (space != n) {
                    end = space;
                    next = space + 1;
                } else {
                    end = before;
                    next = before;
                }
                break;
            }
            if (cp == ' ')
                space = before;
            width += advance;
            end = next;
        }
        while (end > start && value[end - 1] == ' ')
            --end;
        const bool more = next < n;
        const bool lastLine = !wrap || y + 2 * lineHeight > int(op.y) + op.h;
        const bool dots = (ellipsis || (wrap && lastLine && more)) &&
            (more || textWidth(op.font, value + start, end - start) > op.w);
        static constexpr uint8_t marker[]{0xe2, 0x80, 0xa6};
        const int markerWidth = dots ? textWidth(op.font, marker, sizeof(marker)) : 0;
        if (dots) {
            size_t cursor = start, fitted = start;
            int fittedWidth = 0;
            while (cursor < end) {
                const auto cp = nextCodepoint(value, end, cursor);
                const auto advance = metrics(op.font, cp).advance;
                if (fittedWidth + advance + markerWidth > op.w)
                    break;
                fittedWidth += advance;
                fitted = cursor;
            }
            end = fitted;
        }
        const int paintedWidth = textWidth(op.font, value + start, end - start) + markerWidth;
        const int x = op.x + ((op.extra & TextCentered) ? (op.w - paintedWidth) / 2 : 0);
        canvas.label(x, y + ascent, value + start, end - start, op.color, op.font, false);
        if (dots)
            canvas.label(x + paintedWidth - markerWidth, y + ascent, marker, sizeof(marker),
                op.color, op.font, false);
        if (!wrap)
            break;
        start = next;
        while (start < n && value[start] == ' ')
            ++start;
    }
    canvas.clip = saved;
}
inline void render(const Scene &s, Canvas &canvas) {
    for (int i = 0; i < s.count; ++i) {
        const auto &op = s.ops[i];
        const auto b = bounds(s, op);
        if (b.x + b.w <= canvas.clip.x || b.y + b.h <= canvas.clip.y ||
            b.x >= canvas.clip.x + canvas.clip.w || b.y >= canvas.clip.y + canvas.clip.h)
            continue;
        if (op.kind == Text && (op.extra & TextBox))
            textBox(s, canvas, op);
        else if (op.kind == Text)
            canvas.label(op.x, op.y, s.data + op.offset, op.length, op.color, op.font,
                (op.extra & TextCentered) != 0);
        else if (op.kind == Bitmap) {
            for (int bit = 0; bit < 256; ++bit)
                if (s.data[op.offset + bit / 8] & (0x80 >> (bit % 8)))
                    canvas.fill(op.x + (bit % 16) * op.extra, op.y + (bit / 16) * op.extra,
                        op.extra, op.extra, op.color);
        } else if (op.kind == ResourceImage || op.kind == CatalogIcon) {
            if (resourceImage)
                resourceImage(resourceContext, canvas, op);
        } else
            canvas.fill(op.x, op.y, op.w, op.h, op.color, op.kind == Rounded ? op.extra : 0);
    }
}
inline uint32_t pixelHash(const Canvas &canvas) {
    uint32_t h = 2166136261u;
    for (int y = 0; y < canvas.height; ++y)
        for (int x = 0; x < canvas.width; ++x) {
            const auto c = canvas.get(x, y);
            const uint8_t bytes[]{uint8_t(c >> 8), uint8_t(c)};
            h = hash(bytes, 2, h);
        }
    return h;
}
} // namespace FlintRender
