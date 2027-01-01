#pragma once
#include "app_api.h"
#include "manifest.h"
#include <cstdio>
#include <functional>
#include <memory>
#include <utility>
#include <vector>
namespace flint {
struct File {
private:
    friend class PackageManager;
    enum class Buffer { normal, none, readAhead };
    bool openImpl(const std::string &path, Buffer buffer);
    std::array<int64_t, 5> version_{};

public:
    FILE *handle{};
    uint32_t size{};
    File() = default;
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    File(File &&other) noexcept
        : version_(other.version_), handle(std::exchange(other.handle, nullptr)),
          size(std::exchange(other.size, 0)) {}
    File &operator=(File &&other) noexcept {
        if (this != &other) {
            close();
            handle = std::exchange(other.handle, nullptr);
            size = std::exchange(other.size, 0);
            version_ = other.version_;
        }
        return *this;
    }
    ~File() {
        close();
    }
    bool open(const std::string &path, bool buffered = true);
    void close();
    Source source();
    bool unchanged() const;
    // For an exclusively owned filesystem whose rename requires closing the source.
    bool reopenMoved(const std::string &path);
    // Refresh rename-only ctime changes on an already verified, still-open object.
    bool refreshAfterRename();
    bool sameObject(const File &other) const;
};
struct Installed {
    Manifest manifest;
    std::string path;
    bool factory{};
};
// Owner-thread operation; it must not outlive the PackageManager that created it.
class PreparedInstall {
    friend class PackageManager;
    friend class Runtime;
    friend class Core;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit PreparedInstall(std::unique_ptr<Impl> impl);
    File &file();
    Package &package();
    Manifest releaseManifest();
    bool committed() const;

public:
    ~PreparedInstall();
    Error advance(uint32_t byteBudget);
    bool ready() const;
    // Once publication starts, finish it even if the initiating session disconnects.
    bool publishing() const;
    uint32_t verifiedBytes() const;
    uint32_t size() const;
    const Manifest &manifest() const;
};
class PackageManager {
    std::string root_, factory_;
    MemoryBudget available_;
    uint64_t capabilities_;
    uint64_t revision_{};
    bool requireFactory_{};
    bool renameOpenFiles_{true};
    bool readOnlyFactory_{};
    // Match the bounded ID protection table used by the ordered catalog walk.
    static constexpr size_t MaxFactoryIds = 32;
    struct FactoryHint {
        // Store the directory entry only. Most factory filenames fit inline.
        std::string id, name;
        unsigned roles{};
    };
    // Positive hints only. The selected package is always reopened and revalidated.
    mutable std::vector<FactoryHint> factoryHints_;
    mutable bool factoryWithoutServices_{};
    mutable uint64_t serviceRevision_{UINT64_MAX};
    mutable size_t serviceCount_{};
    void walk(const std::function<bool(const Installed &)> &visitor, bool servicesOnly) const;
    Error inspectOpened(const std::string &path, Manifest &manifest, File &file, Package &package,
        bool readAhead = false) const;

public:
    PackageManager(std::string root, std::string factory, MemoryBudget available,
        uint64_t capabilities, bool requireFactory = false, bool renameOpenFiles = true,
        bool readOnlyFactory = false)
        : root_(std::move(root)), factory_(std::move(factory)), available_(available),
          capabilities_(capabilities), requireFactory_(requireFactory),
          renameOpenFiles_(renameOpenFiles), readOnlyFactory_(readOnlyFactory) {}
    // Changes only at catalog mutation boundaries; never caches authorization.
    uint64_t revision() const {
        return revision_;
    }
    // Replay committed removals before deleting their journal markers.
    Error begin(const std::function<Error(std::string_view)> &recoverRemoval = {});
    void visit(const std::function<bool(const Installed &)> &visitor) const;
    // True only after a complete walk of this revision on a read-only factory.
    bool catalogIndexed() const {
        return serviceRevision_ == revision_;
    }
    // Same catalog order and factory ID protection. No service grants or runtime state are cached.
    void visitServices(uint16_t first,
        const std::function<bool(const Installed &, const ComponentInfo &)> &visitor) const;
    std::vector<Installed> list() const;
    Error inspect(const std::string &path, Manifest &manifest) const;
    Error locate(std::string_view id, Installed &result) const;
    // Try an indexed factory ID or the first default provider for a role. On a miss
    // the caller must use the normal ordered search, including alternative providers.
    bool openKnownFactory(
        std::string_view id, Role role, Installed &result, File &file, Package &package) const;
    // Same call-scoped immutable file and validation result. No cached validation.
    Error locate(std::string_view id, Installed &result, File &file, Package &package) const;
    Error commit(const std::string &staging, std::string &installedId);
    Error prepareCommit(std::unique_ptr<PreparedInstall> &prepared,
        std::string_view transferHash = {}, uint32_t expectedSize = 0);
    Error commit(PreparedInstall &prepared, std::string &installedId);
    // One publication stage per call; completed becomes true only after atomic activation.
    Error advanceCommit(PreparedInstall &prepared, std::string &installedId, bool &completed);
    // A failed callback leaves the committed removal pending for begin().
    Error remove(std::string_view id, const std::function<Error()> &afterCommit = {});
    Error rollback(std::string_view id, const std::function<Error()> &beforePublish = {});
    std::string staging() const {
        return root_ + "/incoming.part";
    }
    std::string root() const {
        return root_;
    }
};
// Core supplies the installed namespace; applications cannot choose package identity.
Error privateStorage(const std::string &root, const Manifest &manifest, AppService operation,
    std::string_view key, std::string_view value, AppReply &reply);
bool writeAtomic(const std::string &path, std::span<const uint8_t> bytes);
std::string readText(const std::string &path, size_t max = 256);
} // namespace flint
