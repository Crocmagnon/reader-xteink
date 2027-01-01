#include "ManifestReader.h"

#include <Logging.h>

#include <cstdlib>
#include <cstring>

namespace readerhub {

namespace {
bool isTrue(const char* v, const size_t len, const bool isString) {
  return !isString && len == 4 && std::memcmp(v, "true", 4) == 0;
}
}  // namespace

// Depths: 1 the reply object, 2 its arrays (libraries, groups, documents, saves) and tokens, 3 their
// items, 4 a document's authors, state and ranks, 5 the state's position.

ManifestReader::ManifestReader(const size_t expectedDocuments)
    : parser(JsonCallbacks{this, sOnKey, sOnString, sOnNumber, sOnBool, sOnNull, sOnStart, sOnEnd, sOnStart, sOnEnd}) {
  manifest.documents.reserve(expectedDocuments);
  states.reserve(expectedDocuments);
}

void ManifestReader::feed(const char* data, const size_t len) {
  if (!closed && !invalid) parser.feed(data, len);
}

bool ManifestReader::accepted() const {
  return closed && !invalid && !parser.hasError() && complete &&
         count == static_cast<int64_t>(manifest.documents.size());
}

void ManifestReader::sOnKey(void* ctx, const char* key, const size_t len) {
  auto* r = static_cast<ManifestReader*>(ctx);
  if (r->depth >= 1 && r->depth <= MAX_DEPTH) r->keys[r->depth].assign(key, len);
}
void ManifestReader::sOnString(void* ctx, const char* v, const size_t len) {
  static_cast<ManifestReader*>(ctx)->onValue(v, len, true);
}
void ManifestReader::sOnNumber(void* ctx, const char* v, const size_t len) {
  static_cast<ManifestReader*>(ctx)->onValue(v, len, false);
}
void ManifestReader::sOnBool(void* ctx, const bool v) {
  static_cast<ManifestReader*>(ctx)->onValue(v ? "true" : "false", v ? 4 : 5, false);
}
void ManifestReader::sOnNull(void* ctx) { static_cast<ManifestReader*>(ctx)->onValue("", 0, false); }
void ManifestReader::sOnStart(void* ctx) { static_cast<ManifestReader*>(ctx)->onStart(); }
void ManifestReader::sOnEnd(void* ctx) { static_cast<ManifestReader*>(ctx)->onEnd(); }

void ManifestReader::onStart() {
  depth++;
  if (depth <= MAX_DEPTH) keys[depth].clear();
  if (depth != 3) return;
  const std::string& section = keys[1];
  if (section == "documents") {
    if (manifest.documents.size() == MAX_DOCUMENTS) {
      LOG_ERR("RHUB", "Manifest over %u documents: rejected", static_cast<unsigned>(MAX_DOCUMENTS));
      invalid = true;
      return;
    }
    manifest.documents.emplace_back();
    states.emplace_back();
  } else if (section == "libraries") {
    manifest.libraries.emplace_back();
  } else if (section == "groups") {
    manifest.groups.emplace_back();
  } else if (section == "saves") {
    saves.emplace_back();
  }
}

void ManifestReader::onEnd() {
  if (depth == 3 && keys[1] == "documents") {
    const Document& d = manifest.documents.back();
    if (d.id.empty() || d.file.empty()) invalid = true;
  }
  if (depth <= 0) {
    invalid = true;
    return;
  }
  depth--;
  if (depth == 0) {
    closed = true;
    return;
  }
  // The container was the value of keys[depth].
  if (depth <= MAX_DEPTH) keys[depth].clear();
}

void ManifestReader::onValue(const char* v, const size_t len, const bool isString) {
  if (depth < 1 || depth > MAX_DEPTH) return;
  readValue(keys[depth], v, len, isString);
  // The key is consumed: a value after a key the parser dropped (too long) is then ignored.
  keys[depth].clear();
}

void ManifestReader::readValue(const std::string& k, const char* v, const size_t len, const bool isString) {
  const std::string& section = keys[1];
  const auto integer = [v] { return std::strtoll(v, nullptr, 10); };

  if (depth == 1) {
    if (k == "count") count = integer();
    if (k == "complete") complete = isTrue(v, len, isString);
    return;
  }
  if (depth == 2) {
    if (section == "tokens" && !isString) tokens[k] = static_cast<int>(integer());
    return;
  }
  if (section == "libraries" && depth == 3 && isString) {
    Library& l = manifest.libraries.back();
    if (k == "id") l.id.assign(v, len);
    if (k == "name") l.name.assign(v, len);
    if (k == "group") l.group.assign(v, len);
    return;
  }
  if (section == "saves" && depth == 3) {
    SaveResult& s = saves.back();
    if (k == "id" && isString) s.id.assign(v, len);
    if (k == "ok") s.ok = isTrue(v, len, isString);
    if (k == "error" && isString) s.error.assign(v, len);
    return;
  }
  if (section == "groups" && depth == 3 && isString) {
    Group& g = manifest.groups.back();
    if (k == "id") g.id.assign(v, len);
    if (k == "name") g.name.assign(v, len);
    return;
  }
  if (section != "documents" || manifest.documents.empty() || invalid) return;
  Document& d = manifest.documents.back();
  if (depth == 3) {
    if (k == "id") d.id.assign(v, len);
    if (k == "title") d.title.assign(v, len);
    if (k == "site") d.site.assign(v, len);
    if (k == "file") d.file.assign(v, len);
    if (k == "file_size") d.fileSize = integer();
    // Either order: the name goes before the number. The number's JSON text is what the Kobo shows ("2", "2.5").
    if (k == "series" && isString) d.series.insert(0, v, len);
    if (k == "series_index" && !isString && std::string_view(v, len) != "0") d.series.append(" #").append(v, len);
    return;
  }
  const std::string& parent = keys[3];
  AdoptedState& s = states.back();
  if (depth == 4 && parent == "authors" && isString) {
    if (!d.authors.empty()) d.authors += ", ";
    d.authors.append(v, len);
  } else if (depth == 4 && parent == "ranks" && !isString) {
    // Libraries precede documents in the reply; a rank in an unknown library is dropped.
    for (size_t i = 0; i < manifest.libraries.size(); i++) {
      if (manifest.libraries[i].id == k) {
        d.ranks.push_back(Rank{static_cast<uint16_t>(i), static_cast<int>(integer())});
        break;
      }
    }
  } else if (depth == 4 && parent == "state") {
    if (k == "cycle") s.cycle = static_cast<int>(integer());
    if (k == "status") s.status.assign(v, len);
    if (k == "position_rev") s.positionRev = integer();
    if (k == "position_write_id") s.positionWriteId.assign(v, len);
  } else if (depth == 5 && parent == "state" && keys[4] == "position") {
    Position& p = s.position;
    if (k == "format") p.format = static_cast<int>(integer());
    if (k == "file") p.file.assign(v, len);
    if (k == "spine") p.spine = static_cast<int>(integer());
    if (k == "fraction") p.fraction = std::strtod(v, nullptr);
    if (k == "approximate") p.approximate = isTrue(v, len, isString);
  }
}

void listTitle(const Document& d, std::string& out) {
  out = d.title;
  if (!d.series.empty() && d.series.front() != ' ') out.append(" (").append(d.series).append(")");
}

}  // namespace readerhub
