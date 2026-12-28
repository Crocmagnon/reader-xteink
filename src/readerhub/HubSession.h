#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "Persistence.h"
#include "Storage.h"

namespace readerhub {

class HubLock;

// The one reader-hub client state of the device: the config, the client (the queue, the adopted documents
// and the manifest), the status and the result of loading them. Loaded at first use from /.reader-hub/, shared
// by the screen, the reader's hooks and the sync, which reach it through a HubLock.
class HubSession {
 public:
  // Re-reads the config (the user may have fixed it) and retries a state that failed to load (no client, unreadable).
  void reload();

 private:
  friend class HubLock;
  friend HubSession& hub();
  HubSession();
  void ensureLoaded();  // under the mutex

  SemaphoreHandle_t mutex = nullptr;
  std::optional<HubConfig> config;
  std::unique_ptr<ReaderHubClient> client;
  SyncStatus status;
  LoadResult loaded = LoadResult::Missing;
  bool stateLoaded = false;
  uint32_t generation = 0;
  std::optional<std::string> saveRefusal;  // not persisted: the first refusal text (maybe empty), shown once
};

HubSession& hub();

// Exclusive access to the session while it lives. Not recursive. Keep it short: never across a network wait,
// and never take the render lock while holding it (the render task takes this one under the render lock).
class HubLock {
 public:
  // load false: what is not loaded yet stays so, and usable() is false.
  explicit HubLock(HubSession& session = hub(), bool load = true);
  ~HubLock();
  HubLock(const HubLock&) = delete;
  HubLock& operator=(const HubLock&) = delete;

  const std::optional<HubConfig>& config() const { return s.config; }
  LoadResult loadResult() const { return s.loaded; }
  // False: the client may not be used (out of memory, or an unreadable state that must not be saved over).
  bool usable() const { return s.client && s.loaded != LoadResult::Unreadable; }
  // Only when usable().
  ReaderHubClient& client() { return *s.client; }
  SyncStatus& status() { return s.status; }
  bool save() { return saveState(*s.client, s.status); }
  // Changes each time a sync replaces the manifest: indexes into manifest.documents taken before are stale.
  uint32_t generation() const { return s.generation; }
  void noteAdoption() { s.generation++; }
  // The text of the first save the server refused in the last sync (empty if it gave none), once.
  void setSaveRefusal(std::string text) { s.saveRefusal = std::move(text); }
  std::optional<std::string> takeSaveRefusal() { return std::exchange(s.saveRefusal, std::nullopt); }

 private:
  HubSession& s;
};

}  // namespace readerhub
