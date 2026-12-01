#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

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

// The 32-byte digest equals the 64 hex characters (either case).
bool digestMatches(const uint8_t (&sha)[32], const std::string& hex);

}  // namespace readerhub
