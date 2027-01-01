#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What to look up when the dictionary has no entry for a word with an apostrophe. Same rule as reader-kobo.
namespace readerhub {

// Bytes of the French elision that starts the word ("l'", "qu’"), 0 for none. Either apostrophe, any case.
inline size_t elisionLength(std::string_view word) {
  constexpr std::string_view ELIDED[] = {"l", "d",  "j",     "m",      "t",      "s",     "n",
                                         "c", "qu", "jusqu", "lorsqu", "puisqu", "quoiqu"};
  const size_t apostrophe = std::min(word.find('\''), word.find("\xE2\x80\x99"));
  if (apostrophe == std::string_view::npos) return 0;
  for (const std::string_view elided : ELIDED) {
    if (elided.size() != apostrophe) continue;
    size_t i = 0;
    // Setting bit 5 lowercases an ASCII letter and maps no other byte to one.
    while (i < apostrophe && (word[i] | 0x20) == elided[i]) i++;
    if (i == apostrophe) return apostrophe + (word[apostrophe] == '\'' ? 1 : 3);
  }
  return 0;
}

// The other forms to try in turn, none without an apostrophe: the whole word with straight then curly apostrophes,
// then the word without its elision (l'homme -> homme). The word as written is not repeated.
inline std::vector<std::string> apostropheFallbacks(std::string_view word) {
  constexpr std::string_view CURLY = "\xE2\x80\x99";  // U+2019
  std::vector<std::string> forms;
  if (word.find('\'') == std::string_view::npos && word.find(CURLY) == std::string_view::npos) return forms;
  const auto replaced = [](std::string_view in, std::string_view from, std::string_view to) {
    std::string out(in);
    for (size_t at = out.find(from); at != std::string::npos; at = out.find(from, at + to.size()))
      out.replace(at, from.size(), to);
    return out;
  };
  const auto add = [&forms, word](std::string form) {
    if (form != word) forms.push_back(std::move(form));
  };
  const std::string straight = replaced(word, CURLY, "'");
  add(straight);
  add(replaced(straight, "'", CURLY));
  const size_t skip = elisionLength(straight);
  if (skip == 0 || skip == straight.size()) return forms;
  const std::string rest = straight.substr(skip);
  add(rest);
  if (rest.find('\'') != std::string::npos) add(replaced(rest, "'", CURLY));
  return forms;
}

}  // namespace readerhub
