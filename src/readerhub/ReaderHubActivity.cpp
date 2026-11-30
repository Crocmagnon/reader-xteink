#include "ReaderHubActivity.h"

#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <ctime>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"

namespace fui = freeink::ui;
using readerhub::LoadResult;
using readerhub::SyncOutcome;

void ReaderHubActivity::onEnter() {
  config = readerhub::loadConfig();
  client = makeUniqueNoThrow<readerhub::ReaderHubClient>(readerhub::newId, nullptr);
  if (client) {
    [[maybe_unused]] readerhub::PsramFirst psram;
    loaded = readerhub::loadState(*client, status);
  } else {
    LOG_ERR("RHUB", "OOM: client state");
  }
  syncRow.label = tr(STR_RH_SYNC);
  updateStatusLine();
  UiListActivity::onEnter();
}

void ReaderHubActivity::onExit() {
  UiListActivity::onExit();
  client.reset();
}

const char* ReaderHubActivity::headerTitle() const { return tr(STR_READER_HUB); }

void ReaderHubActivity::onBackButton() { onGoHome(HomeMenuItem::READER_HUB); }

void ReaderHubActivity::updateStatusLine() {
  char line[96];
  const auto failure = [&]() -> const char* {
    if (!config) return tr(STR_RH_NOT_CONFIGURED);
    if (!client || loaded == LoadResult::Unreadable) return tr(STR_RH_STATE_UNREADABLE);
    if (syncing) return tr(STR_RH_SYNCING);
    if (!lastOutcome) return nullptr;
    switch (*lastOutcome) {
      case SyncOutcome::Offline:
        snprintf(line, sizeof(line), tr(STR_RH_OFFLINE), unsigned(client->queue.size()));
        return line;
      case SyncOutcome::Unreachable:
        return tr(STR_RH_UNREACHABLE);
      case SyncOutcome::TokenRefused:
        return tr(STR_RH_TOKEN_REFUSED);
      case SyncOutcome::Error:
        return tr(STR_RH_SYNC_FAILED);
      default:
        return nullptr;
    }
  }();
  if (failure) {
    statusLine = failure;
  } else if (status.lastSyncTime > 0) {
    const time_t at = time_t(status.lastSyncTime);
    struct tm local;
    localtime_r(&at, &local);
    snprintf(line, sizeof(line), tr(STR_RH_SYNCED_AT), local.tm_hour, local.tm_min);
    statusLine = line;
  } else {
    statusLine = tr(STR_RH_NEVER_SYNCED);
  }
  syncRow.subtitle = statusLine.c_str();
}

void ReaderHubActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps props;
  props.items = &syncRow;
  props.count = 1;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.subtitleText = screen.theme().smallText;
  props.subtitleText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}

void ReaderHubActivity::activateIndex(int) {
  app.clearTapFlash();
  if (config && client && loaded != LoadResult::Unreadable) runSync();
}

void ReaderHubActivity::runSync() {
  {
    RenderLock lock(*this);
    syncing = true;
    updateStatusLine();
  }
  requestUpdateAndWait();

  // The main loop is blocked while the sync runs: pump the input here, as upstream's downloads do.
  bool back = false, home = false;
  const SyncOutcome outcome = readerhub::sync(*config, *client, status, {}, [&] {
    mappedInput.update(true);
    back = back || mappedInput.isPressed(MappedInputManager::Button::Back) ||
           mappedInput.wasPressed(MappedInputManager::Button::Back);
    home = home || mappedInput.wasHomeGesture();
    return back || home;
  });

  {
    RenderLock lock(*this);
    syncing = false;
    lastOutcome = outcome;
    updateStatusLine();
  }
  LOG_INF("RHUB", "status line: %s", statusLine.c_str());
  if (home) {
    onGoHome();
  } else if (back) {
    onBackButton();
  } else {
    requestUpdate();
  }
}
