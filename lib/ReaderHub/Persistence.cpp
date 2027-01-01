#include "Persistence.h"

#include <StreamingJsonParser.h>

#include <algorithm>
#include <cstring>

namespace readerhub {

bool syncedRecently(const SyncStatus& status, const int64_t now) {
  const auto recent = [now](const int64_t at) { return at > 0 && now >= at && now - at <= OPEN_SYNC_SKIP_S; };
  return recent(status.lastReplyTime) || (status.lastAttemptOutcome == "ok" && recent(status.lastAttemptTime));
}

SleepSync sleepSyncKind(const SyncStatus& status, const int64_t now, const size_t pendingDownloads,
                        const size_t queued) {
  if (status.lastSyncTime <= 0 || now <= 0 || now < status.lastSyncTime) return SleepSync::Age;
  const int64_t age = now - status.lastSyncTime;
  if (age >= SLEEP_SYNC_INTERVAL_S) return SleepSync::Age;
  if (pendingDownloads > 0 && status.outcome != SLEEP_DOWNLOADS_LEFT &&
      (age >= SLEEP_RETRY_S || status.lastAttemptOutcome == ATTEMPT_STOPPED)) {
    return SleepSync::Files;
  }
  return queued > 0 ? SleepSync::Queue : SleepSync::None;
}

const char* sleepSyncReason(const SleepSync kind) {
  switch (kind) {
    case SleepSync::Queue:
      return "queue, no downloads";
    case SleepSync::Files:
      return "files";
    case SleepSync::Age:
      return "age";
    case SleepSync::None:
      break;
  }
  return "";
}

void recordAdoption(SyncStatus& status, const int64_t now, const bool downloads, const size_t missing) {
  status.lastAttemptTime = now;
  status.lastReplyTime = now;
  if (missing == 0 || downloads) {
    status.lastSyncTime = now;
    status.outcome = "ok";
    // Until the downloads end: a stop or a reset meanwhile leaves the sync stopped, files left.
    status.lastAttemptOutcome = missing == 0 ? "ok" : ATTEMPT_STOPPED;
  } else if (status.lastAttemptOutcome != ATTEMPT_STOPPED) {
    status.lastAttemptOutcome = "ok";
  }
}

SyncOutcome joinEnded(const bool stopAsked) { return stopAsked ? SyncOutcome::Stopped : SyncOutcome::Offline; }

bool answeredWithoutTheFile(const int status, const bool complete) {
  return status > 0 && status != 401 && status != 403 && (status != 200 || complete);
}

const char* outcomeCode(const SyncOutcome outcome) {
  switch (outcome) {
    case SyncOutcome::Ok:
      return "ok";
    case SyncOutcome::Offline:
      return "offline";
    case SyncOutcome::Unreachable:
      return "unreachable";
    case SyncOutcome::TokenRefused:
      return "token";
    case SyncOutcome::Error:
      return "error";
    case SyncOutcome::NotAllowed:
      return "not-allowed";
    case SyncOutcome::Stopped:
      break;
  }
  return ATTEMPT_STOPPED;
}

std::optional<SyncOutcome> outcomeFromCode(const std::string_view code) {
  for (const SyncOutcome outcome : SYNC_OUTCOMES) {
    if (code == outcomeCode(outcome)) return outcome;
  }
  return std::nullopt;
}

namespace {

constexpr uint32_t MAGIC = 0x52485354;  // "RHST"
constexpr size_t MAX_STRING = 1 << 16;
constexpr uint32_t MAX_COUNT = 100000;  // a corrupt count must not drive a huge loop
constexpr size_t BUFFER = 512;

class Writer {
 public:
  explicit Writer(const StateSink& sink) : sink(sink) {}
  void u8(uint8_t v) { put(&v, 1); }
  void u32(uint32_t v) {
    uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
    put(b, 4);
  }
  void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
  void u64(uint64_t v) {
    u32(static_cast<uint32_t>(v));
    u32(static_cast<uint32_t>(v >> 32));
  }
  void i64(int64_t v) { u64(static_cast<uint64_t>(v)); }
  void f64(double v) {
    uint64_t bits;
    std::memcpy(&bits, &v, 8);
    u64(bits);
  }
  void str(const std::string& s) {
    u32(static_cast<uint32_t>(s.size()));
    put(s.data(), s.size());
  }
  void optionalStr(const std::optional<std::string>& s) {
    u8(s.has_value());
    if (s) str(*s);
  }
  void position(const Position& p) {
    i32(p.format);
    str(p.file);
    i32(p.spine);
    f64(p.fraction);
    u8(p.approximate);
  }
  // The checksum covers everything written before it.
  bool finish() {
    const uint32_t h = hash;
    u32(h);
    return flush() && ok;
  }

