#include "SyncRunner.h"

#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "Annotations.h"
#include "HubSession.h"
#include "Storage.h"
#include "WifiManager.h"
#include "certs.h"
#include "network/WifiPowerSaveGuard.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
constexpr uint32_t CLOCK_SLICE_MS = 200;  // the SNTP wait checks the stop this often

void logHeap(const char* when) {
  const HalMemory::HeapStats h = HalMemory::getInternalHeap();
  LOG_INF(TAG, "internal heap %s sync: free %u, largest block %u; psram free %u", when, unsigned(h.freeBytes),
          unsigned(h.largestBlockBytes), unsigned(HalMemory::getPsramHeap().freeBytes));
}

std::string toHex(const uint8_t* bytes, size_t n) {
  static constexpr char DIGITS[] = "0123456789abcdef";
  std::string s(n * 2, '0');
  for (size_t i = 0; i < n; i++) {
    s[2 * i] = DIGITS[bytes[i] >> 4];
    s[2 * i + 1] = DIGITS[bytes[i] & 15];
  }
  return s;
}

// A file version is the sha256 of its bytes.
class Sha256 {
 public:
#ifdef SIMULATOR
  // The simulator's streaming mbedtls_sha256_* is a stand-in, not SHA-256; its one-shot
  // mbedtls_sha256() is the host's real one. The host has the memory for the whole file.
  void update(const uint8_t* data, size_t len) { bytes.append(reinterpret_cast<const char*>(data), len); }
  std::string hex() {
    uint8_t out[32];
    mbedtls_sha256(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(), out, 0);
    return toHex(out, sizeof(out));
  }

 private:
  std::string bytes;
#else
  Sha256() {
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
  }
  ~Sha256() { mbedtls_sha256_free(&ctx); }
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;
  void update(const uint8_t* data, size_t len) { mbedtls_sha256_update(&ctx, data, len); }
  std::string hex() {
    uint8_t out[32];
    mbedtls_sha256_finish(&ctx, out);
    return toHex(out, sizeof(out));
  }

 private:
  mbedtls_sha256_context ctx;
#endif
};

// Withheld: answeredWithoutTheFile(). Failed: the connection, the token or the card.
enum class Download { Kept, Withheld, Failed };

// GET the file into its .part, then rename it, only once its size and sha256 are the manifest's.
Download download(freeink::SecureHttpClient& http, const HubConfig& config, const std::string& doc,
                  const std::string& version, int64_t size, const uint32_t timeoutMs, const StopCheck& stop) {
  const std::string part = partPath(doc, version);
  HalFile file;
  if (part.empty() || !Storage.openFileForWrite(TAG, part, file)) return Download::Failed;
  Sha256 sha;
  int64_t received = 0;
  bool written = true;
  beginRequest(http, config, "/api/v1/files/" + version, timeoutMs);
  const int code = http.sendRequest(
      "GET", nullptr, 0,
      [&](const uint8_t* data, size_t len) {
        if (http.getStatus() != 200) return true;  // an error body: not the file
        if (file.write(data, len) != len) {
          written = false;
          return false;
        }
        sha.update(data, len);
        received += int64_t(len);
        return true;
      },
      stop);
  written = file.close() && written;
  const bool complete = code == 200 && http.responseComplete() && written;
  const bool intact = complete && received == size && sha.hex() == version;
  if (!intact || !commitDownload(doc, version)) {
    if (stop()) {
      LOG_INF(TAG, "download of %s stopped, not kept", doc.c_str());
    } else {
      LOG_ERR(TAG, "download of %s failed (HTTP %d, %lld of %lld bytes, complete %d)", doc.c_str(), code,
              (long long)received, (long long)size, int(complete));
      logToCard("download of " + doc + " failed: HTTP " + std::to_string(code) + ", " + std::to_string(received) +
                " of " + std::to_string(size) + " bytes");
    }
    Storage.remove(part.c_str());
    const bool withheld = written && !intact && answeredWithoutTheFile(code, http.responseComplete());
    return withheld ? Download::Withheld : Download::Failed;
  }
  return Download::Kept;
}

