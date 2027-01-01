#pragma once

#include <flint/registry.h>
#include <flint/services.h>
#include <iostream>
#include <iterator>

namespace ignite {
inline void reportTool(const char *tool, bool scenarios) {
    std::cout << "{\"tool\":\"" << tool << "\",\"revision\":" << flint::ContractRevision
              << ",\"registry_digest\":\"" FLINT_REGISTRY_DIGEST "\""
#ifdef FLINT_PREVIEW_DIGEST
              << ",\"preview_digest\":\"" FLINT_PREVIEW_DIGEST "\""
#endif
              << ",\"services\":" << std::size(flint::ServiceRegistry)
              << ",\"permissions\":" << std::size(flint::PermissionRegistry)
#ifdef FLINT_ENABLE_LUA
              << ",\"lua\":true"
#else
              << ",\"lua\":false"
#endif
              << ",\"scenarios\":" << (scenarios ? "true" : "false") << "}\n";
}
} // namespace ignite
