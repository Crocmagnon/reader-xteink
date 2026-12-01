#include "ReaderHubActivity.h"

#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <ctime>
#include <utility>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "util/BookProgress.h"

namespace fui = freeink::ui;
using readerhub::LoadResult;
using readerhub::SyncOutcome;

namespace {

// As Library's LONG_PRESS_MS and the file browser's GO_HOME_MS: both file-local upstream.
constexpr unsigned long HOLD_MS = 1000;

// The document opened from this screen and where from (ids: a sync while reading may renumber the
// manifest). Empty after a reboot, or once Back has used it.
struct {
  std::string path, group, library, document;
} returnTo;

int groupIndex(const readerhub::Manifest& m, const std::string& id) {
  for (size_t i = 0; i < m.groups.size(); i++)
    if (m.groups[i].id == id) return int(i);
  return -1;
}

int libraryIndex(const readerhub::Manifest& m, const std::string& id) {
  for (size_t i = 0; i < m.libraries.size(); i++)
    if (m.libraries[i].id == id) return int(i);
  return -1;
}

}  // namespace

void ReaderHubActivity::onEnter() {
  config = readerhub::loadConfig();
  client = makeUniqueNoThrow<readerhub::ReaderHubClient>(readerhub::newId, nullptr);
  if (client) {
    [[maybe_unused]] readerhub::PsramFirst psram;
    loaded = readerhub::loadState(*client, status);
    if (loaded != LoadResult::Unreadable) client->held = readerhub::reconcileHeldFiles(client->manifest);
  } else {
    LOG_ERR("RHUB", "OOM: client state");
  }
  updateStatusLine();
  UiListActivity::onEnter();

  if (resume && client) {
    const auto& m = client->manifest;
    const auto& docs = m.documents;
    const auto doc = std::find_if(docs.begin(), docs.end(), [](const auto& d) { return d.id == returnTo.document; });
    showLevel(groupIndex(m, returnTo.group), libraryIndex(m, returnTo.library), Row::Document, int(doc - docs.begin()));
  } else {
    showLevel(-1, -1);
  }
}

void ReaderHubActivity::onExit() {
  UiListActivity::onExit();
  client.reset();
}

const char* ReaderHubActivity::headerTitle() const {
  if (client && library >= 0) return client->manifest.libraries[library].name.c_str();
  if (client && group >= 0) return client->manifest.groups[group].name.c_str();
  return tr(STR_READER_HUB);
}

std::vector<ReaderHubActivity::Row> ReaderHubActivity::buildRows() const {
  std::vector<Row> out;
  if (library < 0 && group < 0) out.push_back(Row{Row::Sync});
  if (!client) return out;
  const auto& m = client->manifest;
  const auto isHeld = [&](const readerhub::Document& d) { return client->held.count(d.id) != 0; };

  if (library >= 0) {
    std::vector<std::pair<int, uint16_t>> byRank;  // rank, document
    for (size_t i = 0; i < m.documents.size(); i++) {
      if (!isHeld(m.documents[i])) continue;
      for (const auto& r : m.documents[i].ranks)
        if (r.library == library) byRank.emplace_back(r.rank, uint16_t(i));
    }
    std::sort(byRank.begin(), byRank.end());
    for (const auto& [rank, i] : byRank) {
      Row row{Row::Document};
      row.index = i;
      const std::string& id = m.documents[i].id;
      const std::string s = client->status(id);
      row.status = s == "read" ? 2 : s == "reading" ? 1 : 0;
      // A progress file exists only for a document opened on this device.
      if (row.status == 1) row.percent = int8_t(loadBookProgress(readerhub::filePath(id, client->held.at(id))));
      out.push_back(row);
    }
    return out;
  }

  // Documents on the card per collection, and per group (once, even if in several of its collections).
  std::vector<uint16_t> held(m.libraries.size(), 0), groupHeld(m.groups.size(), 0);
  std::vector<int> libGroup(m.libraries.size());
  for (size_t i = 0; i < m.libraries.size(); i++)
    libGroup[i] = m.libraries[i].group.empty() ? -1 : groupIndex(m, m.libraries[i].group);
  std::vector<bool> counted(m.groups.size());
  for (const auto& d : m.documents) {
    if (!isHeld(d)) continue;
    std::fill(counted.begin(), counted.end(), false);
    for (const auto& r : d.ranks) {
      if (r.library >= held.size()) continue;
      held[r.library]++;
      const int g = libGroup[r.library];
      if (g >= 0 && !counted[g]) {
        counted[g] = true;
        groupHeld[g]++;
      }
    }
  }
  std::vector<bool> shown(m.groups.size(), false);
  for (size_t i = 0; i < m.libraries.size(); i++) {
    const int g = libGroup[i];
    if (group >= 0 ? g != group : g >= 0) {
      // At the top, a group takes its first collection's place.
      if (group < 0 && !shown[g]) {
        shown[g] = true;
        Row row{Row::Group};
        row.index = uint16_t(g);
        row.count = groupHeld[g];
        out.push_back(row);
      }
      continue;
    }
    Row row{Row::Library};
    row.index = uint16_t(i);
    row.count = held[i];
    out.push_back(row);
  }
  return out;
}