// Up to `ms`, but no later than the deadline (0: none); at least 1 ms.
uint32_t capped(const uint32_t ms, const unsigned long deadline) {
  if (deadline == 0) return ms;
  const long left = long(deadline - millis());
  return left <= 1 ? 1 : std::min<uint32_t>(ms, uint32_t(left));
}

// The session is locked in short scopes, never across a network wait.
SyncOutcome exchange(const HubConfig& config, HubSession& session, const std::set<std::string>& protectedDocs,
                     const StopCheck& stop, const Progress& progress, const PhaseChange& phase,
                     const unsigned long deadline, const bool downloads) {
  removeLeftovers();
  size_t knownDocuments;
  {
    HubLock lock(session);
    lock.client().held = reconcileHeldFiles(lock.client().manifest, protectedDocs);
    knownDocuments = lock.client().manifest.documents.size();
  }
  auto http = makeUniqueNoThrow<freeink::SecureHttpClient>();
  auto reader = makeUniqueNoThrow<ManifestReader>(knownDocuments);
  if (!http || !reader) {
    LOG_ERR(TAG, "OOM: sync client");
    return SyncOutcome::Error;
  }

  // Marks the queue sent: from here a failure leaves the updates queued, resent next time. The mark is saved before
  // the request: the server may apply an update whose reply never arrives, so a later position must not replace it.
  std::vector<std::string> sentIds;
  std::string body;
  size_t savesSent = 0;
  {
    HubLock lock(session);
    {
      [[maybe_unused]] PsramFirst psram;
      body = lock.client().buildRequest(sentIds);
    }
    if (!sentIds.empty() && !lock.save()) LOG_ERR(TAG, "sent marks NOT saved");
    savesSent = lock.client().saves.size();
  }
  beginRequest(*http, config, "/api/v1/sync", capped(HTTP_TIMEOUT_MS, deadline));
  http->addHeader("Content-Type", "application/json");
  const int code = http->sendRequest(
      "POST", reinterpret_cast<const uint8_t*>(body.data()), body.size(),
      [&](const uint8_t* data, size_t len) {
        if (http->getStatus() == 200) {
          [[maybe_unused]] PsramFirst psram;
          reader->feed(reinterpret_cast<const char*>(data), len);
        }
        return true;
      },
      stop);
  LOG_INF(TAG, "sync request: HTTP %d, %u updates sent, %u links to save", code, unsigned(sentIds.size()),
          unsigned(savesSent));
  const bool replied = code == 200 && http->responseComplete();
  // A stop cuts the request: that is its cause, and the outcome says it.
  if (!replied && !stop()) {
    logToCard("sync request failed: HTTP " + std::to_string(code) + (code == 200 ? ", reply cut" : ""));
  }
  if (code == 401 || code == 403) return SyncOutcome::TokenRefused;
  if (!replied) return stop() ? SyncOutcome::Stopped : SyncOutcome::Unreachable;
  if (!reader->accepted()) {
    LOG_ERR(TAG, "reply rejected (incomplete manifest or count mismatch)");
    logToCard("sync reply rejected: incomplete manifest or count mismatch");
    return SyncOutcome::Error;
  }
  if (stop()) return SyncOutcome::Stopped;  // not adopted: the updates stay queued

  ApplyResult result;
  {
    HubLock lock(session);
    HeapLow low;
    {
      [[maybe_unused]] PsramFirst psram;
      // The parse only grows: its end holds the parsed reply next to the previous manifest.
      low.sample();
      result = lock.client().applyReply(*reader, sentIds, protectedDocs);
      low.sample();
      reader.reset();
    }
    lock.noteAdoption();
    for (const SaveResult& refusal : result.refused) {
      LOG_ERR(TAG, "save refused %s: %s", refusal.id.c_str(), refusal.error.c_str());
      appendSyncLog(syncLogLine(localNow(), "save refused " + refusal.id + ": " + refusal.error));
    }
    if (!result.refused.empty()) lock.setSaveRefusal(result.refused.front().error);
    LOG_INF(TAG, "heap low while parsing and adopting: internal free %u, largest block %u; psram free %u",
            unsigned(low.internalFree), unsigned(low.internalBlock), unsigned(low.psramFree));
    SyncStatus& status = lock.status();
    recordAdoption(status, nowSeconds(), downloads, result.downloads.size());
    if (!lock.save()) return SyncOutcome::Error;
    LOG_INF(TAG, "reply adopted: %u documents, %u to download, %u to delete, %u still queued",
            unsigned(lock.client().manifest.documents.size()), unsigned(result.downloads.size()),
            unsigned(result.deletes.size()), unsigned(lock.client().queue.size()));

    for (const std::string& doc : result.deletes) {
      removeDocumentFiles(doc);
      lock.client().held.erase(doc);
    }
  }
  if (!downloads) return SyncOutcome::Ok;
  if (phase && !result.downloads.empty()) phase(SyncPhase::Downloading);
  bool failed = false;
  for (size_t i = 0; i < result.downloads.size(); i++) {
    const auto& [doc, version] = result.downloads[i];
    if (stop()) return SyncOutcome::Stopped;
    if (progress) progress(i, result.downloads.size());
    int64_t fileSize;
    {
      HubLock lock(session);
      const auto& docs = lock.client().manifest.documents;
      const auto d = std::find_if(docs.begin(), docs.end(), [&](const Document& x) { return x.id == doc; });
      if (d == docs.end()) continue;
      fileSize = d->fileSize;
    }
    LOG_INF(TAG, "downloading %s (%lld bytes)", doc.c_str(), (long long)fileSize);
    const Download got = download(*http, config, doc, version, fileSize, capped(HTTP_TIMEOUT_MS, deadline), stop);
    if (got != Download::Kept) {
      if (stop()) return SyncOutcome::Stopped;
      failed = failed || got == Download::Failed;
      continue;
    }
    HubLock lock(session);
    auto& held = lock.client().held;
    const auto previous = held.find(doc);
    if (previous != held.end() && previous->second != version) {
      // A book may be opening on the previous version: the next reconcile hands over.
      if (stop()) return SyncOutcome::Stopped;
      removeSupersededFile(filePath(doc, previous->second), filePath(doc, version));
    }
    [[maybe_unused]] PsramFirst psram;
    held[doc] = version;
  }
  return failed ? SyncOutcome::Error : SyncOutcome::Ok;
}

}  // namespace

