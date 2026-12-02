#include "ReaderHooks.h"

#include <ChapterXPathResolver.h>
#include <CrossPointPosition.h>
#include <Epub.h>
#include <Epub/Section.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <Logging.h>
#include <Memory.h>
#include <TrustedTime.h>

#include <algorithm>
#include <set>

#include "Position.h"
#include "Storage.h"
#include "SyncRunner.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr unsigned long SLEEP_BUDGET_MS = 60000;

// The client state, loaded as the reader-hub screen does; null when it must not be used (an
// unreadable state must not be saved over).
std::unique_ptr<ReaderHubClient> load(SyncStatus& status) {
  auto client = makeUniqueNoThrow<ReaderHubClient>(newId, nullptr);
  if (!client) {
    LOG_ERR(TAG, "OOM: client state");
    return nullptr;
  }
  [[maybe_unused]] PsramFirst psram;
  if (loadState(*client, status) == LoadResult::Unreadable) return nullptr;
  return client;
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

std::optional<Jump> takeJump(const std::shared_ptr<Epub>& epub) {
  std::string doc, version;
  if (!epub || !parseBookPath(epub->getPath(), doc, version)) return std::nullopt;
  SyncStatus status;
  const auto client = load(status);
  if (!client) return std::nullopt;
  const auto position = client->positionToApply(doc);
  // Written for another version: applied once that version is downloaded and opened.
  if (!position || position->file != version) return std::nullopt;

  std::optional<Jump> jump;
  if (position->spine >= 0 && position->spine < epub->getSpineItemsCount()) {
    if (const auto total = ChapterXPathResolver::countVisibleText(epub, position->spine)) {
      jump = Jump{position->spine, offsetFromFraction(position->fraction, *total)};
      LOG_INF(TAG, "position from another device: spine %d, fraction %.4f -> offset %u of %u", jump->spine,
              position->fraction, unsigned(jump->offset), unsigned(*total));
    }
  }
  if (!jump) LOG_ERR(TAG, "position from another device not mappable (spine %d), declined", position->spine);
  // Applied or declined, it becomes the base of this device's next write.
  client->positionApplied(doc);
  if (!saveState(*client, status)) LOG_ERR(TAG, "state NOT saved after applying a position");
  return jump;
}

void readerClosing(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position,
                   const bool atEnd) {
  std::string doc, version;
  if (!epub || !parseBookPath(epub->getPath(), doc, version)) return;
  const unsigned long start = millis();

  // The end screen sits past the last spine item: the end of that item.
  std::optional<Position> here;
  uint32_t total = 0;
  if (atEnd && epub->getSpineItemsCount() > 0) {
    here = Position{1, version, epub->getSpineItemsCount() - 1, 1.0, true};
  } else if (position.hasVisibleTextOffset) {
    if (const auto counted = ChapterXPathResolver::countVisibleText(epub, position.spineIndex)) {
      total = *counted;
      here = Position{1, version, position.spineIndex, fractionFromOffset(position.visibleTextOffset, total), true};
    }
  }
  if (!here) LOG_DBG(TAG, "%s: no position to queue (spine %d)", doc.c_str(), position.spineIndex);
  const unsigned long countedAt = millis();

  SyncStatus status;
  const auto client = load(status);
  if (!client) return;
  const auto d = client->docs.find(doc);
  if (d == client->docs.end()) return;  // not adopted from a sync (yet)
  const std::optional<Position> before = d->second.localPosition;
  const size_t queued = client->queue.size();

  // Still on the page of the last known position: no write (a jump lands on a page start). Nor for
  // a document opened and closed at a chapter start with no position yet: it was not read.
  const bool samePage = !atEnd && here && section && before && before->file == version &&
                        before->spine == here->spine &&
                        section->getPageForVisibleTextOffset(offsetFromFraction(before->fraction, total)) ==
                            std::optional<uint16_t>(uint16_t(position.pageNumber));
  // (where a first opening lands: the text reference's spine item, or one before it).
  const bool unread = !atEnd && here && !before && here->fraction == 0.0 &&
                      here->spine <= std::max(0, epub->getSpineIndexForTextReference());
  if (here && !samePage && !unread) client->queueSetPosition(doc, *here);
  if (atEnd) client->queueMarkRead(doc);

  // cppcheck-suppress knownConditionTrueFalse ; false positive: queueSetPosition/queueMarkRead above grow the queue
  if (client->docs[doc].localPosition == before && client->queue.size() == queued) return;
  const bool saved = saveState(*client, status);
  LOG_INF(TAG, "%s closed: spine %d fraction %.4f%s, %u queued, state %s (count %lu ms, total %lu ms)", doc.c_str(),
          here ? here->spine : -1, here ? here->fraction : 0.0, atEnd ? ", read" : "", unsigned(client->queue.size()),
          saved ? "saved" : "NOT saved", countedAt - start, millis() - start);
}

bool syncOnSleep(const std::string& sleepBook) {
  const auto config = loadConfig();
  if (!config) return false;
  SyncStatus status;
  const auto client = load(status);
  if (!client) {
    LOG_ERR(TAG, "sleep sync skipped: state unreadable");
    return false;
  }
  std::string open, version;
  std::set<std::string> protectedDocs;
  if (parseBookPath(sleepBook, open, version)) protectedDocs.insert(open);
  client->held = reconcileHeldFiles(client->manifest);
  const int64_t now = trustedtime::trustedNow();
  const size_t pending = client->pendingDownloads(open);
  const long long age = now > 0 && status.lastSyncTime > 0 ? (long long)(now - status.lastSyncTime) : -1;
  if (!sleepSyncDue(status, now, pending)) {
    LOG_INF(TAG, "sleep sync not due: last sync %lld s ago, %u to download, outcome %s", age, unsigned(pending),
            status.outcome.c_str());
    return false;
  }
  // As the sleep path's own Wi-Fi join (main.cpp joinWifiForSleep): only a known low battery skips it.
  uint16_t battery = 0;
  if (powerManager.readBatteryPercentage(battery) && battery < 20) {
    LOG_INF(TAG, "sleep sync skipped: battery %u%%", unsigned(battery));
    return false;
  }
  LOG_INF(TAG, "sleep sync: last sync %lld s ago, %u to download, %u queued, open book %s", age, unsigned(pending),
          unsigned(client->queue.size()), open.empty() ? "none" : open.c_str());
  const unsigned long start = millis();
  const int64_t lastSync = status.lastSyncTime;
  // Any key stops it: the user is waking the device.
  bool keyPressed = false;
  sync(*config, *client, status, protectedDocs,
       {.trigger = SyncTrigger::Sleep,
        .stop =
            [&] {
              gpio.update();
              return keyPressed = keyPressed || gpio.wasAnyPressed();
            },
        .deadline = start + SLEEP_BUDGET_MS});
  LOG_INF(TAG, "sleep sync ended after %lu ms%s", millis() - start, keyPressed ? ", stopped by a key" : "");
  // Adopted (the sync saved a new time) but files left: not retried at every sleep (sleepSyncDue).
  if (status.lastSyncTime != lastSync && client->pendingDownloads(open) > 0) {
    status.outcome = SLEEP_DOWNLOADS_LEFT;
    if (!saveState(*client, status)) LOG_ERR(TAG, "state NOT saved after a partial sleep sync");
    LOG_INF(TAG, "sleep sync left %u to download (outcome %s)", unsigned(client->pendingDownloads(open)),
            SLEEP_DOWNLOADS_LEFT);
  }
  return keyPressed;
}

}  // namespace readerhub