void ReaderHubActivity::showLevel(const int g, const int l, const Row::Kind selectKind, const int select) {
  std::vector<Row> next;
  {
    // buildRows() reads the level; the render task reads it too.
    RenderLock lock(*this);
    group = g;
    library = l;
  }
  next = buildRows();  // reads progress files: outside the lock
  int selected = 0;
  for (size_t i = 0; i < next.size(); i++) {
    const Row& r = next[i];
    if (r.kind == selectKind && r.index == select) selected = int(i);
  }
  {
    RenderLock lock(*this);
    rows = std::move(next);
    activeNav().reset();
  }
  moveSelectionTo(selected);
}

void ReaderHubActivity::onBackButton() {
  if (library >= 0) {
    showLevel(group, -1, Row::Library, library);
  } else if (group >= 0) {
    showLevel(-1, -1, Row::Group, group);
  } else {
    onGoHome(HomeMenuItem::READER_HUB);
  }
}

void ReaderHubActivity::updateStatusLine() {
  char line[96];
  const auto failure = [&]() -> const char* {
    if (!config) return tr(STR_RH_NOT_CONFIGURED);
    if (!client || loaded == LoadResult::Unreadable) return tr(STR_RH_STATE_UNREADABLE);
    if (syncing && downloadCount > 0) {
      snprintf(line, sizeof(line), tr(STR_RH_DOWNLOADING), downloadIndex, downloadCount);
      return line;
    }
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
      case SyncOutcome::Stopped:
        return tr(STR_RH_STOPPED);
      case SyncOutcome::Ok:
        break;
    }
    return nullptr;
  }();
  if (failure) {
    statusLine = failure;
  } else if (status.lastSyncTime > 0) {
    const time_t at = time_t(status.lastSyncTime);
    struct tm local;
    localtime_r(&at, &local);
    const auto& docs = client->manifest.documents;
    const auto missing =
        unsigned(std::count_if(docs.begin(), docs.end(), [&](const auto& d) { return client->held.count(d.id) == 0; }));
    if (missing > 0) {
      snprintf(line, sizeof(line), tr(STR_RH_SYNCED_AT_MISSING), local.tm_hour, local.tm_min, missing);
    } else {
      snprintf(line, sizeof(line), tr(STR_RH_SYNCED_AT), local.tm_hour, local.tm_min);
    }
    statusLine = line;
  } else {
    statusLine = tr(STR_RH_NEVER_SYNCED);
  }
}

void ReaderHubActivity::provideRow(void* ctx, const uint16_t index, fui::ListItem& item) {
  auto* self = static_cast<ReaderHubActivity*>(ctx);
  if (index >= self->rows.size()) return;
  const Row& row = self->rows[index];
  item.actionValue = static_cast<int16_t>(index);
  if (row.kind == Row::Sync) {
    item.label = tr(STR_RH_SYNC);
    item.subtitle = self->statusLine.c_str();
    return;
  }
  const auto& m = self->client->manifest;
  char* buf = self->valueBuf;
  switch (row.kind) {
    case Row::Group:
    case Row::Library:
      item.label = (row.kind == Row::Group ? m.groups[row.index].name : m.libraries[row.index].name).c_str();
      snprintf(buf, sizeof(valueBuf), "%u", unsigned(row.count));
      item.value = buf;
      break;
    case Row::Document: {
      const auto& d = m.documents[row.index];
      item.label = d.title.c_str();
      // Articles have a site, books authors.
      const std::string& by = d.site.empty() ? d.authors : d.site;
      if (!by.empty()) item.subtitle = by.c_str();
      if (row.status == 2) {
        item.value = tr(STR_RH_READ);
      } else if (row.status == 1 && row.percent >= 0) {
        snprintf(buf, sizeof(valueBuf), tr(STR_RH_READING_PERCENT), int(row.percent));
        item.value = buf;
      } else {
        item.value = row.status == 1 ? tr(STR_RH_READING) : tr(STR_RH_UNREAD);
      }
      break;
    }
    case Row::Sync:
      break;
  }
}

void ReaderHubActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  if (listCount() == 0) {
    screen.centeredText(tr(STR_RH_EMPTY), screen.theme().bodyText);
    return;
  }
  fui::ListProps props;
  props.rowProvider = &ReaderHubActivity::provideRow;
  props.rowProviderCtx = this;
  // While syncing, only the Sync row: the reply replaces the manifest the other rows point into.
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;  // physical buttons stay in loop()
  fui::TextStyle label = screen.theme().bodyText;
  label.maxLines = 2;
  props.labelText = label;
  props.subtitleText = screen.theme().smallText;
  props.subtitleText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}

void ReaderHubActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

bool ReaderHubActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool ReaderHubActivity::handleButtons() {
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, HOLD_MS)) {
    onRowLongPress(activeNav().selected);
    return true;
  }
  return UiListActivity::handleButtons();
}

void ReaderHubActivity::activateIndex(const int index) {
  app.clearTapFlash();
  if (index < 0 || index >= listCount()) return;
  const Row row = rows[index];
  switch (row.kind) {
    case Row::Sync:
      if (config && client && loaded != LoadResult::Unreadable) runSync();
      break;
    case Row::Group:
      showLevel(row.index, -1);
      break;
    case Row::Library:
      showLevel(group, row.index);
      break;
    case Row::Document:
      openDocument(index);
      break;
  }
}

void ReaderHubActivity::onRowLongPress(const int index) {
  app.clearTapFlash();
  if (index < 0 || index >= listCount() || rows[index].kind != Row::Document) return;
  const bool read = rows[index].status == 2;
  const char* options[] = {tr(STR_OPEN), read ? tr(STR_RH_MARK_UNREAD) : tr(STR_RH_MARK_READ)};
  {
    RenderLock lock(*this);
    optionPopup.show("", client->manifest.documents[rows[index].index].title.c_str(), options, 2, 0,
                     [this, index, read](const int choice) {
                       if (choice == 0) openDocument(index);
                       if (choice == 1) setRead(index, !read);
                     });
  }
  requestUpdate();
}

void ReaderHubActivity::setRead(const int index, const bool read) {
  if (index < 0 || index >= listCount() || loaded == LoadResult::Unreadable) return;
  const std::string& doc = client->manifest.documents[rows[index].index].id;
  {
    RenderLock lock(*this);
    read ? client->queueMarkRead(doc) : client->queueMarkUnread(doc);
    rows[index].status = read ? 2 : 0;
    rows[index].percent = -1;
  }
  const bool saved = readerhub::saveState(*client, status);
  LOG_INF("RHUB", "marked %s %s, %u queued, state %s", doc.c_str(), read ? "read" : "unread",
          unsigned(client->queue.size()), saved ? "saved" : "NOT saved");
  requestUpdate();
}

void ReaderHubActivity::openDocument(const int index) {
  const auto& m = client->manifest;
  const auto& doc = m.documents[rows[index].index];
  returnTo.group = group >= 0 ? m.groups[group].id : "";
  returnTo.library = library >= 0 ? m.libraries[library].id : "";
  returnTo.document = doc.id;
  const std::string path = readerhub::filePath(doc.id, client->held.at(doc.id));
  returnTo.path = path;
  LOG_INF("RHUB", "opening %s", path.c_str());
  onSelectBook(path);
}

void ReaderHubActivity::runSync() {
  {
    RenderLock lock(*this);
    syncing = true;
    downloadCount = 0;
    updateStatusLine();
  }
  requestUpdateAndWait();

  // The main loop is blocked while the sync runs: pump the input here, as upstream's downloads do.
  bool back = false, home = false;
  const SyncOutcome outcome = readerhub::sync(
      *config, *client, status, {},
      [&] {
        mappedInput.update(true);
        back = back || mappedInput.isPressed(MappedInputManager::Button::Back) ||
               mappedInput.wasPressed(MappedInputManager::Button::Back);
        home = home || mappedInput.wasHomeGesture();
        return back || home;
      },
      [&](const size_t done, const size_t total) {
        {
          RenderLock lock(*this);
          downloadIndex = unsigned(done) + 1;
          downloadCount = unsigned(total);
          updateStatusLine();
        }
        LOG_INF("RHUB", "status line: %s", statusLine.c_str());
        requestUpdate();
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
    onGoHome(HomeMenuItem::READER_HUB);
  } else {
    showLevel(-1, -1);
  }
}

namespace readerhub {

bool backToList(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& bookPath) {
  // Only the document opened from the list: one opened from Home, Recents or the Library goes Home.
  if (returnTo.path.empty() || bookPath != returnTo.path) return false;
  returnTo.path.clear();
  auto activity = makeUniqueNoThrow<ReaderHubActivity>(renderer, mappedInput, /*resume=*/true);
  if (!activity) return false;
  activityManager.replaceActivity(std::move(activity));
  return true;
}

}  // namespace readerhub
