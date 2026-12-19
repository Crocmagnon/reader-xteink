#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace readerhub {

// Protocol types shared with reader-hub (internal/adapters/httpapi/wire.go).

struct Position {
  int format = 1;
  std::string file;  // file version
  int spine = 0;
  double fraction = 0.0;
  bool approximate = true;

  bool operator==(const Position&) const = default;
};

// The server rejects an update unless exactly one of cycle (non-zero) or cycleToken is set:
// cycle 0 with no token is invalid.
struct Update {
  enum Kind { SetPosition, MarkRead, MarkUnread };

  std::string id, documentId;
  int cycle = 0;           // used when cycleToken is empty
  std::string cycleToken;  // set when the update cites an unacknowledged local unread
  Kind kind = SetPosition;
  std::optional<Position> position;  // SetPosition only
  std::string newCycleToken;
  int64_t baseRev = 0;
  std::string prevWriteId;
  // Not on the wire. Once in a request, the server may have applied it: never coalesced.
  bool sent = false;

  bool operator==(const Update&) const = default;
};

// A document's reading state as the server reconciled it (the manifest's `state`).
struct AdoptedState {
  int cycle = 0;
  std::string status;  // unread | reading | read
  Position position;
  int64_t positionRev = 0;
  std::string positionWriteId;

  bool operator==(const AdoptedState&) const = default;
};

// A link to save to Readeck through the hub.
struct SaveRequest {
  std::string id, url;

  bool operator==(const SaveRequest&) const = default;
};

// The hub's answer to a SaveRequest; error is empty when the server gave none.
struct SaveResult {
  std::string id;
  bool ok = false;
  std::string error;
};

}  // namespace readerhub
