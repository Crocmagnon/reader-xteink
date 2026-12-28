#include "HubSession.h"

#include <Logging.h>
#include <Memory.h>

#include "SyncRunner.h"

#define TAG "RHUB"

namespace readerhub {

HubSession::HubSession() : mutex(xSemaphoreCreateMutex()) {}

HubSession& hub() {
  static HubSession session;
  return session;
}

void HubSession::ensureLoaded() {
  if (stateLoaded) return;
  stateLoaded = true;
  config = loadConfig();
  // One client for the life of the device, in PSRAM first: it holds every document of the manifest.
  [[maybe_unused]] PsramFirst psram;
  client = makeUniqueNoThrow<ReaderHubClient>(newId, nullptr);
  if (!client) {
    LOG_ERR(TAG, "OOM: client state");
    return;
  }
  loaded = loadState(*client, status);
}

void HubSession::reload() {
  HubLock lock(*this);
  config = loadConfig();
  if (!client || loaded == LoadResult::Unreadable) stateLoaded = false;
  ensureLoaded();
}

HubLock::HubLock(HubSession& session, const bool load) : s(session) {
  xSemaphoreTake(s.mutex, portMAX_DELAY);
  if (load) s.ensureLoaded();
}

HubLock::~HubLock() { xSemaphoreGive(s.mutex); }

}  // namespace readerhub
