#include "Storage.h"

#include <HalStorage.h>
#include <Logging.h>

#include <vector>

#include "Annotations.h"
#include "util/BookCacheUtils.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

constexpr char CONFIG[] = "/.reader-hub/config.json";
constexpr char STATE[] = "/.reader-hub/state.bin";
constexpr char STATE_TMP[] = "/.reader-hub/state.bin.tmp";
constexpr char STATE_BAK[] = "/.reader-hub/state.bin.bak";  // HalStorage::replaceFile's backup
constexpr char STATE_CORRUPT[] = "/.reader-hub/state.bin.corrupt";
constexpr size_t MAX_CONFIG = 4096;

std::string inDir(const std::string& name) { return std::string(DIR) + "/" + name; }

bool endsWith(const std::string& s, const char* suffix) {
  const size_t n = strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

struct Entry {
  std::string name;
  uint32_t modified;
};

std::vector<Entry> listDir() {
  [[maybe_unused]] PsramFirst psram;  // a name per held file
  std::vector<Entry> out;
  HalFile dir = Storage.open(DIR);
  if (!dir || !dir.isDirectory()) return out;
  char name[256];
  for (HalFile f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) continue;
    f.getName(name, sizeof(name));
    out.push_back({name, f.modificationTime()});
  }
  return out;
}

}  // namespace

std::optional<HubConfig> loadConfig() {
  std::string json;
  if (!Storage.readFileToString(TAG, CONFIG, MAX_CONFIG, json)) return std::nullopt;
  auto config = parseConfig(json);
  if (!config) LOG_ERR(TAG, "%s is not valid: needs url and token", CONFIG);
  return config;
}

LoadResult loadState(ReaderHubClient& client, SyncStatus& status) {
  // A crash inside HalStorage::replaceFile can leave only the backup: put it back.
  if (!Storage.exists(STATE) && Storage.exists(STATE_BAK)) Storage.rename(STATE_BAK, STATE);
  // A leftover state.bin.tmp is never read: it may be half written.
  if (!Storage.exists(STATE)) return LoadResult::Missing;
  auto unreadable = [&] {
    client.queue.clear();
    client.docs.clear();
    client.toApply.clear();
    client.manifest = {};
    status = {};
    return LoadResult::Unreadable;
  };
  HalFile file;
  if (!Storage.openFileForRead(TAG, STATE, file)) {
    LOG_ERR(TAG, "cannot open the state file, leaving it in place");
    return unreadable();
  }
  bool ioError = false;
  const StateLoad result = readState(
      [&](void* data, size_t len) {
        const int n = file.read(data, len);
        if (n < 0) ioError = true;
        return size_t(std::max(0, n));
      },
      client, status);
  file.close();
  if (ioError) {
    LOG_ERR(TAG, "read error on the state file, leaving it in place");
    return unreadable();
  }
  if (result == StateLoad::Ok) return LoadResult::Ok;
  // Never overwrite what may be the only copy of reading positions: keep it, numbered so an
  // earlier aside copy survives.
  LOG_ERR(TAG, "state file %s: setting it aside",
          result == StateLoad::WrongVersion ? "has another version" : "is corrupt");
  for (int i = 1; i < 1000; i++) {
    const std::string aside = std::string(STATE_CORRUPT) + "." + std::to_string(i);
    if (!Storage.exists(aside.c_str())) {
      if (Storage.rename(STATE, aside.c_str())) return LoadResult::SetAside;
      break;
    }
  }
  // Still in place: a save would overwrite it.
  LOG_ERR(TAG, "could not set the state file aside, leaving it in place");
  return unreadable();
}

bool saveState(const ReaderHubClient& client, const SyncStatus& status) {
  if (!Storage.ensureDirectoryExists(DIR)) return false;
  HalFile file;
  if (!Storage.openFileForWrite(TAG, STATE_TMP, file)) return false;
  size_t total = 0;
  const bool written = writeState(client, status, [&](const void* data, size_t len) {
    total += len;
    return file.write(data, len) == len;
  });
  file.flush();
  const bool closed = file.close();
  // HalFile::flush() has no result: check the size on the card before publishing the tmp file.
  bool sized = false;
  if (written && closed) {
    HalFile check;
    sized = Storage.openFileForRead(TAG, STATE_TMP, check) && check.fileSize() == total;
  }
  if (!sized || !Storage.replaceFile(STATE_TMP, STATE)) {
    LOG_ERR(TAG, "saving the state failed");
    Storage.remove(STATE_TMP);
    return false;
  }
  return true;
}

std::string filePath(const std::string& doc, const std::string& version) {
  const std::string name = documentFileName(doc, version);
  return name.empty() ? name : inDir(name);
}

std::string partPath(const std::string& doc, const std::string& version) {
  const std::string path = filePath(doc, version);
  return path.empty() ? path : path + ".part";
}

bool commitDownload(const std::string& doc, const std::string& version) {
  const std::string path = filePath(doc, version);
  return !path.empty() && Storage.replaceFile((path + ".part").c_str(), path.c_str());
}

std::map<std::string, std::string> reconcileHeldFiles(const Manifest& manifest,
                                                      const std::set<std::string>& protectedDocs) {
  [[maybe_unused]] PsramFirst psram;          // the result stays in client.held
  std::map<std::string, std::string> wanted;  // the manifest's version per document
  for (const auto& d : manifest.documents) wanted[d.id] = d.file;

  struct Best {
    std::string version;
    uint32_t modified;
  };
  std::map<std::string, Best> best;
  std::vector<std::pair<std::string, std::string>> superseded;  // document, version
  for (const auto& e : listDir()) {
    std::string doc, version;
    if (!parseDocumentFileName(e.name, doc, version)) continue;
    const auto it = best.find(doc);
    const bool wins = it == best.end() || e.modified > it->second.modified ||
                      (e.modified == it->second.modified && wanted[doc] == version);
    if (it != best.end()) superseded.emplace_back(doc, wins ? it->second.version : version);
    if (wins) best[doc] = {version, e.modified};
  }
  // Once the winners are known: each older version hands over to the held one directly.
  for (const auto& [doc, version] : superseded) {
    if (!protectedDocs.count(doc)) removeSupersededFile(filePath(doc, version), filePath(doc, best[doc].version));
  }
  std::map<std::string, std::string> held;
  for (const auto& [doc, b] : best) held[doc] = b.version;
  return held;
}

void removeDocumentFiles(const std::string& doc) {
  for (const auto& e : listDir()) {
    std::string d, version;
    if (parseDocumentFileName(e.name, d, version) && d == doc) removeBookFile(inDir(e.name));
  }
}

void removeLeftovers() {
  for (const auto& e : listDir()) {
    if (endsWith(e.name, ".part") || e.name == "state.bin.tmp") Storage.remove(inDir(e.name).c_str());
  }
}

}  // namespace readerhub
