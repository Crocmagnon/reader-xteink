#include "Storage.h"

#include <HalStorage.h>
#include <Logging.h>

#include <vector>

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
  HalFile file;
  if (!Storage.exists(STATE)) return LoadResult::Missing;
  StateLoad result = StateLoad::Corrupt;
  if (Storage.openFileForRead(TAG, STATE, file)) {
    result = readState([&](void* data, size_t len) { return size_t(std::max(0, file.read(data, len))); }, client, status);
    file.close();
  }
  if (result == StateLoad::Ok) return LoadResult::Ok;
  // Never overwrite what may be the only copy of reading positions: keep it for inspection.
  LOG_ERR(TAG, "state file %s: setting it aside", result == StateLoad::WrongVersion ? "has another version" : "unreadable");
  Storage.remove(STATE_CORRUPT);
  Storage.rename(STATE, STATE_CORRUPT);
  return LoadResult::SetAside;
}

bool saveState(const ReaderHubClient& client, const SyncStatus& status) {
  if (!Storage.ensureDirectoryExists(DIR)) return false;
  HalFile file;
  if (!Storage.openFileForWrite(TAG, STATE_TMP, file)) return false;
  const bool written = writeState(client, status, [&](const void* data, size_t len) {
    return file.write(data, len) == len;
  });
  file.flush();
  file.close();
  if (!written || !Storage.replaceFile(STATE_TMP, STATE)) {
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

std::map<std::string, std::string> listHeldFiles() {
  std::map<std::string, std::string> held;
  std::map<std::string, uint32_t> modified;
  for (const auto& e : listDir()) {
    std::string doc, version;
    if (!parseDocumentFileName(e.name, doc, version)) continue;
    const auto it = modified.find(doc);
    if (it == modified.end() || e.modified > it->second) {
      if (it != modified.end()) Storage.remove(filePath(doc, held[doc]).c_str());
      held[doc] = version;
      modified[doc] = e.modified;
    } else {
      Storage.remove(filePath(doc, version).c_str());
    }
  }
  return held;
}

void removeDocumentFiles(const std::string& doc) {
  for (const auto& e : listDir()) {
    std::string d, version;
    if (parseDocumentFileName(e.name, d, version) && d == doc) Storage.remove(inDir(e.name).c_str());
  }
}

void removeLeftovers() {
  for (const auto& e : listDir()) {
    if (endsWith(e.name, ".part") || e.name == "state.bin.tmp") Storage.remove(inDir(e.name).c_str());
  }
}

}  // namespace readerhub
