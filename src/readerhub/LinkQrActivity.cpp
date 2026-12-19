#include "LinkQrActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "ReaderHooks.h"
#include "components/UITheme.h"
#include "util/QrUtils.h"

namespace fui = freeink::ui;

void LinkQrActivity::onEnter() {
  Activity::onEnter();
  // Read once here: hubConfigured() reads config.json.
  showSave = readerhub::hubConfigured();
  urlLines = renderer.wrappedText(UrlFontId, url.c_str(), safeArea().width - 2 * MarginX, UrlMaxLines);
  resetUi();
  app.on(ACTION_SAVE, &LinkQrActivity::onSaveEvent, this);
  app.setScreen(&LinkQrActivity::screenTrampoline, this);
  requestUpdate();
}

void LinkQrActivity::loop() {
  // Back (button or header arrow) and Confirm close with no result, so does a tap that is not on the button.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    finish();
    return;
  }
  const auto route = routeTouch(mappedInput);
  if (route.routed && app.invalidated()) requestUpdate();
  if (route) return;
  int x = 0;
  int y = 0;
  if (mappedInput.wasScreenTapped(x, y)) finish();
}

void LinkQrActivity::onSaveEvent(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<LinkQrActivity*>(user);
  self->app.clearTapFlash();
  self->save();
}

void LinkQrActivity::save() {
  if (!readerhub::saveLink(url)) {
    LOG_ERR("LINK", "link not saved: %s", url.c_str());
    finish();
    return;
  }
  setResult(ActivityResult{LinkSavedResult{}});
  finish();
}

Rect LinkQrActivity::safeArea() const {
  const Rect content = UITheme::getContentArea(renderer);
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  return Rect{safe.x - content.x, safe.y - content.y, renderer.getScreenWidth() - content.width + safe.width,
              renderer.getScreenHeight() - content.height + safe.height};
}

int LinkQrActivity::qrSize() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect area = safeArea();
  const int linkHeight = static_cast<int>(urlLines.size()) * renderer.getLineHeight(UrlFontId);
  const int buttonHeight = showSave ? metrics.verticalSpacing + app.theme().rowHeight : 0;
  const int heightLeft = area.y + area.height - qrTop() - 2 * metrics.verticalSpacing - linkHeight - buttonHeight;
  return std::min(area.width - 2 * MarginX, heightLeft);
}

int LinkQrActivity::qrTop() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return safeArea().y + metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
}

void LinkQrActivity::screenTrampoline(UiScreen& screen, void* user) {
  static_cast<LinkQrActivity*>(user)->buildScreen(screen);
}

// Only the button goes through the FUI screen; the header, code and link are drawn by render().
void LinkQrActivity::buildScreen(UiScreen& screen) {
  if (!showSave) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  const int y = qrTop() + qrSize() + metrics.verticalSpacing +
                static_cast<int>(urlLines.size()) * renderer.getLineHeight(UrlFontId) + metrics.verticalSpacing;
  fui::ButtonProps button;
  button.label = tr(STR_LINK_ADD_READECK);
  button.action = ACTION_SAVE;
  button.styles = theme.button;
  button.styles.normal.border = fui::Paint::solid(fui::Color::Black);
  button.styles.normal.borderWidth = 1;
  button.text = theme.bodyText;
  button.radius = theme.controlRadius;
  screen.button(button, fui::Rect{static_cast<int16_t>(qrLeft()), static_cast<int16_t>(y),
                                  static_cast<int16_t>(qrSize()), static_cast<int16_t>(theme.rowHeight)});
}

void LinkQrActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, UITheme::getInstance().getHeaderRect(renderer, true), tr(STR_LINK_MENU_TITLE));

  QrUtils::drawQrCode(renderer, Rect{qrLeft(), qrTop(), qrSize(), qrSize()}, url);

  const int lineHeight = renderer.getLineHeight(UrlFontId);
  int y = qrTop() + qrSize() + metrics.verticalSpacing;
  for (const auto& line : urlLines) {
    renderer.drawText(UrlFontId, safeArea().x + MarginX, y, line.c_str());
    y += lineHeight;
  }

  renderUi();

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