 private:
  void put(const void* data, size_t len) {
    const auto* p = static_cast<const uint8_t*>(data);
    if (len > MAX_STRING) {
      ok = false;
      return;
    }
    for (size_t i = 0; i < len; i++) hash = (hash ^ p[i]) * 16777619u;
    while (len > 0 && ok) {
      if (used == BUFFER && !flush()) return;
      const size_t n = std::min(len, BUFFER - used);
      std::memcpy(buf + used, p, n);
      used += n;
      p += n;
      len -= n;
    }
  }
  bool flush() {
    if (used && ok) ok = sink(buf, used);
    used = 0;
    return ok;
  }

  const StateSink& sink;
  uint8_t buf[BUFFER];
  size_t used = 0;
  uint32_t hash = 2166136261u;
  bool ok = true;
};

class Reader {
 public:
  explicit Reader(const StateSource& source) : source(source) {}
  bool raw(void* out, size_t len) {
    auto* p = static_cast<uint8_t*>(out);
    for (size_t i = 0; i < len; i++) {
      if (pos == end) {
        end = source(buf, sizeof(buf));
        pos = 0;
        if (end == 0) return ok = false;
      }
      p[i] = buf[pos++];
    }
    return true;
  }
  // Reads len bytes into the running checksum.
  bool hashed(void* out, size_t len) {
    if (!raw(out, len)) return false;
    const auto* p = static_cast<const uint8_t*>(out);
    for (size_t i = 0; i < len; i++) hash = (hash ^ p[i]) * 16777619u;
    return true;
  }
  uint8_t u8() {
    uint8_t v = 0;
    hashed(&v, 1);
    return v;
  }
  uint32_t u32() {
    uint8_t b[4] = {};
    hashed(b, 4);
    return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
  }
  int32_t i32() { return static_cast<int32_t>(u32()); }
  uint64_t u64() {
    const uint64_t lo = u32();
    return lo | uint64_t(u32()) << 32;
  }
  int64_t i64() { return static_cast<int64_t>(u64()); }
  double f64() {
    const uint64_t bits = u64();
    double v;
    std::memcpy(&v, &bits, 8);
    return v;
  }
  std::string str() {
    const uint32_t n = u32();
    std::string s;
    if (!ok || n > MAX_STRING) {
      ok = false;
      return s;
    }
    // Grown chunk by chunk: a corrupt length is only caught by the checksum at the end, and
    // must not allocate it all up front.
    char chunk[BUFFER];
    for (uint32_t left = n; left > 0 && ok;) {
      const size_t k = std::min<size_t>(left, sizeof(chunk));
      if (!hashed(chunk, k)) break;
      s.append(chunk, k);
      left -= static_cast<uint32_t>(k);
    }
    return s;
  }
  std::optional<std::string> optionalStr() {
    if (!u8()) return std::nullopt;
    return str();
  }
  Position position() {
    Position p;
    p.format = i32();
    p.file = str();
    p.spine = i32();
    p.fraction = f64();
    p.approximate = u8() != 0;
    return p;
  }
  uint32_t count() {
    const uint32_t n = u32();
    if (n > MAX_COUNT) ok = false;
    return ok ? n : 0;
  }
  uint32_t checksum() const { return hash; }

  bool ok = true;

