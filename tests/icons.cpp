#include <chrono>
#include <filesystem>
#include <flint/icons.h>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
int main(int argc, char **argv) {
    CHECK(argc == 2);
    const std::filesystem::path root(argv[1]);
    PackageManager packages((root / "store").string(), (root / "factory").string(),
        {1024 * 1024, 1024 * 1024, 100000}, UINT64_MAX);
    CHECK(packages.begin() == Error::ok);
    IconCache cache;
    std::array<uint8_t, FlimDecoder::ScratchBytes> scratch{};
    FlimDecoder decoder(scratch);
    const auto install = [&](const char *name) {
        cache.clear(); // Core closes cached files before filesystem mutations too.
        packages.remove("test.icons");
        std::ifstream file(root / name, std::ios::binary);
        Bytes bytes{std::istreambuf_iterator<char>(file), {}};
        if (!writeAtomic(packages.staging(), bytes))
            return Error::io_error;
        std::string id;
        return packages.commit(packages.staging(), id);
    };
    std::array<uint16_t, 48 * 48> pixels;
    FlintRender::Canvas canvas(pixels.data(), 48, 48);
    FlintRender::Op op;
    op.kind = FlintRender::CatalogIcon;
    op.w = op.h = 48;
    op.extra = 1;
    op.color = 0xffff;
    uint64_t owner = 1;
    const auto paint = [&](bool themed = false, bool dark = false) {
        pixels.fill(0x1234);
        cache.draw(packages, decoder, canvas, op, owner, themed, dark);
        return canvas.get(0, 0);
    };
    const auto checkEdges = [&](bool themed, bool dark) {
        const auto full = pixels;
        // Rows 4..44 cross every batch size and leave a partial final batch.
        // Slide off both screen edges, down to a single visible column.
        canvas.clip = {0, 1, 48, 41};
        op.y = -3;
        for (int left : {-47, -3, 2, 47}) {
            op.x = left;
            paint(themed, dark);
            for (int y = 0; y < 48; ++y)
                for (int x = 0; x < 48; ++x) {
                    const int sx = x - left;
                    const bool visible = sx >= 0 && sx < 48 && y >= 1 && y < 42;
                    const auto expected = visible ? full[(y - op.y) * 48 + sx] : 0x1234;
                    if (canvas.get(x, y) != expected)
                        return false;
                }
        }
        op.x = op.y = 0;
        canvas.clip = {0, 0, 48, 48};
        return true;
    };
    CHECK(install("variants.ignit") == Error::ok);
    packages.visit([&](const Installed &installed) {
        cache.remember(packages.revision(), 0, installed);
        return false;
    });
    // Hide the catalog reference, leaving the package readable. Neither first draw
    // nor preview -> launcher or theme changes should need another catalog scan.
    const auto ref = root / "store" / "test.icons.ref";
    const auto offline = root / "store" / "test.icons.offline";
    std::filesystem::rename(ref, offline);
    CHECK(paint() == 0x07e0 && pixels.back() == 0x07e0);
    CHECK(checkEdges(false, false));
    const auto previewGeneration = cache.generation();
    cache.commitPreview(owner, owner + 1);
    ++owner;
    CHECK(paint() == 0x07e0 && cache.generation() == previewGeneration);
    cache.commitPreview(owner - 1, owner + 1); // Stale preview cannot transfer ownership.
    ++owner;
    CHECK(paint() == 0x07e0 && cache.generation() != previewGeneration);
    CHECK(paint(false, true) == 0x001f && pixels.back() == 0x001f);
    CHECK(checkEdges(false, true));
    canvas.clip = {0, 3, 48, 42};
    CHECK(paint(false, true) == 0x1234);
    for (int y = 0; y < 48; ++y) {
        const auto expected = y < 3 || y >= 45 ? 0x1234 : y % 5 == 1 ? 0xf800 : 0x001f;
        CHECK(canvas.get(0, y) == expected);
    }
    canvas.clip = {3, 4, 40, 41};
    CHECK(paint(false, true) == 0x1234 && canvas.get(42, 44) == 0x001f &&
        canvas.get(43, 44) == 0x1234 && canvas.get(42, 45) == 0x1234);
    canvas.clip = {0, 0, 48, 48};
    CHECK(paint(true, true) == 0xffff && paint(true, false) == 0xffff); // semantic mask tint
    CHECK(canvas.get(12, 12) == 0xffff); // fallback would draw contrasting ink
    CHECK(checkEdges(true, false));
    op.color = 0;
    CHECK(paint(true, false) == 0 && pixels.back() == 0 && canvas.get(12, 12) == 0);
    op.color = 0xffff;
    cache.clear();
    CHECK(paint() == 0xffff);
    std::filesystem::rename(offline, ref);
    // Without a priming visit the first miss resolves adjacent cells in one scan.
    cache.clear();
    CHECK(paint() == 0x07e0);
    std::filesystem::rename(ref, offline);
    op.extra = 2;
    CHECK(paint() == 0x07e0);
    op.extra = 1;
    std::filesystem::rename(offline, ref);
    {
        Installed user;
        CHECK(packages.locate("test.icons", user) == Error::ok && !user.factory);
        const Installed factory{user.manifest, (root / "variants.ignit").string(), true};
        const auto revision = packages.revision();
        // Make a reopen observable without renaming or modifying an open file.
        const auto hidePath = [&](IconCache &icons, uint32_t index, Installed app) {
            app.path += ".unavailable";
            icons.remember(revision, index, app);
        };
        cache.clear();
        cache.remember(revision, 0, factory);
        CHECK(!cache.prewarm(revision, decoder, 0, owner, false, false));
        CHECK(paint() == 0x07e0);
        hidePath(cache, 0, factory);
        ++owner;
        CHECK(paint() == 0xffff); // Default hosts reopen factory files too.

        IconCache immutable(true);
        const auto draw = [&](uint32_t index, bool dark = false) {
            auto icon = op;
            icon.extra = index + 1;
            pixels.fill(0x1234);
            immutable.draw(packages, decoder, canvas, icon, owner, false, dark);
            return canvas.get(0, 0);
        };
        immutable.remember(revision, 0, factory);
        immutable.remember(revision, 1, user);
        CHECK(draw(0) == 0x07e0);
        const auto generation = immutable.generation();
        hidePath(immutable, 0, factory);
        ++owner;
        CHECK(draw(0) == 0x07e0 && immutable.generation() == generation);
        CHECK(draw(1) == 0x07e0);
        hidePath(immutable, 1, user);
        ++owner;
        CHECK(draw(1) == 0xffff && immutable.generation() != generation);
        CHECK(draw(0) == 0x07e0); // The user miss must reuse a hole, not evict slot zero.
        immutable.remember(revision, 0, factory);
        CHECK(draw(0, true) == 0x001f); // A theme change reselects the factory variant.
        hidePath(immutable, 1, factory);
        CHECK(draw(1, true) == 0xffff);
        immutable.remember(revision, 1, factory);
        CHECK(draw(1, true) == 0xffff);
        ++owner;
        CHECK(draw(1, true) == 0x001f); // The next runtime retries failed factory entries.

        const auto warm = [&](uint32_t index, bool themed = false, bool dark = false) {
            return immutable.prewarm(revision, decoder, index, owner, themed, dark);
        };
        immutable.clear();
        immutable.remember(revision, 0, factory);
        immutable.remember(revision, 1, user);
        CHECK(!warm(1) && !warm(2) && !warm(UINT32_MAX));
        CHECK(!immutable.prewarm(revision + 1, decoder, 0, owner, false, false));
        CHECK(warm(0) && decoder.info().width == 0);
        hidePath(immutable, 0, factory);
        CHECK(warm(0)); // Already validated, no reopen.
        ++owner;
        CHECK(draw(0) == 0x07e0);
        immutable.remember(revision, 0, factory);
        CHECK(warm(0, false, true) && draw(0, true) == 0x001f);
#ifndef _WIN32
        CHECK(warm(0));
        const auto before = immutable.generation();
        const auto stamp = std::filesystem::last_write_time(factory.path);
        std::filesystem::last_write_time(factory.path, stamp + std::chrono::hours(1));
        CHECK(draw(0) == op.color && immutable.generation() != before);
        std::filesystem::last_write_time(factory.path, stamp);
#endif
        CHECK(warm(0, true));
        hidePath(immutable, 0, factory);
        pixels.fill(0x1234);
        immutable.draw(packages, decoder, canvas, op, owner, true, false);
        CHECK(canvas.get(12, 12) == op.color); // A4 tint, not the fallback tile.

        // A failed speculative read must leave the regular draw free to retry.
        immutable.clear();
        hidePath(immutable, 0, factory);
        CHECK(!warm(0));
        immutable.remember(revision, 0, factory);
        CHECK(draw(0) == 0x07e0);
        for (const auto name :
            {"integrity.ignit", "truncated.ignit", "bad-index.ignit", "bad-type.ignit"}) {
            auto invalid = factory;
            invalid.path = (root / name).string();
            invalid.manifest.icons = {103};
            immutable.remember(revision, 1, invalid);
            CHECK(!warm(1) && decoder.info().width == 0);
        }
        immutable.remember(revision, 1, factory);
        CHECK(draw(1) == 0x07e0);

        auto padded = factory;
        padded.path = (root / "limit.ignit").string();
        immutable.remember(revision, 2, padded);
        CHECK(std::filesystem::file_size(padded.path) == 16384 && warm(2));
        padded.path = (root / "over.ignit").string();
        immutable.remember(revision, 3, padded);
        CHECK(std::filesystem::file_size(padded.path) == 16385 && !warm(3));
        CHECK(draw(3) == 0x07e0); // The size cap applies only to speculative work.

        immutable.clear();
        for (unsigned i = 0; i < 6; ++i) {
            immutable.remember(revision, i, factory);
            CHECK(warm(i));
            hidePath(immutable, i, factory);
        }
        immutable.remember(revision, 6, factory);
        CHECK(!warm(6));
        for (unsigned i = 0; i < 6; ++i)
            CHECK(draw(i) == 0x07e0); // A full cache cannot lose a slot to prewarming.
    }
    CHECK(install("main.ignit") == Error::ok);
    CHECK(paint() == 0xf800 && paint(true, true) == 0xf800 && paint(false, true) == 0xf800);
    // Update without manually clearing: revision must invalidate a warm entry.
    {
        std::ifstream file(root / "updated.ignit", std::ios::binary);
        Bytes bytes{std::istreambuf_iterator<char>(file), {}};
        CHECK(writeAtomic(packages.staging(), bytes));
        std::string id;
        CHECK(packages.commit(packages.staging(), id) == Error::ok);
    }
    CHECK(paint() == 0x001f);
    cache.clear();
    CHECK(packages.remove("test.icons") == Error::ok);
    CHECK(paint() == 0xffff);   // cached missing resource becomes the standard tile
    canvas.clip = {0, 0, 1, 1}; // Invalid indices outside the clip must still trigger fallback.
    for (const auto name :
        {"missing.ignit", "truncated.ignit", "bad-index.ignit", "bad-type.ignit"}) {
        CHECK(install(name) == Error::ok);
        CHECK(paint() == 0xffff);
    }
    // Resource corruption with a broken package digest is rejected, not icon fallback.
    CHECK(install("integrity.ignit") == Error::integrity_failed);
    std::cout
        << "Icon variants, tint, fallback, installation/update/removal and integrity passed\n";
}
