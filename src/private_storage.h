#pragma once
#include <flint/storage.h>
#include <map>

namespace flint {
// Internal FKV1 reader. Use only with a verified installed identity and an empty result.
// On error the partial result must be discarded.
Error readPrivateRecords(const std::string &root, const Manifest &manifest,
    std::map<std::string, std::string, std::less<>> &values);
} // namespace flint
