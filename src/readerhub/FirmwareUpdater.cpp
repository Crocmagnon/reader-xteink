#include "FirmwareUpdater.h"

#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>

#include <string>

#include "Storage.h"
#include "SyncRunner.h"
#include "network/FirmwareBoardTag.h"

#define TAG "RHUB"

namespace readerhub {
namespace {
constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
constexpr size_t MAX_OFFER_BYTES = 1024;  // the offer is about 150 bytes
}  // namespace

FirmwareUpdater::OtaUpdaterError FirmwareUpdater::checkForUpdate() {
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
  syncClockForTls(*config, CLOCK_WAIT_MS);
  beginRequest(*http, *config, "/api/v1/firmware/latest?board=" + board, HTTP_TIMEOUT_MS);
  std::string body;
  const int code = http->sendRequest("GET", nullptr, 0, [&](const uint8_t* data, size_t len) {
    if (http->getStatus() != 200) return true;  // an error body: not the offer
    if (body.size() + len > MAX_OFFER_BYTES) return false;
    body.append(reinterpret_cast<const char*>(data), len);
    return true;
  });
  LOG_INF(TAG, "firmware check: HTTP %d (current %s, board %s)", code, CROSSPOINT_VERSION, board.c_str());
  if (code == 404) return NO_UPDATE;
  if (code == 401 || code == 403) return UNAUTHORIZED;
  if (code != 200 || !http->responseComplete()) return HTTP_ERROR;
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
  LOG_INF(TAG, "firmware offer: %s, %u bytes, sha256 %s", offer.version.c_str(), unsigned(offer.size),
          offer.sha256.c_str());
  return OK;
}

bool FirmwareUpdater::isUpdateNewer() const {
  return !offer.version.empty() && isNewerVersion(offer.version.c_str(), CROSSPOINT_VERSION);
}

FirmwareUpdater::OtaUpdaterError FirmwareUpdater::installUpdate(ProgressCallback, void*) {
  processedSize = 0;
  LOG_ERR(TAG, "firmware install not implemented yet");
  return INTERNAL_UPDATE_ERROR;
}

}  // namespace readerhub
