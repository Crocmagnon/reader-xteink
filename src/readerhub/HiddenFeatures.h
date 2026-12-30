#pragma once

#include <cstddef>
#include <cstdint>

#include "CrossPointSettings.h"
#include "activities/settings/SettingsSection.h"

// What the fork hides from its menus; the code stays (docs/reader-xteink/AGENTS.md, "Hidden features").
// Upstream files read these flags, so that bringing a feature back is one line here.
namespace hidden {

inline constexpr bool KOREADER_SYNC = true;  // CrossPoint Sync too
inline constexpr bool OPDS = true;
inline constexpr bool PLUGINS = true;
inline constexpr bool LIBRARY = true;
inline constexpr bool NETWORK_FILE_TRANSFER = true;  // web server, Calibre and hotspot; USB Drive stays
inline constexpr bool VOCABULARY = true;

inline bool isSetting(uint8_t CrossPointSettings::* field) {
  return (LIBRARY && (field == &CrossPointSettings::libraryUseMetadata ||
                      field == &CrossPointSettings::libraryRecentOpenedOnly)) ||
         (VOCABULARY && field == &CrossPointSettings::vocabularyHistoryEnabled);
}

// Rows of a list that leaves out the entry `skipped` (-1: none).
constexpr int entryAtRow(int row, int skipped) { return skipped >= 0 && row >= skipped ? row + 1 : row; }
constexpr int rowOfEntry(int entry, int skipped) { return skipped >= 0 && entry > skipped ? entry - 1 : entry; }

// Settings root: no Library section.
inline constexpr int NO_SECTION = LIBRARY ? static_cast<int>(SettingsSection::Library) : -1;
inline constexpr int SECTION_ROWS = static_cast<int>(SETTINGS_SECTION_COUNT) - (LIBRARY ? 1 : 0);
constexpr SettingsSection sectionAtRow(int row) { return static_cast<SettingsSection>(entryAtRow(row, NO_SECTION)); }
constexpr int rowOfSection(SettingsSection section) { return rowOfEntry(static_cast<int>(section), NO_SECTION); }

// Home key actions: no KOReader Sync. A gesture saved with it shows, and does, nothing.
inline constexpr int NO_ACTION = KOREADER_SYNC ? static_cast<int>(HomeButtonAction::Sync) : -1;
inline constexpr int ACTION_ROWS = static_cast<int>(HomeButtonAction::Count) - (KOREADER_SYNC ? 1 : 0);
constexpr uint8_t shownAction(uint8_t action) {
  return action == NO_ACTION ? static_cast<uint8_t>(HomeButtonAction::Ignore) : action;
}

constexpr bool rowsRoundTrip(int rows, int skipped) {
  for (int row = 0; row < rows; ++row) {
    if (entryAtRow(row, skipped) == skipped || rowOfEntry(entryAtRow(row, skipped), skipped) != row) return false;
  }
  return true;
}
static_assert(rowsRoundTrip(SECTION_ROWS, NO_SECTION) && rowsRoundTrip(ACTION_ROWS, NO_ACTION));
static_assert(entryAtRow(SECTION_ROWS - 1, NO_SECTION) == static_cast<int>(SETTINGS_SECTION_COUNT) - 1);
static_assert(entryAtRow(ACTION_ROWS - 1, NO_ACTION) == static_cast<int>(HomeButtonAction::Count) - 1);

}  // namespace hidden
