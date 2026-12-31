#include "FirmwareNotice.h"

#include <HalStorage.h>
#include <Logging.h>

#include "FirmwareOffer.h"
#include "FirmwareUpdater.h"
#include "HubSession.h"
#include "Storage.h"
#include "SyncLog.h"
#include "WifiManager.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr size_t MAX_FILE_BYTES = 128;

// Under the HubLock: the worker and the main task both get here, and the status line must not read the card.
std::optional<FirmwareCheck> cached;

std::string checkPath() { return std::string(DIR) + "/firmware-check"; }

FirmwareCheck& load() {
  if (!cached) {
    std::string text;
    const std::string path = checkPath();
    if (Storage.exists(path.c_str())) Storage.readFileToString(TAG, path, MAX_FILE_BYTES, text);
    cached = parseFirmwareCheck(text);
  }
  return *cached;
}

void save(const FirmwareCheck& check) {
  const std::string path = checkPath();
  Storage.mkdir(DIR);
  if (!Storage.writeFile(path.c_str(), String(formatFirmwareCheck(check).c_str()))) {
    LOG_ERR(TAG, "firmware-check NOT written");
  }
}

FirmwareCheck current() {
  HubLock lock(hub(), false);
  return load();
}

}  // namespace

void recordFirmwareCheck(const std::optional<std::string>& latest) {
  HubLock lock(hub(), false);
  FirmwareCheck& check = load();
  check.checkedAt = nowSeconds();
  if (latest) check.latest = *latest;
  save(check);
}

void recordFirmwareInstall(const std::string& version) {
  HubLock lock(hub(), false);
  FirmwareCheck& check = load();
  check.installed = version;
  save(check);
}

bool firmwareUpdateAnnounced() { return updateAnnounced(current(), CROSSPOINT_VERSION); }

void checkFirmwareDaily(const std::function<bool()>& stop) {
  if (stop() || !firmwareCheckDue(current(), nowSeconds())) return;
  // An automatic use of its own, after the sync's: same rights, and no join on a radio that already left.
  const wifi::Acquire network = wifi::acquire(Actor::Automatic, stop);
  if (network == wifi::Acquire::NotAllowed) return;
  if (network == wifi::Acquire::Connected) {
    LOG_INF(TAG, "daily firmware check");
    FirmwareUpdater().checkForUpdate(stop);
  }
  wifi::release();
}

}  // namespace readerhub
