#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "fontIds.h"

// Menu opened by a tap on a web link in the reader: show the link as a QR code and, when reader-hub is configured, add
// it to Readeck. Finishes with a LinkSavedResult once the link is queued, with no result otherwise.
class LinkMenuActivity final : public UiListActivity {
 public:
  LinkMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string url)
      : UiListActivity("LinkMenu", renderer, mappedInput), url(std::move(url)) {}

  void onEnter() override;

 private:
  static constexpr int UrlFontId = UI_10_FONT_ID;
  static constexpr int UrlMarginX = 20;
  static constexpr int UrlMaxLines = 3;
  enum Row { ShowQr = 0, AddReadeck = 1, RowCount };

  std::string url;
  // The link wrapped under the header; a URL has no spaces, so it is split at the width.
  std::vector<std::string> urlLines;
  freeink::ui::ListItem rows[RowCount]{};
  int count = 1;

  int listCount() const override { return count; }
  int urlBandHeight() const;
  void drawChrome() override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
};
