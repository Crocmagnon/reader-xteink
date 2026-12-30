#pragma once
#include <cstddef>
#include <string>
#include <string_view>

// The dictionary remembered per book language (/.reader-hub/dictionaries), one "<language>\t<folder>\n"
// line each. Pure: the file's content and the card's state come in as arguments.
namespace readerhub {

constexpr size_t MAX_DICTIONARY_CHOICES_BYTES = 4096;

// "fr" for "fr-FR", "FR" or "fr_CA": the primary subtag of a dc:language, in lower case. "" for none.
std::string primaryLanguage(std::string_view tag);

// The folder remembered for that language, "" for none. A line without its newline is a cut file's: ignored.
std::string savedDictionary(std::string_view file, std::string_view language);

// The file with that language's choice replaced; an empty folder removes it. Damaged lines are dropped.
std::string withDictionary(std::string_view file, std::string_view language, std::string_view folder);

enum class DictionarySource { Saved, Global, Missing };  // Missing: the saved folder is not on the card
struct DictionaryResolution {
  std::string name;
  DictionarySource source;
};
DictionaryResolution resolveDictionary(std::string_view saved, bool savedOnCard, std::string_view global);
const char* dictionarySourceName(DictionarySource source);

}  // namespace readerhub