 private:
  const StateSource& source;
  uint8_t buf[BUFFER];
  size_t pos = 0, end = 0;
  uint32_t hash = 2166136261u;
};

void writeUpdate(Writer& w, const Update& u) {
  w.str(u.id);
  w.str(u.documentId);
  w.i32(u.cycle);
  w.str(u.cycleToken);
  w.u8(u.kind);
  w.u8(u.position.has_value());
  if (u.position) w.position(*u.position);
  w.str(u.newCycleToken);
  w.i64(u.baseRev);
  w.str(u.prevWriteId);
  w.u8(u.sent);
}

Update readUpdate(Reader& r) {
  Update u;
  u.id = r.str();
  u.documentId = r.str();
  u.cycle = r.i32();
  u.cycleToken = r.str();
  const uint8_t kind = r.u8();
  if (kind > Update::MarkUnread) r.ok = false;
  u.kind = static_cast<Update::Kind>(kind);
  if (r.u8()) u.position = r.position();
  u.newCycleToken = r.str();
  u.baseRev = r.i64();
  u.prevWriteId = r.str();
  u.sent = r.u8() != 0;
  return u;
}

}  // namespace

bool writeState(const ReaderHubClient& c, const SyncStatus& status, const StateSink& sink) {
  Writer w(sink);
  w.u32(MAGIC);
  w.u32(STATE_FORMAT_VERSION);
  w.i64(status.lastSyncTime);
  w.str(status.outcome);
  w.i64(status.lastAttemptTime);
  w.str(status.lastAttemptOutcome);

  w.u32(c.queue.size());
  for (const auto& u : c.queue) writeUpdate(w, u);

  w.u32(c.docs.size());
  for (const auto& [id, d] : c.docs) {
    w.str(id);
    w.i32(d.cycle);
    w.str(d.status);
    w.i64(d.positionRev);
    w.str(d.lastWriteId);
    w.u8(d.localPosition.has_value());
    if (d.localPosition) w.position(*d.localPosition);
    w.str(d.pendingCycleToken);
    w.optionalStr(d.positionWriteId);
  }

  w.u32(c.toApply.size());
  for (const auto& [id, p] : c.toApply) {
    w.str(id);
    w.position(p.position);
    w.i64(p.rev);
    w.optionalStr(p.writeId);
  }

  w.u32(c.manifest.libraries.size());
  for (const auto& l : c.manifest.libraries) {
    w.str(l.id);
    w.str(l.name);
    w.str(l.group);
  }
  w.u32(c.manifest.groups.size());
  for (const auto& g : c.manifest.groups) {
    w.str(g.id);
    w.str(g.name);
  }
  w.u32(c.manifest.documents.size());
  for (const auto& d : c.manifest.documents) {
    w.str(d.id);
    w.str(d.title);
    w.str(d.site);
    w.str(d.authors);
    w.str(d.file);
    w.i64(d.fileSize);
    w.u32(d.ranks.size());
    for (const auto& rk : d.ranks) {
      w.u32(rk.library);
      w.i32(rk.rank);
    }
    w.str(d.series);
  }

  w.u32(c.saves.size());
  for (const auto& s : c.saves) {
    w.str(s.id);
    w.str(s.url);
  }
  return w.finish();
}

StateLoad readState(const StateSource& source, ReaderHubClient& c, SyncStatus& status) {
  Reader r(source);
  auto fail = [&](StateLoad why) {
    c.queue.clear();
    c.saves.clear();
    c.docs.clear();
    c.toApply.clear();
    c.manifest = {};
    status = {};
    return why;
  };
  if (r.u32() != MAGIC || !r.ok) return fail(StateLoad::Corrupt);
  const uint32_t version = r.u32();
  if (version < 1 || version > STATE_FORMAT_VERSION) return fail(r.ok ? StateLoad::WrongVersion : StateLoad::Corrupt);

  status.lastSyncTime = r.i64();
  status.outcome = r.str();
  status.lastAttemptTime = 0;
  status.lastAttemptOutcome.clear();
  if (version >= 2) {
    status.lastAttemptTime = r.i64();
    status.lastAttemptOutcome = r.str();
  }

  c.queue.clear();
  for (uint32_t i = 0, n = r.count(); i < n && r.ok; i++) c.queue.push_back(readUpdate(r));

  c.docs.clear();
  for (uint32_t i = 0, n = r.count(); i < n && r.ok; i++) {
    std::string id = r.str();
    DocState d;
    d.cycle = r.i32();
    d.status = r.str();
    d.positionRev = r.i64();
    d.lastWriteId = r.str();
    if (r.u8()) d.localPosition = r.position();
    d.pendingCycleToken = r.str();
    if (version >= 4) d.positionWriteId = r.optionalStr();
    c.docs[std::move(id)] = std::move(d);
  }

  c.toApply.clear();
  for (uint32_t i = 0, n = r.count(); i < n && r.ok; i++) {
    std::string id = r.str();
    PendingPosition p;
    p.position = r.position();
    p.rev = r.i64();
    if (version >= 4) p.writeId = r.optionalStr();
    c.toApply[std::move(id)] = std::move(p);
  }

  c.manifest = {};
  for (uint32_t i = 0, n = r.count(); i < n && r.ok; i++) {
    Library l;
    l.id = r.str();
    l.name = r.str();
    l.group = r.str();
    c.manifest.libraries.push_back(std::move(l));
  }
  for (uint32_t i = 0, n = r.count(); i < n && r.ok; i++) {
    Group g;
    g.id = r.str();
    g.name = r.str();
    c.manifest.groups.push_back(std::move(g));
  }
  const uint32_t nDocs = r.count();
  // No reserve(nDocs): the count is unverified until the checksum.
  for (uint32_t i = 0; i < nDocs && r.ok; i++) {
    Document d;
    d.id = r.str();
    d.title = r.str();
    d.site = r.str();
    d.authors = r.str();
    d.file = r.str();
    d.fileSize = r.i64();
    for (uint32_t k = 0, nr = r.count(); k < nr && r.ok; k++) {
      Rank rk;
      rk.library = static_cast<uint16_t>(r.u32());
      rk.rank = r.i32();
      d.ranks.push_back(rk);
    }
    if (version >= 5) d.series = r.str();
    c.manifest.documents.push_back(std::move(d));
  }

  c.saves.clear();
  if (version >= 3) {
    for (uint32_t i = 0, n = r.count(); i < n && r.ok; i++) {
      SaveRequest s;
      s.id = r.str();
      s.url = r.str();
      c.saves.push_back(std::move(s));
    }
  }

  const uint32_t expected = r.checksum();
  uint8_t tail[4] = {};
  const bool got = r.ok && r.raw(tail, 4);
  const uint32_t stored =
      uint32_t(tail[0]) | uint32_t(tail[1]) << 8 | uint32_t(tail[2]) << 16 | uint32_t(tail[3]) << 24;
  uint8_t extra;
  if (!got || stored != expected || r.raw(&extra, 1)) return fail(StateLoad::Corrupt);  // trailing garbage
  return StateLoad::Ok;
}

namespace {
struct ConfigScan {
  int depth = 0;
  std::string key;
  HubConfig config;
};
}  // namespace

std::optional<HubConfig> parseConfig(std::string_view json) {
  ConfigScan scan;
  JsonCallbacks cb{};
  cb.ctx = &scan;
  cb.onKey = [](void* c, const char* k, size_t n) { static_cast<ConfigScan*>(c)->key.assign(k, n); };
  cb.onString = [](void* c, const char* v, size_t n) {
    auto* s = static_cast<ConfigScan*>(c);
    if (s->depth != 1) return;
    if (s->key == "url") s->config.url.assign(v, n);
    if (s->key == "token") s->config.token.assign(v, n);
  };
  cb.onNumber = [](void*, const char*, size_t) {};
  cb.onBool = [](void*, bool) {};
  cb.onNull = [](void*) {};
  cb.onObjectStart = [](void* c) { static_cast<ConfigScan*>(c)->depth++; };
  cb.onObjectEnd = [](void* c) { static_cast<ConfigScan*>(c)->depth--; };
  cb.onArrayStart = cb.onObjectStart;
  cb.onArrayEnd = cb.onObjectEnd;
  StreamingJsonParser parser(cb);
  parser.feed(json.data(), json.size());
  if (parser.hasError() || scan.depth != 0 || scan.config.url.empty() || scan.config.token.empty()) return std::nullopt;
  return scan.config;
}

namespace {
constexpr size_t MAX_ID = 64, MAX_VERSION = 128;
constexpr char EXT[] = ".epub";

bool safe(std::string_view s, bool allowDash, size_t max) {
  if (s.empty() || s.size() > max) return false;
  for (const char ch : s) {
    const bool alnum = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
    if (!alnum && !(allowDash && ch == '-')) return false;
  }
  return true;
}
}  // namespace

std::string documentFileName(const std::string& doc, const std::string& version) {
  // The version has no '-', so the last one splits the name unambiguously (reader-hub ids are 32 hex characters,
  // versions 64 hex).
  if (!safe(doc, true, MAX_ID) || !safe(version, false, MAX_VERSION)) return "";
  return doc + "-" + version + EXT;
}

bool parseDocumentFileName(std::string_view name, std::string& doc, std::string& version) {
  constexpr size_t extLen = sizeof(EXT) - 1;
  if (name.size() <= extLen || name.substr(name.size() - extLen) != EXT) return false;
  name.remove_suffix(extLen);
  const size_t dash = name.rfind('-');
  if (dash == std::string_view::npos) return false;
  const std::string_view d = name.substr(0, dash), v = name.substr(dash + 1);
  if (!safe(d, true, MAX_ID) || !safe(v, false, MAX_VERSION)) return false;
  doc.assign(d);
  version.assign(v);
  return true;
}

}  // namespace readerhub
