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

int main(int argc, char **argv) {
    CHECK(argc == 9);
    const auto original = readPackage(argv[3]);
    const auto candidate = readPackage(argv[4]);
    const bool update = std::string_view(argv[5]) == "update";
    const int step = std::stoi(argv[7]);
    CHECK(step >= 1 && step <= 4);
    Platform platform;
    platform.monotonic = [] { return uint64_t(1000); };
    platform.rename_open_files = std::string_view(argv[6]) == "open";
    Core core(argv[1], argv[2], platform);
    CHECK(core.begin() == Error::ok);
    auto &packages = core.packages();
    if (std::string_view(argv[8]) == "interrupt") {
        if (update)
            install(packages, original);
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
        // Bypass destructors, including those of the still-live publication and Core.
        std::_Exit(42);
    }

    CHECK(std::string_view(argv[8]) == "recover");
    if (step < 4) {
        if (update)
            checkLaunch(core, 1, original);
        else {
            Installed result;
            CHECK(packages.locate(Id, result) == Error::source_unavailable);
        }
        // The moved candidate is unreachable until the reference is published.
        size_t objects = 0;
        for (const auto &entry : std::filesystem::directory_iterator(packages.root()))
            if (entry.path().extension() == ".ignit")
                ++objects;
        CHECK(objects == (update ? 1u : 0u));
        install(packages, candidate);
    }
    checkLaunch(core, 2, candidate);
    if (update) {
        CHECK(packages.rollback(Id) == Error::ok);
        checkLaunch(core, 1, original);
    } else
        CHECK(packages.rollback(Id) == Error::source_unavailable);
}
