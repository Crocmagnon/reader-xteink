#pragma once
#include <string>

namespace FsHelpers {
inline bool hasReflowableBookExtension(const std::string& path) { return path.ends_with(".epub"); }
inline bool hasXtcExtension(const std::string&) { return false; }
}  // namespace FsHelpers
