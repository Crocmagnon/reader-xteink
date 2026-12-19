#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Storage.h"
#include "SyncRunner.h"
#include "SyncWorker.h"
#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// The reader-hub screen, laid out like the Library: a header with Sync and Search, a bar with a library
// dropdown (a group or an ungrouped collection, or all documents) and a collection dropdown (one of the
// group's collections, or all of them), the documents below, the sync status on the line above the
// button hints. Only documents whose file is on the card are listed. Buttons walk one ring: the header's
// and the bar's controls (the Wi-Fi indicator first), then the documents. A dropdown opens a picker; a held Confirm or
// a long-press on a document offers to mark it read or unread. Search lists every document whose title, authors or site
// contain the query; Back leaves the results. Sync asks the background sync worker for a pass; the screen stays usable
// meanwhile and follows the pass from the worker's snapshot. The Wi-Fi indicator opens the three positions.
class ReaderHubActivity final : public UiListActivity {
 public:
  enum class Entry : uint8_t {
    Opened,            // from Home or another screen: syncs
    BackFromDocument,  // shows where the document was opened from and selects it, syncs
    Wake,              // the device slept on this screen: its view, no sync (none starts at boot)
  };
  ReaderHubActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, Entry entry = Entry::Opened)
      : UiListActivity("ReaderHub", renderer, mappedInput, /*wantsTouchLongPress=*/true), entry(entry) {}

  void onEnter() override;

 private:
  static constexpr freeink::ui::ActionId ACTION_BAR = ACTION_USER;  // value: the Slot
  static constexpr freeink::ui::ActionId ACTION_BACK = ACTION_USER + 1;
  // view.library: every document of view.group, or of all groups and collections with group -1.
  static constexpr int ALL = -2;
  enum class Slot : uint8_t { Sync, Search, Library, Collection, Wifi };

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
  int listCount() const override { return static_cast<int>(rows.size()); }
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
  // The view of these ids (a group's or empty; a collection's, ALL_ID or empty), else the first collection.
  static View resolve(const readerhub::Manifest& m, const std::string& group, const std::string& library);
  // Shows the view of those ids, or that search's results, and selects that document, else a new search's
  // first result, else that slot. Ids: a sync may replace the manifest meanwhile. keepPlace: the same view with
  // new rows; the scroll and the selection are left alone, and the ring position of that document is returned
  // (-1: not listed) for the caller to select. The ids may be returnTo's or selectedDocument: show() writes those
  // only after its last read of the ids.
  int show(const std::string& group, const std::string& library, std::string search, Slot focus,
           const std::string& document = {}, bool keepPlace = false);
  std::vector<Row> buildRows(View v, const std::string& search, uint32_t& generation) const;
  // The remembered view and the query again, the scroll and the selected document kept: after an adoption or new
  // files on the card.
  void refreshRows();
  // Moves the selection (follow: pulls the viewport to it) and notes its document.
  void select(int ring, bool follow = true);
  void noteSelection();
  // The current row of the document drawn at that row of the frame on the panel, -1 if it cannot be known.
  int currentRow(int drawnRow);
  // Documents on the card per collection and per group (once, even if in several of its
  // collections); returns the documents on the card in any collection.
  static unsigned countHeld(const readerhub::ReaderHubClient& client, std::vector<uint16_t>& perLibrary,
                            std::vector<uint16_t>& perGroup);
  int ringOf(Slot slot) const;
  void activateSlot(Slot slot);
  void pickLibrary();
  void pickCollection();
  void pickWifiPosition();
  void openSearch();
  void goBack();
  // The manifest id of that row, empty if a sync replaced the manifest since the rows were built.
  std::string rowDocument(int row) const;
  void openDocument(const std::string& id);
  void setRead(const std::string& id, bool read);
  void startSync();
  // Polls the worker each loop pass: redraws the status line when a pass starts or ends, at a phase change,
  // every ELAPSED_REDRAW_MS for the counter, and as PROGRESS_REDRAW_MS allows for downloads, with the files
  // landed since. force: redraws it now.
  void followSync(bool force = false);
  // Under the render lock.
  void updateStatusLine();

  const Entry entry;
  bool syncing = false;                 // a pass ran at the last followSync()
  readerhub::worker::Snapshot shown{};  // the one the status line shows
  unsigned long lastCounterDraw = 0, lastProgressDraw = 0;
  std::string statusLine;
  std::string refusalLine;  // a refused save of the last pass, shown in place of the sync line until the next pass

  // The view, the query and the slots, with labels copied out of the manifest: a sync replaces it
  // while the render task draws them.
  View view;
  std::string query, title;
  Slot slots[5]{};
  uint8_t slotCount = 0;
  std::string libraryLabel, collectionLabel;
  std::vector<Row> rows;
  uint32_t rowsGeneration = 0;  // of the manifest the rows index (HubLock::generation())
  // A tap aims at the frame on the panel, which rows rebuilt since may not match: the rows that frame drew
  // (kept from a rebuild to the next draw only) and its manifest's generation. Epochs count the rows built.
  uint32_t rowsEpoch = 0, drawnEpoch = 0;
  std::vector<Row> drawnRows;
  uint32_t drawnGeneration = 0;
  // The selected document's id, to find it again once a sync replaced the manifest the rows index.
  std::string selectedDocument;
  const readerhub::ReaderHubClient* listClient = nullptr;  // under the HubLock buildScreen holds, for provideRow
  char valueBuf[32]{};
  OptionPopup optionPopup;
};

namespace readerhub {
// Back from the reader: the document last opened from the list returns to it. False otherwise.
bool backToList(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& bookPath);
// The Home key's reader-hub action: Home from the reader-hub screen; elsewhere the reader-hub screen, the list a
// document came from when it came from one. False when the key did not ask for it.
bool homeKeyAction(Activity& current, GfxRenderer& renderer, MappedInputManager& mappedInput);
// Sleep path: remembers whether the device sleeps on the reader-hub screen (screen: ActivityManager::currentName()),
// with its view, on the card.
void noteSleepScreen(const std::string& screen);
// Boot, whatever screen it then opens: whether the device slept on the reader-hub screen. Restores that view and
// removes the record, so no later boot reopens it.
bool takeWakeScreen();
// The reader-hub screen in the view takeWakeScreen() restored. cleanRefresh: its first paint clears the sleep image
// (main.cpp's cleanInitialHome, as Home's). False when it could not be opened.
bool openOnWake(GfxRenderer& renderer, MappedInputManager& mappedInput, bool cleanRefresh);
}  // namespace readerhub
