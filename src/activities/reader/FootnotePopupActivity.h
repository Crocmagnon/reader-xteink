#pragma once

#include <Epub/Page.h>
#include <I18n.h>

#include <memory>
#include <vector>

#include "activities/Activity.h"

// A note shown in a box at the bottom of the screen, over the reader's page. Several pages: swipe up/down or the
// page buttons turn them, Right on the last page closes. A tap outside the box closes; a tap inside does nothing.
// The message form shows one line in the same box and closes on any tap or button. Closing returns a cancelled
// result: there is nothing to hand back.
class FootnotePopupActivity final : public Activity {
 public:
  // Size of the area the note's pages are laid out in (the box minus its border, padding and page indicator).
  static void noteViewport(const GfxRenderer& renderer, uint16_t& width, uint16_t& height);

  FootnotePopupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::unique_ptr<Page> readerPage,
                        int readerMarginLeft, int readerMarginTop, std::vector<std::unique_ptr<Page>> notePages);
  FootnotePopupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::unique_ptr<Page> readerPage,
                        int readerMarginLeft, int readerMarginTop, StrId message);

 private:
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

  void closePopup();
  void turnPage(int delta);
  // Box position and size for the current page (or the message line).
  void boxRect(int& x, int& y, int& width, int& height) const;
  // Vertical extent of a page's elements: top of the first, bottom of the last.
  void contentExtent(const Page& page, int& top, int& bottom) const;

  std::unique_ptr<Page> readerPage;
  const int readerMarginLeft;
  const int readerMarginTop;
  std::vector<std::unique_ptr<Page>> notePages;
  StrId message = StrId::STR_NOTE_UNAVAILABLE;  // shown when there are no note pages
  size_t pageIndex = 0;
};
