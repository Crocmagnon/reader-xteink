#include "WireJson.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace readerhub {

namespace {

void appendString(std::string& out, const std::string& s) {
  out += '"';
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[7];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += ch;  // UTF-8 passes through
        }
    }
  }
  out += '"';
}

void appendKey(std::string& out, const char* key) {
  out += '"';
  out += key;
  out += "\":";
}

const char* kindName(const Update::Kind k) {
  switch (k) {
    case Update::MarkRead:
      return "mark_read";
    case Update::MarkUnread:
      return "mark_unread";
    default:
      return "set_position";
  }
}

void appendPosition(std::string& out, const Position& p) {
  char buf[64];
  // A non-finite fraction would print nan/inf: invalid JSON, the server would reject the whole batch.
  const double fraction = std::isfinite(p.fraction) ? std::clamp(p.fraction, 0.0, 1.0) : 0.0;
  out += '{';
  snprintf(buf, sizeof(buf), "\"format\":%d,", p.format);
  out += buf;
  appendKey(out, "file");
  appendString(out, p.file);
  snprintf(buf, sizeof(buf), ",\"spine\":%d,\"fraction\":%.10g,\"approximate\":%s}", p.spine, fraction,
           p.approximate ? "true" : "false");
  out += buf;
}

void appendUpdate(std::string& out, const Update& u) {
  out += '{';
  appendKey(out, "id");
  appendString(out, u.id);
  out += ',';
  appendKey(out, "document_id");
  appendString(out, u.documentId);
  out += ',';
  if (u.cycleToken.empty()) {
    out += "\"cycle\":";
    out += std::to_string(u.cycle);
  } else {
    appendKey(out, "cycle_token");
    appendString(out, u.cycleToken);
  }
  out += ",\"kind\":\"";
  out += kindName(u.kind);
  out += "\",";
  appendKey(out, "position");
  if (u.position) {
    appendPosition(out, *u.position);
  } else {
    out += "null";
  }
  out += ',';
  appendKey(out, "new_cycle_token");
  appendString(out, u.newCycleToken);
  out += ",\"base_rev\":";
  out += std::to_string(u.baseRev);
  out += ',';
  appendKey(out, "prev_write_id");
  appendString(out, u.prevWriteId);
  out += '}';
}

}  // namespace

std::string encodeSyncRequest(const std::vector<Update>& updates, const std::map<std::string, std::string>& held,
                              const std::vector<SaveRequest>& saves) {
  std::string out;
  out.reserve(64 + updates.size() * 320 + held.size() * 80);
  out += "{\"updates\":[";
  for (size_t i = 0; i < updates.size(); i++) {
    if (i) out += ',';
    appendUpdate(out, updates[i]);
  }
  out += "],\"held\":{";
  bool first = true;
  for (const auto& [doc, version] : held) {
    if (!first) out += ',';
    first = false;
    appendString(out, doc);
    out += ':';
    appendString(out, version);
  }
  out += "},\"saves\":[";
  for (size_t i = 0; i < saves.size(); i++) {
    if (i) out += ',';
    out += '{';
    appendKey(out, "id");
    appendString(out, saves[i].id);
    out += ',';
    appendKey(out, "url");
    appendString(out, saves[i].url);
    out += '}';
  }
  out += "]}";
  return out;
}

}  // namespace readerhub
