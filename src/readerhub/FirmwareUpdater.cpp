#include "FirmwareUpdater.h"

#include <HalMemory.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>

#include <string>

#ifndef SIMULATOR
#include <ResumableFetch.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstring>

#include "network/FirmwareFlasher.h"
#include "network/HttpDownloader.h"
#include "network/WifiPowerSaveGuard.h"
#endif

#include "FirmwareNotice.h"
#include "Storage.h"
#include "SyncRunner.h"
#include "SyncWorker.h"
#include "network/FirmwareBoardTag.h"

#define TAG "RHUB"

namespace readerhub {

const char* FirmwareUpdater::failureText(OtaUpdaterError error) {
  switch (error) {
    case NOT_CONFIGURED:
      return tr(STR_RH_NOT_CONFIGURED);
    case UNAUTHORIZED:
      return tr(STR_RH_TOKEN_REFUSED);
    case HTTP_ERROR:
      return tr(STR_RH_UNREACHABLE);
    case WRONG_DEVICE_ERROR:
      return tr(STR_FIRMWARE_WRONG_DEVICE);
    case DIGEST_MISMATCH:
      return tr(STR_RH_FIRMWARE_CORRUPT);
    case LOW_MEMORY:
      return tr(STR_DICT_LOW_MEMORY);
    case PREPARING:
      return tr(STR_RH_FIRMWARE_PREPARING);
    case UPSTREAM:
      return tr(STR_RH_FIRMWARE_UPSTREAM);
    case SERVER_ERROR:
      return tr(STR_RH_SERVER_ERROR);
    default:
      return nullptr;
  }
}
namespace {
constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
constexpr size_t MAX_OFFER_BYTES = 1024;  // the offer is about 150 bytes

// The error of a status that is not the one expected. reader-kobo maps them the same way.
FirmwareUpdater::OtaUpdaterError statusError(const int status) {
  switch (status) {
    case 401:
    case 403:
      return FirmwareUpdater::UNAUTHORIZED;
    case 500:
      return FirmwareUpdater::SERVER_ERROR;
    case 502:
      return FirmwareUpdater::UPSTREAM;
    case 503:
      return FirmwareUpdater::PREPARING;
    default:
      return FirmwareUpdater::HTTP_ERROR;
  }
}
}  // namespace

FirmwareUpdater::OtaUpdaterError FirmwareUpdater::checkForUpdate(const std::function<bool()>& stop) {
  offer = {};
  const std::optional<HubConfig> config = loadConfig();
  if (!config) {
    LOG_INF(TAG, "firmware check: no reader-hub config");
    return NOT_CONFIGURED;
  }
  auto http = makeUniqueNoThrow<freeink::SecureHttpClient>();
  if (!http) {
    LOG_ERR(TAG, "OOM: firmware check client");
    return OOM_ERROR;
  }
  const std::string board(board_tag::boardName(), board_tag::boardNameLen());
  syncClockForTls(*config, CLOCK_WAIT_MS, stop);
  beginRequest(*http, *config, "/api/v1/firmware/latest?board=" + board, HTTP_TIMEOUT_MS);
  std::string body;
  const int code = http->sendRequest(
      "GET", nullptr, 0,
      [&](const uint8_t* data, size_t len) {
        if (http->getStatus() != 200) return true;  // an error body: not the offer
        if (body.size() + len > MAX_OFFER_BYTES) return false;
        body.append(reinterpret_cast<const char*>(data), len);
        return true;
      },
      stop);
  LOG_INF(TAG, "firmware check: HTTP %d (current %s, board %s)", code, CROSSPOINT_VERSION, board.c_str());
  logToCard("update check: HTTP " + std::to_string(code) + " (current " + CROSSPOINT_VERSION + ")");
  const bool replied = code == 404 || (code == 200 && http->responseComplete());
  if (!replied && stop && stop()) return HTTP_ERROR;
  // Dated whatever the answer: once a day, not at every sync while the server fails. Not on 503: reader-hub is still
  // fetching the release and asks to retry.
  if (code != 503) recordFirmwareCheck(code == 404 ? std::optional<std::string>("") : std::nullopt);
  if (code == 404) return NO_UPDATE;
  if (code != 200) return statusError(code);
  if (!replied) return HTTP_ERROR;
  FirmwareOffer parsed;
  if (!parseFirmwareOffer(body.data(), body.size(), parsed)) {
    LOG_ERR(TAG, "firmware offer rejected: %s", body.c_str());
    return JSON_PARSE_ERROR;
  }
  if (parsed.board != board) {
    LOG_ERR(TAG, "firmware offer for board %s", parsed.board.c_str());
    return WRONG_DEVICE_ERROR;
  }
  offer = parsed;
  recordFirmwareCheck(offer.version);
  LOG_INF(TAG, "firmware offer: %s, %u bytes, sha256 %s", offer.version.c_str(), unsigned(offer.size),
          offer.sha256.c_str());
  return OK;
}

bool FirmwareUpdater::isUpdateNewer() const {
  return !offer.version.empty() && isNewerVersion(offer.version.c_str(), CROSSPOINT_VERSION);
}

#ifdef SIMULATOR
// The simulator's esp_ota_ops.h has no esp_ota_begin/write/end/abort/set_boot_partition.
FirmwareUpdater::OtaUpdaterError FirmwareUpdater::installUpdate(ProgressCallback, void*) {
  processedSize = 0;
  return INTERNAL_UPDATE_ERROR;
}
#else
// Upstream's OtaUpdater::installUpdate, with reader-hub as the source (OTA design, "The install"). It runs on
// the main task, inside OtaUpdateActivity::loop(), and blocks it: main.cpp's loop() cannot reach
// enterDeepSleep() (the only caller of both sleep syncs) until it returns, no request() can start a worker pass,
// and the running one is joined first, so no sync overlaps an install.
FirmwareUpdater::OtaUpdaterError FirmwareUpdater::installUpdate(ProgressCallback onProgress, void* ctx) {
  processedSize = 0;
  if (!isUpdateNewer()) return UPDATE_OLDER_ERROR;
  const std::optional<HubConfig> config = loadConfig();
  if (!config) return NOT_CONFIGURED;
  if (!worker::stopAndJoin()) return INTERNAL_UPDATE_ERROR;  // a sync still runs: it would share the radio

  logToCard("update install: " + offer.version);
  const HalMemory::HeapStats before = HalMemory::getInternalHeap();
  LOG_INF(TAG, "internal heap before install: free %u, largest block %u", unsigned(before.freeBytes),
          unsigned(before.largestBlockBytes));
  if (before.freeBytes < HttpDownloader::MIN_TLS_FREE_HEAP ||
      before.largestBlockBytes < HttpDownloader::MIN_TLS_MAX_ALLOC) {
    LOG_ERR(TAG, "firmware install: not enough memory for TLS");
    logToCard("update install failed: not enough memory");
    return LOW_MEMORY;
  }

  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  esp_ota_handle_t ota = 0;
  // The size is known: the slot is erased once, up front.
  const esp_err_t begun = next ? esp_ota_begin(next, offer.size, &ota) : ESP_ERR_NOT_FOUND;
  if (begun != ESP_OK) {
    LOG_ERR(TAG, "esp_ota_begin failed: %s", esp_err_to_name(begun));
    logToCard(std::string("update install failed: ") + esp_err_to_name(begun));
    return INTERNAL_UPDATE_ERROR;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  // Upstream's checks: the chip ID at offset 12 of the image header, and the board tag in the stream.
  uint8_t hdr[14];
  size_t hdrLen = 0;
  bool wrongChip = false;
  bool flashOk = true;
  bool oversize = false;
  board_tag::Scanner tagScanner;
  int lastPct = -1;
  HeapLow low;

  freeink::FetchSink sink;
  sink.write = [&](const uint8_t* data, size_t len) {
    if (hdrLen < sizeof(hdr)) {
      const size_t take = std::min(len, sizeof(hdr) - hdrLen);
      std::memcpy(hdr + hdrLen, data, take);
      hdrLen += take;
      if (hdrLen == sizeof(hdr)) {
        uint16_t imageChip;
        std::memcpy(&imageChip, hdr + 12, sizeof(imageChip));
        const uint16_t deviceChip = firmware_flash::runningPartitionChipId();
        if (deviceChip != 0xFFFF && imageChip != deviceChip) {
          LOG_ERR(TAG, "wrong chip: image=0x%04X device=0x%04X", imageChip, deviceChip);
          wrongChip = true;
          return false;
        }
      }
    }
    tagScanner.feed(data, len);
    if (tagScanner.mismatch()) {
      LOG_ERR(TAG, "wrong board: image=%s", tagScanner.foundName());
      return false;
    }
    if (len > offer.size - processedSize) {  // the slot is erased for offer.size bytes only
      oversize = true;
      return false;
    }
    mbedtls_sha256_update(&sha, data, len);
    if (esp_ota_write(ota, data, len) != ESP_OK) {
      flashOk = false;
      return false;
    }
    processedSize += len;
    low.sample();
    // Whole-percent changes only: each wakes the render task, which competes with TLS for the internal heap.
    const int pct = int(uint64_t(processedSize) * 100 / offer.size);
    if (onProgress && pct != lastPct) {
      lastPct = pct;
      onProgress(ctx);
    }
    return true;
  };
  // A server that ignores Range would restart the body over a half-written slot: stop instead.
  sink.rewind = [] { return false; };

  freeink::FetchResult result;
  {
    WifiPowerSaveGuard psGuard;
    syncClockForTls(*config, CLOCK_WAIT_MS);
    result = freeink::fetchResumable(
        hubUrl(*config, "/api/v1/firmware/" + offer.sha256), {},
        [&](freeink::SecureHttpClient& http, const bool sameOrigin) {
          prepareRequest(http, HTTP_TIMEOUT_MS);
          if (sameOrigin) http.addHeader("Authorization", "Bearer " + config->token);
        },
        sink);
  }
  uint8_t digest[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  LOG_INF(TAG, "firmware download: HTTP %d, %u of %u bytes, complete %d", result.status, unsigned(processedSize),
          unsigned(offer.size), int(result.complete));
  LOG_INF(TAG, "heap low during install: internal free %u, largest block %u", unsigned(low.internalFree),
          unsigned(low.internalBlock));

  OtaUpdaterError error = OK;
  if (wrongChip || tagScanner.mismatch()) {
    error = WRONG_DEVICE_ERROR;
  } else if (!flashOk) {
    LOG_ERR(TAG, "firmware install: flash write failed");
    error = INTERNAL_UPDATE_ERROR;
  } else if (oversize) {
    error = DIGEST_MISMATCH;
  } else if (result.status < 200 || result.status >= 300) {
    error = statusError(result.status);
  } else if (result.stopped || result.aborted || !result.complete) {
    error = HTTP_ERROR;
  } else if (processedSize != offer.size || !digestMatches(digest, offer.sha256)) {
    error = DIGEST_MISMATCH;
  }
  if (error != OK) {
    LOG_ERR(TAG, "firmware install failed: %d", error);
    logToCard("update install failed: error " + std::to_string(error) + ", HTTP " + std::to_string(result.status) +
              ", " + std::to_string(processedSize) + " of " + std::to_string(offer.size) + " bytes");
    esp_ota_abort(ota);
    return error;
  }

  esp_err_t err = esp_ota_end(ota);  // also checks the image's own checksum and appended SHA-256
  if (err == ESP_OK) err = esp_ota_set_boot_partition(next);
  if (err != ESP_OK) {
    LOG_ERR(TAG, "firmware install: %s", esp_err_to_name(err));
    logToCard(std::string("update install failed: ") + esp_err_to_name(err));
    return INTERNAL_UPDATE_ERROR;
  }
  const HalMemory::HeapStats after = HalMemory::getInternalHeap();
  LOG_INF(TAG, "internal heap after install: free %u, largest block %u", unsigned(after.freeBytes),
          unsigned(after.largestBlockBytes));
  LOG_INF(TAG, "firmware %s installed in %s", offer.version.c_str(), next->label);
  logToCard("update installed: " + offer.version);
  recordFirmwareInstall(offer.version);
  return OK;
}
#endif

}  // namespace readerhub
