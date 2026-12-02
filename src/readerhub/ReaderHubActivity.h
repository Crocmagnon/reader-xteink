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

// The reader-hub screen, laid out like the Library: a header with Sync and Search, a bar with a library
// dropdown (a group or an ungrouped collection, or all documents) and a collection dropdown (one of the
// group's collections, or all of them), the documents below, the sync status on the line above the
// button hints. Only documents whose file is on the card are listed. Buttons walk one ring: the header's
// and the bar's controls, then the documents. A dropdown opens a picker; a held Confirm or a long-press
// on a document offers to mark it read or unread. Search lists every document whose title, authors or
// site contain the query; Back leaves the results. The sync runs in the foreground; Back or Home during
// it stops it and leaves the screen.
class ReaderHubActivity final : public UiListActivity {
 public:
  // resume: back from a reader-hub document, show where it was opened from and select it.
  ReaderHubActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool resume = false)
      : UiListActivity("ReaderHub", renderer, mappedInput, /*wantsTouchLongPress=*/true), resume(resume) {}

  void onEnter() override;
  bool preventAutoSleep() override { return syncing; }

 private:
  static constexpr freeink::ui::ActionId ACTION_BAR = ACTION_USER;  // value: the Slot
  static constexpr freeink::ui::ActionId ACTION_BACK = ACTION_USER + 1;
  // view.library: every document of view.group, or of all groups and collections with group -1.
  static constexpr int ALL = -2;
  enum class Slot : uint8_t { Sync, Search, Library, Collection };

  struct Row {
    uint16_t index = 0;  // in manifest.documents
    enum Status : uint8_t { Unread, Reading, Read };
    Status status = Unread;
    int8_t percent = -1;  // being read: CrossPoint's own percentage, if opened here
  };
  // What the list shows: a collection (library >= 0, group its own), a group's or all documents
  // (library ALL), nothing (library -1, no manifest). A non-empty query shows search results instead.
  struct View {
    int group = -1, library = -1;
  };

  // Documents only; the ring puts the slots before them.
  int listCount() const override { return syncing ? 0 : static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  void onRowAction(const freeink::ui::ActionEvent& event) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  void navigateButtons() override;
  void drawChrome() override {}  // the header is part of the screen, for its touch targets
  void drawFooter() override;
  void render(RenderLock&& lock) override;
  static void provideRow(void* ctx, uint16_t index, freeink::ui::ListItem& item);
  static void barActionTrampoline(const freeink::ui::ActionEvent& event, void* user);
  static void backActionTrampoline(const freeink::ui::ActionEvent& event, void* user);

  void buildHeader(UiScreen& screen, int ring);
  View remembered() const;
  // Shows that view, or that search's results, and selects that document, else a new search's first
  // result, else that slot.
  void show(View next, std::string search, Slot focus, int document = -1);
  std::vector<Row> buildRows(View v, const std::string& search, uint32_t& generation) const;
  // Documents on the card per collection and per group (once, even if in several of its
  // collections); returns the documents on the card in any collection.
  static unsigned countHeld(const readerhub::ReaderHubClient& client, std::vector<uint16_t>& perLibrary,
                            std::vector<uint16_t>& perGroup);
  int ringOf(Slot slot) const;
  void activateSlot(Slot slot);
  void pickLibrary();
  void pickCollection();
  void openSearch();
  void goBack();
  void openDocument(int row);
  void setRead(int row, bool read);
  bool syncPossible() const;
  void runSync();
  // Under the render lock.
  void updateStatusLine();

  const bool resume;
  std::optional<readerhub::SyncOutcome> lastOutcome;  // of a sync run on this visit
  bool syncing = false;
  readerhub::SyncPhase phase = readerhub::SyncPhase::Requesting;
  unsigned elapsedSeconds = 0;                    // in this phase, once it shows (0: not yet)
  unsigned downloadIndex = 0, downloadCount = 0;  // during a sync's downloads
  std::string statusLine;

  // The view, the query and the slots, with labels copied out of the manifest: a sync replaces it
  // while the render task draws them.
  View view;
  std::string query, title;
  Slot slots[4]{};
  uint8_t slotCount = 0;
  std::string libraryLabel, collectionLabel;
  std::vector<Row> rows;
  uint32_t rowsGeneration = 0;                             // of the manifest the rows index (HubLock::generation())
  const readerhub::ReaderHubClient* listClient = nullptr;  // under the HubLock buildScreen holds, for provideRow
  char valueBuf[32]{};
  OptionPopup optionPopup;
};

namespace readerhub {
// Back from the reader: the document last opened from the list returns to it. False otherwise.
bool backToList(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& bookPath);
}  // namespace readerhub
