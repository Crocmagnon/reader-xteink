#include "SyncLog.h"

#include <HalStorage.h>
#include <Logging.h>
#include <TrustedTime.h>

#include <mutex>

#include "Storage.h"

#define TAG "RHUB"

namespace readerhub {

namespace {
std::mutex appending;  // the worker and the Wi-Fi manager append from two tasks
}  // namespace

int64_t nowSeconds() {
  const int64_t trusted = trustedtime::trustedNow();
  return trusted ? trusted : int64_t(time(nullptr));
}

tm localNow() {
  const time_t now = time_t(nowSeconds());
  tm local{};
  localtime_r(&now, &local);
  return local;
}

void logToCard(const std::string& text) { appendSyncLog(syncLogLine(localNow(), text)); }

void appendSyncLog(const std::string& line) {
  const std::lock_guard<std::mutex> lock(appending);
  const std::string path = std::string(DIR) + "/sync.log";
  const std::string text = line + "\n";
  Storage.mkdir(DIR);
  size_t size = 0;
  if (Storage.exists(path.c_str())) {
    HalFile existing;
    if (Storage.openFileForRead(TAG, path, existing)) {
      size = existing.fileSize();
      existing.close();
    }
  }
  if (shouldRotate(size, text.size())) {
    const std::string older = path + ".1";
    Storage.remove(older.c_str());
    if (!Storage.rename(path.c_str(), older.c_str())) {
      LOG_ERR(TAG, "sync log rotation failed, dropping the log");
      Storage.remove(path.c_str());
    }
  }
  HalFile file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND);
  if (!file) {
    LOG_ERR(TAG, "sync log not writable");
    return;
  }
  if (file.write(text.data(), text.size()) != text.size()) LOG_ERR(TAG, "sync log write failed");
  file.close();
}

}  // namespace readerhub
