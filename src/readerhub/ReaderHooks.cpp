#include "ReaderHooks.h"

#include <ChapterXPathResolver.h>
#include <CrossPointPosition.h>
#include <Epub.h>
#include <Epub/Section.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <TrustedTime.h>

#include <algorithm>
#include <set>
#include <utility>

#include "Band.h"
#include "HubSession.h"
#include "Position.h"
#include "Storage.h"
#include "SyncRunner.h"
#include "SyncText.h"
#include "SyncWorker.h"
#include "WifiManager.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr unsigned long SLEEP_BUDGET_MS = 60000;
// The open document, when the position read here could not be shown at its opening.
std::string unplacedDoc;
std::string reopenedBook;  // noteReopen()
bool reopenedOnWake = false;

struct SleepPlan {
  HubConfig config;
  SleepSync kind;
  int64_t lastSync;
  std::string open;  // the document open at sleep, or ""
};
const std::string* sleepBook = nullptr;  // noteSleepBook()
bool sleepNetworkAllowed = false;
std::optional<SleepPlan> sleepPlan;
std::string sleepBand;  // on the sleep screen, "" for none
bool sleepResultPending = false;

// The words for a pass's outcome. Not under a HubLock: it takes one.
std::string resultText(const SyncOutcome outcome) {
  // Before the HubLock: the Wi-Fi manager is not called under it.
  const bool paused = wifi::paused();
  HubLock lock;
  if (!lock.config()) return tr(STR_RH_NOT_CONFIGURED);
  if (!lock.usable()) return tr(STR_RH_STATE_UNREADABLE);
  if (outcome != SyncOutcome::Ok) return outcomeText(outcome, paused, unsigned(lock.client().pendingSends()));
  return syncedAtText(lock.status().lastAttemptTime);
}

void showSleepResult(const SyncOutcome outcome) {
  if (sleepBand.empty()) return;
  sleepBand = resultText(outcome);
  sleepResultPending = true;
}

// Why an automatic sync did not run, on the card too. Not under a HubLock: it reads the Wi-Fi manager.
const char* notAllowedCause() { return wifi::paused() ? "automatic syncs paused" : "Wi-Fi off"; }

// Only for something left to send: a line at every sleep would fill the card's log.
void logSleepSkip(const char* cause, const size_t unsent) {
  if (unsent > 0) logToCard(std::string("sync sleep skipped: ") + cause + ", " + std::to_string(unsent) + " to send");
}

// As the sleep path's own Wi-Fi join (main.cpp joinWifiForSleep): only a known low battery skips an automatic sync.
bool batteryLow(const char* sync) {
  uint16_t battery = 0;
  if (!powerManager.readBatteryPercentage(battery) || battery >= 20) return false;
  LOG_INF(TAG, "%s skipped: battery %u%%", sync, unsigned(battery));
  return true;
}

std::optional<uint32_t> countVisible(void* ctx, const int spine) {
  return ChapterXPathResolver::countVisibleText(*static_cast<const std::shared_ptr<Epub>*>(ctx), spine);
}

// The page shown as a position of this file version; total: the spine item's visible codepoints.
std::optional<Position> positionShown(const std::shared_ptr<Epub>& epub, const std::string& version,
                                      const CrossPointPosition& position, uint32_t& total) {
  if (!position.hasVisibleTextOffset) return std::nullopt;
  const auto counted = ChapterXPathResolver::countVisibleText(epub, position.spineIndex);
  if (!counted) return std::nullopt;
  total = *counted;
  return Position{1, version, position.spineIndex, fractionFromOffset(position.visibleTextOffset, total), true};
}

