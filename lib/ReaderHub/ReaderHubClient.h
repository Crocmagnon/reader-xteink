#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ClientState.h"
#include "ManifestReader.h"
#include "Position.h"

namespace readerhub {

// What the device keeps per document besides the manifest.
struct DocState {
  int cycle = 0;                          // adopted
  std::string status;                     // adopted: unread | reading | read
  int64_t positionRev = 0;                // adopted: the base of the next position write
  std::string lastWriteId;                // this device's last position write (or unread)
  std::optional<Position> localPosition;  // the last position read here, resent after a server restore
  std::string pendingCycleToken;          // our unread's token until the server numbers its cycle
  // The write at positionRev ("" for a source's); nullopt when unknown (state saved before format 4).
  std::optional<std::string> positionWriteId;

  bool operator==(const DocState&) const = default;
};

// A position written elsewhere, not applied here yet.
struct PendingPosition {
  Position position;
  int64_t rev = 0;
  std::optional<std::string> writeId;  // as DocState::positionWriteId

  bool operator==(const PendingPosition&) const = default;
};

// A newer position another device wrote for the open (protected) book, to propose. Never saved.
struct Candidate {
  std::string doc;
  Position position;
  int64_t rev = 0;
  std::string writeId;
};

// The jump to a position written elsewhere, and its revision for positionLanded().
struct PendingJump {
  Jump jump;
  int64_t rev = 0;
};

// The visible code points of a spine item, or nullopt when they cannot be counted.
using CountVisible = std::optional<uint32_t> (*)(void* ctx, int spine);

struct ApplyResult {
  bool accepted = false;                                       // false: nothing changed
  std::vector<std::pair<std::string, std::string>> downloads;  // document id, file version
  std::vector<std::string> deletes;                            // documents whose files to remove
  std::vector<SaveResult> refused;                             // the replied saves the server refused (ok false)
};

// Returns a fresh UUID v4 (the hardware RNG on the device).
using NewId = std::string (*)(void* ctx);

// The reading-state rules of reader-hub's protocol (reader-kobo's design, "Reading state").
// The public fields are the state to persist, except `held`, rebuilt from the card, and `candidate`.
class ReaderHubClient {
 public:
  ReaderHubClient(NewId newId, void* rngCtx) : newId(newId), rngCtx(rngCtx) {}

  void queueSetPosition(const std::string& doc, const Position& position);
  void queueMarkRead(const std::string& doc);
  void queueMarkUnread(const std::string& doc);
  // Queues a link to save to Readeck; false, nothing added, when that URL is already queued.
  bool queueSave(const std::string& url);

  // The request body for the whole queue; sentIds receives the IDs it carries. Resets `candidate`.
  std::string buildRequest(std::vector<std::string>& sentIds);

  // Adopts a reply, or changes nothing if the reader did not accept it. Consumes the reader: its
  // manifest is moved out. protectedDocs (the open
  // book, the book being read at sleep) are not deleted, re-versioned or repositioned: only their status
  // is adopted, and a newer position is reported in `candidate`. The caller downloads and deletes, then
  // updates `held`.
  ApplyResult applyReply(ManifestReader& reply, const std::vector<std::string>& sentIds,
                         const std::set<std::string>& protectedDocs);

  // A position written elsewhere to move to at next opening, in the file version it names.
  std::optional<Position> positionToApply(const std::string& doc) const;
  // At opening `version` of `doc` (spineCount spine items): the jump to the position written elsewhere. The
  // caller then calls positionLanded(). One that cannot be mapped stays pending and the base stays: this
  // device's next write then competes with it on the server (furthest wins) instead of overwriting it.
  std::optional<PendingJump> jumpToApply(const std::string& doc, const std::string& version, int spineCount,
                                         CountVisible countVisible, void* countCtx) const;
  // The position last read here as a jump with revision 0, whatever its file version: for an opening without
  // CrossPoint's own reading position.
  std::optional<PendingJump> jumpToLastRead(const std::string& doc, int spineCount, CountVisible countVisible,
                                            void* countCtx) const;
  // The candidate as a jump, when it is for this version of `doc` and still valid. Changes nothing, except that
  // one that cannot be mapped is forgotten.
  std::optional<PendingJump> candidateJump(const std::string& doc, const std::string& version, int spineCount,
                                           CountVisible countVisible, void* countCtx);
  // The page of the position at `rev` is shown and saved: it becomes the write base and localPosition, and
  // replaces any queued position. False, nothing changed, when neither toApply nor a still valid candidate
  // has that revision.
  bool positionLanded(const std::string& doc, int64_t rev);
  // The candidate at `rev` is declined: `rev` becomes the write base and `here` is queued on it, in place of
  // any queued position. False, nothing changed, when the candidate is not at `rev` or no longer valid.
  bool stayHere(const std::string& doc, int64_t rev, const Position& here);

  // Manifest documents whose file is missing from `held` or held in another version, except `skip`.
  size_t pendingDownloads(const std::string& skip = "") const;

  // What waits to be sent: the queued updates and the links to save.
  size_t pendingSends() const { return queue.size() + saves.size(); }

  // unread | reading | read, queued updates included.
  std::string status(const std::string& doc) const;

  std::vector<Update> queue;
  std::vector<SaveRequest> saves;
  std::map<std::string, DocState> docs;
  std::map<std::string, PendingPosition> toApply;
  Manifest manifest;
  // Not persisted: the files on the card (document id -> version), set by the storage layer.
  std::map<std::string, std::string> held;
  // Not persisted. Reset by buildRequest(), by every adopted reply and by the answer: while it is set, no queued
  // update has been sent.
  std::optional<Candidate> candidate;

 private:
  Update makeUpdate(const std::string& doc, const DocState& d, Update::Kind kind, const Position* position = nullptr);
  void adoptProtected(const std::string& doc, const std::string& file, const AdoptedState& s,
                      const std::vector<std::string>& sentIds, bool marked);
  // Once the server's state is adopted: queues the read mark again, in the server's cycle.
  void resendRead(const std::string& doc);
  // The candidate is for `doc` at `rev`, and nothing since has moved the base or restarted the position.
  bool candidateValid(const std::string& doc, int64_t rev) const;
  void dropQueuedPositions(const std::string& doc, DocState& d);
  void dropAnswered(ManifestReader& reply, const std::vector<std::string>& sentIds);
  // After a server restore: the positions queued, or else the one read here unless `theirs` must be taken, go back
  // with no base, so that the server keeps the furthest. In an earlier cycle there (s.cycle < d.cycle) they are sent
  // as current. False when nothing of ours is queued. Drops any position pending.
  bool resendAfterRestore(const std::string& doc, DocState& d, const AdoptedState& s, bool theirs);

  NewId newId;
  void* rngCtx;
};

}  // namespace readerhub
