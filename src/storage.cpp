#include "private_storage.h"
#ifndef _WIN32
#include <dirent.h>
#else
#include <direct.h>
#include <fcntl.h>
#include <filesystem>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <algorithm>
#include <cerrno>
#include <flint/os.h>
#include <map>
#include <new>
#include <sys/stat.h>
namespace flint {
static int replaceFile(const char *source, const char *target) {
#ifdef _WIN32
    return MoveFileExA(source, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
#else
    return rename(source, target);
#endif
}

static std::array<int64_t, 5> fileVersion(const struct stat &status) {
    std::array<int64_t, 5> result{
        int64_t(status.st_size), int64_t(status.st_mtime), int64_t(status.st_ctime), 0, 0};
#if defined(__linux__)
    result[3] = status.st_mtim.tv_nsec;
    result[4] = status.st_ctim.tv_nsec;
#elif defined(__APPLE__)
    result[3] = status.st_mtimespec.tv_nsec;
    result[4] = status.st_ctimespec.tv_nsec;
#endif
    return result;
}
bool File::open(const std::string &path, bool buffered) {
    return openImpl(path, buffered ? Buffer::normal : Buffer::none);
}
bool File::openImpl(const std::string &path, Buffer buffer) {
    close();
#ifdef _WIN32
    // Keep a verified object open across an atomic rename. Disallow writers while
    // holding this read handle; ordinary fopen does not permit FILE_SHARE_DELETE.
    const auto native = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (native == INVALID_HANDLE_VALUE)
        return false;
    const auto descriptor =
        _open_osfhandle(reinterpret_cast<intptr_t>(native), _O_RDONLY | _O_BINARY);
    if (descriptor < 0) {
        CloseHandle(native);
        return false;
    }
    handle = _fdopen(descriptor, "rb");
    if (!handle) {
        _close(descriptor);
        return false;
    }
#else
    handle = fopen(path.c_str(), "rb");
    if (!handle)
        return false;
#endif
    // A full read buffer lets repeated section checks seek within a small factory package.
    // This is a hint. If libc declines it, validation still reads the file normally.
    if (buffer == Buffer::readAhead)
        std::setvbuf(handle, nullptr, _IOFBF, 8 * 1024);
    if (buffer == Buffer::none && setvbuf(handle, nullptr, _IONBF, 0)) {
        close();
        return false;
    }
    struct stat st{};
    if (fstat(fileno(handle), &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        uint64_t(st.st_size) > MaxPackageBytes) {
        close();
        return false;
    }
    size = st.st_size;
    version_ = fileVersion(st);
    return true;
}
bool File::unchanged() const {
    struct stat status{};
    return handle && !fstat(fileno(handle), &status) && fileVersion(status) == version_;
}
bool File::reopenMoved(const std::string &path) {
    const auto expected = version_;
    if (!open(path))
        return false;
    // Rename can change ctime; size and content mtime must remain unchanged.
    if (version_[0] != expected[0] || version_[1] != expected[1] || version_[3] != expected[3]) {
        close();
        return false;
    }
    return true;
}
bool File::refreshAfterRename() {
    struct stat status{};
    if (!handle || fstat(fileno(handle), &status))
        return false;
    const auto current = fileVersion(status);
    if (current[0] != version_[0] || current[1] != version_[1] || current[3] != version_[3])
        return false;
    version_ = current;
    return true;
}
bool File::sameObject(const File &other) const {
    if (!handle || !other.handle)
        return false;
#ifdef _WIN32
    BY_HANDLE_FILE_INFORMATION first{}, second{};
    return GetFileInformationByHandle(
               reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(handle))), &first) &&
        GetFileInformationByHandle(
            reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(other.handle))), &second) &&
        first.dwVolumeSerialNumber == second.dwVolumeSerialNumber &&
        first.nFileIndexHigh == second.nFileIndexHigh &&
        first.nFileIndexLow == second.nFileIndexLow;
#else
    struct stat first{}, second{};
    return !fstat(fileno(handle), &first) && !fstat(fileno(other.handle), &second) &&
        first.st_dev == second.st_dev && first.st_ino == second.st_ino;
