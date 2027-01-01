#pragma once
#include <flint/storage.h>
#include <map>

namespace flint {
// Prepare a durable temporary without publishing it. Unpublished writes are discarded.
class PendingWrite {
    std::string path_, temporary_;

public:
    PendingWrite() = default;
    PendingWrite(const PendingWrite &) = delete;
    PendingWrite &operator=(const PendingWrite &) = delete;
    ~PendingWrite();
    Error prepare(const std::string &path, std::span<const uint8_t> bytes);
    Error publish();
};

// Internal FKV1 reader. Use only with a verified installed identity and an empty result.
// On error the partial result must be discarded.
Error readPrivateRecords(const std::string &root, const Manifest &manifest,
    std::map<std::string, std::string, std::less<>> &values);
} // namespace flint
