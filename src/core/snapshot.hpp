#pragma once
#include <string>
#include "core/types.hpp"

namespace tus {
Snapshot load_snapshot(const std::string& path);
Snapshot load_snapshot_from_string(const std::string& json_text);
} // namespace tus