#endif
}
void File::close() {
    if (handle)
        fclose(handle);
    handle = nullptr;
    size = 0;
}
Source File::source() {
    return {this, size, [](void *context, uint32_t offset, std::span<uint8_t> out) {
                auto &f = *static_cast<File *>(context);
                return f.handle && offset <= f.size && out.size() <= f.size - offset &&
                    fseek(f.handle, offset, SEEK_SET) == 0 &&
                    fread(out.data(), 1, out.size(), f.handle) == out.size();
            }};
}
PendingWrite::~PendingWrite() {
    if (!temporary_.empty())
        unlink(temporary_.c_str());
}
static Error writeTemporary(const std::string &temporary, std::span<const uint8_t> bytes) {
    FILE *file = fopen(temporary.c_str(), "wb");
    if (!file)
        return Error::io_error;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    if (fflush(file) || fsync(fileno(file)))
        ok = false;
    if (fclose(file))
        ok = false;
    if (!ok)
        unlink(temporary.c_str());
    return ok ? Error::ok : Error::io_error;
}
Error PendingWrite::prepare(const std::string &path, std::span<const uint8_t> bytes) {
    if (!temporary_.empty())
        return Error::invalid_state;
    auto temporary = path + ".tmp";
    const auto error = writeTemporary(temporary, bytes);
    if (error == Error::ok) {
        path_ = path;
        temporary_ = std::move(temporary);
    }
    return error;
}
Error PendingWrite::publish() {
    if (!temporary_.empty() && replaceFile(temporary_.c_str(), path_.c_str()))
        return Error::io_error;
    temporary_.clear();
    return Error::ok;
}
static Error publishAtomic(const std::string &path, std::span<const uint8_t> bytes,
    const std::function<Error()> &beforePublish) {
    PendingWrite write;
    auto result = write.prepare(path, bytes);
    if (result == Error::ok && beforePublish)
        result = beforePublish();
    return result == Error::ok ? write.publish() : result;
}
bool writeAtomic(const std::string &path, std::span<const uint8_t> bytes) {
    return publishAtomic(path, bytes, {}) == Error::ok;
}
std::string readText(const std::string &path, size_t max) {
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return {};
    std::string out(max + 1, '\0');
    auto size = fread(out.data(), 1, out.size(), file);
    fclose(file);
    if (size > max)
        return {};
    out.resize(size);
    return out;
}
static bool mkdirOne(const std::string &path) {
#ifdef _WIN32
    return _mkdir(path.c_str()) == 0 || errno == EEXIST;
#else
    return mkdir(path.c_str(), 0700) == 0 || errno == EEXIST;
#endif
}
static bool listFiles(
    const std::string &path, std::string_view suffix, std::vector<std::string> &result);

namespace {
struct ObjectReference {
    std::array<char, 71> bytes{}; // Read one extra byte to reject oversized references.
    size_t size{};

    bool read(const std::string &path, bool optional = false) {
        size = 0;
        FILE *file = fopen(path.c_str(), "rb");
        if (!file)
            return optional && errno == ENOENT;
        size = fread(bytes.data(), 1, bytes.size(), file);
        const bool failed = ferror(file);
        return fclose(file) == 0 && !failed;
    }
    std::string_view value() const {
        return {bytes.data(), size};
    }
};
} // namespace

static bool objectName(std::string_view name) {
    if (name.size() != 70 || !name.ends_with(".ignit"))
        return false;
    for (auto c : name.substr(0, 64))
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    return true;
}
// The digest in .ref selects the matching predecessor as well as the immutable object.
// Until that single switch, a staged predecessor cannot shadow the live rollback target.
static std::string stagedPrevious(const std::string &root, std::string_view object) {
    return root + "/" + std::string(object.substr(0, 64)) + ".r.tmp";
}
static bool previousPath(
    const std::string &root, const std::string &ref, std::string_view object, std::string &path) {
    if (objectName(object)) {
        path = stagedPrevious(root, object);
        struct stat st{};
        if (stat(path.c_str(), &st) == 0)
            return S_ISREG(st.st_mode);
        if (errno != ENOENT)
            return false;
    }
    path = ref + ".previous";
    return true;
}
static bool readReferences(const std::string &root, const std::string &ref,
    ObjectReference &current, ObjectReference &previous) {
    std::string path;
    return current.read(ref) && previousPath(root, ref, current.value(), path) &&
        previous.read(path, true);
}
static bool missingOrOversized(const std::string &path) {
    // File::open rejects missing and oversized objects. Other I/O failures are not
    // proof of corruption and must not authorize a rollback or replacement.
    struct stat metadata{};
    if (stat(path.c_str(), &metadata) != 0)
        return errno == ENOENT;
    return int64_t(metadata.st_size) > MaxPackageBytes;
}
static void collectObjects(const std::string &root, const std::vector<std::string> &refs) {
    // Cleanup is best-effort. Never delete objects based on an incomplete set of references.
    std::vector<std::string> objects;
    if (!listFiles(root, ".ignit", objects))
        return;
    // listFiles sorts the names. Track one bit per object without duplicating their strings.
    std::vector<bool> used(objects.size());
    for (const auto &ref : refs) {
        ObjectReference current, previous;
        if (!readReferences(root, root + "/" + ref, current, previous))
            return;
        for (const auto value : {current.value(), previous.value()}) {
            const auto found = std::lower_bound(objects.begin(), objects.end(), value);
            if (found != objects.end() && *found == value)
                used[found - objects.begin()] = true;
        }
    }
    for (size_t i = 0; i < objects.size(); ++i)
        if (!used[i] && objectName(objects[i]))
            unlink((root + "/" + objects[i]).c_str());
}
static Error finishRemoval(const std::string &root, const std::string &id) {
    const auto base = root + "/" + id;
    for (const auto &path : {root + "/app-" + id + ".kv", root + "/shared-" + id + ".bin",
             base + ".ref.previous", base + ".removing"})
        if (unlink(path.c_str()) && errno != ENOENT)
            return Error::io_error;
    return Error::ok;
}
Error PackageManager::begin(const std::function<Error(std::string_view)> &recoverRemoval) {
    factoryHints_.clear();
    factoryWithoutServices_ = false;
    ++revision_;
    std::vector<std::string> names;
    if (!mkdirOne(root_) || !listFiles(root_, ".removing", names))
        return Error::io_error;
    for (const auto &marker : names) {
        const auto id = marker.substr(0, marker.size() - 9);
        if (!identifier(id))
            continue;
        struct stat st{};
        if (stat((root_ + "/" + id + ".ref").c_str(), &st) == 0 || errno != ENOENT ||
            (recoverRemoval && recoverRemoval(id) != Error::ok) ||
            finishRemoval(root_, id) != Error::ok)
            return Error::io_error;
    }
    if (!listFiles(root_, ".ref", names))
        return Error::io_error;
    bool keepStaged = false;
    for (const auto &ref : names) {
        auto id = ref.substr(0, ref.size() - 4);
        if (!identifier(id))
            continue;
        auto path = root_ + "/" + ref;
        ObjectReference reference;
        if (!reference.read(path)) {
            keepStaged = true;
            continue; // An I/O error does not establish corruption or justify a rollback.
        }
        const std::string object(reference.value());
        std::string previousFile;
        if (!previousPath(root_, path, object, previousFile)) {
            keepStaged = true;
            continue;
        }
        // A process may have stopped after switching .ref but before folding the
        // selected predecessor into the normal .previous file.
        const auto canonical = path + ".previous";
        if (previousFile != canonical) {
            if (replaceFile(previousFile.c_str(), canonical.c_str()))
                keepStaged = true;
            else
                previousFile = canonical;
        }
        Manifest current;
        const auto status =
            objectName(object) ? inspect(root_ + "/" + object, current) : Error::invalid_package;
        // A firmware, capability or memory limit change is not evidence of storage corruption.
        // Keep both references and objects for explicit package upgrade or firmware recovery.
        if (status == Error::incompatible_contract || status == Error::not_supported ||
            status == Error::resource_exhausted)
            continue;
        if (status == Error::io_error && !missingOrOversized(root_ + "/" + object))
            continue;
        if (status != Error::ok || current.id != id) {
            if (!reference.read(previousFile, true))
                continue;
            const std::string previous(reference.value());
            Manifest backup;
            if (objectName(previous) && inspect(root_ + "/" + previous, backup) == Error::ok &&
                backup.id == id) {
                if (!writeAtomic(path,
                        {reinterpret_cast<const uint8_t *>(previous.data()), previous.size()}))
                    return Error::io_error;
            }
        }
    }
    collectObjects(root_, names);
    if (listFiles(root_, ".tmp", names))
        for (const auto &temporary : names)
            if (!keepStaged || !temporary.ends_with(".r.tmp"))
                unlink((root_ + "/" + temporary).c_str());
    return Error::ok;
}
Error PackageManager::inspect(const std::string &path, Manifest &m) const {
    File file;
    Package package;
    return inspectOpened(path, m, file, package);
}
Error PackageManager::inspectOpened(const std::string &path, Manifest &manifest, File &file,
    Package &package, bool readAhead) const {
    package.close();
    if (!file.openImpl(path, readAhead ? File::Buffer::readAhead : File::Buffer::normal))
        return Error::io_error;
    const auto error = package.open(file.source());
    return error == Error::ok ? validateApplication(package, manifest, available_, capabilities_)
                              : error;
}

