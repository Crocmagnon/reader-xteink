#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "ReaderHubClient.h"

namespace readerhub {

// The on-card formats of the reader-hub client, independent of the storage layer so they are
// host-testable: the state file, the config file, the document file names.

struct SyncStatus {
  int64_t lastSyncTime = 0;  // unix seconds of the last complete sync, 0 = never
  std::string outcome;       // a short machine-readable code of how it ended ("" = none yet)
  // The last attempt, successful or not. A sync stopped before its reply was adopted records nothing; one
  // adopted with files to download records ATTEMPT_STOPPED until it ends.
  int64_t lastAttemptTime = 0;     // unix seconds, 0 = none
  std::string lastAttemptOutcome;  // an outcomeCode() value, never SLEEP_DOWNLOADS_LEFT; "" = none
  bool operator==(const SyncStatus&) const = default;
};

// The sleep sync runs (a saved network in range permitting) when the last complete sync is an hour
// old or more. Files still to download also make it due: at once after a stopped sync (last attempt
// ATTEMPT_STOPPED), else 10 minutes after the last sync; unless a sleep sync already left files
// undownloaded (outcome SLEEP_DOWNLOADS_LEFT): a file that keeps failing or does not fit the sleep
// budget then waits for the hour or a manual sync, rather than turning Wi-Fi on at every sleep.
// now 0 (clock not trusted) or behind the last sync: due.
constexpr int64_t SLEEP_SYNC_INTERVAL_S = 3600;
constexpr int64_t SLEEP_RETRY_S = 600;
constexpr char SLEEP_DOWNLOADS_LEFT[] = "sleep-downloads-left";
constexpr char ATTEMPT_STOPPED[] = "stopped";
bool sleepSyncDue(const SyncStatus& status, int64_t now, size_t pendingDownloads);

// How a sync ended. NotAllowed: the Wi-Fi position or the pause forbids this sync to join (an automatic sync).
enum class SyncOutcome { Ok, Offline, Unreachable, TokenRefused, Error, Stopped, NotAllowed };
constexpr SyncOutcome SYNC_OUTCOMES[] = {SyncOutcome::Ok,           SyncOutcome::Offline, SyncOutcome::Unreachable,
                                         SyncOutcome::TokenRefused, SyncOutcome::Error,   SyncOutcome::Stopped,
                                         SyncOutcome::NotAllowed};
// Its code, kept in lastAttemptOutcome and written to sync.log; Stopped's is ATTEMPT_STOPPED.
const char* outcomeCode(SyncOutcome outcome);
// None for "" and any other code.
std::optional<SyncOutcome> outcomeFromCode(std::string_view code);

// Bump when the layout below changes: an older reader then reports WrongVersion rather than
// misreading, and the storage layer sets the file aside.
constexpr uint32_t STATE_FORMAT_VERSION = 2;

enum class StateLoad { Ok, Corrupt, WrongVersion };

using StateSink = std::function<bool(const void* data, size_t len)>;
using StateSource = std::function<size_t(void* data, size_t len)>;  // bytes read, 0 at the end

// Everything except `held`: the queue with each update's `sent` flag, the per-document state,
// toApply, the compact manifest and the sync status. Streamed through a small buffer (no second
// copy of the state). A truncated or damaged file is caught by the trailing checksum.
bool writeState(const ReaderHubClient& client, const SyncStatus& status, const StateSink& sink);

// Reads into `client` and `status`; on anything but Ok both are left empty.
StateLoad readState(const StateSource& source, ReaderHubClient& client, SyncStatus& status);

struct HubConfig {
  std::string url, token;
};
// {"url": "...", "token": "..."}: both non-empty strings, else nullopt.
std::optional<HubConfig> parseConfig(std::string_view json);

// <document-id>-<file version>.epub. The full version rather than a prefix: it fits FAT's 255
// characters, cannot collide, and lets the held map be rebuilt from the names alone. Empty when
// the id or version holds characters unsafe in a file name.
std::string documentFileName(const std::string& doc, const std::string& version);
// The inverse; false for anything else (a .part file, a foreign file).
bool parseDocumentFileName(std::string_view name, std::string& doc, std::string& version);

}  // namespace readerhub