// readerClosing()'s rules. why: what the log says happened to the book.
void queuePage(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position,
               const bool atEnd, const char* why) {
  std::string doc, version;
  if (!epub || !parseBookPath(epub->getPath(), doc, version)) return;
  const unsigned long start = millis();

  // The end screen sits past the last spine item: the end of that item.
  uint32_t total = 0;
  const std::optional<Position> here = atEnd && epub->getSpineItemsCount() > 0
                                           ? Position{1, version, epub->getSpineItemsCount() - 1, 1.0, true}
                                           : positionShown(epub, version, position, total);
  if (!here) LOG_DBG(TAG, "%s: no position to queue (spine %d)", doc.c_str(), position.spineIndex);
  const unsigned long countedAt = millis();

  HubLock lock;
  if (!lock.usable()) return;
  ReaderHubClient& client = lock.client();
  const auto d = client.docs.find(doc);
  if (d == client.docs.end()) return;  // not adopted from a sync (yet)
  const std::optional<Position> before = d->second.localPosition;
  const size_t queued = client.queue.size();

  // Still on the page of the last known position: no write (a jump lands on a page start). Nor for
  // a document opened and closed at a chapter start with no position yet: it was not read.
  const bool samePage = !atEnd && here && section && before && before->file == version &&
                        before->spine == here->spine &&
                        section->getPageForVisibleTextOffset(offsetFromFraction(before->fraction, total)) ==
                            std::optional<uint16_t>(uint16_t(position.pageNumber));
  // (where a first opening lands: the text reference's spine item, or one before it).
  const bool unread = !atEnd && here && (!before || doc == unplacedDoc) && here->fraction == 0.0 &&
                      here->spine <= std::max(0, epub->getSpineIndexForTextReference());
  if (here && !samePage && !unread) client.queueSetPosition(doc, *here);
  if (atEnd) client.queueMarkRead(doc);

  // cppcheck-suppress knownConditionTrueFalse ; false positive: queueSetPosition/queueMarkRead above grow the queue
  if (client.docs[doc].localPosition == before && client.queue.size() == queued) return;
  const bool saved = lock.save();
  LOG_INF(TAG, "%s %s: spine %d fraction %.4f%s, %u queued, state %s (count %lu ms, total %lu ms)", doc.c_str(), why,
          here ? here->spine : -1, here ? here->fraction : 0.0, atEnd ? ", read" : "", unsigned(client.queue.size()),
          saved ? "saved" : "NOT saved", countedAt - start, millis() - start);
}

}  // namespace

bool parseBookPath(const std::string& path, std::string& doc, std::string& version) {
  const size_t dir = sizeof(DIR) - 1;
  return path.size() > dir + 1 && path.compare(0, dir, DIR) == 0 && path[dir] == '/' &&
         parseDocumentFileName(std::string_view(path).substr(dir + 1), doc, version);
}

bool isHubBook(const std::string& path) {
  std::string doc, version;
  return parseBookPath(path, doc, version);
}

std::optional<PendingJump> jumpToApply(const std::shared_ptr<Epub>& epub, const bool hasProgress) {
  std::string doc, version;
  if (!epub || !parseBookPath(epub->getPath(), doc, version)) return std::nullopt;
  HubLock lock;
  if (!lock.usable()) return std::nullopt;
  auto book = epub;
  unplacedDoc.clear();
  const ReaderHubClient& client = lock.client();
  auto jump = client.jumpToApply(doc, version, epub->getSpineItemsCount(), countVisible, &book);
  if (jump || hasProgress) return jump;
  jump = client.jumpToLastRead(doc, epub->getSpineItemsCount(), countVisible, &book);
  const auto d = client.docs.find(doc);
  if (!jump && d != client.docs.end() && d->second.localPosition) unplacedDoc = doc;
  return jump;
}

bool isUnplaced(const std::string& path) {
  std::string doc, version;
  return parseBookPath(path, doc, version) && doc == unplacedDoc;
}

void positionLanded(const std::shared_ptr<Epub>& epub, const int64_t rev) {
  std::string doc, version;
  // Revision 0: the position read here, shown again, nothing to adopt.
  if (rev == 0 || !epub || !parseBookPath(epub->getPath(), doc, version)) return;
  HubLock lock;
  if (!lock.usable()) return;
  if (!lock.client().positionLanded(doc, rev)) {
    LOG_INF(TAG, "%s: position shown, rev %lld no longer pending, not adopted", doc.c_str(),
            static_cast<long long>(rev));
    return;
  }
  const bool saved = lock.save();
  LOG_INF(TAG, "%s: position shown, rev %lld adopted, state %s", doc.c_str(), static_cast<long long>(rev),
          saved ? "saved" : "NOT saved");
}

void forgetReadingPosition(const std::string& path) {
  // For the cache path only: nothing is read.
  const auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) {
    LOG_ERR(TAG, "OOM: reading position of %s kept", path.c_str());
    return;
  }
  if (Storage.remove((epub->getCachePath() + "/progress.bin").c_str())) {
    LOG_INF(TAG, "reading position forgotten: %s", path.c_str());
  }
  // The way back from a footnote the book was closed on (EpubReaderActivity::saveLinkStack).
  const std::string links = epub->getCachePath() + "/links.bin";
  if (Storage.exists(links.c_str())) Storage.remove(links.c_str());
}

void readerClosing(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position,
                   const bool atEnd) {
  queuePage(epub, section, position, atEnd, "closed");
}

void syncFromBook(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position) {
  queuePage(epub, section, position, false, "synced while open");
  worker::requestForBook();
}

std::string bookSyncResult() {
  // Read before resultText's HubLock: the worker is not called under it.
  return resultText(worker::snapshot().outcome.value_or(SyncOutcome::Error));
}

