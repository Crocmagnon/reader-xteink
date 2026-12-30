#include "BookDictionary.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <iterator>
#include <vector>

#include "CrossPointSettings.h"
#include "DictionaryChoice.h"
#include "Storage.h"
#include "components/OptionPopup.h"
#include "util/DictionaryRegistry.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr char CHOICES[] = "/.reader-hub/dictionaries";
constexpr char CHOICES_TMP[] = "/.reader-hub/dictionaries.tmp";
constexpr char CHOICES_BAK[] = "/.reader-hub/dictionaries.bak";  // HalStorage::replaceFile's backup

std::string language;  // of the open book, "" for none
std::string resolved;

// "" for a file that is missing, empty, too large or unreadable.
std::string readChoices() {
  // A crash inside HalStorage::replaceFile can leave only the backup: put it back.
  if (!Storage.exists(CHOICES) && Storage.exists(CHOICES_BAK)) Storage.rename(CHOICES_BAK, CHOICES);
  std::string file;
  if (!Storage.exists(CHOICES) || !Storage.readFileToString(TAG, CHOICES, MAX_DICTIONARY_CHOICES_BYTES, file)) {
    return "";
  }
  return file;
}

bool writeChoices(const std::string& file) {
  if (file.size() > MAX_DICTIONARY_CHOICES_BYTES) return false;
  Storage.mkdir(DIR);
  return Storage.writeFile(CHOICES_TMP, String(file.c_str())) && Storage.replaceFile(CHOICES_TMP, CHOICES);
}

void save(const std::string& folder) {
  const std::string before = readChoices();
  const std::string after = withDictionary(before, language, folder);
  if (after == before) return;
  const bool written = writeChoices(after);
  LOG_INF(TAG, "dictionary choice for '%s': '%s'%s", language.c_str(), folder.c_str(), written ? "" : " NOT written");
}

}  // namespace

void setBookLanguage(const std::string& tag) {
  language = primaryLanguage(tag);
  resolved.clear();
}

const std::string& bookDictionary() {
  const std::string saved = language.empty() ? std::string() : savedDictionary(readChoices(), language);
  std::string path;
  const bool onCard = !saved.empty() && DictionaryRegistry::resolveBasePath(saved.c_str(), path);
  auto resolution = resolveDictionary(saved, onCard, SETTINGS.dictionaryName);
  LOG_INF(TAG, "dictionary '%s' for language '%s': %s", resolution.name.c_str(), language.c_str(),
          dictionarySourceName(resolution.source));
  resolved = std::move(resolution.name);
  return resolved;
}

const char* bookDictionaryLabel() { return resolved.empty() ? tr(STR_NONE_OPT) : resolved.c_str(); }

bool offersDictionaryChoice() {
  if (language.empty()) return false;
  std::vector<DictionaryEntry> found;
  DictionaryRegistry::discover(found);
  return !found.empty();
}

void showDictionaryChoice(OptionPopup& popup, std::function<void()> chosen) {
  std::vector<DictionaryEntry> found;
  DictionaryRegistry::discover(found);
  std::vector<std::string> names;
  names.reserve(found.size() + 1);
  names.emplace_back(tr(STR_RH_DICT_GLOBAL));
  std::transform(found.begin(), found.end(), std::back_inserter(names),
                 [](const DictionaryEntry& entry) { return entry.name; });

  const std::string saved = savedDictionary(readChoices(), language);
  const auto it = std::find(names.begin() + 1, names.end(), saved);
  const int current = it == names.end() ? 0 : static_cast<int>(it - names.begin());

  std::vector<const char*> labels;
  labels.reserve(names.size());
  std::transform(names.begin(), names.end(), std::back_inserter(labels),
                 [](const std::string& name) { return name.c_str(); });
  const std::string title = std::string(tr(STR_DICTIONARY)) + " (" + language + ")";
  // The popup copies the labels, so the chosen name is read back from it.
  popup.show(title.c_str(), labels.data(), static_cast<int>(labels.size()), current,
             [&popup, chosen = std::move(chosen)](const int index) {
               save(index == 0 ? std::string() : std::string(popup.optionLabel(index)));
               chosen();
             });
}

}  // namespace readerhub
