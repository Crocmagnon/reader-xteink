#pragma once
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>

#include <map>
#include <optional>
#include <set>
#include <string>

#include "Persistence.h"

// reader-hub's files on the SD card, all under /.reader-hub/ (a dot directory: skipped by the
// Library index, and by the file browser unless "show hidden files" is on).
namespace readerhub {

constexpr char DIR[] = "/.reader-hub";

// While reader-hub's own data is built (client state, file lists, request, reply, held files),
// every allocation goes to PSRAM first, even the small ones (short strings, rank vectors), so a
// large card leaves internal RAM to Wi-Fi and TLS. Global: while open, other tasks' plain mallocs
// (lwIP, the Wi-Fi driver, the render task) go to PSRAM too; IDF supports that (it is what
// CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP does), only slower: keep windows short and off the
// transfers. Nests, also across tasks (the UI and the sync worker): the count and the switch change together
// under a spinlock, so the last window to close restores the default.
#if defined(BOARD_HAS_PSRAM) && !defined(SIMULATOR) && !defined(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL)
#error "PsramFirst restores CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL (sdkconfig)"
#endif
struct PsramFirst {
#if defined(BOARD_HAS_PSRAM) && defined(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL)
  PsramFirst() {
    portENTER_CRITICAL(&lock);
    if (depth++ == 0) heap_caps_malloc_extmem_enable(0);
    portEXIT_CRITICAL(&lock);
  }
  ~PsramFirst() {
    portENTER_CRITICAL(&lock);
    if (--depth == 0) heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
    portEXIT_CRITICAL(&lock);
  }

 private:
  static inline int depth = 0;
  static inline portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
#endif
};

// /.reader-hub/config.json; nullopt when missing or invalid.
std::optional<HubConfig> loadConfig();

enum class LoadResult {
  Missing,  // no state file: first run
  Ok,
  SetAside,    // verified corrupt or another format version: moved to state.bin.corrupt.N, client empty
  Unreadable,  // an I/O error, or a corrupt file that could not be set aside: state.bin untouched,
               // client empty. The caller must NOT saveState() in this run (it would overwrite the
               // queue that a retry could still read).
};
// Fills client (queue, docs, toApply, manifest) and status. `held` is left to reconcileHeldFiles().
LoadResult loadState(ReaderHubClient& client, SyncStatus& status);
// state.bin.tmp, then rename over state.bin. False: the previous state is untouched.
bool saveState(const ReaderHubClient& client, const SyncStatus& status);

// "" when the id or version cannot be a file name.
std::string filePath(const std::string& doc, const std::string& version);
// The in-progress download of that file; commitDownload() renames it to filePath().
std::string partPath(const std::string& doc, const std::string& version);
bool commitDownload(const std::string& doc, const std::string& version);

// document id -> file version, from the file names. `.part` files are ignored. If a crash left
// two versions of a document, the most recently written one is held (on a tie the one the
// manifest names) and the other hands it its highlights and bookmarks, then is removed; both stay
// for a protected (open) document.
std::map<std::string, std::string> reconcileHeldFiles(const Manifest& manifest,
                                                      const std::set<std::string>& protectedDocs = {});
void removeDocumentFiles(const std::string& doc);
// Deletes every leftover *.part (and state.bin.tmp); run at the start of a sync.
void removeLeftovers();

}  // namespace readerhub
