#pragma once
#include <string>
#include <string_view>

namespace readerhub {

// A place in a book: "<chapter>, page 12/40 (31 %)". An empty chapter is left out, and the page when
// pageCount is 0. pageFormat takes the two page numbers.
std::string placeText(std::string_view chapter, const char* pageFormat, int page, int pageCount, int percent);

}  // namespace readerhub
