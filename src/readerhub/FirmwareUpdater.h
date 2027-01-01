#pragma once
#include <cstddef>
#include <functional>
#include <string>

#include "FirmwareOffer.h"

namespace readerhub {

// Upstream's OtaUpdater interface with reader-hub as the update source: OtaUpdateActivity uses it
// through `using OtaUpdater = readerhub::FirmwareUpdater;` (OTA design, "The device code").
class FirmwareUpdater {
 public:
  using ProgressCallback = void (*)(void* ctx);

  // Upstream's values (same names), then ours.
  enum OtaUpdaterError {
    OK = 0,
    NO_UPDATE,
    HTTP_ERROR,
    JSON_PARSE_ERROR,
    UPDATE_OLDER_ERROR,
    INTERNAL_UPDATE_ERROR,
    OOM_ERROR,
    WRONG_DEVICE_ERROR,
    NOT_CONFIGURED,  // no /.reader-hub/config.json
    UNAUTHORIZED,    // the device token was refused
    DIGEST_MISMATCH,
    LOW_MEMORY,
    PREPARING,     // 503: reader-hub is downloading the package from GitHub
    UPSTREAM,      // 502: reader-hub could not reach GitHub
    SERVER_ERROR,  // 500
  };

  // GET /api/v1/firmware/latest?board=<this board>: OK with an offer, NO_UPDATE when the server has
  // none (404). Cut by stop, it records nothing (FirmwareNotice.h).
  OtaUpdaterError checkForUpdate(const std::function<bool()>& stop = nullptr);
  bool isUpdateNewer() const;
  const std::string& getLatestVersion() const { return offer.version; }
  OtaUpdaterError installUpdate(ProgressCallback onProgress = nullptr, void* ctx = nullptr);
  size_t getProcessedSize() const { return processedSize; }
  // The offer's size once a check succeeded.
  size_t getTotalSize() const { return offer.size; }
  // The translated text for a failure, nullptr for the generic one.
  static const char* failureText(OtaUpdaterError error);

 private:
  FirmwareOffer offer;
  size_t processedSize = 0;
};

}  // namespace readerhub
