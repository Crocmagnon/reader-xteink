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

// The reader-hub screen, laid out like the Library: under the header, a bar with a source dropdown
// (a group or an ungrouped collection), a collection dropdown (a group's collections) and a Sync
// button; the selected collection's documents by rank below; the sync status on the line above the
// button hints. Only documents whose file is on the card are listed. Buttons walk one ring: the
// bar's controls, then the documents. A dropdown opens a picker; a held Confirm or a long-press on a
// document offers to mark it read or unread. The sync runs in the foreground; Back or Home during it
// stops it and leaves the screen.
class ReaderHubActivity final : public UiListActivity {
 public:
  // resume: back from a reader-hub document, select it again.
  ReaderHubActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool resume = false)
      : UiListActivity("ReaderHub", renderer, mappedInput, /*wantsTouchLongPress=*/true), resume(resume) {}

  void onEnter() override;
  void onExit() override;
  bool preventAutoSleep() override { return syncing; }

 private:
  static constexpr freeink::ui::ActionId ACTION_BAR = ACTION_USER;
  enum class Slot : uint8_t { Source, Collection, Sync };

  struct Row {
    uint16_t index = 0;   // in manifest.documents
    uint8_t status = 0;   // 0 unread, 1 reading, 2 read
    int8_t percent = -1;  // being read: CrossPoint's own percentage, if opened here
  };

  // Documents only; the ring puts the bar's slots before them.
  int listCount() const override { return syncing ? 0 : static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  void onRowAction(const freeink::ui::ActionEvent& event) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  void navigateButtons() override;
  const char* headerTitle() const override;
  void drawFooter() override;
  void render(RenderLock&& lock) override;
  static void provideRow(void* ctx, uint16_t index, freeink::ui::ListItem& item);
  static void barActionTrampoline(const freeink::ui::ActionEvent& event, void* user);

  // Shows a collection (-1: none) and selects that document, or else that slot.
  void show(int library, Slot focus, int document = -1);
  std::vector<Row> buildRows(int library) const;
  // Documents on the card per collection and per group (once, even if in several of its collections).
  void countHeld(std::vector<uint16_t>& perLibrary, std::vector<uint16_t>& perGroup) const;
  int ringOf(Slot slot) const;
  void activateSlot(Slot slot);
  void pickSource();
  void pickCollection();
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

  // The collection shown and the bar, copied out of the manifest: a sync replaces it while the
  // render task draws the bar.
  int library = -1, group = -1;
  Slot slots[3]{};
  uint8_t slotCount = 0;
  std::string sourceName, collectionName;
  std::vector<Row> rows;
  char valueBuf[32]{};
  OptionPopup optionPopup;
};

namespace readerhub {
// Back from the reader: the document last opened from the list returns to it. False otherwise.
bool backToList(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& bookPath);
}  // namespace readerhub
