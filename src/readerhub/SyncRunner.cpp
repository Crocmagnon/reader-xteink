#include "SyncRunner.h"

#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <memory>
#include <vector>

#include "HubSession.h"
#include "Storage.h"
#include "SyncWorker.h"
#include "WifiCredentialStore.h"
#include "certs.h"
#include "network/WifiPowerSaveGuard.h"
#include "util/BookCacheUtils.h"

// main.cpp: the saved networks to try, best first (the sleep path's choice).
std::vector<WifiCredential> pickSleepNetworks();

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr unsigned long JOIN_TIMEOUT_MS = 10000;  // per network, as the sleep path
constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
constexpr uint32_t CLOCK_SLICE_MS = 200;  // the SNTP wait checks the stop this often

const char* outcomeCode(const SyncOutcome outcome) {
  switch (outcome) {
    case SyncOutcome::Ok:
      return "ok";
    case SyncOutcome::Offline:
      return "offline";
    case SyncOutcome::Unreachable:
      return "unreachable";
    case SyncOutcome::TokenRefused:
      return "token";
    case SyncOutcome::Error:
      return "error";
    case SyncOutcome::Stopped:
      break;
  }
  return "stopped";
}

int64_t nowSeconds() {
  const int64_t trusted = trustedtime::trustedNow();
  return trusted ? trusted : int64_t(time(nullptr));
}

// The timezone setting applies through TZ.
tm localNow() {
  const time_t now = time_t(nowSeconds());
  tm local{};
  localtime_r(&now, &local);
  return local;
}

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

// Joins a saved network as the sleep path does (main.cpp joinWifiForSleep), bounded per network.
bool joinWifi(const StopCheck& stop) {
  WIFI_STORE.loadFromFile();
  WiFi.mode(WIFI_STA);
  const std::vector<WifiCredential> networks = pickSleepNetworks();
  WiFi.persistent(false);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  for (const WifiCredential& network : networks) {
    LOG_INF(TAG, "joining %s", network.ssid.c_str());
    WiFi.disconnect(true, true);
    delay(100);
    WiFi.begin(network.ssid.c_str(), network.password.c_str());
    const unsigned long deadline = millis() + JOIN_TIMEOUT_MS;
    while (WiFi.status() != WL_CONNECTED && millis() < deadline && !stop()) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
      WiFi.setSleep(false);  // modem sleep stalls transfers; the radio goes off after the sync
      trustedtime::startSync();
      return true;
    }
    if (stop()) break;
  }
  LOG_INF(TAG, "no saved network joined (%u saved in range)", unsigned(networks.size()));
  return false;
}

