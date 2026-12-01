#pragma once
#include <cstdint>
#include <functional>
#include <set>
#include <string>

#include "Persistence.h"

namespace freeink {
class SecureHttpClient;
}

// One sync with reader-hub (reader-kobo's design, "Sync"): Wi-Fi up through the saved networks,
// one request, the reply streamed into the client, state saved, deletions, downloads, Wi-Fi off
// again if the sync turned it on.
namespace readerhub {

enum class SyncOutcome { Ok, Offline, Unreachable, TokenRefused, Error, Stopped };

// Polled while the sync waits or transfers; true stops it (the user left the screen, a time
// budget ran out). A stop before the reply is fully adopted changes nothing; after it, the files
// not downloaded yet wait for the next sync.
using StopCheck = std::function<bool()>;
// Called before each file download: done files so far, files to download.
using Progress = std::function<void(size_t done, size_t total)>;

// `client` and `status` as loadState() filled them (never after LoadResult::Unreadable). Once the
// reply is adopted, `status` records the time and outcome "ok" and the state is saved; a failure
// saves nothing.
// protectedDocs: open documents, never deleted, re-versioned or repositioned.
// deadline: a millis() time (0: none) that also caps the waits stop cannot interrupt (clock sync,
// HTTP connect and read timeouts), so it is a ceiling for the whole sync, Wi-Fi join included.
SyncOutcome sync(const HubConfig& config, ReaderHubClient& client, SyncStatus& status,
                 const std::set<std::string>& protectedDocs, const StopCheck& stop, const Progress& progress = {},
                 unsigned long deadline = 0);

// The request setup of every reader-hub call (sync, files, firmware): the TLS roots, the timeout, our
// User-Agent, begin() on <config.url><path> and the device token.
void beginRequest(freeink::SecureHttpClient& http, const HubConfig& config, const std::string& path,
                  uint32_t timeoutMs);
// Before the first https request of a session: waits up to timeoutMs for SNTP (certificate dates).
constexpr uint32_t CLOCK_WAIT_MS = 5000;
void syncClockForTls(const HubConfig& config, uint32_t timeoutMs);

// A UUID v4 from the hardware RNG, for ReaderHubClient's update IDs.
std::string newId(void* ctx);

}  // namespace readerhub
