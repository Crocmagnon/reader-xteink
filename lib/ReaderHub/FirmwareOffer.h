#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace readerhub {

// The answer of GET /api/v1/firmware/latest?board=<board> (OTA design, "The bridge in reader-hub").
struct FirmwareOffer {
  std::string version, board, sha256;
  size_t size = 0;
};

// {"version": "...", "board": "...", "size": n, "sha256": "<64 hex>"}; false when malformed or a
// field is missing.
bool parseFirmwareOffer(const char* json, size_t len, FirmwareOffer& out);

// Upstream's 3-segment rule and its -rc case, with initialised numbers: a current version that
// does not parse counts as 0.0.0; a latest that does not parse is never newer.
bool isNewerVersion(const char* latest, const char* current);

// What is remembered between update checks (/.reader-hub/firmware-check).
struct FirmwareCheck {
  int64_t checkedAt = 0;  // epoch seconds of the last request
  std::string latest;     // the server's offer then, "" for none
  std::string installed;  // the last version installed from reader-hub
};
constexpr int64_t FIRMWARE_CHECK_INTERVAL_S = 24 * 3600;
// Never checked, a day ago or more, or the clock went back since.
bool firmwareCheckDue(const FirmwareCheck& check, int64_t now);
// Three lines. Anything else reads as never checked.
std::string formatFirmwareCheck(const FirmwareCheck& check);
FirmwareCheck parseFirmwareCheck(std::string_view text);
// The offer is newer than the running version, and was not installed already: running something older after its
// install means it was rolled back.
bool updateAnnounced(const FirmwareCheck& check, const char* current);

// The 32-byte digest equals the 64 hex characters (either case).
bool digestMatches(const uint8_t (&sha)[32], const std::string& hex);

}  // namespace readerhub
