#pragma once
#include <HalMemory.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <set>
#include <string>

#include "Persistence.h"
#include "SyncLog.h"

namespace freeink {
class SecureHttpClient;
}

// One sync with reader-hub (reader-kobo's design, "Sync"): the network from the Wi-Fi manager (which may
// join a saved network), one request, the reply streamed into the client, state saved, deletions,
// downloads. The radio is left on: the manager switches it off.
namespace readerhub {

class HubSession;

// Polled while the sync waits or transfers; true stops it (the user left the screen, a time
// budget ran out). A stop before the reply is fully adopted adopts nothing, and the updates stay
// queued, those sent marked so; after it, the files not downloaded yet wait for the next sync.
using StopCheck = std::function<bool()>;
// Called before each file download: done files so far, files to download.
using Progress = std::function<void(size_t done, size_t total)>;
// What the sync waits for: the Wi-Fi join, the sync request (and its reply), then the file downloads.
enum class SyncPhase { Joining, Requesting, Downloading };
// Called when the sync enters a phase; Requesting comes first when the Wi-Fi was already up.
using PhaseChange = std::function<void(SyncPhase)>;

// The budget of a sync the user did not ask for and that keeps the device awake: the sleep sync of a queued position,
// the sync at wake.
constexpr unsigned long SHORT_SYNC_BUDGET_MS = 20000;

struct SyncOptions {
  SyncTrigger trigger;
  StopCheck stop;
  Progress progress;
  PhaseChange phase;
  // A millis() time (0: none) that also caps the waits stop cannot interrupt (clock sync, HTTP connect and
  // read timeouts), so it is a ceiling for the whole sync, Wi-Fi join included. A join it cuts ends as "offline".
  unsigned long deadline = 0;
  // False: the reply is adopted and its deletions applied, nothing is downloaded.
  bool downloads = true;
  std::string_view detail = {};  // for syncLogStart
};

// `session` must be usable (HubLock::usable()). Every access to it is a short HubLock, never held across a
// network wait. Once the reply is adopted, the status records what recordAdoption() says and the state is saved;
// without downloads, an "ok" sync writes nothing more. Otherwise every outcome but Stopped records the
// attempt (lastAttempt*) and saves the state; every outcome is logged to sync.log. A manual sync lifts the pause; an
// automatic one that finds no network sets it.
// protectedDocs: open documents, never deleted, re-versioned or repositioned.
SyncOutcome sync(const HubConfig& config, HubSession& session, const std::set<std::string>& protectedDocs,
                 const SyncOptions& options);

// The request setup of every reader-hub call (sync, files, firmware): the TLS roots, the timeout, our
// User-Agent, begin() on <config.url><path> and the device token.
void beginRequest(freeink::SecureHttpClient& http, const HubConfig& config, const std::string& path,
                  uint32_t timeoutMs);
// Its parts, for fetchResumable, which calls begin() itself: the TLS roots, the timeout and our User-Agent;
// and the URL.
void prepareRequest(freeink::SecureHttpClient& http, uint32_t timeoutMs);
std::string hubUrl(const HubConfig& config, const std::string& path);

// The lowest heap seen over a transfer (the manifest's parsing and adoption, a firmware download).
struct HeapLow {
  size_t internalFree = SIZE_MAX, internalBlock = SIZE_MAX, psramFree = SIZE_MAX;
  void sample() {
    const HalMemory::HeapStats h = HalMemory::getInternalHeap();
    internalFree = std::min(internalFree, h.freeBytes);
    internalBlock = std::min(internalBlock, h.largestBlockBytes);
    psramFree = std::min(psramFree, HalMemory::getPsramHeap().freeBytes);
  }
};
// Before the first https request of a session: waits up to timeoutMs for SNTP (certificate dates), or until
// stop returns true (checked every 200 ms).
constexpr uint32_t CLOCK_WAIT_MS = 5000;
void syncClockForTls(const HubConfig& config, uint32_t timeoutMs, const StopCheck& stop = nullptr);

// A UUID v4 from the hardware RNG, for ReaderHubClient's update IDs.
std::string newId(void* ctx);

}  // namespace readerhub
