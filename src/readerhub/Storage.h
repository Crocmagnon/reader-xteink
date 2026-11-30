#pragma once
#include <map>
#include <optional>
#include <string>

#include "Persistence.h"

// reader-hub's files on the SD card, all under /.reader-hub/ (a dot directory: skipped by the
// Library index, and by the file browser unless "show hidden files" is on).
namespace readerhub {

constexpr char DIR[] = "/.reader-hub";

// /.reader-hub/config.json; nullopt when missing or invalid.
std::optional<HubConfig> loadConfig();

enum class LoadResult {
  Missing,   // no state file: first run
  Ok,
  SetAside,  // unreadable or from another format version: moved to state.bin.corrupt, client empty
};
// Fills client (queue, docs, toApply, manifest) and status. `held` is left to listHeldFiles().
LoadResult loadState(ReaderHubClient& client, SyncStatus& status);
// state.bin.tmp, then rename over state.bin. False: the previous state is untouched.
bool saveState(const ReaderHubClient& client, const SyncStatus& status);

// "" when the id or version cannot be a file name.
std::string filePath(const std::string& doc, const std::string& version);
// The in-progress download of that file; commitDownload() renames it to filePath().
std::string partPath(const std::string& doc, const std::string& version);
bool commitDownload(const std::string& doc, const std::string& version);

// document id -> file version, from the file names. `.part` files are ignored. If a crash left
// two versions of a document, the most recently written one is held and the other removed.
std::map<std::string, std::string> listHeldFiles();
void removeDocumentFiles(const std::string& doc);
// Deletes every leftover *.part (and state.bin.tmp); run at the start of a sync.
void removeLeftovers();

}  // namespace readerhub
