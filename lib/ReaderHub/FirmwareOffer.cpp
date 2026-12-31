#include "FirmwareOffer.h"

#include <StreamingJsonParser.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace readerhub {

namespace {

constexpr size_t DIGEST_HEX = 64;

struct OfferScan {
  FirmwareOffer offer;
  std::string key;
  int depth = 0;
  bool sizeSeen = false;
};

bool isHex(const std::string& s) {
  for (const char ch : s) {
    if (!std::isxdigit(static_cast<unsigned char>(ch))) return false;
  }
  return true;
}

bool parseVersion(const char* s, int (&v)[3]) {
  return s != nullptr && std::sscanf(s, "%d.%d.%d", &v[0], &v[1], &v[2]) == 3;
}

}  // namespace

bool parseFirmwareOffer(const char* json, const size_t len, FirmwareOffer& out) {
  OfferScan scan;
  JsonCallbacks cb{};
  cb.ctx = &scan;
  cb.onKey = [](void* c, const char* k, size_t n) { static_cast<OfferScan*>(c)->key.assign(k, n); };
  cb.onString = [](void* c, const char* v, size_t n) {
    auto* s = static_cast<OfferScan*>(c);
    if (s->depth != 1) return;
    if (s->key == "version") s->offer.version.assign(v, n);
    if (s->key == "board") s->offer.board.assign(v, n);
    if (s->key == "sha256") s->offer.sha256.assign(v, n);
  };
  cb.onNumber = [](void* c, const char* v, size_t n) {
    auto* s = static_cast<OfferScan*>(c);
    if (s->depth != 1 || s->key != "size") return;
    const std::string digits(v, n);
    char* end = nullptr;
    const unsigned long long size = std::strtoull(digits.c_str(), &end, 10);
    s->sizeSeen = !digits.empty() && std::isdigit(static_cast<unsigned char>(digits[0])) && *end == '\0' && size > 0 &&
                  size <= SIZE_MAX;
    s->offer.size = s->sizeSeen ? size_t(size) : 0;
  };
  cb.onBool = [](void*, bool) {};
  cb.onNull = [](void*) {};
  cb.onObjectStart = [](void* c) { static_cast<OfferScan*>(c)->depth++; };
  cb.onObjectEnd = [](void* c) { static_cast<OfferScan*>(c)->depth--; };
  cb.onArrayStart = cb.onObjectStart;
  cb.onArrayEnd = cb.onObjectEnd;
  StreamingJsonParser parser(cb);
  parser.feed(json, len);
  const FirmwareOffer& o = scan.offer;
  if (parser.hasError() || scan.depth != 0 || o.version.empty() || o.board.empty() || !scan.sizeSeen ||
      o.sha256.size() != DIGEST_HEX || !isHex(o.sha256)) {
    return false;
  }
  out = o;
  return true;
}

bool isNewerVersion(const char* latest, const char* current) {
  int l[3] = {}, c[3] = {};
  if (!parseVersion(latest, l)) return false;
  if (!parseVersion(current, c)) c[0] = c[1] = c[2] = 0;
  if (std::strcmp(latest, current) == 0) return false;
  for (int i = 0; i < 3; i++) {
    if (l[i] != c[i]) return l[i] > c[i];
  }
  // Equal segments: an RC build is older than its release.
  return std::strstr(current, "-rc") != nullptr;
}

bool firmwareCheckDue(const FirmwareCheck& check, const int64_t now) {
  return check.checkedAt <= 0 || now < check.checkedAt || now - check.checkedAt >= FIRMWARE_CHECK_INTERVAL_S;
}

std::string formatFirmwareCheck(const FirmwareCheck& check) {
  return std::to_string(check.checkedAt) + "\n" + check.latest + "\n" + check.installed + "\n";
}

FirmwareCheck parseFirmwareCheck(const std::string_view text) {
  std::string lines[3];
  size_t start = 0;
  for (std::string& line : lines) {
    const size_t end = text.find('\n', start);
    if (end == std::string_view::npos) return {};
    line = text.substr(start, end - start);
    start = end + 1;
  }
  return {std::strtoll(lines[0].c_str(), nullptr, 10), lines[1], lines[2]};
}

bool updateAnnounced(const FirmwareCheck& check, const char* current) {
  return check.latest != check.installed && isNewerVersion(check.latest.c_str(), current);
}

bool digestMatches(const uint8_t (&sha)[32], const std::string& hex) {
  static constexpr char DIGITS[] = "0123456789abcdef";
  if (hex.size() != DIGEST_HEX) return false;
  for (size_t i = 0; i < 32; i++) {
    if (std::tolower(static_cast<unsigned char>(hex[2 * i])) != DIGITS[sha[i] >> 4] ||
        std::tolower(static_cast<unsigned char>(hex[2 * i + 1])) != DIGITS[sha[i] & 15]) {
      return false;
    }
  }
  return true;
}

}  // namespace readerhub
