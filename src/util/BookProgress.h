#pragma once

#include <string>

// Saved reading percentage, or -1 when unavailable. Never builds reading caches.
int loadBookProgress(const std::string& path);

// Percentage of an EPUB position (spine item, fraction of it), or -1 when unavailable. Never builds reading caches.
int epubProgressAt(const std::string& path, int spine, float fraction);
