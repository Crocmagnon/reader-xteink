#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"
#include "components/UiAppHost.h"
#include "fontIds.h"

// Opened by a tap on a web link in the reader: the link as a QR code and, when reader-hub is configured, an
// "Add to Readeck" button. Finishes with a LinkSavedResult once the link is queued, with no result otherwise.
class LinkQrActivity final : public Activity, private UiAppHost {
 public:
  LinkQrActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string url)
      : Activity("LinkQr", renderer, mappedInput), UiAppHost(renderer), url(std::move(url)) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  static constexpr int UrlFontId = UI_10_FONT_ID;
  static constexpr int MarginX = 20;
  static constexpr int UrlMaxLines = 3;
  static constexpr freeink::ui::ActionId ACTION_SAVE = 1;

  std::string url;
  // The link wrapped under the code; a URL has no spaces, so it is split at the width.
  std::vector<std::string> urlLines;
  bool showSave = false;

  static void screenTrampoline(UiScreen& screen, void* user);
  static void onSaveEvent(const freeink::ui::ActionEvent& event, void* user);
  void buildScreen(UiScreen& screen);
  void save();
  int qrSize() const { return renderer.getScreenWidth() - 2 * MarginX; }
  int qrTop() const;
};