void prepareRequest(freeink::SecureHttpClient& http, const uint32_t timeoutMs) {
  http.setCACert(ROOT_CERTS);  // used for https only
  http.setTimeout(timeoutMs);
  // Replaces SecureHttpClient's default (FreeInk-ESP32); reader-hub logs it with the device.
  http.setUserAgent("CrossPoint-ESP32-" CROSSPOINT_VERSION);
}

std::string hubUrl(const HubConfig& config, const std::string& path) {
  std::string base = config.url;
  while (!base.empty() && base.back() == '/') base.pop_back();
  return base + path;
}

void beginRequest(freeink::SecureHttpClient& http, const HubConfig& config, const std::string& path,
                  const uint32_t timeoutMs) {
  prepareRequest(http, timeoutMs);
  http.begin(hubUrl(config, path));
  http.addHeader("Authorization", "Bearer " + config.token);
}

void syncClockForTls(const HubConfig& config, const uint32_t timeoutMs, const StopCheck& stop) {
  // wolfSSL checks certificate dates: after a power loss the clock may restart at the NVS floor, before the
  // server certificate's notBefore. Nothing tells whether the RTC was adopted at boot, so always wait (bounded)
  // for SNTP before the first TLS request; a failure is not fatal, the clock may already be right.
  if (config.url.rfind("https://", 0) != 0) return;
  // syncNow() restarts SNTP at each call, so it only starts it here (no wait); the sync callback persists the
  // floor. Reading COMPLETED resets the status: read it once per slice.
  trustedtime::syncNow(0);
  const unsigned long start = millis();
  while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
    const unsigned long waited = millis() - start;
    if (waited >= timeoutMs || (stop && stop())) {
      LOG_INF(TAG, "clock not synced after %lu ms", waited);
      return;
    }
    delay(std::min<unsigned long>(CLOCK_SLICE_MS, timeoutMs - waited));
  }
}

