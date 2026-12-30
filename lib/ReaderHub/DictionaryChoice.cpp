#include "DictionaryChoice.h"

namespace readerhub {
namespace {

bool isSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// Calls line(language, folder, whole line with its newline) for each complete, well-formed line.
template <typename Line>
void forEachChoice(std::string_view file, const Line& line) {
  for (size_t end; (end = file.find('\n')) != std::string_view::npos; file.remove_prefix(end + 1)) {
    const std::string_view text = file.substr(0, end);
    const size_t tab = text.find('\t');
    if (tab == std::string_view::npos || tab == 0 || tab + 1 == text.size()) continue;
    line(text.substr(0, tab), text.substr(tab + 1), file.substr(0, end + 1));
  }
}

}  // namespace

std::string primaryLanguage(std::string_view tag) {
  while (!tag.empty() && isSpace(tag.front())) tag.remove_prefix(1);
  while (!tag.empty() && isSpace(tag.back())) tag.remove_suffix(1);
  tag = tag.substr(0, tag.find_first_of("-_"));
  // ISO 639 codes are 2 or 3 letters; BCP 47 allows up to 8.
  if (tag.size() < 2 || tag.size() > 8) return "";
  std::string language(tag);
  for (char& c : language) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c < 'a' || c > 'z') return "";
  }
  // Codes for no known, several or no language: reader-hub writes "und" in articles of any language.
  if (language == "und" || language == "mul" || language == "zxx") return "";
  return language;
}

std::string savedDictionary(const std::string_view file, const std::string_view language) {
  std::string folder;
  forEachChoice(file, [&](const std::string_view lang, const std::string_view name, std::string_view) {
    if (lang == language) folder = name;
  });
  return folder;
}

std::string withDictionary(const std::string_view file, const std::string_view language,
                           const std::string_view folder) {
  if (savedDictionary(file, language) == folder) return std::string(file);
  std::string out;
  forEachChoice(file, [&](const std::string_view lang, std::string_view, const std::string_view whole) {
    if (lang != language) out += whole;
  });
  if (!folder.empty()) out.append(language).append(1, '\t').append(folder).append(1, '\n');
  return out;
}

DictionaryResolution resolveDictionary(const std::string_view saved, const bool savedOnCard,
                                       const std::string_view global) {
  if (saved.empty()) return {std::string(global), DictionarySource::Global};
  if (!savedOnCard) return {std::string(global), DictionarySource::Missing};
  return {std::string(saved), DictionarySource::Saved};
}

const char* dictionarySourceName(const DictionarySource source) {
  switch (source) {
    case DictionarySource::Saved:
      return "saved choice";
    case DictionarySource::Global:
      return "global setting";
    case DictionarySource::Missing:
      return "global setting, saved choice missing from the card";
  }
  return "";
}

}  // namespace readerhub
