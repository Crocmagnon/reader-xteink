#include "QrDisplayActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/QrUtils.h"

void QrDisplayActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void QrDisplayActivity::onExit() { Activity::onExit(); }

void QrDisplayActivity::loop() {
  int x = 0;
  int y = 0;
  // Back (button, header arrow, swipe) is a cancel; a tap or Confirm dismisses.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    ActivityResult cancelled;
    cancelled.isCancelled = true;
    setResult(std::move(cancelled));
    finish();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
    finish();
    return;
  }
}

namespace {
constexpr int CaptionMaxLines = 3;
}

void QrDisplayActivity::render(RenderLock&&) {
  renderer.clearScreen();
  auto metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, I18N.get(title), nullptr);

  const int availableWidth = pageWidth - 40;
  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const auto captionLines = renderer.wrappedText(SMALL_FONT_ID, caption.c_str(), availableWidth, CaptionMaxLines);
  const int captionHeight =
      captionLines.empty() ? 0 : static_cast<int>(captionLines.size()) * lineHeight + metrics.verticalSpacing;
  const int availableHeight =
      pageHeight - metrics.topPadding - metrics.headerHeight - metrics.verticalSpacing * 2 - 40 - captionHeight;
  const int startY = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;

  const Rect qrBounds(20, startY, availableWidth, availableHeight);
  QrUtils::drawQrCode(renderer, qrBounds, textPayload);

  int captionY = startY + availableHeight + metrics.verticalSpacing;
  for (const auto& line : captionLines) {
    const int textX = (pageWidth - renderer.getTextWidth(SMALL_FONT_ID, line.c_str())) / 2;
    renderer.drawText(SMALL_FONT_ID, textX, captionY, line.c_str());
    captionY += lineHeight;
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer();
}
