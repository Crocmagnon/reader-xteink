#include "LinkMenuActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <memory>

#include "ReaderHooks.h"
#include "activities/reader/QrDisplayActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace fui = freeink::ui;

void LinkMenuActivity::onEnter() {
  // Read once here: hubConfigured() reads config.json.
  count = readerhub::hubConfigured() ? RowCount : 1;
  urlLines = renderer.wrappedText(UrlFontId, url.c_str(), renderer.getScreenWidth() - 2 * UrlMarginX, UrlMaxLines);
  UiListActivity::onEnter();
}

void LinkMenuActivity::activateIndex(const int index) {
  if (index < 0 || index >= count) return;
  app.clearTapFlash();
  if (index == ShowQr) {
    auto qr = makeUniqueNoThrow<QrDisplayActivity>(renderer, mappedInput, url, url, StrId::STR_LINK_SHOW_QR);
    if (!qr) {
      LOG_ERR("LINK", "OOM: QrDisplayActivity");
      return;
    }
    startActivityForResult(std::move(qr), [this](const ActivityResult& qrResult) {
      // Back returns to this menu; a tap on the code or Confirm closes it too.
      if (!qrResult.isCancelled) finish();
    });
    return;
  }
  if (!readerhub::saveLink(url)) {
    LOG_ERR("LINK", "link not saved: %s", url.c_str());
    finish();
    return;
  }
  setResult(ActivityResult{LinkSavedResult{}});
  finish();
}

int LinkMenuActivity::urlBandHeight() const {
  return static_cast<int>(urlLines.size()) * renderer.getLineHeight(UrlFontId) +
         2 * UITheme::getInstance().getMetrics().verticalSpacing;
}

void LinkMenuActivity::drawChrome() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                 tr(STR_LINK_MENU_TITLE));
  const int lineHeight = renderer.getLineHeight(UrlFontId);
  int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  for (const auto& line : urlLines) {
    renderer.drawText(UrlFontId, UrlMarginX, y, line.c_str());
    y += lineHeight;
  }
}

void LinkMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(
      fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight + urlBandHeight()), 0,
                  static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows[ShowQr].label = tr(STR_LINK_SHOW_QR);
  rows[AddReadeck].label = tr(STR_LINK_ADD_READECK);
  for (int i = 0; i < count; ++i) rows[i].actionValue = static_cast<int16_t>(i);
  fui::ListProps props;
  props.items = rows;
  props.count = count;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}