std::optional<Received> receivedPosition(const std::shared_ptr<Epub>& epub) {
  std::string doc, version;
  if (!epub || !parseBookPath(epub->getPath(), doc, version)) return std::nullopt;
  HubLock lock;
  if (!lock.usable() || !lock.client().candidate) return std::nullopt;
  ReaderHubClient& client = lock.client();
  const double fraction = client.candidate->position.fraction;
  auto book = epub;
  const auto to = client.candidateJump(doc, version, epub->getSpineItemsCount(), countVisible, &book);
  if (!to) return std::nullopt;
  return Received{*to, fraction};
}

void stayHere(const std::shared_ptr<Epub>& epub, const CrossPointPosition& here, const int64_t rev) {
  std::string doc, version;
  if (!epub || !parseBookPath(epub->getPath(), doc, version)) return;
  uint32_t total = 0;
  const auto position = positionShown(epub, version, here, total);
  if (!position) {
    LOG_ERR(TAG, "%s: page shown not mappable, rev %lld neither declined nor taken", doc.c_str(),
            static_cast<long long>(rev));
    forgetReceived();
    return;
  }
  HubLock lock;
  if (!lock.usable()) return;
  if (!lock.client().stayHere(doc, rev, *position)) {
    LOG_INF(TAG, "%s: rev %lld no longer pending, page not queued", doc.c_str(), static_cast<long long>(rev));
    return;
  }
  const bool saved = lock.save();
  LOG_INF(TAG, "%s: stayed on spine %d fraction %.4f, queued on rev %lld, state %s", doc.c_str(), position->spine,
          position->fraction, static_cast<long long>(rev), saved ? "saved" : "NOT saved");
}

void forgetReceived() {
  HubLock lock;
  if (lock.usable()) lock.client().candidate.reset();
}

bool hubConfigured() { return loadConfig().has_value(); }

bool saveLink(const std::string& url) {
  hub().reload();  // the state is needed to queue: load it now, not when the menu opens
  HubLock lock;
  if (!lock.config()) {
    LOG_ERR(TAG, "link not queued: reader-hub not configured");
    return false;
  }
  if (!lock.usable()) {
    LOG_ERR(TAG, "link not queued: client state unusable");
    return false;
  }
  if (!lock.client().queueSave(url)) {
    LOG_INF(TAG, "link already queued");
    return true;
  }
  const bool saved = lock.save();
  if (saved) {
    LOG_INF(TAG, "link queued to save, state saved");
  } else {
    LOG_ERR(TAG, "link queued to save, but the state was NOT saved");
  }
  return saved;
}

void noteReopen(const std::string& path, const bool wake) {
  if (!isHubBook(path)) return;
  reopenedBook = path;
  reopenedOnWake = wake;
}

Opening takeOpening(const std::string& path) {
  const bool reopened = std::exchange(reopenedBook, {}) == path;
  if (!isHubBook(path)) return Opening::None;
  if (reopened) return reopenedOnWake ? Opening::Wake : Opening::None;
  return Opening::Book;
}

bool syncOnOpening(const Opening opening, const bool interrupted) {
  const bool wake = opening == Opening::Wake;
  const char* name = wake ? "wake" : "open";
  if (!wake && !interrupted) {
    HubLock lock;
    if (lock.usable() && syncedRecently(lock.status(), nowSeconds())) {
      LOG_INF(TAG, "open sync not needed: synced a moment ago");
      return false;
    }
  }
  if (!wifi::allowAutomaticJoin()) {
    LOG_INF(TAG, "%s sync skipped: network not allowed", name);
    logToCard(std::string("sync ") + name + " skipped: " + notAllowedCause());
    return false;
  }
  if (batteryLow(wake ? "wake sync" : "open sync")) {
    logToCard(std::string("sync ") + name + " skipped: low battery");
    return false;
  }
  worker::requestForBook(wake ? SyncTrigger::Wake : SyncTrigger::Open);
  return true;
}

void noteSleepBook(const std::string* book, const bool networkAllowed) {
  sleepBook = book;
  sleepNetworkAllowed = networkAllowed;
}

