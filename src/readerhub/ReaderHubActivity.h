#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Storage.h"
#include "SyncRunner.h"
#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// The reader-hub screen, one list with three levels: the top (the "Sync" row with the status line,
// then groups and ungrouped collections in the manifest's order), a group's collections, a
// collection's documents by rank. Only documents whose file is on the card are listed. Back goes up
// a level; a held Confirm or a long-press on a document offers to mark it read or unread.
// The sync runs in the foreground; Back or Home during it stops it and leaves the screen.
class ReaderHubActivity final : public UiListActivity {
 public:
  // resume: back from a reader-hub document, reopen the level it was opened from.
  ReaderHubActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool resume = false)
      : UiListActivity("ReaderHub", renderer, mappedInput, /*wantsTouchLongPress=*/true), resume(resume) {}

  void onEnter() override;
  void onExit() override;
  bool preventAutoSleep() override { return syncing; }

 private:
  struct Row {
    enum Kind : uint8_t { Sync, Group, Library, Document };
    Kind kind;
    uint8_t status = 0;   // documents: 0 unread, 1 reading, 2 read
    int8_t percent = -1;  // documents being read: CrossPoint's own percentage, if opened here
    uint16_t index = 0;   // in manifest.groups, .libraries or .documents
    uint16_t count = 0;   // groups and collections: documents on the card
  };

  int listCount() const override { return syncing ? 1 : static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  void onBackButton() override;
  const char* headerTitle() const override;
  void render(RenderLock&& lock) override;
  static void provideRow(void* ctx, uint16_t index, freeink::ui::ListItem& item);

  // Shows a level (-1: none) and selects the row of that kind and index, if any.
  void showLevel(int group, int library, Row::Kind selectKind = Row::Sync, int select = 0);
  std::vector<Row> buildRows() const;
  void openDocument(int row);
  void setRead(int row, bool read);
  void runSync();
  // Under the render lock.
  void updateStatusLine();

  const bool resume;
  std::optional<readerhub::HubConfig> config;
  std::unique_ptr<readerhub::ReaderHubClient> client;  // the whole client state: heap, never the stack
  readerhub::SyncStatus status;
  readerhub::LoadResult loaded = readerhub::LoadResult::Missing;
  std::optional<readerhub::SyncOutcome> lastOutcome;  // of a sync run on this visit
  bool syncing = false;
  unsigned downloadIndex = 0, downloadCount = 0;  // during a sync's downloads
  std::string statusLine;

  int group = -1, library = -1;  // the level shown
  std::vector<Row> rows;
  char valueBuf[32]{};
  OptionPopup optionPopup;
};

namespace readerhub {
// Back from the reader: the document last opened from the list returns to it. False otherwise.
bool backToList(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& bookPath);
}  // namespace readerhub