// GET the file into its .part, then rename it, only once its size and sha256 are the manifest's.
bool download(freeink::SecureHttpClient& http, const HubConfig& config, const std::string& doc,
              const std::string& version, int64_t size, const uint32_t timeoutMs, const StopCheck& stop) {
  const std::string part = partPath(doc, version);
  HalFile file;
  if (part.empty() || !Storage.openFileForWrite(TAG, part, file)) return false;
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
  if (!complete || received != size || sha.hex() != version || !commitDownload(doc, version)) {
    if (stop()) {
      LOG_INF(TAG, "download of %s stopped, not kept", doc.c_str());
    } else {
      LOG_ERR(TAG, "download of %s failed (HTTP %d, %lld of %lld bytes, complete %d)", doc.c_str(), code,
              (long long)received, (long long)size, int(complete));
    }
    Storage.remove(part.c_str());
    return false;
  }
  return true;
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
                     const unsigned long deadline) {
  removeLeftovers();
  size_t knownDocuments;
  {
    HubLock lock(session);
    lock.client().held = reconcileHeldFiles(lock.client().manifest);
    knownDocuments = lock.client().manifest.documents.size();
  }
  auto http = makeUniqueNoThrow<freeink::SecureHttpClient>();
  auto reader = makeUniqueNoThrow<ManifestReader>(knownDocuments);
  if (!http || !reader) {
    LOG_ERR(TAG, "OOM: sync client");
    return SyncOutcome::Error;
  }

  // Marks the queue sent: from here a failure leaves the updates queued, resent next time.
  std::vector<std::string> sentIds;
  std::string body;
  {
    HubLock lock(session);
    [[maybe_unused]] PsramFirst psram;
    body = lock.client().buildRequest(sentIds);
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
  LOG_INF(TAG, "sync request: HTTP %d, %u updates sent", code, unsigned(sentIds.size()));
  if (code == 401 || code == 403) return SyncOutcome::TokenRefused;
  if (code != 200 || !http->responseComplete()) return stop() ? SyncOutcome::Stopped : SyncOutcome::Unreachable;
  if (!reader->accepted()) {
    LOG_ERR(TAG, "reply rejected (incomplete manifest or count mismatch)");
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
    LOG_INF(TAG, "heap low while parsing and adopting: internal free %u, largest block %u; psram free %u",
            unsigned(low.internalFree), unsigned(low.internalBlock), unsigned(low.psramFree));
    const int64_t now = trustedtime::trustedNow();
    SyncStatus& status = lock.status();
    status.lastSyncTime = now ? now : int64_t(time(nullptr));
    status.outcome = "ok";
    status.lastAttemptTime = status.lastSyncTime;
    status.lastAttemptOutcome = "ok";
    if (!lock.save()) return SyncOutcome::Error;
    LOG_INF(TAG, "reply adopted: %u documents, %u to download, %u to delete, %u still queued",
            unsigned(lock.client().manifest.documents.size()), unsigned(result.downloads.size()),
            unsigned(result.deletes.size()), unsigned(lock.client().queue.size()));

    for (const std::string& doc : result.deletes) {
      removeDocumentFiles(doc);
      lock.client().held.erase(doc);
    }
  }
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
    if (!download(*http, config, doc, version, fileSize, capped(HTTP_TIMEOUT_MS, deadline), stop)) {
      if (stop()) return SyncOutcome::Stopped;
      failed = true;
      continue;
    }
    HubLock lock(session);
    auto& held = lock.client().held;
    const auto previous = held.find(doc);
    if (previous != held.end() && previous->second != version) removeBookFile(filePath(doc, previous->second));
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
  // Once stopped, stays stopped (the check may consume an input edge).
  bool stopped = false;
  const StopCheck stopNow = [&] {
    return stopped || (stopped = options.stop() || (deadline != 0 && long(millis() - deadline) >= 0));
  };
  logHeap("before");
  const unsigned long start = millis();
  appendSyncLog(syncLogStart(localNow(), options.trigger));
  const bool wifiWasUp = WiFi.status() == WL_CONNECTED;
  SyncOutcome outcome;
  if (!wifiWasUp && options.phase) options.phase(SyncPhase::Joining);
  if (!wifiWasUp && !joinWifi(stopNow)) {
    outcome = stopNow() ? SyncOutcome::Stopped : SyncOutcome::Offline;
  } else {
    if (options.phase) options.phase(SyncPhase::Requesting);
    WifiPowerSaveGuard powerSave;
    syncClockForTls(config, capped(CLOCK_WAIT_MS, deadline), stopNow);
    outcome = stopNow() ? SyncOutcome::Stopped
                        : exchange(config, session, protectedDocs, stopNow, options.progress, options.phase, deadline);
  }
  // Once stopped, nothing more is saved: only an adopted reply (saved then) keeps its outcome.
  if (outcome != SyncOutcome::Ok && stopNow()) outcome = SyncOutcome::Stopped;
  if (!wifiWasUp && currentScreen() == Screen::Busy) {
    // An upstream network screen may have brought the radio up since; it handles it and reboots on exit.
    LOG_INF(TAG, "radio left on: a busy screen is in front");
  } else if (!wifiWasUp) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
  LOG_INF(TAG, "sync outcome: %s", outcomeCode(outcome));
  // Ok was already saved with its attempt where the reply was adopted.
  if (outcome != SyncOutcome::Stopped && outcome != SyncOutcome::Ok) {
    HubLock lock(session);
    lock.status().lastAttemptTime = nowSeconds();
    lock.status().lastAttemptOutcome = outcomeCode(outcome);
    if (!lock.save()) LOG_ERR(TAG, "state NOT saved after a failed sync");
  }
  appendSyncLog(
      syncLogEnd(localNow(), options.trigger, outcomeCode(outcome), (millis() - start + 500) / 1000, !wifiWasUp));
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