void planSleepSync(const bool band) {
  if (!sleepNetworkAllowed) return;
  std::string open;
  if (sleepBook) {
    std::string version;
    parseBookPath(*sleepBook, open, version);
  }
  if (worker::running()) {  // stopAndJoin() timed out: two syncs must not share the radio and the state
    LOG_ERR(TAG, "sleep sync skipped: the background sync still runs");
    return;
  }
  // Before the HubLock: the Wi-Fi manager is not called under it.
  const bool allowed = wifi::allowAutomaticJoin();
  hub().reload();
  HubConfig config;
  int64_t lastSync = 0;
  SleepSync kind = SleepSync::None;
  bool lowBattery = false;
  size_t unsent = 0;
  {
    HubLock lock;
    if (!lock.config()) return;
    if (!lock.usable()) {
      LOG_ERR(TAG, "sleep sync skipped: state unreadable");
      return;
    }
    config = *lock.config();
    ReaderHubClient& client = lock.client();
    const SyncStatus& status = lock.status();
    unsent = client.pendingSends();
    if (!allowed) {
      LOG_INF(TAG, "sleep sync skipped: network not allowed");
    } else {
      client.held = reconcileHeldFiles(client.manifest, {open});
      const int64_t now = trustedtime::trustedNow();
      const size_t pending = client.pendingDownloads(open);
      const long long age = now > 0 && status.lastSyncTime > 0 ? (long long)(now - status.lastSyncTime) : -1;
      kind = sleepSyncKind(status, now, pending, unsent);
      if (kind == SleepSync::None) {
        LOG_INF(TAG, "sleep sync not due: last sync %lld s ago, %u to download, outcome %s", age, unsigned(pending),
                status.outcome.c_str());
        return;
      }
      lowBattery = batteryLow("sleep sync");
      if (!lowBattery) {
        LOG_INF(TAG, "sleep sync: last sync %lld s ago, %u to download, %u queued, open book %s, due: %s", age,
                unsigned(pending), unsigned(unsent), open.empty() ? "none" : open.c_str(), sleepSyncReason(kind));
        lastSync = status.lastSyncTime;
      }
    }
  }
  // No sync to run: the screen says what stays unsent, and is not drawn again.
  if (!allowed || lowBattery) {
    logSleepSkip(lowBattery ? "low battery" : notAllowedCause(), unsent);
    if (band && unsent > 0) {
      sleepBand = lowBattery ? batteryLowText(unsigned(unsent))
                             : outcomeText(SyncOutcome::NotAllowed, wifi::paused(), unsigned(unsent));
    }
    return;
  }
  sleepPlan = SleepPlan{std::move(config), kind, lastSync, std::move(open)};
  if (band) sleepBand = tr(STR_RH_SYNCING);
}

bool syncOnSleep() {
  if (!sleepPlan) return false;
  const SleepPlan& plan = *sleepPlan;
  // Asked again: a join that failed since the plan, in the sleep path's other syncs, pauses the automatic ones.
  if (!wifi::allowAutomaticJoin()) {
    LOG_INF(TAG, "sleep sync skipped: network not allowed");
    size_t unsent = 0;
    {
      HubLock lock;
      if (lock.usable()) unsent = lock.client().pendingSends();
    }
    logSleepSkip(notAllowedCause(), unsent);
    showSleepResult(SyncOutcome::NotAllowed);
    return false;
  }
  std::set<std::string> protectedDocs;
  if (!plan.open.empty()) protectedDocs.insert(plan.open);
  const unsigned long start = millis();
  const bool full = plan.kind != SleepSync::Queue;
  // Any key stops it: the user is waking the device.
  bool keyPressed = false;
  const SyncOutcome outcome = sync(plan.config, hub(), protectedDocs,
                                   {.trigger = SyncTrigger::Sleep,
                                    .stop =
                                        [&] {
                                          gpio.update();
                                          return keyPressed = keyPressed || gpio.wasAnyPressed();
                                        },
                                    .deadline = start + (full ? SLEEP_BUDGET_MS : SHORT_SYNC_BUDGET_MS),
                                    .downloads = full,
                                    .detail = sleepSyncReason(plan.kind)});
  LOG_INF(TAG, "sleep sync ended after %lu ms%s", millis() - start, keyPressed ? ", stopped by a key" : "");
  // A short one leaves missing files for a full one.
  if (full) {
    HubLock lock;
    ReaderHubClient& client = lock.client();
    SyncStatus& status = lock.status();
    // Adopted (the sync saved a new time) but files left: not retried at every sleep (sleepSyncKind).
    if (status.lastSyncTime != plan.lastSync && client.pendingDownloads(plan.open) > 0) {
      status.outcome = SLEEP_DOWNLOADS_LEFT;
      if (!lock.save()) LOG_ERR(TAG, "state NOT saved after a partial sleep sync");
      LOG_INF(TAG, "sleep sync left %u to download (outcome %s)", unsigned(client.pendingDownloads(plan.open)),
              SLEEP_DOWNLOADS_LEFT);
    }
  }
  showSleepResult(outcome);
  return keyPressed;
}

void drawSleepBand(const GfxRenderer& renderer) {
  if (sleepBand.empty()) return;
  drawBand(renderer, sleepBand.c_str());
  sleepResultPending = false;
}

bool sleepResultToShow() { return sleepResultPending; }

const std::string& sleepBandText() { return sleepBand; }

}  // namespace readerhub
