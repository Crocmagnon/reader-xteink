#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "ManifestReader.h"
#include "ReaderHubClient.h"

namespace readerhub::test {

struct Doc {
  std::string id;
  AdoptedState state;
  std::string file = "v1";
};

using Tokens = std::map<std::string, int>;

inline std::string jsonString(const std::string& s) { return "\"" + s + "\""; }

// A reply as reader-hub's wire.go writes it.
inline std::string reply(const std::vector<Doc>& docs, const std::map<std::string, int>& tokens = {}, int count = -1,
                         bool complete = true) {
  std::ostringstream o;
  o << R"({"libraries":[{"id":"L","name":"Lib","group":"","sources":["readeck"],"labels":[],"status":"any",)"
    << R"("sort":[{"field":"added_at","desc":true}]}],"groups":[],"documents":[)";
  for (size_t i = 0; i < docs.size(); i++) {
    const Doc& d = docs[i];
    const AdoptedState& s = d.state;
    if (i) o << ',';
    o << R"({"id":)" << jsonString(d.id) << R"(,"source":"readeck","title":"T )" << d.id
      << R"(","site":"s","lang":"en","description":"about","authors":[],"labels":[],"series":"","series_index":0,)"
      << R"("added_at":"2026-11-01T10:00:00Z","file":)" << jsonString(d.file) << R"(,"file_size":1,)"
      << R"("state":{"cycle":)" << s.cycle << R"(,"status":)" << jsonString(s.status) << R"(,"position":{"format":)"
      << s.position.format << R"(,"file":)" << jsonString(s.position.file) << R"(,"spine":)" << s.position.spine
      << R"(,"fraction":)" << s.position.fraction << R"(,"approximate":)" << (s.position.approximate ? "true" : "false")
      << R"(},"position_rev":)" << s.positionRev << R"(,"position_write_id":)" << jsonString(s.positionWriteId)
      << R"(},"ranks":{"L":)" << i << "}}";
  }
  o << R"(],"tokens":{)";
  bool first = true;
  for (const auto& [t, n] : tokens) {
    if (!first) o << ',';
    first = false;
    o << jsonString(t) << ':' << n;
  }
  o << R"(},"saves":[],"count":)" << (count < 0 ? static_cast<int>(docs.size()) : count) << R"(,"complete":)"
    << (complete ? "true" : "false") << '}';
  return o.str();
}

inline void feed(ManifestReader& r, const std::string& json, size_t chunk = 7) {
  for (size_t i = 0; i < json.size(); i += chunk) r.feed(json.data() + i, std::min(chunk, json.size() - i));
}

inline ApplyResult applyJson(ReaderHubClient& c, const std::string& json, const std::vector<std::string>& sent = {},
                             const std::set<std::string>& protectedDocs = {}) {
  ManifestReader r(c.manifest.documents.size());
  feed(r, json);
  return c.applyReply(r, sent, protectedDocs);
}

}  // namespace readerhub::test
