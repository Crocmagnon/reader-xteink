#include "Band.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <string>

#include "components/UITheme.h"
#include "fontIds.h"

namespace readerhub {
namespace {

constexpr int LINE_WIDTH = 2;
constexpr int SIDE_PADDING = 8;
constexpr int STATUS_TEXT_RISE = 4;  // BaseTheme::drawStatusBar: its text starts this far above its lane

}  // namespace

void drawBand(const GfxRenderer& renderer, const char* text) {
  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  const int width = renderer.getScreenWidth();
  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  // Above the bezel inset: the whole status bar, at least. In its font and no higher than needed: the page's last line
  // stays readable.
  const int visible = std::max(LINE_WIDTH + lineHeight, UITheme::getInstance().getStatusBarHeight() + STATUS_TEXT_RISE);
  const int y = renderer.getScreenHeight() - bottom - visible;
  // An overlay mask: zero bits (fillRect's black) leave the black and white frame's band as it is.
  if (renderer.getRenderMode() != GfxRenderer::BW && !renderer.grayPlanesAreAbsolute()) {
    renderer.fillRect(0, y, width, visible + bottom, true);
    return;
  }
  renderer.fillRect(0, y, width, visible + bottom, false);
  renderer.fillRect(0, y, width, LINE_WIDTH, true);
  const std::string shown =
      renderer.truncatedText(SMALL_FONT_ID, text, width - 2 * (std::max(left, right) + SIDE_PADDING));
  renderer.drawCenteredText(SMALL_FONT_ID, y + LINE_WIDTH + (visible - LINE_WIDTH - lineHeight) / 2, shown.c_str());
}

}  // namespace readerhub