SyncOutcome sync(const HubConfig& config, HubSession& session, const std::set<std::string>& protectedDocs,
                 const SyncOptions& options) {
  const unsigned long deadline = options.deadline;
  // A stop asked stays asked: the check may consume an input edge. Kept apart from the deadline: a join cut by the
  // deadline is "no network", not a stop.
  bool stopAsked = false;
  const StopCheck stopNow = [&] {
    return stopAsked || (stopAsked = options.stop()) || (deadline != 0 && long(millis() - deadline) >= 0);
  };
  logHeap("before");
  const unsigned long start = millis();
  appendSyncLog(syncLogStart(localNow(), options.trigger, options.detail));
  const Actor actor = options.trigger == SyncTrigger::Manual ? Actor::Gesture : Actor::Automatic;
  if (actor == Actor::Gesture) wifi::liftPause("manual sync");
  bool joined = false;
  const wifi::Acquire network = wifi::acquire(actor, stopNow, [&] {
    joined = true;
    if (options.phase) options.phase(SyncPhase::Joining);
  });
  SyncOutcome outcome;
  switch (network) {
    case wifi::Acquire::Connected: {
      if (options.phase) options.phase(SyncPhase::Requesting);
      WifiPowerSaveGuard powerSave;
      syncClockForTls(config, capped(CLOCK_WAIT_MS, deadline), stopNow);
      outcome = stopNow() ? SyncOutcome::Stopped
                          : exchange(config, session, protectedDocs, stopNow, options.progress, options.phase, deadline,
                                     options.downloads);
      break;
    }
    case wifi::Acquire::NotAllowed:
      outcome = SyncOutcome::NotAllowed;
      break;
    case wifi::Acquire::NoNetwork:
    case wifi::Acquire::Stopped:
      outcome = joinEnded(stopAsked);
      break;
  }
  // The radio stays on: the manager switches it off when idle or at sleep.
  if (network != wifi::Acquire::NotAllowed) wifi::release();
  // Once stopped, nothing more is saved: an adopted reply was saved then, as stopped while files were left.
  // "Offline" is kept past the deadline, for the attempt to be recorded and the pause set.
  if (outcome != SyncOutcome::Ok && stopNow() && (stopAsked || outcome != SyncOutcome::Offline)) {
    outcome = SyncOutcome::Stopped;
  }
  if (outcome == SyncOutcome::Offline && actor == Actor::Automatic) wifi::automaticNoNetwork();
  LOG_INF(TAG, "sync outcome: %s", outcomeCode(outcome));
  if (outcome != SyncOutcome::Stopped) {
    HubLock lock(session);
    SyncStatus& status = lock.status();
    // Ok with nothing left to write was saved where the reply was adopted (without downloads it must not erase a
    // kept ATTEMPT_STOPPED); a refusal already recorded changes nothing.
    const bool recorded = (outcome == SyncOutcome::Ok && !options.downloads) ||
                          ((outcome == SyncOutcome::Ok || outcome == SyncOutcome::NotAllowed) &&
                           status.lastAttemptOutcome == outcomeCode(outcome));
    if (!recorded) {
      status.lastAttemptTime = nowSeconds();
      status.lastAttemptOutcome = outcomeCode(outcome);
      if (!lock.save()) LOG_ERR(TAG, "state NOT saved after the sync");
    }
  }
  appendSyncLog(syncLogEnd(localNow(), options.trigger, outcomeCode(outcome), (millis() - start + 500) / 1000, joined));
  logHeap("after");
  return outcome;
}

std::string newId(void*) {
  uint8_t b[16];
  for (int i = 0; i < 16; i += 4) {
    const uint32_t r = esp_random();
    memcpy(b + i, &r, 4);
  }
  b[6] = (b[6] & 0x0f) | 0x40;  // version 4
  b[8] = (b[8] & 0x3f) | 0x80;  // RFC 4122 variant
  const std::string h = toHex(b, sizeof(b));
  return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20);
}

}  // namespace readerhub
