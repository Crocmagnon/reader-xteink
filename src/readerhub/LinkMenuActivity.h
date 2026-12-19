#pragma once

#include <string>

#include "activities/UiListActivity.h"

// Menu opened by a tap on a web link in the reader: show the link as a QR code and, when reader-hub is configured, add
// it to Readeck. Finishes with a LinkSavedResult once the link is queued, with no result otherwise.
class LinkMenuActivity final : public UiListActivity {
 public:
  LinkMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string url)
      : UiListActivity("LinkMenu", renderer, mappedInput), url(std::move(url)) {}

  void onEnter() override;

 private:
  enum Row { ShowQr = 0, AddReadeck = 1, RowCount };

  std::string url;
  std::string title;
  freeink::ui::ListItem rows[RowCount]{};
  int count = 1;

  int listCount() const override { return count; }
  const char* headerTitle() const override { return title.c_str(); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
};
