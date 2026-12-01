#pragma once
#include <memory>
#include <optional>
#include <string>

#include "Storage.h"
#include "SyncRunner.h"
#include "activities/UiListActivity.h"

// The reader-hub screen: the status line and the "Sync" action. The sync runs in the foreground;
// Back or Home during it stops it and leaves the screen.
class ReaderHubActivity final : public UiListActivity {
 public:
  ReaderHubActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ReaderHub", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  bool preventAutoSleep() override { return syncing; }

 private:
  int listCount() const override { return 1; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  const char* headerTitle() const override;

  void runSync();
  // Under the render lock.
  void updateStatusLine();

  std::optional<readerhub::HubConfig> config;
  std::unique_ptr<readerhub::ReaderHubClient> client;  // the whole client state: heap, never the stack
  readerhub::SyncStatus status;
  readerhub::LoadResult loaded = readerhub::LoadResult::Missing;
  std::optional<readerhub::SyncOutcome> lastOutcome;  // of a sync run on this visit
  bool syncing = false;
  std::string statusLine;
  freeink::ui::ListItem syncRow{};
};
