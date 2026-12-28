#include "ReaderHubActivity.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryText.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <ctime>
#include <iterator>
#include <tuple>
#include <utility>

#include "CrossPointState.h"
#include "HubSession.h"
#include "MappedInputManager.h"
#include "ReaderHooks.h"
#include "SyncWorker.h"
#include "WifiIndicator.h"
#include "WifiManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/headerIcons.h"
#include "components/icons/listIcons.h"
#include "components/icons/search32.h"
#include "fontIds.h"
#include "util/BookProgress.h"

namespace fui = freeink::ui;
using readerhub::SyncOutcome;
using readerhub::SyncPhase;

namespace {

// As Library's LONG_PRESS_MS and the file browser's GO_HOME_MS: both file-local upstream.
constexpr unsigned long HOLD_MS = 1000;
// At most one download progress refresh per this, besides the first and the last file. Measured when the sync ran
// on the main task, a refresh held it about 0.5 s (emulator, first sync of 107 documents: 18.5 s on main, 23.5 s
// with 2 s, 19.5 s with 5 s); the count still moves on a slow one.
constexpr unsigned long PROGRESS_REDRAW_MS = 5000;
// As the Library's search field.
constexpr size_t QUERY_MAX = 48;
// returnTo.library for every document of returnTo.group (or of everything).
constexpr const char* ALL_ID = "*";

// The view shown last and the document opened from it (ids: a sync may renumber the manifest).
// Empty after a reboot; path is cleared once Back has used it, query is kept only for that Back.
struct {
  std::string path, group, library, document, query;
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

// The group of each collection, -1 for an ungrouped one.
std::vector<int> libraryGroups(const readerhub::Manifest& m) {
  std::vector<int> groups(m.libraries.size());
  for (size_t i = 0; i < m.libraries.size(); i++) groups[i] = libraryGroup(m, int(i));
  return groups;
}

std::string withCount(const std::string& name, const unsigned count) {
  char n[16];
  snprintf(n, sizeof(n), " (%u)", count);
  return name + n;
}

// Folded (case and accents dropped) substring match.
bool contains(const std::string& text, const std::string& needle) {
  return !text.empty() && library::fold(text).find(needle) != std::string::npos;
}

bool hubSyncable() {
  readerhub::HubLock lock;
  return lock.config() && lock.usable();
}

// reader-kobo's automatic triggers: entering the screen, coming back from a document, a read state changed.
void requestAutoSync(const char* why) {
  if (!hubSyncable()) return;
  LOG_INF("RHUB", "automatic sync: %s", why);
  readerhub::worker::request(readerhub::SyncTrigger::Auto);
}

}  // namespace

void ReaderHubActivity::onEnter() {
  readerhub::hub().reload();
  // A running pass reconciled the card when it started and keeps held up to date while it downloads.
  if (!readerhub::worker::syncing()) {
    readerhub::HubLock lock;
    if (lock.usable()) {
      [[maybe_unused]] readerhub::PsramFirst psram;
      // cppcheck-suppress unreadVariable // the shared client's field, read by the rows and the sync
      lock.client().held = readerhub::reconcileHeldFiles(lock.client().manifest);
    }
  }
  if (entry != Entry::Wake)
    requestAutoSync(entry == Entry::BackFromDocument ? "back from a document" : "screen entered");
  followSync(/*force=*/true);
  UiListActivity::onEnter();
  app.on(ACTION_BAR, &ReaderHubActivity::barActionTrampoline, this);
  app.on(ACTION_BACK, &ReaderHubActivity::backActionTrampoline, this);

  const bool back = entry == Entry::BackFromDocument;
  if (!back) returnTo.query.clear();
  show(returnTo.group, returnTo.library, returnTo.query, Slot::Sync, back ? returnTo.document : std::string());
}

// The view of those ids, else the first collection.
ReaderHubActivity::View ReaderHubActivity::resolve(const readerhub::Manifest& m, const std::string& group,
                                                   const std::string& library) {
  View v;
  v.group = groupIndex(m, group);
  v.library = library == ALL_ID ? ALL : libraryIndex(m, library);
  if (v.library >= 0) v.group = libraryGroup(m, v.library);
  if (v.library == -1 && !m.libraries.empty()) {
    v.library = 0;
    v.group = libraryGroup(m, 0);
  }
  return v;
}

unsigned ReaderHubActivity::countHeld(const readerhub::ReaderHubClient& client, std::vector<uint16_t>& perLibrary,
                                      std::vector<uint16_t>& perGroup) {
  const auto& m = client.manifest;
  perLibrary.assign(m.libraries.size(), 0);
  perGroup.assign(m.groups.size(), 0);
  const std::vector<int> libGroup = libraryGroups(m);
  std::vector<bool> counted(m.groups.size());
  unsigned total = 0;
  for (const auto& d : m.documents) {
    if (client.held.count(d.id) == 0) continue;
    std::fill(counted.begin(), counted.end(), false);
    bool listed = false;
    for (const auto& r : d.ranks) {
      if (r.library >= perLibrary.size()) continue;
      listed = true;
      perLibrary[r.library]++;
      const int g = libGroup[r.library];
      if (g >= 0 && !counted[g]) {
        counted[g] = true;
        perGroup[g]++;
      }
    }
    if (listed) total++;
  }
  return total;
}

// Collections in manifest order, each by rank; a document is listed where it first appears.
// The generation of the manifest the rows index goes to `generation`.
std::vector<ReaderHubActivity::Row> ReaderHubActivity::buildRows(const View v, const std::string& search,
                                                                 uint32_t& generation) const {
  [[maybe_unused]] readerhub::PsramFirst psram;  // per-document: the rows stay, the rest is transient
  std::vector<Row> out;
  readerhub::HubLock lock;
  generation = lock.generation();
  if (!lock.usable() || (v.library == -1 && search.empty())) return out;
  readerhub::ReaderHubClient& client = lock.client();
  const auto& m = client.manifest;
  const std::vector<int> libGroup = libraryGroups(m);
  const auto inView = [&](const uint16_t lib) {
    if (!search.empty() || (v.library == ALL && v.group < 0)) return true;
    return v.library == ALL ? libGroup[lib] == v.group : lib == v.library;
  };
  std::vector<std::tuple<uint16_t, int, uint16_t>> byPlace;  // collection, rank, document
  for (size_t i = 0; i < m.documents.size(); i++) {
    if (client.held.count(m.documents[i].id) == 0) continue;
    for (const auto& r : m.documents[i].ranks)
      if (r.library < m.libraries.size() && inView(r.library)) byPlace.emplace_back(r.library, r.rank, uint16_t(i));
  }
  std::sort(byPlace.begin(), byPlace.end());
  const std::string needle = search.empty() ? std::string() : library::fold(search);
  std::vector<bool> listed(m.documents.size(), false);
  for (const auto& [lib, rank, i] : byPlace) {
    if (listed[i]) continue;
    listed[i] = true;
    const auto& d = m.documents[i];
    // The client keeps title, authors and site; no series or labels.
    if (!needle.empty() && !contains(d.title, needle) && !contains(d.authors, needle) && !contains(d.site, needle))
      continue;
    Row row;
    row.index = i;
    const std::string s = client.status(d.id);
    row.status = s == "read" ? Row::Read : s == "reading" ? Row::Reading : Row::Unread;
    if (row.status == Row::Reading) {
      const std::string& version = client.held.at(d.id);
      const std::string path = readerhub::filePath(d.id, version);
      // A position from another device replaces this device's at the next opening (jumpToApply).
      const auto pending = client.positionToApply(d.id);
      int percent =
          pending && pending->file == version ? epubProgressAt(path, pending->spine, float(pending->fraction)) : -1;
      // A progress file exists only for a document opened on this device.
      if (percent < 0) percent = loadBookProgress(path);
      row.percent = int8_t(percent);
    }
    out.push_back(row);
  }
  return out;
}

int ReaderHubActivity::show(const std::string& group, const std::string& library, std::string search, const Slot focus,
                            const std::string& document, const bool keepPlace) {
  // Ids, resolved under the lock: a sync may replace the manifest at any time. If it does while the rows are
  // built (outside the render lock: they read progress files), they are built again, so nothing asked is dropped.
  for (;;) {
    View next;
    int doc = -1;
    uint32_t resolvedAt;
    {
      readerhub::HubLock lock;
      resolvedAt = lock.generation();
      if (lock.usable()) {
        const auto& m = lock.client().manifest;
        next = resolve(m, group, library);
        const auto it = std::find_if(m.documents.begin(), m.documents.end(),
                                     [&](const auto& d) { return !document.empty() && d.id == document; });
        if (it != m.documents.end()) doc = int(it - m.documents.begin());
      }
    }
    uint32_t generation;
    std::vector<Row> nextRows = buildRows(next, search, generation);
    int selected = -1;
    for (size_t i = 0; i < nextRows.size(); i++)
      if (doc >= 0 && nextRows[i].index == doc) selected = int(i);
    // A new search lands on its first result.
    if (selected < 0 && focus == Slot::Search && !search.empty() && !nextRows.empty()) selected = 0;
    {
      RenderLock lock(*this);
      readerhub::HubLock hubLock;
      if (generation != resolvedAt || hubLock.generation() != generation) {
        LOG_INF("RHUB", "a sync replaced the manifest while the rows were built: built again");
        continue;
      }
      view = next;
      query = std::move(search);
      slotCount = 0;
      slots[slotCount++] = Slot::Wifi;
      slots[slotCount++] = Slot::Sync;
      slots[slotCount++] = Slot::Search;
      title = query.empty() ? tr(STR_READER_HUB) : "“" + query + "”";
      if (hubLock.usable() && query.empty() && view.library != -1) {
        const auto& m = hubLock.client().manifest;
        slots[slotCount++] = Slot::Library;
        libraryLabel = view.group >= 0     ? m.groups[view.group].name
                       : view.library >= 0 ? m.libraries[view.library].name
                                           : tr(STR_RH_ALL);
        if (view.group >= 0) {
          slots[slotCount++] = Slot::Collection;
          collectionLabel = view.library >= 0 ? m.libraries[view.library].name : tr(STR_RH_ALL_COLLECTIONS);
        }
        returnTo.group = view.group >= 0 ? m.groups[view.group].id : "";
        returnTo.library = view.library >= 0 ? m.libraries[view.library].id : ALL_ID;
      }
      if (drawnEpoch == rowsEpoch) {  // the rows on the panel: kept for a tap aimed at them
        drawnRows = std::move(rows);
        drawnGeneration = rowsGeneration;
      }
      rows = std::move(nextRows);
      rowsGeneration = generation;
      rowsEpoch++;
      if (!keepPlace) activeNav().reset();
    }
    const int ring = selected >= 0 ? selected + slotCount : -1;
    if (!keepPlace) select(ring >= 0 ? ring : ringOf(focus));
    return ring;
  }
}

void ReaderHubActivity::refreshRows() {
  const int ring = activeNav().selected;
  const bool onDocument = ring >= slotCount && ring - slotCount < listCount();
  const Slot focus = ring >= 0 && ring < slotCount ? slots[ring] : Slot::Sync;
  const int found = show(returnTo.group, returnTo.library, query, focus, onDocument ? selectedDocument : std::string(),
                         /*keepPlace=*/true);
  // A document no longer listed: the selection stays at its place in the list.
  const int listed = slotCount + listCount();
  select(!onDocument       ? ringOf(focus)
         : found >= 0      ? found
         : listCount() > 0 ? std::min(ring, listed - 1)
                           : 0,
         /*follow=*/false);
}

void ReaderHubActivity::select(const int ring, const bool follow) {
  if (follow) {
    moveSelectionTo(ring);
  } else {
    activeNav().selected = ring;
    requestUpdate();
  }
  noteSelection();
}

void ReaderHubActivity::noteSelection() {
  const int row = activeNav().selected - slotCount;
  if (row < 0 || row >= listCount()) {
    selectedDocument.clear();
    return;
  }
  readerhub::HubLock lock;
  // Rows of a replaced manifest: the id noted before stays.
  if (lock.usable() && lock.generation() == rowsGeneration)
    selectedDocument = lock.client().manifest.documents[rows[row].index].id;
}

int ReaderHubActivity::currentRow(const int drawnRow) {
  RenderLock lock(*this);
  if (drawnEpoch == rowsEpoch) return drawnRow < listCount() ? drawnRow : -1;
  readerhub::HubLock hubLock;
  // The indexes of a replaced manifest name no document any more.
  if (drawnRow < 0 || drawnRow >= int(drawnRows.size()) || drawnGeneration != hubLock.generation() ||
      rowsGeneration != hubLock.generation())
    return -1;
  const auto it =
      std::find_if(rows.begin(), rows.end(), [&](const Row& row) { return row.index == drawnRows[drawnRow].index; });
  return it == rows.end() ? -1 : int(it - rows.begin());
}

int ReaderHubActivity::ringOf(const Slot slot) const {
  for (int i = 0; i < slotCount; i++)
    if (slots[i] == slot) return i;
  return slot == Slot::Sync ? 0 : ringOf(Slot::Sync);  // Sync is always there
}

namespace {
// A stamp before this (2025-01-01, TrustedTime's floor) comes from a clock never set: not shown as a time.
constexpr int64_t MIN_PLAUSIBLE_EPOCH = 1735689600;
// After this long in the join or the request, the line counts the seconds.
constexpr unsigned long ELAPSED_SHOWN_MS = 10000;
constexpr unsigned long ELAPSED_REDRAW_MS = 2000;
}  // namespace

void ReaderHubActivity::updateStatusLine() {
  char line[96];
  const bool paused = readerhub::wifi::paused();  // before the HubLock: the manager's lock is never taken under it
  readerhub::HubLock lock;
  const readerhub::SyncStatus& status = lock.status();
  const auto failure = [&]() -> const char* {
    if (!lock.config()) return tr(STR_RH_NOT_CONFIGURED);
    if (!lock.usable()) return tr(STR_RH_STATE_UNREADABLE);
    if (syncing && shown.phase == SyncPhase::Downloading && shown.total > 0) {
      snprintf(line, sizeof(line), tr(STR_RH_DOWNLOADING), shown.done + 1, shown.total);
      return line;
    }
    if (syncing) {
      const char* text = shown.phase == SyncPhase::Joining ? tr(STR_RH_JOINING) : tr(STR_RH_SYNCING);
      const unsigned long elapsed = millis() - shown.startedMs;
      if (elapsed < ELAPSED_SHOWN_MS) return text;
      snprintf(line, sizeof(line), tr(STR_RH_ELAPSED), text, unsigned(elapsed / 1000));
      return line;
    }
    // The worker's last pass since boot, else the last attempt kept with the state (a sleep sync, a reboot).
    const std::optional<SyncOutcome> outcome =
        shown.outcome ? shown.outcome : readerhub::outcomeFromCode(status.lastAttemptOutcome);
    if (!outcome) return nullptr;
    if (paused && (*outcome == SyncOutcome::Offline || *outcome == SyncOutcome::NotAllowed)) {
      snprintf(line, sizeof(line), tr(STR_RH_PAUSED), unsigned(lock.client().queue.size()));
      return line;
    }
    switch (*outcome) {
      case SyncOutcome::Offline:
        snprintf(line, sizeof(line), tr(STR_RH_OFFLINE), unsigned(lock.client().queue.size()));
        return line;
      case SyncOutcome::Unreachable:
        return tr(STR_RH_UNREACHABLE);
      case SyncOutcome::TokenRefused:
        return tr(STR_RH_TOKEN_REFUSED);
      case SyncOutcome::Error:
        return tr(STR_RH_SYNC_FAILED);
      case SyncOutcome::Stopped:
        snprintf(line, sizeof(line), tr(STR_RH_STOPPED), unsigned(lock.client().queue.size()));
        return line;
      case SyncOutcome::NotAllowed:
        snprintf(line, sizeof(line), tr(STR_RH_WIFI_OFF), unsigned(lock.client().queue.size()));
        return line;
      case SyncOutcome::Ok:
        break;
    }
    return nullptr;
  }();
  // Taken only once a pass has ended, so a running pass does not consume it; kept until the next pass starts.
  if (syncing) {
    refusalLine.clear();
  } else if (const auto refusal = lock.takeSaveRefusal()) {
    char text[96];
    snprintf(text, sizeof(text), tr(STR_RH_SAVE_REFUSED),
             refusal->empty() ? tr(STR_RH_UNKNOWN_ERROR) : refusal->c_str());
    refusalLine = text;
  }
  if (!refusalLine.empty()) {
    statusLine = refusalLine;
  } else if (failure) {
    statusLine = failure;
  } else if (status.lastSyncTime > 0 && status.lastSyncTime < MIN_PLAUSIBLE_EPOCH) {
    statusLine = tr(STR_RH_SYNCED);
  } else if (status.lastSyncTime > 0) {
    const time_t at = time_t(status.lastSyncTime);
    struct tm local;
    localtime_r(&at, &local);
    const auto missing = unsigned(lock.client().pendingDownloads());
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
  if (!self->listClient || index >= self->rows.size()) return;
  const Row& row = self->rows[index];
  item.actionValue = static_cast<int16_t>(index);
  const auto& d = self->listClient->manifest.documents[row.index];
  item.label = d.title.c_str();
  // Articles have a site, books authors.
  const std::string& by = d.site.empty() ? d.authors : d.site;
  if (!by.empty()) item.subtitle = by.c_str();
  if (row.status == Row::Read) {
    item.value = tr(STR_RH_READ);
  } else if (row.status == Row::Reading && row.percent >= 0) {
    snprintf(self->valueBuf, sizeof(valueBuf), tr(STR_RH_READING_PERCENT), int(row.percent));
    item.value = self->valueBuf;
  } else {
    item.value = row.status == Row::Reading ? tr(STR_RH_READING) : tr(STR_RH_UNREAD);
  }
}

void ReaderHubActivity::buildHeader(UiScreen& screen, const int ring) {
  // As the Library's header: back arrow, title, Sync and Search on the right.
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  fui::HeaderProps header;
  header.title = title.c_str();
  header.titleText = theme.titleText;
  header.titleText.align = theme.headerTitleAlign;
  header.sidePadding = theme.headerSidePadding;
  header.minTouchSize = theme.minTouchSize;
  header.styles = theme.popup;
  if (header.styles.normal.border.kind == fui::PaintKind::None && theme.headerUnderline > 0) {
    header.styles.normal.border = fui::Paint::solid(fui::Color::Black);
    header.styles.normal.borderWidth = theme.headerUnderline;
  }
  header.trailingStyles = fui::plainStyles(fui::Paint::solid(fui::Color::Black));
  header.borderEdges = fui::EdgeBottom;
  GUI.applyHeaderStatus(renderer, header);
  if (mappedInput.hasTouch()) {
    header.leadingIcon = fui::bitmapFromIcon(icon_header_back_32);
    header.leadingAction = ACTION_BACK;
  }
  header.trailingIcon = fui::bitmapFromIcon(icon_search_32);
  header.trailingAction = ACTION_BAR;
  header.trailingValue = int16_t(Slot::Search);
  header.trailingAdjacentIcon = fui::bitmapFromIcon(icon_refresh_cw_32);
  header.trailingAdjacentAction = ACTION_BAR;  // during a pass: one more after it
  header.trailingAdjacentValue = int16_t(Slot::Sync);
  const auto frameRect = screen.frame().screen();
  const fui::Rect band = BaseTheme::headerBand(renderer,
                                               fui::Rect{frameRect.x, static_cast<int16_t>(metrics.topPadding),
                                                         frameRect.width, static_cast<int16_t>(metrics.headerHeight)},
                                               header);
  fui::header(screen.frame(), band, header);

  // The header's buttons have no focus state: redraw the focused one, and Sync during a pass, over itself, at
  // header()'s own place for them. That geometry is copied from freeink-sdk's header.h (the trailing
  // and adjacent buttons in header()): check it again when the SDK changes.
  const bool syncFocus = ring >= 0 && ring < slotCount && slots[ring] == Slot::Sync;
  const bool searchFocus = ring >= 0 && ring < slotCount && slots[ring] == Slot::Search;
  const int16_t size = header.trailingSize;
  const int16_t anchor = static_cast<int16_t>(band.right() - 12);
  const auto overdraw = [&](const fui::BitmapRef& icon, const int16_t x, const fui::State state) {
    fui::ButtonProps button;
    button.icon = icon;
    button.state = state;
    button.radius = theme.listRowRadius;
    fui::button(screen.frame(), fui::Rect{x, static_cast<int16_t>(band.y + 4 + header.actionOffsetY), size, size},
                button);
  };
  if (syncing || syncFocus)
    overdraw(fui::bitmapFromIcon(icon_refresh_cw_32), static_cast<int16_t>(anchor - 4 - 2 * size),
             fui::State((syncing ? fui::StateActive : 0) | (syncFocus ? fui::StateFocused : 0)));
  if (searchFocus)
    overdraw(fui::bitmapFromIcon(icon_search_32), static_cast<int16_t>(anchor - size), fui::StateFocused);

  // The Wi-Fi indicator, in the status strip above Sync: its tap area stays in the strip, off Sync's.
  fui::ButtonProps wifi;
  wifi.icon = fui::bitmapFromIcon(readerhub::wifiIcon(readerhub::wifi::radio(), readerhub::wifi::level()));
  wifi.action = ACTION_BAR;
  wifi.value = int16_t(Slot::Wifi);
  wifi.state = ring >= 0 && ring < slotCount && slots[ring] == Slot::Wifi ? fui::StateFocused : fui::StateNormal;
  wifi.radius = theme.listRowRadius;
  constexpr int16_t FOCUS_MARGIN = 3;
  wifi.padding = fui::Insets{FOCUS_MARGIN, FOCUS_MARGIN, FOCUS_MARGIN, FOCUS_MARGIN};
  wifi.minTouchSize = 0;
  wifi.hitPadding = fui::Insets{0, 9, 0, 9};
  fui::button(screen.frame(),
              readerhub::wifiIndicatorRect(screen.target(), band, header)
                  .inset(fui::Insets{-FOCUS_MARGIN, -FOCUS_MARGIN, -FOCUS_MARGIN, -FOCUS_MARGIN}),
              wifi);
}

void ReaderHubActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  const int ring = activeNav().selected;
  buildHeader(screen, ring);
  // As the Library: the line above the button hints is the status line's.
  const int16_t statusReserved = static_cast<int16_t>(renderer.getLineHeight(SMALL_FONT_ID) + 6);
  const Rect area = UITheme::getContentArea(renderer);
  const auto bottomInset = static_cast<int16_t>(renderer.getScreenHeight() - area.y - area.height);
  screen.setContentMarginFromScreen(
      fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                  static_cast<int16_t>(bottomInset + metrics.buttonHintsHeight + statusReserved), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  // The bar: [library v] [collection v], when not searching.
  int dropdowns = 0;
  for (int i = 0; i < slotCount; i++) dropdowns += slots[i] == Slot::Library || slots[i] == Slot::Collection;
  if (dropdowns > 0) {
    const int16_t barH = std::max<int16_t>(theme.minTouchSize,
                                           static_cast<int16_t>(screen.target().lineHeight(theme.bodyText.font) + 16));
    const fui::Rect bar = screen.takeTop(barH, static_cast<int16_t>(metrics.verticalSpacing));
    const auto side = static_cast<int16_t>(metrics.contentSidePadding);
    constexpr int16_t GAP = 8;
    const auto dropW = static_cast<int16_t>((bar.width - 2 * side - GAP * (dropdowns - 1)) / dropdowns);
    int16_t x = static_cast<int16_t>(bar.x + side);
    for (int i = 0; i < slotCount; i++) {
      if (slots[i] != Slot::Library && slots[i] != Slot::Collection) continue;
      fui::DropdownProps drop;
      drop.value = (slots[i] == Slot::Library ? libraryLabel : collectionLabel).c_str();
      drop.action = ACTION_BAR;
      drop.actionValue = int16_t(slots[i]);
      drop.inputMask = fui::InputTouch;
      drop.valueText = theme.bodyText;
      drop.state = ring == i ? fui::StateFocused : fui::StateNormal;
      drop.radius = theme.listRowRadius;
      drop.minTouchSize = theme.minTouchSize;
      drop.styles = fui::defaultButtonStyles();
      drop.styles.normal.border = fui::Paint::solid(fui::Color::Black);
      drop.styles.normal.borderWidth = 1;
      fui::dropdown(screen.frame(), fui::Rect{x, bar.y, dropW, barH}, drop);
      x = static_cast<int16_t>(x + dropW + GAP);
    }
  }

  if (listCount() == 0) {
    const char* empty = syncing             ? tr(STR_RH_SYNCING)
                        : !query.empty()    ? tr(STR_RH_NO_RESULTS)
                        : view.library >= 0 ? tr(STR_RH_EMPTY_COLLECTION)
                                            : tr(STR_RH_EMPTY);
    screen.centeredText(empty, theme.bodyText);
    drawnEpoch = rowsEpoch;
    std::vector<Row>().swap(drawnRows);
    return;
  }
  // The rows' strings point into the manifest until list() is done. A sync replaced it since the rows were
  // built: nothing is drawn, the next loop pass rebuilds them (handleCustomInput).
  readerhub::HubLock lock;
  if (!lock.usable() || lock.generation() != rowsGeneration) return;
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
  listClient = &lock.client();
  screen.list(props);
  listClient = nullptr;
  drawnEpoch = rowsEpoch;
  std::vector<Row>().swap(drawnRows);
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
      mappedInput.mapLabels(query.empty() ? tr(STR_HOME) : tr(STR_BACK), onDocument ? tr(STR_OPEN) : tr(STR_SELECT),
                            tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void ReaderHubActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

bool ReaderHubActivity::handleCustomInput() {
  followSync();
  // A sync replaced the manifest the rows index.
  bool stale;
  {
    readerhub::HubLock lock;
    stale = lock.generation() != rowsGeneration;
  }
  if (stale) refreshRows();
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool ReaderHubActivity::handleButtons() {
  const int ring = activeNav().selected;
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, HOLD_MS)) {
    if (ring >= slotCount) onRowLongPress(ring - slotCount);
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    goBack();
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
  // One ring: the slots, then the documents.
  const int size = slotCount + listCount();
  const auto& n = activeNav();
  buttonNavigator.onNextPress([&] { select(ButtonNavigator::nextIndex(n.selected, size)); });
  buttonNavigator.onPreviousPress([&] { select(ButtonNavigator::previousIndex(n.selected, size)); });
  buttonNavigator.onNextContinuous(
      [&] { select(ButtonNavigator::nextPageIndex(n.selected, size, n.inputPageRows())); });
  buttonNavigator.onPreviousContinuous(
      [&] { select(ButtonNavigator::previousPageIndex(n.selected, size, n.inputPageRows())); });
}

void ReaderHubActivity::onRowAction(const fui::ActionEvent& event) {
  const int row = currentRow(event.value);
  if (row < 0) {
    app.clearTapFlash();
    LOG_INF("RHUB", "tap on row %d of a frame whose manifest a sync replaced, ignored", event.value);
    return;
  }
  activeNav().selected = row + slotCount;  // ring position, not row
  noteSelection();
  if (event.longPress) {
    onRowLongPress(row);
    return;
  }
  activateIndex(row);
}

void ReaderHubActivity::barActionTrampoline(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<ReaderHubActivity*>(user);
  self->app.clearTapFlash();
  const auto slot = static_cast<Slot>(event.value);
  self->activeNav().selected = self->ringOf(slot);
  self->noteSelection();
  self->activateSlot(slot);
}

void ReaderHubActivity::backActionTrampoline(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<ReaderHubActivity*>(user);
  self->app.clearTapFlash();
  self->goBack();
}

// Out of the search results, else Home.
void ReaderHubActivity::goBack() {
  if (query.empty()) {
    onGoHome(HomeMenuItem::READER_HUB);
    return;
  }
  show(returnTo.group, returnTo.library, {}, Slot::Search);
}

void ReaderHubActivity::activateSlot(const Slot slot) {
  switch (slot) {
    case Slot::Sync:
      startSync();
      break;
    case Slot::Search:
      openSearch();
      break;
    case Slot::Library:
      pickLibrary();
      break;
    case Slot::Collection:
      pickCollection();
      break;
    case Slot::Wifi:
      pickWifiPosition();
      break;
  }
}

void ReaderHubActivity::startSync() {
  if (!hubSyncable()) return;
  LOG_INF("RHUB", "sync asked%s", readerhub::worker::running() ? " during a pass" : "");
  readerhub::worker::request(readerhub::SyncTrigger::Manual);
  followSync(/*force=*/true);  // a task that could not start ends the pass at once
}

void ReaderHubActivity::openSearch() {
  {
    readerhub::HubLock lock;
    if (!lock.usable()) return;
  }
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_SEARCH), query, QUERY_MAX,
                                                           InputType::Text);
  if (!keyboard) {
    LOG_ERR("RHUB", "OOM: search keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    show(returnTo.group, returnTo.library, std::get<KeyboardResult>(result.data).text, Slot::Search);
    LOG_INF("RHUB", "search \"%s\": %u documents", query.c_str(), unsigned(rows.size()));
  });
}

// "All", then groups and ungrouped collections in the manifest's order: a group takes its first
// collection's place, and opens on its first collection with documents on the card.
void ReaderHubActivity::pickLibrary() {
  // Group and collection ids: a sync may replace the manifest while the picker is open.
  std::vector<std::pair<std::string, std::string>> targets{{"", ALL_ID}};
  std::vector<std::string> options;
  int current = 0;
  {
    readerhub::HubLock lock;
    if (!lock.usable()) return;
    const auto& m = lock.client().manifest;
    const View v = resolve(m, returnTo.group, returnTo.library);  // `view` may index a manifest replaced since
    std::vector<uint16_t> perLibrary, perGroup;
    const unsigned total = countHeld(lock.client(), perLibrary, perGroup);
    const std::vector<int> libGroup = libraryGroups(m);
    std::vector<int> opens(m.groups.size(), -1);  // per group
    for (size_t i = 0; i < m.libraries.size(); i++) {
      const int g = libGroup[i];
      if (g >= 0 && (opens[g] < 0 || (perLibrary[opens[g]] == 0 && perLibrary[i] > 0))) opens[g] = int(i);
    }
    options.push_back(withCount(tr(STR_RH_ALL), total));
    std::vector<bool> groupListed(m.groups.size(), false);
    for (size_t i = 0; i < m.libraries.size(); i++) {
      const int g = libGroup[i];
      if (g >= 0 && groupListed[g]) continue;
      if (g >= 0 ? g == v.group : int(i) == v.library) current = int(targets.size());
      if (g >= 0) {
        groupListed[g] = true;
        targets.emplace_back(m.groups[g].id, m.libraries[opens[g]].id);
        options.push_back(withCount(m.groups[g].name, perGroup[g]));
      } else {
        targets.emplace_back("", m.libraries[i].id);
        options.push_back(withCount(m.libraries[i].name, perLibrary[i]));
      }
    }
  }
  {
    RenderLock lock(*this);
    optionPopup.show(StrId::STR_RH_LIBRARY, std::move(options), current, [this, targets](const int choice) {
      show(targets[choice].first, targets[choice].second, {}, Slot::Library);
    });
  }
  requestUpdate();
}

// "All" of the group, then its collections.
void ReaderHubActivity::pickCollection() {
  std::vector<std::string> targets{ALL_ID};  // collection ids, as pickLibrary()'s
  std::vector<std::string> options;
  int current = 0;
  {
    readerhub::HubLock lock;
    if (!lock.usable()) return;
    const auto& m = lock.client().manifest;
    const View v = resolve(m, returnTo.group, returnTo.library);  // `view` may index a manifest replaced since
    if (v.group < 0) return;
    std::vector<uint16_t> perLibrary, perGroup;
    countHeld(lock.client(), perLibrary, perGroup);
    const std::vector<int> libGroup = libraryGroups(m);
    options.push_back(withCount(tr(STR_RH_ALL_COLLECTIONS), perGroup[v.group]));
    for (size_t i = 0; i < m.libraries.size(); i++) {
      if (libGroup[i] != v.group) continue;
      if (int(i) == v.library) current = int(targets.size());
      targets.push_back(m.libraries[i].id);
      options.push_back(withCount(m.libraries[i].name, perLibrary[i]));
    }
  }
  {
    RenderLock lock(*this);
    optionPopup.show(StrId::STR_RH_COLLECTION, std::move(options), current, [this, targets](const int choice) {
      show(returnTo.group, targets[choice], {}, Slot::Collection);
    });
  }
  requestUpdate();
}

void ReaderHubActivity::pickWifiPosition() {
  static constexpr StrId OPTIONS[] = {StrId::STR_RH_WIFI_ALWAYS, StrId::STR_RH_WIFI_ON_DEMAND,
                                      StrId::STR_RH_WIFI_POSITION_OFF};
  static constexpr readerhub::WifiMode MODES[] = {readerhub::WifiMode::Always, readerhub::WifiMode::OnDemand,
                                                  readerhub::WifiMode::Off};
  const readerhub::WifiMode current = readerhub::wifi::mode();
  const int index = int(std::find(std::begin(MODES), std::end(MODES), current) - std::begin(MODES));
  {
    RenderLock lock(*this);
    optionPopup.show(StrId::STR_RH_WIFI, OPTIONS, 3, index, [this](const int choice) {
      if (!readerhub::wifi::setMode(MODES[choice])) return;
      if (MODES[choice] != readerhub::WifiMode::Off) {
        requestAutoSync("Wi-Fi position");
        return;
      }
      // reader-kobo: towards "off" nothing starts and the line says so, until the next pass.
      if (readerhub::worker::running()) return;
      {
        RenderLock renderLock(*this);
        shown.outcome = SyncOutcome::NotAllowed;
        updateStatusLine();
      }
      LOG_INF("RHUB", "status line: %s", statusLine.c_str());
      requestUpdate();
    });
  }
  requestUpdate();
}

void ReaderHubActivity::activateIndex(const int index) {
  app.clearTapFlash();
  if (index < 0 || index >= listCount()) return;
  const std::string id = rowDocument(index);
  if (id.empty()) LOG_INF("RHUB", "row %d: a sync replaced its manifest, ignored", index);
  openDocument(id);
}

std::string ReaderHubActivity::rowDocument(const int row) const {
  readerhub::HubLock lock;
  if (!lock.usable() || lock.generation() != rowsGeneration || row < 0 || row >= listCount()) return {};
  return lock.client().manifest.documents[rows[row].index].id;
}

void ReaderHubActivity::onRowLongPress(const int index) {
  app.clearTapFlash();
  if (index < 0 || index >= listCount()) return;
  // A document being read can go either way.
  const bool offerRead = rows[index].status != Row::Read;
  const bool offerUnread = rows[index].status != Row::Unread;
  // The id, not the row: a sync may rebuild the rows while the options are shown.
  std::string doc, docTitle;
  {
    readerhub::HubLock lock;
    if (!lock.usable() || lock.generation() != rowsGeneration) return;
    const auto& d = lock.client().manifest.documents[rows[index].index];
    doc = d.id;
    docTitle = d.title;
  }
  {
    const char* options[3] = {tr(STR_OPEN)};
    int count = 1;
    if (offerRead) options[count++] = tr(STR_RH_MARK_READ);
    if (offerUnread) options[count++] = tr(STR_RH_MARK_UNREAD);
    RenderLock lock(*this);
    optionPopup.show("", docTitle.c_str(), options, count, 0, [this, doc, offerRead](const int choice) {
      if (choice == 0) openDocument(doc);
      if (choice == 1) setRead(doc, offerRead);
      if (choice == 2) setRead(doc, false);
    });
  }
  requestUpdate();
}

void ReaderHubActivity::openDocument(const std::string& id) {
  if (id.empty()) return;
  std::string path;
  {
    readerhub::HubLock lock;
    if (!lock.usable()) return;
    const auto held = lock.client().held.find(id);
    if (held == lock.client().held.end()) {
      LOG_INF("RHUB", "%s is no longer on the card", id.c_str());
      return;
    }
    path = readerhub::filePath(id, held->second);
  }
  returnTo.document = id;
  returnTo.query = query;
  returnTo.path = path;
  LOG_INF("RHUB", "opening %s", path.c_str());
  onSelectBook(path);
}

void ReaderHubActivity::setRead(const std::string& id, const bool read) {
  std::string path;  // unread: the book reopens at its start
  {
    RenderLock renderLock(*this);
    readerhub::HubLock lock;
    if (!lock.usable()) return;
    const auto& docs = lock.client().manifest.documents;
    if (std::none_of(docs.begin(), docs.end(), [&](const auto& d) { return d.id == id; })) return;
    read ? lock.client().queueMarkRead(id) : lock.client().queueMarkUnread(id);
    const auto held = lock.client().held.find(id);
    if (!read && held != lock.client().held.end()) path = readerhub::filePath(id, held->second);
    if (lock.generation() == rowsGeneration) {
      for (Row& row : rows) {
        if (docs[row.index].id != id) continue;
        row.status = read ? Row::Read : Row::Unread;
        row.percent = -1;
      }
    }
  }
  {
    readerhub::HubLock lock;
    const bool saved = lock.save();
    LOG_INF("RHUB", "marked %s %s, %u queued, state %s", id.c_str(), read ? "read" : "unread",
            unsigned(lock.client().queue.size()), saved ? "saved" : "NOT saved");
  }
  if (!path.empty()) readerhub::forgetReadingPosition(path);
  requestAutoSync(read ? "marked read" : "marked unread");
  requestUpdate();
}

void ReaderHubActivity::followSync(const bool force) {
  const bool running = readerhub::worker::running();
  if (!force && !running && !syncing) return;
  const readerhub::worker::Snapshot now = readerhub::worker::snapshot();
  const unsigned long t = millis();
  const bool startedOrEnded = running != syncing;
  const bool phaseChanged = now.phase != shown.phase || now.startedMs != shown.startedMs;
  const bool downloading = running && now.phase == SyncPhase::Downloading;
  // A file landed (or failed) since the last draw.
  const bool progressed = downloading && (now.done != shown.done || now.total != shown.total);
  const bool progressDue =
      progressed && (now.done == 0 || now.done + 1 == now.total || t - lastProgressDraw >= PROGRESS_REDRAW_MS);
  const bool counterDue =
      running && !downloading && t - now.startedMs >= ELAPSED_SHOWN_MS && t - lastCounterDraw >= ELAPSED_REDRAW_MS;
  if (!force && !startedOrEnded && !(running && phaseChanged) && !progressDue && !counterDue) return;
  const bool landed = (progressDue && now.done > shown.done) || (startedOrEnded && !running);
  const std::string before = statusLine;
  {
    RenderLock lock(*this);
    syncing = running;
    shown = now;
    updateStatusLine();
  }
  if (progressDue) lastProgressDraw = t;
  if (counterDue) lastCounterDraw = t;
  if (statusLine != before) LOG_INF("RHUB", "status line: %s", statusLine.c_str());
  // Files on the card since the rows were built: the list shows them. Not from onEnter(), which shows the rows.
  if (landed && !force) {
    refreshRows();
  } else if (force || startedOrEnded || statusLine != before) {
    requestUpdate();  // an e-ink refresh: only for a change
  }
}

namespace readerhub {

bool backToList(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& bookPath) {
  // Only the document opened from the list: one opened from Home, Recents or the Library goes Home.
  if (returnTo.path.empty() || bookPath != returnTo.path) return false;
  returnTo.path.clear();
  auto activity =
      makeUniqueNoThrow<ReaderHubActivity>(renderer, mappedInput, ReaderHubActivity::Entry::BackFromDocument);
  if (!activity) return false;
  activityManager.replaceActivity(std::move(activity));
  return true;
}

bool homeKeyAction(Activity& current, GfxRenderer& renderer, MappedInputManager& mappedInput) {
  if (mappedInput.homeButtonAction() != HomeButtonAction::ReaderHub) return false;
  if (current.getName() == "ReaderHub") {
    activityManager.goHome(HomeMenuItem::READER_HUB);
    return true;
  }
  // Popups over the reader close first, as with Home.
  if (current.handleHomeGesture()) return true;
  // The reader under one of its screens (contents, dictionary, ...) counts.
  if (activityManager.isReaderActivity() && backToList(renderer, mappedInput, APP_STATE.openEpubPath)) return true;
  auto activity = makeUniqueNoThrow<ReaderHubActivity>(renderer, mappedInput);
  if (activity) {
    activityManager.replaceActivity(std::move(activity));
  } else {
    LOG_ERR("RHUB", "OOM: reader-hub screen");
  }
  return true;
}

namespace {
// Present when the device slept on the reader-hub screen: returnTo.group, then returnTo.library, one per line.
std::string wakeScreenPath() { return std::string(DIR) + "/wake-screen"; }
}  // namespace

void noteSleepScreen(const std::string& screen) {
  const std::string path = wakeScreenPath();
  if (screen != "ReaderHub") {
    if (Storage.exists(path.c_str())) Storage.remove(path.c_str());
    return;
  }
  const bool saved = Storage.writeFile(path.c_str(), String((returnTo.group + "\n" + returnTo.library + "\n").c_str()));
  LOG_INF("RHUB", "wake screen %s", saved ? "saved" : "NOT saved");
}

bool takeWakeScreen() {
  const std::string path = wakeScreenPath();
  if (!Storage.exists(path.c_str())) return false;
  std::string view;
  // Ids are short; an unreadable or cut file leaves the default view.
  if (Storage.readFileToString("RHUB", path, 512, view)) {
    const size_t first = view.find('\n');
    const size_t second = first == std::string::npos ? std::string::npos : view.find('\n', first + 1);
    if (second != std::string::npos) {
      returnTo.group = view.substr(0, first);
      returnTo.library = view.substr(first + 1, second - first - 1);
    }
  }
  Storage.remove(path.c_str());
  return true;
}

bool openOnWake(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool cleanRefresh) {
  auto activity = makeUniqueNoThrow<ReaderHubActivity>(renderer, mappedInput, ReaderHubActivity::Entry::Wake);
  if (!activity) return false;
  // The list paints with FAST_REFRESH, which leaves the sleep image showing through.
  if (cleanRefresh) renderer.promoteNextRefresh(HalDisplay::HALF_REFRESH);
  LOG_INF("RHUB", "woke on the reader-hub screen%s", cleanRefresh ? ", clean refresh" : "");
  activityManager.replaceActivity(std::move(activity));
  return true;
}

}  // namespace readerhub
