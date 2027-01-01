#pragma once
#include <string>

struct Epub {
  static std::string findCachePath(const std::string& path, const char* dir) {
    return std::string(dir) + "/epub" + path;
  }
};
