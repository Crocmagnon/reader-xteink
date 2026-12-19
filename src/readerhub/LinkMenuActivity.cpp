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
  title = renderer.truncatedText(UI_12_FONT_ID, url.c_str(), renderer.getScreenWidth() - 140);
  UiListActivity::onEnter();
}

void LinkMenuActivity::activateIndex(const int index) {
  if (index < 0 || index >= count) return;
  app.clearTapFlash();
  if (index == ShowQr) {
    startActivityForResult(std::make_unique<QrDisplayActivity>(renderer, mappedInput, url, url),
                           [this](const ActivityResult&) {
                             ActivityResult result;
                             result.isCancelled = true;
                             setResult(std::move(result));
                             finish();
                           });
    return;
  }
  ActivityResult result;
  result.isCancelled = !readerhub::saveLink(url);
  if (result.isCancelled) LOG_ERR("LINK", "saveLink failed");
  setResult(std::move(result));
  finish();
}

void LinkMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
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
