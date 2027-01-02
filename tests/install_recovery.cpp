#include <cstdlib>
#include <filesystem>
#include <flint/core.h>
#include <fstream>
#include <iostream>
#include <iterator>

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

using namespace flint;
static constexpr auto Id = "example.counter";

static Bytes readPackage(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    return {std::istreambuf_iterator<char>(file), {}};
}

static void install(PackageManager &packages, const Bytes &bytes) {
    std::string id;
    CHECK(writeAtomic(packages.staging(), bytes));
    CHECK(packages.commit(packages.staging(), id) == Error::ok && id == Id);
}

static void checkLaunch(Core &core, uint32_t version, const Bytes &expected) {
    Installed result;
    CHECK(core.packages().locate(Id, result) == Error::ok);
    CHECK(!result.factory && result.manifest.version == version);
    CHECK(readPackage(result.path) == expected);
    CHECK(core.launch(Id, "main") == Error::ok);
    CHECK(core.runtime().manifest().version == version && core.runtime().scripted());
    core.runtime().stop();
}

static void checkObjects(PackageManager &packages, size_t expected) {
    size_t objects = 0;
    for (const auto &entry : std::filesystem::directory_iterator(packages.root()))
        if (entry.path().extension() == ".ignit")
            ++objects;
    CHECK(objects == expected);
}

int main(int argc, char **argv) {
    CHECK(argc == 10);
    const auto original = readPackage(argv[3]);
    const auto second = readPackage(argv[4]);
    const auto candidate = readPackage(argv[5]);
    const std::string_view operation = argv[6], mode = argv[9];
    const bool chain = operation == "chain";
    const bool update = operation == "update" || chain;
    const int step = std::stoi(argv[8]);
    CHECK(step >= 0 && step <= 4);
    Platform platform;
    platform.monotonic = [] { return uint64_t(1000); };
    platform.rename_open_files = std::string_view(argv[7]) == "open";
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    auto &packages = core.packages();
    const auto root = std::filesystem::path(packages.root());
    const auto previous = root / "example.counter.ref.previous";
    if (mode != "recover" && mode != "rollback") {
        if (update)
            install(packages, original);
        if (chain)
            install(packages, second);
        CHECK(writeAtomic(packages.staging(), candidate));
        std::unique_ptr<PreparedInstall> prepared;
        CHECK(packages.prepareCommit(prepared) == Error::ok);
        while (!prepared->ready())
            CHECK(prepared->advance(4096) == Error::ok);
        std::string id;
        bool completed = false;
        for (int i = 1; i <= step; ++i) {
            CHECK(packages.advanceCommit(*prepared, id, completed) == Error::ok);
            CHECK(completed == (i == 4));
        }
        if (mode == "interrupt") {
            // Bypass destructors, including those of the still-live publication and Core.
            std::_Exit(42);
        }
        CHECK(chain && step == 3);
        const auto revision = packages.revision();
        if (mode == "defer" || mode == "defer-now" || mode == "defer-restart") {
            // Force the housekeeping rename to fail after the real .ref switch.
            const auto saved = root / "saved-previous";
            std::filesystem::rename(previous, saved);
            CHECK(std::filesystem::create_directory(previous));
            CHECK(packages.advanceCommit(*prepared, id, completed) == Error::ok);
            CHECK(completed && id == Id && packages.revision() == revision + 1);
            checkLaunch(core, 3, candidate);
            if (mode == "defer-restart") {
                // Leave exactly the files present between the switch and the rename.
                CHECK(std::filesystem::remove(previous));
                std::filesystem::rename(saved, previous);
                std::_Exit(42);
            }
            prepared.reset();
            if (mode == "defer") {
                // An unreadable selector must not authorize collecting either generation.
                const auto current = root / "example.counter.ref";
                std::filesystem::rename(current, root / "saved-current");
                CHECK(std::filesystem::create_directory(current));
                CHECK(packages.begin() == Error::ok);
                checkObjects(packages, 3);
                CHECK(std::filesystem::remove(current));
                std::filesystem::rename(root / "saved-current", current);
                CHECK(packages.begin() == Error::ok);
                checkObjects(packages, 2);
            }
            CHECK(packages.rollback(Id) == Error::ok);
            checkLaunch(core, 2, second);
            CHECK(std::filesystem::remove(previous));
            CHECK(packages.begin() == Error::ok);
            checkObjects(packages, 1);
            return 0;
        }
        const auto blocked = root / "example.counter.ref.tmp";
        CHECK(std::filesystem::create_directory(blocked));
        CHECK(packages.advanceCommit(*prepared, id, completed) == Error::io_error);
        CHECK(!completed && id.empty() && packages.revision() == revision);
        CHECK(std::filesystem::remove(blocked));
        checkLaunch(core, 2, second);
        if (mode == "fail-restart")
            std::_Exit(42);
        if (mode == "retry") {
            prepared.reset();
            install(packages, candidate);
            checkLaunch(core, 3, candidate);
            CHECK(packages.rollback(Id) == Error::ok);
            checkLaunch(core, 2, second);
            return 0;
        }
        CHECK(mode == "fail");
        CHECK(packages.rollback(Id) == Error::ok);
        checkLaunch(core, 1, original);
        return 0;
    }

    CHECK(packages.begin() == Error::ok);
    if (step < 4) {
        if (chain)
            checkLaunch(core, 2, second);
        else if (update)
            checkLaunch(core, 1, original);
        else {
            Installed result;
            CHECK(packages.locate(Id, result) == Error::source_unavailable);
        }
        // The moved candidate is unreachable until the reference is published.
        checkObjects(packages, chain ? 2u : update ? 1u : 0u);
        if (mode == "rollback") {
            CHECK(chain && packages.rollback(Id) == Error::ok);
            checkLaunch(core, 1, original);
            return 0;
        }
        install(packages, candidate);
    }
    CHECK(mode == "recover");
    checkLaunch(core, chain ? 3 : 2, candidate);
    CHECK(packages.begin() == Error::ok);
    checkObjects(packages, update ? 2u : 1u);
    if (update) {
        CHECK(packages.rollback(Id) == Error::ok);
        checkLaunch(core, chain ? 2 : 1, chain ? second : original);
    } else
        CHECK(packages.rollback(Id) == Error::source_unavailable);
}
