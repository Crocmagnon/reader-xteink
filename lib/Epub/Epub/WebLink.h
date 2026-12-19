#pragma once

#include <strings.h>

// True for an absolute http(s) URL; the scheme is case-insensitive.
inline bool isWebLink(const char* href) {
  if (!href) return false;
  return strncasecmp(href, "http://", 7) == 0 || strncasecmp(href, "https://", 8) == 0;
}
