#include "FootnotePopupActivity.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>

#include <algorithm>
#include <string>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "ReaderUtils.h"
#include "fontIds.h"

namespace {
constexpr int BORDER = 1;
constexpr int PADDING_Y = 6;
constexpr int MAX_HEIGHT_PERCENT = 40;

// Space and border between the box's edge and the note's text.
constexpr int INSET_Y = BORDER + PADDING_Y;

struct Insets {
  int left, right, bottom;
};

Insets viewableInsets(const GfxRenderer& renderer) {
  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  return {left, right, bottom};
}
}  // namespace

void FootnotePopupActivity::noteViewport(const GfxRenderer& renderer, uint16_t& width, uint16_t& height) {
  const Insets insets = viewableInsets(renderer);
  width = static_cast<uint16_t>(renderer.getScreenWidth() - insets.left - insets.right - 2 * SETTINGS.screenMargin);
  const int maxBox = renderer.getScreenHeight() * MAX_HEIGHT_PERCENT / 100;
  height = static_cast<uint16_t>(maxBox - 2 * INSET_Y - renderer.getLineHeight(SMALL_FONT_ID));
}

FootnotePopupActivity::FootnotePopupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                             std::unique_ptr<Page> readerPage, const int readerMarginLeft,
                                             const int readerMarginTop, std::vector<std::unique_ptr<Page>> notePages)
    : Activity("FootnotePopup", renderer, mappedInput),
      readerPage(std::move(readerPage)),
      readerMarginLeft(readerMarginLeft),
      readerMarginTop(readerMarginTop),
      notePages(std::move(notePages)) {}

FootnotePopupActivity::FootnotePopupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                             std::unique_ptr<Page> readerPage, const int readerMarginLeft,
                                             const int readerMarginTop, const StrId message)
    : Activity("FootnotePopup", renderer, mappedInput),
      readerPage(std::move(readerPage)),
      readerMarginLeft(readerMarginLeft),
      readerMarginTop(readerMarginTop),
      message(message) {}

void FootnotePopupActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void FootnotePopupActivity::contentExtent(const Page& page, int& top, int& bottom) const {
  const int lineHeight = renderer.getLineHeight(SETTINGS.getReaderFontId());
  top = INT16_MAX;
  bottom = 0;
  for (const auto& element : page.elements) {
    int elementBottom = element->yPos + lineHeight;
    if (element->getTag() == TAG_PageImage) {
      elementBottom = element->yPos + static_cast<const PageImage&>(*element).getImageBlock().getHeight();
    }
    top = std::min<int>(top, element->yPos);
    bottom = std::max(bottom, elementBottom);
  }
  if (top > bottom) top = bottom;
}

void FootnotePopupActivity::boxRect(int& x, int& y, int& width, int& height) const {
  const Insets insets = viewableInsets(renderer);
  x = insets.left;
  width = renderer.getScreenWidth() - insets.left - insets.right;
  if (notePages.empty()) {
    height = renderer.getLineHeight(UI_10_FONT_ID) + 2 * INSET_Y;
  } else if (notePages.size() > 1) {
    height = renderer.getScreenHeight() * MAX_HEIGHT_PERCENT / 100;
  } else {
    int top, bottom;
    contentExtent(*notePages[0], top, bottom);
    height = bottom - top + 2 * INSET_Y;
  }
  y = renderer.getScreenHeight() - insets.bottom - height;
}

void FootnotePopupActivity::render(RenderLock&&) {
  renderer.clearScreen();
  // The reader's own render of the page cannot be relied on to be in the framebuffer: laying out the note may have
  // borrowed it.
  if (readerPage) readerPage->render(renderer, SETTINGS.getReaderFontId(), readerMarginLeft, readerMarginTop);

  int x, y, width, height;
  boxRect(x, y, width, height);
  renderer.fillRect(x, y, width, height, false);
  renderer.drawRect(x, y, width, height, BORDER, true);

  const int textX = x + SETTINGS.screenMargin;
  if (notePages.empty()) {
    const char* text = I18N.get(message);
    renderer.drawText(UI_10_FONT_ID, textX + PADDING_Y, y + INSET_Y, text);
  } else {
    const Page& page = *notePages[pageIndex];
    int top, bottom;
    contentExtent(page, top, bottom);
    page.render(renderer, SETTINGS.getReaderFontId(), textX, y + INSET_Y - top);
    if (notePages.size() > 1) {
      const std::string indicator = std::to_string(pageIndex + 1) + "/" + std::to_string(notePages.size());
      const int indicatorWidth = renderer.getTextWidth(SMALL_FONT_ID, indicator.c_str());
      renderer.drawText(SMALL_FONT_ID, x + width - SETTINGS.screenMargin - indicatorWidth,
                        y + height - INSET_Y - renderer.getLineHeight(SMALL_FONT_ID), indicator.c_str());
    }
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void FootnotePopupActivity::closePopup() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

void FootnotePopupActivity::turnPage(const int delta) {
  const int target = static_cast<int>(pageIndex) + delta;
  if (target >= static_cast<int>(notePages.size())) {
    closePopup();
    return;
  }
  if (target < 0) return;
  {
    RenderLock lock;
    pageIndex = static_cast<size_t>(target);
  }
  requestUpdate();
}

void FootnotePopupActivity::loop() {
  using Button = MappedInputManager::Button;
  const auto front = ReaderUtils::getFrontPageTurnButtons(mappedInput);
  // The reader turns pages on press or on release depending on the long-press setting; closing on the same edge
  // leaves it no release of ours to act on after the popup is gone.
  const bool usePress = SETTINGS.longPressButtonBehavior == SETTINGS.OFF;
  const auto triggered = [&](const Button button) {
    return usePress ? mappedInput.wasPressed(button) : mappedInput.wasReleased(button);
  };
  const bool next = triggered(Button::PageForward) || triggered(front.next);
  const bool prev = triggered(Button::PageBack) || triggered(front.previous);
  const bool back = mappedInput.wasReleased(Button::Back);

  int touchX = 0;
  int touchY = 0;
  const bool tapped = mappedInput.hasTouch() && mappedInput.wasScreenTapped(touchX, touchY);

  if (notePages.empty()) {
    if (tapped || next || prev || back || mappedInput.wasReleased(Button::Confirm)) {
      closePopup();
    }
    return;
  }

  if (back) {
    closePopup();
    return;
  }
  if (tapped) {
    int x, y, width, height;
    boxRect(x, y, width, height);
    const bool inside = touchX >= x && touchX < x + width && touchY >= y && touchY < y + height;
    if (!inside) closePopup();
    return;
  }

  const auto swipe = mappedInput.wasSwipe();
  if (next || swipe == MappedInputManager::SwipeDir::Up) {
    turnPage(1);
  } else if (prev || swipe == MappedInputManager::SwipeDir::Down) {
    turnPage(-1);
  }
}