static bool scan(const std::string &path, std::string_view suffix,
    const std::function<bool(const std::string &)> &visitor) {
#ifdef _WIN32
    std::error_code error;
    std::filesystem::directory_iterator it(path, error), end;
    while (!error && it != end) {
        const auto name = it->path().filename().string();
        if (name.size() > suffix.size() && name.ends_with(suffix) && !visitor(name))
            return false;
        it.increment(error);
    }
    return !error;
#else
    auto *directory = opendir(path.c_str());
    if (!directory)
        return false;
    bool complete = false;
    for (;;) {
        errno = 0;
        const auto *entry = readdir(directory);
        if (!entry) {
            complete = errno == 0;
            break;
        }
        const std::string name = entry->d_name;
        if (name.size() > suffix.size() && name.ends_with(suffix) && !visitor(name))
            break;
    }
    return closedir(directory) == 0 && complete;
#endif
}
void PackageManager::visit(const std::function<bool(const Installed &)> &visitor) const {
    walk(visitor, false);
}
void PackageManager::visitServices(uint16_t first,
    const std::function<bool(const Installed &, const ComponentInfo &)> &visitor) const {
    if (catalogIndexed() && first >= serviceCount_)
        return;
    size_t index = 0;
    walk(
        [&](const Installed &package) {
            for (const auto &component : package.manifest.components)
                if (component.type == Component::service && index++ >= first &&
                    !visitor(package, component))
                    return false;
            return true;
        },
        true);
}
void PackageManager::walk(
    const std::function<bool(const Installed &)> &visitor, bool servicesOnly) const {
    // Keep a bounded set of factory identities, not full manifests or package contents.
    std::array<std::string, MaxFactoryIds> protectedIds;
    size_t protectedCount = 0;
    bool complete = true;
    bool proceed = true;
    const auto revision = revision_;
    size_t services = 0;
    bool valid = readOnlyFactory_;
    const auto deliver = [&](const Installed &package) {
        if (valid)
            for (const auto &component : package.manifest.components)
                services += component.type == Component::service;
        return visitor(package);
    };
    bool indexFactory = readOnlyFactory_ && factoryHints_.empty();
    std::vector<FactoryHint> hints;
    // A complete, immutable factory with no services still protects all of its IDs.
    const bool skipFactory = servicesOnly && factoryWithoutServices_;
    if (skipFactory)
        for (const auto &hint : factoryHints_)
            protectedIds[protectedCount++] = hint.id;
    const bool scanned = skipFactory || scan(factory_, ".ignit", [&](const auto &name) {
        Manifest manifest;
        const auto path = factory_ + "/" + name;
        if (inspect(path, manifest) == Error::ok) {
            if (protectedCount < protectedIds.size())
                protectedIds[protectedCount++] = manifest.id;
            else
                complete = false;
            if (indexFactory && hints.size() < MaxFactoryIds) {
                unsigned roles{};
                for (const auto &component : manifest.components)
                    roles |= 1u << unsigned(component.role);
                // Avoid reserving the whole protection table for the stock factory.
                if (hints.empty())
                    hints.reserve(MaxFactoryIds / 2);
                hints.push_back({manifest.id, name, roles});
            }
            proceed = deliver({std::move(manifest), path, true});
        } else
            valid = indexFactory = false;
        return proceed;
    });
    if (!proceed) {
        return;
    }
    if (scanned && indexFactory) {
        factoryWithoutServices_ = !services && complete && hints.size() == protectedCount;
        factoryHints_ = std::move(hints);
    }
    const bool usersScanned = scan(root_, ".ref", [&](const auto &name) {
        const auto id = name.substr(0, name.size() - 4);
        if (!identifier(id)) {
            return true;
        }
        const auto object = readText(root_ + "/" + name);
        if (!objectName(object)) {
            valid = false;
            return true;
        }
        Manifest manifest;
        const auto path = root_ + "/" + object;
        if (inspect(path, manifest) != Error::ok || manifest.id != id) {
            valid = false;
            return true;
        }
        bool protectedId = std::find(protectedIds.begin(), protectedIds.begin() + protectedCount,
                               id) != protectedIds.begin() + protectedCount;
        if (!complete && !protectedId)
            scan(factory_, ".ignit", [&](const auto &factoryName) {
                Manifest factoryManifest;
                if (inspect(factory_ + "/" + factoryName, factoryManifest) == Error::ok &&
                    factoryManifest.id == id) {
                    protectedId = true;
                    return false;
                }
                return true;
            });
        return protectedId || deliver({std::move(manifest), path, false});
    });
    if (valid && scanned && complete && usersScanned && revision == revision_) {
        serviceCount_ = services;
        serviceRevision_ = revision;
    }
}
std::vector<Installed> PackageManager::list() const {
    std::vector<Installed> result;
    visit([&](const Installed &installed) {
        result.push_back(installed);
        return true;
    });
    return result;
}
bool PackageManager::openKnownFactory(
    std::string_view id, Role role, Installed &result, File &file, Package &package) const {
    if (!readOnlyFactory_ || role > Role::locale || (id.empty() && role == Role::none))
        return false;
    for (const auto &hint : factoryHints_) {
        if ((!id.empty() && hint.id != id) ||
            (role != Role::none && !(hint.roles & (1u << unsigned(role)))))
            continue;
        Manifest manifest;
        const bool readAhead = role == Role::launcher && hint.id == "system.launcher";
        auto path = factory_ + "/" + hint.name;
        if (inspectOpened(path, manifest, file, package, readAhead) == Error::ok &&
            manifest.id == hint.id &&
            (role == Role::none ||
                std::any_of(manifest.components.begin(), manifest.components.end(),
                    [&](const auto &component) { return component.role == role; }))) {
            result = {std::move(manifest), std::move(path), true};
            return true;
        }
        factoryHints_.clear();
        factoryWithoutServices_ = false;
        serviceRevision_ = UINT64_MAX;
        return false;
    }
    return false;
}
Error PackageManager::locate(std::string_view id, Installed &result) const {
    File file;
    Package package;
    return locate(id, result, file, package);
}
Error PackageManager::locate(
    std::string_view id, Installed &result, File &file, Package &package) const {
    if (!identifier(id)) {
        return Error::invalid_argument;
    }
    if (openKnownFactory(id, Role::none, result, file, package))
        return Error::ok;
    bool found = false;
    scan(factory_, ".ignit", [&](const auto &name) {
        Manifest manifest;
        const auto path = factory_ + "/" + name;
        if (inspectOpened(path, manifest, file, package) == Error::ok && manifest.id == id) {
            result = {std::move(manifest), path, true};
            found = true;
            return false;
        }
        return true;
    });
    if (found)
        return Error::ok;
    const auto object = readText(root_ + "/" + std::string(id) + ".ref");
    if (!objectName(object))
        return Error::source_unavailable;
    const auto path = root_ + "/" + object;
    Manifest manifest;
    const auto error = inspectOpened(path, manifest, file, package);
    if (error == Error::incompatible_contract || error == Error::not_supported)
        return error;
    if (error != Error::ok || manifest.id != id)
        return Error::source_unavailable;
    result = {std::move(manifest), path, false};
    return Error::ok;
}
namespace {
class DirectoryCursor {
    bool missing_{};
#ifdef _WIN32
    std::filesystem::directory_iterator current_, end_;
#else
    DIR *directory_{};
#endif
public:
    DirectoryCursor() = default;
    DirectoryCursor(const DirectoryCursor &) = delete;
    DirectoryCursor &operator=(const DirectoryCursor &) = delete;
    bool missing() const {
        return missing_;
    }
    ~DirectoryCursor() {
        close();
    }
    void close() {
#ifdef _WIN32
        current_ = {};
#else
        if (directory_)
            closedir(directory_);
        directory_ = nullptr;
#endif
    }
    Error open(const std::string &path) {
        close();
        missing_ = false;
#ifdef _WIN32
        std::error_code error;
        current_ = std::filesystem::directory_iterator(path, error);
        missing_ = error == std::errc::no_such_file_or_directory;
        return error ? Error::io_error : Error::ok;
#else
        directory_ = opendir(path.c_str());
        missing_ = !directory_ && errno == ENOENT;
        return directory_ ? Error::ok : Error::io_error;
#endif
    }
    Error next(std::string &name, bool &present) {
        present = false;
#ifdef _WIN32
        if (current_ == end_)
            return Error::ok;
        name = current_->path().filename().string();
        std::error_code error;
        current_.increment(error);
        if (error)
            return Error::io_error;
#else
        if (!directory_)
            return Error::invalid_state;
        errno = 0;
        const auto *entry = readdir(directory_);
        if (!entry)
            return errno ? Error::io_error : Error::ok;
        name = entry->d_name;
#endif
        present = true;
        return Error::ok;
    }
};
static std::string hexDigest(const std::array<uint8_t, 32> &digest) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const auto byte : digest) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}
} // namespace
static bool listFiles(
    const std::string &path, std::string_view suffix, std::vector<std::string> &result) {
    result.clear();
    DirectoryCursor directory;
    if (directory.open(path) != Error::ok)
        return false;
    std::string name;
    bool present = false;
    for (;;) {
        if (directory.next(name, present) != Error::ok)
            return false;
        if (!present)
            break;
        if (name.size() > suffix.size() && name.ends_with(suffix))
            result.push_back(name);
    }
    std::sort(result.begin(), result.end());
    return true;
}
struct PreparedInstall::Impl {
    enum class Phase {
        candidate_package,
        candidate_application,
        factory_next,
        factory_package,
        factory_application,
        current_open,
        current_package,
        current_application,
        collect_open,
        collect_next,
        collect_refs_open,
        collect_ref,
        collect_remove,
        ready
    };
    PackageManager *owner{};
    uint64_t revision{};
    MemoryBudget available{};
    uint64_t capabilities{};
    std::string root, factory, expectedHash, previousRef;
    File candidateFile, auxiliaryFile;
    Package candidatePackage, auxiliaryPackage;
    Manifest candidateManifest, auxiliaryManifest;
    PackageValidation candidateValidation, auxiliaryValidation;
    ApplicationValidation candidateApplication, auxiliaryApplication;
    DirectoryCursor directory, references;
    std::string garbage;
    unsigned publication{};
    uint32_t total{};
    Phase phase{Phase::candidate_package};
    Error error{Error::ok};
    bool committed{};
    bool consumed{};
    bool requireFactory{};
    void clearAuxiliary() {
        auxiliaryPackage.close();
        auxiliaryFile.close();
        auxiliaryManifest = {};
    }
    Error finishCurrent() {
        if (auxiliaryManifest.id == candidateManifest.id) {
            if (auxiliaryManifest.publisher != candidateManifest.publisher)
                return Error::permission_denied;
            if (candidateManifest.version <= auxiliaryManifest.version)
                return Error::incompatible_contract;
        }
        clearAuxiliary();
        phase = Phase::collect_open;
        return Error::ok;
    }
};
PreparedInstall::PreparedInstall(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
PreparedInstall::~PreparedInstall() = default;
bool PreparedInstall::ready() const {
    return !impl_->consumed && impl_->error == Error::ok && impl_->phase == Impl::Phase::ready;
}
bool PreparedInstall::publishing() const {
    return impl_->publication != 0;
}
bool PreparedInstall::committed() const {
    return impl_->committed && !impl_->consumed;
}
uint32_t PreparedInstall::size() const {
    return impl_->total;
}
uint32_t PreparedInstall::verifiedBytes() const {
    return impl_->candidateValidation.verifiedBytes();
}
const Manifest &PreparedInstall::manifest() const {
    return impl_->candidateManifest;
}
File &PreparedInstall::file() {
    return impl_->candidateFile;
}
Package &PreparedInstall::package() {
    return impl_->candidatePackage;
}
Manifest PreparedInstall::releaseManifest() {
    impl_->consumed = true;
    return std::move(impl_->candidateManifest);
}
Error PreparedInstall::advance(uint32_t budget) {
    auto &state = *impl_;
    using Phase = Impl::Phase;
    if (state.committed)
        return Error::invalid_state;
    if (state.error != Error::ok || state.phase == Phase::ready)
        return state.error;
    if (budget < EntrySize)
        return Error::invalid_argument;
    if (state.owner->revision() != state.revision)
        return state.error = Error::stale_handle;
    Error error = Error::ok;
    switch (state.phase) {
    case Phase::candidate_package:
        error = state.candidateValidation.advance(budget);
        if (error == Error::ok && state.candidateValidation.done()) {
            if (!state.expectedHash.empty() &&
                hexDigest(state.candidateValidation.transferDigest()) != state.expectedHash)
                return state.error = Error::integrity_failed;
            error = state.candidateApplication.begin(state.candidatePackage,
                state.candidateManifest, state.available, state.capabilities);
            state.phase = Phase::candidate_application;
        }
        break;
    case Phase::candidate_application:
        error = state.candidateApplication.advance(budget);
        if (error == Error::ok && state.candidateApplication.done()) {
            error = state.directory.open(state.factory);
            if (error != Error::ok && state.directory.missing() && !state.requireFactory) {
                error = Error::ok;
                state.phase = Phase::current_open;
            } else
                state.phase = Phase::factory_next;
        }
        break;
    case Phase::factory_next: {
        std::string name;
        bool present = false;
        error = state.directory.next(name, present);
        if (error != Error::ok)
            break;
        if (!present) {
            state.directory.close();
            state.phase = Phase::current_open;
        } else if (name.size() > 6 && name.ends_with(".ignit")) {
            state.clearAuxiliary();
            if (!state.auxiliaryFile.open(state.factory + "/" + name))
                return state.error = Error::io_error;
            error = state.auxiliaryValidation.begin(
                state.auxiliaryPackage, state.auxiliaryFile.source());
            state.phase = Phase::factory_package;
        }
        break;
    }
    case Phase::factory_package:
    case Phase::current_package: {
        const bool factory = state.phase == Phase::factory_package;
        error = state.auxiliaryValidation.advance(budget);
        if (error == Error::ok && state.auxiliaryValidation.done()) {
            // Read-only factory identities remain protected even when this model disables
            // optional background execution. This is metadata validation, never admission.
            error = state.auxiliaryApplication.begin(state.auxiliaryPackage,
                state.auxiliaryManifest, state.available,
                factory ? state.capabilities | CapBackground | CapComponentIpc
                        : state.capabilities);
            // A valid installed manifest still governs updates when this boot cannot
            // run its components. The candidate itself has already passed admission.
            if (!factory && error == Error::resource_exhausted &&
                !fits(state.auxiliaryManifest.budget, state.available))
                return state.error = state.finishCurrent();
            state.phase = factory ? Phase::factory_application : Phase::current_application;
        }
        // A broken user reference may be repaired; a broken read-only factory
        // catalog must not make protected identities available for replacement.
        if (error != Error::ok && error != Error::io_error && !factory) {
            state.clearAuxiliary();
            state.phase = Phase::collect_open;
            error = Error::ok;
        }
        break;
    }
    case Phase::factory_application:
    case Phase::current_application: {
        const bool factory = state.phase == Phase::factory_application;
        error = state.auxiliaryApplication.advance(budget);
        if (error != Error::ok && error != Error::io_error && !factory) {
            state.clearAuxiliary();
            state.phase = Phase::collect_open;
            error = Error::ok;
        } else if (error == Error::ok && state.auxiliaryApplication.done()) {
            if (!factory)
                return state.error = state.finishCurrent();
            if (state.auxiliaryManifest.id == state.candidateManifest.id)
                return state.error = Error::permission_denied;
            state.phase = Phase::factory_next;
            state.clearAuxiliary();
        }
        break;
    }
    case Phase::current_open: {
        struct stat st{};
        if (stat((state.root + "/" + state.candidateManifest.id + ".removing").c_str(), &st) == 0 ||
            errno != ENOENT)
            return state.error = Error::io_error;
        ObjectReference reference;
        if (!reference.read(state.root + "/" + state.candidateManifest.id + ".ref", true))
            return state.error = Error::io_error;
        state.previousRef = reference.value();
        if (!objectName(state.previousRef)) {
            state.phase = Phase::collect_open;
            break;
        }
        const auto path = state.root + "/" + state.previousRef;
        if (!state.auxiliaryFile.open(path)) {
            if (!missingOrOversized(path))
                return state.error = Error::io_error;
            state.phase = Phase::collect_open;
        } else {
            error = state.auxiliaryValidation.begin(
                state.auxiliaryPackage, state.auxiliaryFile.source());
            state.phase = Phase::current_package;
            if (error != Error::ok && error != Error::io_error) {
                state.clearAuxiliary();
                state.phase = Phase::collect_open;
                error = Error::ok;
            }
        }
        break;
    }
    case Phase::collect_open:
        error = state.directory.open(state.root);
        state.phase = Phase::collect_next;
        break;
    case Phase::collect_next: {
        bool present = false;
        error = state.directory.next(state.garbage, present);
        if (error == Error::ok && !present) {
            state.directory.close();
            state.phase = Phase::ready;
        } else if (error == Error::ok && objectName(state.garbage))
            state.phase = Phase::collect_refs_open;
        break;
    }
    case Phase::collect_refs_open:
        error = state.references.open(state.root);
        state.phase = Phase::collect_ref;
        break;
    case Phase::collect_ref: {
        std::string name;
        bool present = false;
        error = state.references.next(name, present);
        if (error != Error::ok)
            break;
        if (!present) {
            state.references.close();
            state.phase = Phase::collect_remove;
        } else if (name.ends_with(".ref")) {
            // Read at most two tiny references per step, never a catalog-sized set.
            ObjectReference current, previous;
            if (!readReferences(state.root, state.root + "/" + name, current, previous))
                return state.error = Error::io_error;
            if (current.value() == state.garbage || previous.value() == state.garbage) {
                state.references.close();
                state.phase = Phase::collect_next;
            }
        }
        break;
    }
    case Phase::collect_remove:
        if (unlink((state.root + "/" + state.garbage).c_str()) && errno != ENOENT)
            error = Error::io_error;
        state.phase = Phase::collect_next;
        break;
    case Phase::ready:
        break;
    }
    return state.error = error;
}
Error PackageManager::prepareCommit(std::unique_ptr<PreparedInstall> &prepared,
    std::string_view transferHash, uint32_t expectedSize) {
    if ((!transferHash.empty() &&
            (transferHash.size() != 64 ||
                !std::all_of(transferHash.begin(), transferHash.end(),
                    [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))) ||
        expectedSize > MaxPackageBytes)
        return Error::invalid_argument;
    auto state = std::unique_ptr<PreparedInstall::Impl>(new (std::nothrow) PreparedInstall::Impl);
    if (!state)
        return Error::resource_exhausted;
    state->owner = this;
    state->revision = revision_;
    state->root = root_;
    state->factory = factory_;
    state->available = available_;
    state->capabilities = capabilities_;
    state->requireFactory = requireFactory_;
    state->expectedHash = transferHash;
    if (!state->candidateFile.open(staging()))
        return Error::io_error;
    state->total = state->candidateFile.size;
    if (expectedSize && expectedSize != state->total)
        return Error::invalid_state;
    auto error = state->candidateValidation.begin(
        state->candidatePackage, state->candidateFile.source(), !transferHash.empty());
    if (error != Error::ok)
        return error;
    auto result =
        std::unique_ptr<PreparedInstall>(new (std::nothrow) PreparedInstall(std::move(state)));
    if (!result)
        return Error::resource_exhausted;
    prepared = std::move(result);
    return Error::ok;
}
Error PackageManager::advanceCommit(PreparedInstall &prepared, std::string &id, bool &completed) {
    completed = false;
    auto &state = *prepared.impl_;
    if (state.owner != this || !prepared.ready() || state.committed)
        return Error::invalid_state;
    if (state.revision != revision_)
        return Error::stale_handle;
    const auto ref = root_ + "/" + state.candidateManifest.id + ".ref";
    const auto object = hexDigest(state.candidatePackage.digest()) + ".ignit";
    const auto objectPath = root_ + "/" + object;
    const bool stageBackup = !state.previousRef.empty() && state.previousRef != object;
    auto abortPublication = [&] {
        if (stageBackup)
            unlink(stagedPrevious(root_, object).c_str());
        return state.error = Error::io_error;
    };
    switch (state.publication) {
    case 0: {
        File currentStaging;
        ObjectReference reference;
        if (!reference.read(ref, true))
            return state.error = Error::io_error;
        if (!state.candidateFile.unchanged() || !currentStaging.open(staging()) ||
            !state.candidateFile.sameObject(currentStaging) ||
            reference.value() != state.previousRef)
            return state.error = Error::stale_handle;
        break;
    }
    case 1: {
        // Repairing the same object must not replace its backup with itself.
        if (state.previousRef == object)
            break;
        const auto pending = stagedPrevious(root_, object);
        if (state.previousRef.empty()) {
            if (unlink(pending.c_str()) && errno != ENOENT)
                return state.error = Error::io_error;
            break;
        }
        const auto temporary = ref + ".previous.tmp";
        if (writeTemporary(temporary,
                {reinterpret_cast<const uint8_t *>(state.previousRef.data()),
                    state.previousRef.size()}) != Error::ok)
            return state.error = Error::io_error;
        if (replaceFile(temporary.c_str(), pending.c_str())) {
            unlink(temporary.c_str());
            return state.error = Error::io_error;
        }
        break;
    }
    case 2:
        if (!renameOpenFiles_)
            state.candidateFile.close();
        if (replaceFile(staging().c_str(), objectPath.c_str()))
            return abortPublication();
        if (renameOpenFiles_ ? !state.candidateFile.refreshAfterRename()
                             : !state.candidateFile.reopenMoved(objectPath))
            return abortPublication();
        break;
    case 3: {
        const auto pending = stagedPrevious(root_, object);
        const auto previous = ref + ".previous";
        if (!writeAtomic(ref, {reinterpret_cast<const uint8_t *>(object.data()), object.size()}))
            return abortPublication();
        // Already committed. If this housekeeping rename fails, readers use the
        // selected predecessor in place and begin() retries the rename.
        if (stageBackup)
            replaceFile(pending.c_str(), previous.c_str());
        ++revision_;
        state.committed = true;
        id = state.candidateManifest.id;
        completed = true;
        break;
    }
    default:
        return Error::invalid_state;
    }
    ++state.publication;
    return Error::ok;
}
Error PackageManager::commit(PreparedInstall &prepared, std::string &id) {
    bool completed = false;
    auto error = Error::ok;
    while (!completed && error == Error::ok)
        error = advanceCommit(prepared, id, completed);
    return error;
}
Error PackageManager::commit(const std::string &staging, std::string &id) {
    if (staging != this->staging())
        return Error::invalid_argument;
    std::unique_ptr<PreparedInstall> prepared;
    auto error = prepareCommit(prepared);
    while (error == Error::ok && !prepared->ready())
        error = prepared->advance(4096);
    return error == Error::ok ? commit(*prepared, id) : error;
}
Error PackageManager::remove(std::string_view id, const std::function<Error()> &afterCommit) {
    if (!identifier(id))
        return Error::invalid_argument;
    Installed p;
    auto error = locate(id, p);
    if (error != Error::ok)
        return error;
    if (p.factory)
        return Error::permission_denied;
    // The reference rename commits removal. A restart can finish deleting only this
    // package's data before making its identity available for another install.
    const auto base = root_ + "/" + std::string(id);
    if (rename((base + ".ref").c_str(), (base + ".removing").c_str()))
        return Error::io_error;
    ++revision_;
    if (afterCommit && (error = afterCommit()) != Error::ok)
        return error;
    if (finishRemoval(root_, std::string(id)) != Error::ok)
        return Error::io_error;
    std::vector<std::string> refs;
    if (listFiles(root_, ".ref", refs))
        collectObjects(root_, refs);
    return Error::ok;
}
Error PackageManager::rollback(std::string_view id, const std::function<Error()> &beforePublish) {
    if (!identifier(id))
        return Error::invalid_argument;
    Installed current;
    auto error = locate(id, current);
    if (error != Error::ok)
        return error;
    if (current.factory)
        return Error::permission_denied;
    auto ref = root_ + "/" + std::string(id) + ".ref";
    ObjectReference active, reference;
    if (!readReferences(root_, ref, active, reference))
        return Error::io_error;
    const auto previous = reference.value();
    if (!objectName(previous) || root_ + "/" + std::string(previous) == current.path)
        return Error::source_unavailable;
    Manifest m;
    error = inspect(root_ + "/" + std::string(previous), m);
    if (error != Error::ok)
        return error;
    if (m.id != id || m.version >= current.manifest.version)
        return Error::invalid_package;
    if (m.publisher != current.manifest.publisher)
        return Error::permission_denied;
    error = publishAtomic(
        ref, {reinterpret_cast<const uint8_t *>(previous.data()), previous.size()}, beforePublish);
    if (error != Error::ok)
        return error;
    ++revision_;
    return Error::ok;
}
Error readPrivateRecords(const std::string &root, const Manifest &manifest,
    std::map<std::string, std::string, std::less<>> &values) {
    if (!identifier(manifest.id) || !identifier(manifest.publisher) || !values.empty())
        return Error::invalid_argument;
    const auto path = root + "/app-" + manifest.id + ".kv";
    struct stat st{};
    if (stat(path.c_str(), &st) == 0) {
        if (!S_ISREG(st.st_mode) || st.st_size < 4 || st.st_size > 4096)
            return Error::invalid_package;
        const auto data = readText(path, 4096);
        if (data.size() != size_t(st.st_size))
            return Error::io_error;
        const std::span bytes(reinterpret_cast<const uint8_t *>(data.data()), data.size());
        Reader checksum{bytes.last(4)};
        if (crc32(bytes.first(bytes.size() - 4)) != checksum.n())
            return Error::integrity_failed;
        Reader r{bytes.first(bytes.size() - 4)};
        if (r.n() != 0x31564b46)
            return Error::invalid_package; // FKV1
        if (r.text(64) != manifest.id || r.text(64) != manifest.publisher)
            return Error::permission_denied;
        const auto count = r.n(2);
        if (count > 16)
            return Error::invalid_package;
        for (size_t i = 0; i < count; ++i) {
            const auto k = r.text(32), v = r.text(MaxAppString);
            if (!appKey(k) || !appText(v) || !values.emplace(k, v).second)
                return Error::invalid_package;
        }
        if (!r.done())
            return Error::invalid_package;
    } else if (errno != ENOENT)
        return Error::io_error;
    return Error::ok;
}

Error privateStorage(const std::string &root, const Manifest &manifest, AppService operation,
    std::string_view key, std::string_view value, AppReply &reply) {
    if (!identifier(manifest.id) || !identifier(manifest.publisher) || !appKey(key) ||
        value.size() > MaxAppString || !appText(value))
        return Error::invalid_argument;
    if (operation != AppService::storage_get && operation != AppService::storage_set &&
        operation != AppService::storage_delete)
        return Error::not_supported;
    std::map<std::string, std::string, std::less<>> values;
    if (auto error = readPrivateRecords(root, manifest, values); error != Error::ok)
        return error;
    const auto found = values.find(key);
    if (operation == AppService::storage_get)
        return found == values.end() ? Error::source_unavailable : reply.assign(found->second);
    if (operation == AppService::storage_set) {
        if (found == values.end() && values.size() == 16)
            return Error::quota_exceeded;
        values[std::string(key)] = value;
    } else if (found != values.end())
        values.erase(found);
    else
        return Error::source_unavailable;
    Writer w;
    w.n(0x31564b46);
    w.text(manifest.id);
    w.text(manifest.publisher);
    w.n(values.size(), 2);
    for (const auto &[k, v] : values) {
        w.text(k);
        w.text(v);
    }
    w.n(crc32(w.data));
    if (w.data.size() > 4096)
        return Error::quota_exceeded;
    const auto path = root + "/app-" + manifest.id + ".kv";
    return writeAtomic(path, w.data) ? Error::ok : Error::io_error;
}
} // namespace flint
