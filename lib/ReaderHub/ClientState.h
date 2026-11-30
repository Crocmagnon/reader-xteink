#pragma once
#include <cstdint>
#include <optional>
#include <string>

// Protocol types shared with reader-hub (internal/adapters/httpapi/wire.go).

struct Position {
  int format = 1;
  std::string file;  // file version
  int spine = 0;
  double fraction = 0.0;
  bool approximate = true;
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
};

// What the device adopts from the server's reconciliation of a document.
struct AdoptedState {
  int cycle = 0;
  std::string status;
  Position position;
  int64_t positionRev = 0;
  std::string positionWriteId;
  std::string lastWriteId;
};
