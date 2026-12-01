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
#include "components/icons/listIcons.h"
#include "fontIds.h"
#include "util/BookProgress.h"

namespace fui = freeink::ui;
using readerhub::LoadResult;
using readerhub::SyncOutcome;

namespace {

// As Library's LONG_PRESS_MS and the file browser's GO_HOME_MS: both file-local upstream.
constexpr unsigned long HOLD_MS = 1000;

// The collection shown last and the document opened from it (ids: a sync may renumber the manifest).
// Empty after a reboot; path is cleared once Back has used it.
struct {
  std::string path, library, document;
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

int libraryGroup(const readerhub::Manifest& m, const int library) {
  const std::string& g = m.libraries[library].group;
  return g.empty() ? -1 : groupIndex(m, g);
}

// The collection shown last, else the first one; -1 with none.
int rememberedLibrary(const readerhub::Manifest& m) {
  const int lib = libraryIndex(m, returnTo.library);
  return lib >= 0 || m.libraries.empty() ? lib : 0;
}

std::string withCount(const std::string& name, const unsigned count) {
  char n[16];
  snprintf(n, sizeof(n), " (%u)", count);
  return name + n;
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
  app.on(ACTION_BAR, &ReaderHubActivity::barActionTrampoline, this);

  int lib = -1, doc = -1;
  if (client) {
    const auto& m = client->manifest;
    lib = rememberedLibrary(m);
    if (resume) {
      const auto& docs = m.documents;
      const auto it = std::find_if(docs.begin(), docs.end(), [](const auto& d) { return d.id == returnTo.document; });
      if (it != docs.end()) doc = int(it - docs.begin());
    }
  }
  show(lib, Slot::Sync, doc);
}

void ReaderHubActivity::onExit() {
  UiListActivity::onExit();
  client.reset();
}

const char* ReaderHubActivity::headerTitle() const { return tr(STR_READER_HUB); }

void ReaderHubActivity::countHeld(std::vector<uint16_t>& perLibrary, std::vector<uint16_t>& perGroup) const {
  const auto& m = client->manifest;
  perLibrary.assign(m.libraries.size(), 0);
  perGroup.assign(m.groups.size(), 0);
  std::vector<int> libGroup(m.libraries.size());
  for (size_t i = 0; i < m.libraries.size(); i++) libGroup[i] = libraryGroup(m, int(i));
  std::vector<bool> counted(m.groups.size());
  for (const auto& d : m.documents) {
    if (client->held.count(d.id) == 0) continue;
    std::fill(counted.begin(), counted.end(), false);
    for (const auto& r : d.ranks) {
      if (r.library >= perLibrary.size()) continue;
      perLibrary[r.library]++;
      const int g = libGroup[r.library];
      if (g >= 0 && !counted[g]) {
        counted[g] = true;
        perGroup[g]++;
      }
    }
  }
}

std::vector<ReaderHubActivity::Row> ReaderHubActivity::buildRows(const int lib) const {
  std::vector<Row> out;
  if (!client || lib < 0) return out;
  const auto& m = client->manifest;
  std::vector<std::pair<int, uint16_t>> byRank;  // rank, document
  for (size_t i = 0; i < m.documents.size(); i++) {
    if (client->held.count(m.documents[i].id) == 0) continue;
    for (const auto& r : m.documents[i].ranks)
      if (r.library == lib) byRank.emplace_back(r.rank, uint16_t(i));
  }
  std::sort(byRank.begin(), byRank.end());
  for (const auto& [rank, i] : byRank) {
    Row row;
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

void ReaderHubActivity::show(const int lib, const Slot focus, const int document) {
  std::vector<Row> next = buildRows(lib);  // reads progress files: outside the lock
  int selected = -1;
  for (size_t i = 0; i < next.size(); i++)
    if (document >= 0 && next[i].index == document) selected = int(i);
  {
    RenderLock lock(*this);
    library = lib;
    group = -1;
    slotCount = 0;
    sourceName.clear();
    collectionName.clear();
    if (client && lib >= 0) {
      const auto& m = client->manifest;
      group = libraryGroup(m, lib);
      slots[slotCount++] = Slot::Source;
      sourceName = group >= 0 ? m.groups[group].name : m.libraries[lib].name;
      if (group >= 0) {
        slots[slotCount++] = Slot::Collection;
        collectionName = m.libraries[lib].name;
      }
      returnTo.library = m.libraries[lib].id;
    }
    slots[slotCount++] = Slot::Sync;
    rows = std::move(next);
    activeNav().reset();
  }
  moveSelectionTo(selected >= 0 ? selected + slotCount : ringOf(focus));
}

int ReaderHubActivity::ringOf(const Slot slot) const {
  for (int i = 0; i < slotCount; i++)
    if (slots[i] == slot) return i;
  return slotCount - 1;  // Sync, always there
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
    const auto missing = unsigned(client->pendingDownloads());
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
  const auto& d = self->client->manifest.documents[row.index];
  item.label = d.title.c_str();
  // Articles have a site, books authors.
  const std::string& by = d.site.empty() ? d.authors : d.site;
  if (!by.empty()) item.subtitle = by.c_str();
  if (row.status == 2) {
    item.value = tr(STR_RH_READ);
  } else if (row.status == 1 && row.percent >= 0) {
    snprintf(self->valueBuf, sizeof(valueBuf), tr(STR_RH_READING_PERCENT), int(row.percent));
    item.value = self->valueBuf;
  } else {
    item.value = row.status == 1 ? tr(STR_RH_READING) : tr(STR_RH_UNREAD);
  }
}

void ReaderHubActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  // As the Library: the line above the button hints is the status line's.
  const int16_t statusReserved = static_cast<int16_t>(renderer.getLineHeight(SMALL_FONT_ID) + 6);
  const Rect area = UITheme::getContentArea(renderer);
  const auto bottomInset = static_cast<int16_t>(renderer.getScreenHeight() - area.y - area.height);
  screen.setContentMarginFromScreen(
      fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                  static_cast<int16_t>(bottomInset + metrics.buttonHintsHeight + statusReserved), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  // The bar: [source v] [collection v] [sync], each a ring slot.
  const int ring = activeNav().selected;
  const int16_t barH =
      std::max<int16_t>(theme.minTouchSize, static_cast<int16_t>(screen.target().lineHeight(theme.bodyText.font) + 16));
  const fui::Rect bar = screen.takeTop(barH, static_cast<int16_t>(metrics.verticalSpacing));
  const auto side = static_cast<int16_t>(metrics.contentSidePadding);
  constexpr int16_t GAP = 8;
  const int16_t syncW = barH;
  const int dropdowns = slotCount - 1;
  int16_t x = static_cast<int16_t>(bar.x + side);
  const int16_t dropW =
      dropdowns > 0 ? static_cast<int16_t>((bar.width - 2 * side - syncW - GAP * dropdowns) / dropdowns) : 0;
  for (int i = 0; i < slotCount; i++) {
    const auto state = !syncing && ring == i ? fui::StateFocused : fui::StateNormal;
    if (slots[i] == Slot::Sync) {
      fui::ButtonProps sync;
      sync.icon = fui::bitmapFromIcon(icon_refresh_cw_24);
      sync.action = ACTION_BAR;
      sync.value = int16_t(Slot::Sync);
      sync.inputMask = fui::InputTouch;
      sync.state = syncing ? fui::StateActive : state;
      sync.enabled = !syncing;
      sync.radius = theme.listRowRadius;
      sync.minTouchSize = theme.minTouchSize;
      fui::button(screen.frame(), fui::Rect{static_cast<int16_t>(bar.right() - side - syncW), bar.y, syncW, barH},
                  sync);
      continue;
    }
    fui::DropdownProps drop;
    // While syncing the manifest is being replaced: the names are copies, but nothing to pick.
    drop.value = (slots[i] == Slot::Source ? sourceName : collectionName).c_str();
    drop.action = ACTION_BAR;
    drop.actionValue = int16_t(slots[i]);
    drop.inputMask = fui::InputTouch;
    drop.valueText = theme.bodyText;
    drop.state = state;
    drop.enabled = !syncing;
    drop.radius = theme.listRowRadius;
    drop.minTouchSize = theme.minTouchSize;
    drop.styles = fui::defaultButtonStyles();
    drop.styles.normal.border = fui::Paint::solid(fui::Color::Black);
    drop.styles.normal.borderWidth = 1;
    fui::dropdown(screen.frame(), fui::Rect{x, bar.y, dropW, barH}, drop);
    x = static_cast<int16_t>(x + dropW + GAP);
  }

  if (listCount() == 0) {
    screen.centeredText(syncing ? tr(STR_RH_SYNCING) : tr(STR_RH_EMPTY), theme.bodyText);
    return;
  }
  fui::ListProps props;
  props.rowProvider = &ReaderHubActivity::provideRow;
  props.rowProviderCtx = this;
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;  // physical buttons stay in loop()
  fui::TextStyle label = theme.bodyText;
  label.maxLines = 2;
  props.labelText = label;
  props.subtitleText = theme.smallText;
  props.subtitleText.maxLines = 2;
  syncListViewport(screen, props, slotCount);
  screen.list(props);
}

void ReaderHubActivity::drawFooter() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect area = UITheme::getContentArea(renderer);
  const int x = area.x + metrics.contentSidePadding;
  const int y = area.y + area.height - metrics.buttonHintsHeight - renderer.getLineHeight(SMALL_FONT_ID);
  const std::string line =
      renderer.truncatedText(SMALL_FONT_ID, statusLine.c_str(), area.width - 2 * metrics.contentSidePadding);
  // A bottom bar, as Plato's: a rule, then the status.
  renderer.drawLine(area.x, y - 3, area.x + area.width - 1, y - 3);
  renderer.drawText(SMALL_FONT_ID, x, y, line.c_str(), true);
  const bool onDocument = activeNav().selected >= slotCount;
  const auto labels =
      mappedInput.mapLabels(tr(STR_HOME), onDocument ? tr(STR_OPEN) : tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void ReaderHubActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

bool ReaderHubActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool ReaderHubActivity::handleButtons() {
  const int ring = activeNav().selected;
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, HOLD_MS)) {
    if (ring >= slotCount) onRowLongPress(ring - slotCount);
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome(HomeMenuItem::READER_HUB);
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (ring >= 0 && ring < slotCount) {
      activateSlot(slots[ring]);
    } else if (ring - slotCount < listCount()) {
      activateIndex(ring - slotCount);
    }
    return true;
  }
  return false;
}

void ReaderHubActivity::navigateButtons() {
  // One ring: the bar's slots, then the documents.
  const int size = slotCount + listCount();
  const auto& n = activeNav();
  buttonNavigator.onNextPress([&] { moveSelectionTo(ButtonNavigator::nextIndex(n.selected, size)); });
  buttonNavigator.onPreviousPress([&] { moveSelectionTo(ButtonNavigator::previousIndex(n.selected, size)); });
  buttonNavigator.onNextContinuous(
      [&] { moveSelectionTo(ButtonNavigator::nextPageIndex(n.selected, size, n.inputPageRows())); });
  buttonNavigator.onPreviousContinuous(
      [&] { moveSelectionTo(ButtonNavigator::previousPageIndex(n.selected, size, n.inputPageRows())); });
}

void ReaderHubActivity::onRowAction(const fui::ActionEvent& event) {
  activeNav().selected = event.value + slotCount;  // ring position, not row
  if (event.longPress) {
    onRowLongPress(event.value);
    return;
  }
  activateIndex(event.value);
}

void ReaderHubActivity::barActionTrampoline(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<ReaderHubActivity*>(user);
  self->app.clearTapFlash();
  const auto slot = static_cast<Slot>(event.value);
  self->activeNav().selected = self->ringOf(slot);
  self->activateSlot(slot);
}

void ReaderHubActivity::activateSlot(const Slot slot) {
  switch (slot) {
    case Slot::Source:
      pickSource();
      break;
    case Slot::Collection:
      pickCollection();
      break;
    case Slot::Sync:
      if (config && client && loaded != LoadResult::Unreadable) runSync();
      break;
  }
}

// Groups and ungrouped collections, in the manifest's order: a group takes its first collection's place,
// and opens on its first collection with documents on the card.
void ReaderHubActivity::pickSource() {
  if (!client || library < 0) return;
  const auto& m = client->manifest;
  std::vector<uint16_t> perLibrary, perGroup;
  countHeld(perLibrary, perGroup);
  std::vector<int> opens(m.groups.size(), -1);  // per group
  for (size_t i = m.libraries.size(); i-- > 0;) {
    const int g = libraryGroup(m, int(i));
    if (g >= 0 && (opens[g] < 0 || perLibrary[i] > 0 || perLibrary[opens[g]] == 0)) opens[g] = int(i);
  }
  std::vector<int> targets;  // libraries
  std::vector<std::string> options;
  std::vector<bool> shown(m.groups.size(), false);
  int current = 0;
  for (size_t i = 0; i < m.libraries.size(); i++) {
    const int g = libraryGroup(m, int(i));
    if (g >= 0 && shown[g]) continue;
    if (g >= 0 ? g == group : int(i) == library) current = int(targets.size());
    if (g >= 0) {
      shown[g] = true;
      targets.push_back(opens[g]);
      options.push_back(withCount(m.groups[g].name, perGroup[g]));
    } else {
      targets.push_back(int(i));
      options.push_back(withCount(m.libraries[i].name, perLibrary[i]));
    }
  }
  {
    RenderLock lock(*this);
    optionPopup.show(StrId::STR_RH_SOURCE, std::move(options), current,
                     [this, targets](const int choice) { show(targets[choice], Slot::Source); });
  }
  requestUpdate();
}

void ReaderHubActivity::pickCollection() {
  if (!client || group < 0) return;
  const auto& m = client->manifest;
  std::vector<uint16_t> perLibrary, perGroup;
  countHeld(perLibrary, perGroup);
  std::vector<int> targets;
  std::vector<std::string> options;
  int current = 0;
  for (size_t i = 0; i < m.libraries.size(); i++) {
    if (libraryGroup(m, int(i)) != group) continue;
    if (int(i) == library) current = int(targets.size());
    targets.push_back(int(i));
    options.push_back(withCount(m.libraries[i].name, perLibrary[i]));
  }
  {
    RenderLock lock(*this);
    optionPopup.show(StrId::STR_RH_COLLECTION, std::move(options), current,
                     [this, targets](const int choice) { show(targets[choice], Slot::Collection); });
  }
  requestUpdate();
}

void ReaderHubActivity::activateIndex(const int index) {
  app.clearTapFlash();
  if (index >= 0 && index < listCount()) openDocument(index);
}

void ReaderHubActivity::onRowLongPress(const int index) {
  app.clearTapFlash();
  if (index < 0 || index >= listCount()) return;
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
    show(rememberedLibrary(client->manifest), Slot::Sync);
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
