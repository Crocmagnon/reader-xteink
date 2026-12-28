#include "Place.h"

#include <cstdio>

namespace readerhub {

std::string placeText(const std::string_view chapter, const char* pageFormat, const int page, const int pageCount,
                      const int percent) {
  std::string text(chapter);
  if (pageCount > 0) {
    char pages[32];
    snprintf(pages, sizeof(pages), pageFormat, page, pageCount);
    if (!text.empty()) text += ", ";
    text += pages;
  }
  const std::string share = std::to_string(percent) + " %";
  return text.empty() ? share : text + " (" + share + ")";
}

}  // namespace readerhub
