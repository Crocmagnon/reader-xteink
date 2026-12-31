#pragma once
#include <string>

struct Xtc {
  Xtc(const std::string&, const char*) {}
  std::string getCachePath() const { return ""; }
};
