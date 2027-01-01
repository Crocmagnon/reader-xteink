// ReaderHubClient state machine and manifest adoption, ported from reader-kobo's rules (its design,
// "Reading state") and its crates/core/src/reader_hub/domain tests. Each test: a state before,
// a reply in reader-hub's wire format (fed in small chunks), the state after.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "ManifestReader.h"
#include "Persistence.h"
#include "ReaderHubClient.h"
#include "ReplyJson.h"

using namespace readerhub;
using namespace readerhub::test;

namespace {

std::string seqId(void* ctx) {
  int* n = static_cast<int*>(ctx);
  return "id-" + std::to_string(++*n);
}

Position pos(double fraction, const std::string& file = "v1") { return Position{1, file, 0, fraction, true}; }

AdoptedState state(int cycle, const std::string& status, double fraction, int64_t rev, const std::string& write) {
  return AdoptedState{cycle, status, pos(fraction), rev, write};
}

std::string readFixture(const char* name) {
  std::ifstream f(std::string(READER_HUB_FIXTURES) + "/" + name, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

struct Snapshot {
  std::vector<Update> queue;
  std::map<std::string, DocState> docs;
  std::map<std::string, PendingPosition> toApply;
  Manifest manifest;
  bool operator==(const Snapshot&) const = default;
};
Snapshot snap(const ReaderHubClient& c) { return {c.queue, c.docs, c.toApply, c.manifest}; }

// What reader-hub compares to take a position write as current rather than concurrent.
bool current(const Update& u, int64_t rev, const std::string& write) {
  return u.baseRev == rev || (!u.prevWriteId.empty() && u.prevWriteId == write);
}

class ClientTest : public ::testing::Test {
 protected:
  int ids = 0;
  ReaderHubClient c{seqId, &ids};

  // Document "d" adopted at cycle 1, reading at 10 %, its file v1 on the card.
  void reading() {
    c.docs["d"] = DocState{1, "reading", 3, "", pos(0.1), ""};
    c.held["d"] = "v1";
  }
  DocState& d() { return c.docs.at("d"); }
  // The state saved, then loaded by a new client; `held` comes back from the card.
  void restart() {
    std::string bytes;
    ASSERT_TRUE(writeState(c, {}, [&](const void* data, size_t len) {
      bytes.append(static_cast<const char*>(data), len);
      return true;
    }));
    const auto held = c.held;
    c = ReaderHubClient{seqId, &ids};
    size_t at = 0;
    SyncStatus status;
    ASSERT_EQ(readState(
                  [&](void* data, size_t len) {
                    const size_t n = bytes.copy(static_cast<char*>(data), len, at);
                    at += n;
                    return n;
                  },
                  c, status),
              StateLoad::Ok);
    c.held = held;
  }
  // A candidate at revision 4 (0.7), unanswered, then two syncs that fail: the server applies the 0.8 of the first,
  // at revision 5, and never gets the 0.3 of the second. Returns the writes of both pages.
  std::vector<std::string> failedSyncsBehindACandidate() {
    reading();
    openSync(state(1, "reading", 0.7, 4, "other"));
    std::vector<std::string> sent;
    c.queueSetPosition("d", pos(0.8));
    c.buildRequest(sent);
    c.queueSetPosition("d", pos(0.3));
    c.buildRequest(sent);
    return sent;
  }
  // A sync while "d" is the open book.
  ApplyResult openSync(const AdoptedState& s, const std::vector<std::string>& sent = {},
                       const std::string& file = "v1") {
    return applyJson(c, reply({{"d", s, file}}), sent, {"d"});
  }
  std::vector<std::string> queueIds() const {
    std::vector<std::string> out;
    for (const Update& u : c.queue) out.push_back(u.id);
    return out;
  }
};

}  // namespace

// --- Queue ---

TEST_F(ClientTest, SetPositionCitesBaseAndPreviousWrite) {
  reading();
  d().lastWriteId = "w0";
  c.queueSetPosition("d", pos(0.4));
  ASSERT_EQ(c.queue.size(), 1u);
  const Update& u = c.queue[0];
  EXPECT_EQ(u.kind, Update::SetPosition);
  EXPECT_EQ(u.position, pos(0.4));
  EXPECT_EQ(u.cycle, 1);
  EXPECT_EQ(u.cycleToken, "");
  EXPECT_EQ(u.baseRev, 3);
  EXPECT_EQ(u.prevWriteId, "w0");
  EXPECT_EQ(d().lastWriteId, u.id);
  EXPECT_EQ(d().localPosition, pos(0.4));

  c.queueSetPosition("d", pos(0.4));
  EXPECT_EQ(c.queue.size(), 1u) << "an unchanged position queues nothing";
}

TEST_F(ClientTest, SetPositionIsSentAsApproximateFormatOne) {
  reading();
  c.queueSetPosition("d", Position{2, "v1", 1, 0.5, false});
  EXPECT_EQ(c.queue[0].position, (Position{1, "v1", 1, 0.5, true}));
}

TEST_F(ClientTest, UnsentPositionsCoalesce) {
  reading();
  d().lastWriteId = "w0";
  c.queueSetPosition("d", pos(0.4));
  const std::string first = c.queue[0].id;
  c.queueSetPosition("d", pos(0.5));
  ASSERT_EQ(c.queue.size(), 1u);
  const Update& u = c.queue[0];
  EXPECT_NE(u.id, first);
  EXPECT_EQ(u.position, pos(0.5));
  EXPECT_EQ(u.baseRev, 3);
  EXPECT_EQ(u.prevWriteId, "w0");
  EXPECT_EQ(d().lastWriteId, u.id);
}

TEST_F(ClientTest, SentPositionIsNotCoalesced) {
  // The server may have applied it: the next write continues it instead.
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueSetPosition("d", pos(0.5));
  ASSERT_EQ(c.queue.size(), 2u);
  EXPECT_EQ(c.queue[1].prevWriteId, sent[0]);
  EXPECT_EQ(c.queue[1].baseRev, 3);
}

TEST_F(ClientTest, BuildRequestCarriesQueueAndHeld) {
  reading();
  c.queueMarkRead("d");
  std::vector<std::string> sent;
  const std::string body = c.buildRequest(sent);
  EXPECT_EQ(sent, queueIds());
  EXPECT_TRUE(c.queue[0].sent);
  EXPECT_NE(body.find(R"("kind":"mark_read")"), std::string::npos);
  EXPECT_NE(body.find(R"("held":{"d":"v1"})"), std::string::npos);
}

// --- Saves ---

namespace {
std::string repliedSaves(const std::string& savesJson) {
  std::string json = reply({});
  const size_t at = json.find(R"("saves":[])");
  json.replace(at, 10, "\"saves\":" + savesJson);
  return json;
}
}  // namespace

TEST_F(ClientTest, QueueSaveAddsEntry) {
  EXPECT_TRUE(c.queueSave("https://e.com/a"));
  ASSERT_EQ(c.saves.size(), 1u);
  EXPECT_EQ(c.saves[0].url, "https://e.com/a");
  EXPECT_FALSE(c.saves[0].id.empty());
}

TEST_F(ClientTest, SameUrlQueuedOnce) {
  EXPECT_TRUE(c.queueSave("https://e.com/a"));
  EXPECT_FALSE(c.queueSave("https://e.com/a"));
  EXPECT_EQ(c.saves.size(), 1u);
}

TEST_F(ClientTest, RequestCarriesSaves) {
  std::vector<std::string> sent;
  EXPECT_NE(c.buildRequest(sent).find(R"("saves":[])"), std::string::npos);
  c.queueSave("https://e.com/a");
  EXPECT_NE(c.buildRequest(sent).find(R"("saves":[{"id":")" + c.saves[0].id + R"(","url":"https://e.com/a"}])"),
            std::string::npos);
  c.saves.clear();
  c.queueSave("https://e.com/\"x\\");
  EXPECT_NE(c.buildRequest(sent).find(R"("url":"https://e.com/\"x\\"})"), std::string::npos);
}

TEST_F(ClientTest, ReplySavesParsed) {
  ManifestReader r;
  feed(r, repliedSaves(
              R"([{"id":"a","ok":true},{"id":"b","ok":false,"error":"Readeck non configuré"},{"id":"c","ok":false}])"));
  ASSERT_TRUE(r.accepted());
  ASSERT_EQ(r.saves.size(), 3u);
  EXPECT_EQ(r.saves[0].id, "a");
  EXPECT_TRUE(r.saves[0].ok);
  EXPECT_EQ(r.saves[1].id, "b");
  EXPECT_FALSE(r.saves[1].ok);
  EXPECT_EQ(r.saves[1].error, "Readeck non configuré");
  EXPECT_FALSE(r.saves[2].ok);
  EXPECT_TRUE(r.saves[2].error.empty());
}

TEST_F(ClientTest, AcceptedReplyDropsAnsweredSaves) {
  c.queueSave("https://e.com/a");
  c.queueSave("https://e.com/b");
  c.queueSave("https://e.com/d");
  const std::string a = c.saves[0].id, b = c.saves[1].id, dd = c.saves[2].id;
  const ApplyResult r = applyJson(
      c, repliedSaves(R"([{"id":")" + a + R"(","ok":true},{"id":")" + b + R"(","ok":false,"error":"nope"}])"));
  ASSERT_TRUE(r.accepted);
  ASSERT_EQ(c.saves.size(), 1u);
  EXPECT_EQ(c.saves[0].id, dd);
  ASSERT_EQ(r.refused.size(), 1u);
  EXPECT_EQ(r.refused[0].id, b);
  EXPECT_EQ(r.refused[0].error, "nope");
}

TEST_F(ClientTest, RejectedReplyKeepsSaves) {
  c.queueSave("https://e.com/a");
  const std::string id = c.saves[0].id;
  std::string json = reply({}, {}, -1, false);
  json.replace(json.find(R"("saves":[])"), 10, R"("saves":[{"id":")" + id + R"(","ok":true}])");
  const ApplyResult r = applyJson(c, json);
  EXPECT_FALSE(r.accepted);
  ASSERT_EQ(c.saves.size(), 1u);
  EXPECT_TRUE(r.refused.empty());
}

TEST_F(ClientTest, MarkReadQueuedOnce) {
  reading();
  c.queueMarkRead("d");
  c.queueMarkRead("d");
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].kind, Update::MarkRead);
  EXPECT_EQ(c.queue[0].cycle, 1);
  EXPECT_EQ(c.status("d"), "read");
}

TEST_F(ClientTest, MarkUnreadOpensACycleNamedByToken) {
  reading();
  c.queueMarkRead("d");
  c.queueMarkUnread("d");
  const Update unread = c.queue[1];
  EXPECT_EQ(unread.kind, Update::MarkUnread);
  EXPECT_EQ(unread.cycle, 1);
  ASSERT_FALSE(unread.newCycleToken.empty());
  EXPECT_EQ(d().pendingCycleToken, unread.newCycleToken);
  // The server records the unread as the position's last write; the position restarts.
  EXPECT_EQ(d().lastWriteId, unread.id);
  EXPECT_EQ(d().localPosition, std::nullopt);
  EXPECT_EQ(c.status("d"), "unread");
  c.queueMarkUnread("d");
  EXPECT_EQ(c.queue.size(), 2u) << "already unread";

  // Later updates cite the token, not a number.
  c.queueSetPosition("d", pos(0.2));
  const Update& set = c.queue[2];
  EXPECT_EQ(set.cycleToken, unread.newCycleToken);
  EXPECT_EQ(set.prevWriteId, unread.id);
  EXPECT_EQ(c.status("d"), "reading");
}

// --- Adoption ---

TEST_F(ClientTest, AckDropsOnlySentUpdates) {
  reading();
  c.queueMarkRead("d");
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueSetPosition("d", pos(0.3));  // queued while the request was in flight
  const std::string later = c.queue[1].id;
  const ApplyResult r = applyJson(c, reply({{"d", state(1, "read", 0.1, 3, "w0")}}), sent);
  ASSERT_TRUE(r.accepted);
  EXPECT_EQ(queueIds(), std::vector<std::string>{later});
}

TEST_F(ClientTest, MarkDuringSyncSurvivesAdoption) {
  reading();
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueMarkRead("d");  // queued while the request was in flight
  const std::string later = c.queue.back().id;
  const ApplyResult r = applyJson(c, reply({{"d", state(1, "reading", 0.1, 3, "w0")}}), sent);
  ASSERT_TRUE(r.accepted);
  EXPECT_EQ(queueIds(), std::vector<std::string>{later});
  EXPECT_EQ(c.status("d"), "read");
}

TEST_F(ClientTest, TokensRewriteQueuedUpdates) {
  reading();
  d().pendingCycleToken = "tok";
  c.queueSetPosition("d", pos(0.3));
  EXPECT_EQ(c.queue[0].cycleToken, "tok");
  ASSERT_TRUE(applyJson(c, reply({{"d", state(4, "unread", 0.0, 4, "u")}}, Tokens{{"tok", 4}})).accepted);
  EXPECT_EQ(c.queue[0].cycle, 4);
  EXPECT_EQ(c.queue[0].cycleToken, "");
  EXPECT_EQ(d().pendingCycleToken, "");
  EXPECT_EQ(d().cycle, 4);
}

TEST_F(ClientTest, QueuedStatusIsNotAdopted) {
  reading();
  c.queueMarkRead("d");
  ASSERT_TRUE(applyJson(c, reply({{"d", state(1, "unread", 0.1, 3, "w0")}})).accepted);
  EXPECT_EQ(d().status, "reading");
  EXPECT_EQ(c.status("d"), "read");
}

TEST_F(ClientTest, QueuedPositionIsNotAdopted) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  const ApplyResult r = applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}}));
  ASSERT_TRUE(r.accepted);
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d().positionRev, 3);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
}

TEST_F(ClientTest, OwnWriteIsAdoptedSilently) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  const ApplyResult r = applyJson(c, reply({{"d", state(1, "reading", 0.4, 4, sent[0])}}), sent);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
}

TEST_F(ClientTest, ForeignPositionAdvancesBaseOnlyOnceApplied) {
  reading();
  const ApplyResult r = applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}}));
  ASSERT_TRUE(r.accepted);
  EXPECT_EQ(c.positionToApply("d"), pos(0.7));
  EXPECT_EQ(d().positionRev, 3) << "not applied yet: the base stays";

  // Still not applied at the next sync: offered again, base unchanged.
  applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}}));
  EXPECT_EQ(c.positionToApply("d"), pos(0.7));
  EXPECT_EQ(d().positionRev, 3);

  EXPECT_TRUE(c.positionLanded("d", 4));
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_EQ(d().localPosition, pos(0.7));
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  c.queueSetPosition("d", pos(0.8));
  EXPECT_EQ(c.queue[0].baseRev, 4);
}

static std::optional<uint32_t> thousand(void*, int) { return 1000; }
static std::optional<uint32_t> uncountable(void*, int) { return std::nullopt; }
// Counts its calls in *ctx (an int).
static std::optional<uint32_t> countedCall(void* ctx, int) {
  ++*static_cast<int*>(ctx);
  return 1000;
}

TEST_F(ClientTest, MappedForeignPositionGivesAJumpAndChangesNothing) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 4, "other")}}));
  const Snapshot before = snap(c);
  const auto pending = c.jumpToApply("d", "v1", 3, thousand, nullptr);
  ASSERT_TRUE(pending);
  EXPECT_EQ(pending->jump.spine, 0);
  EXPECT_EQ(pending->jump.offset, 500u);
  EXPECT_EQ(pending->rev, 4);
  EXPECT_EQ(snap(c), before);
}

TEST_F(ClientTest, ForeignPositionForAnotherVersionWaits) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 4, "other")}}));
  EXPECT_FALSE(c.jumpToApply("d", "v0", 3, thousand, nullptr));
  EXPECT_EQ(c.positionToApply("d"), pos(0.5));
  EXPECT_EQ(d().positionRev, 3);
}

// A position this device cannot map must become neither its base nor its local position: closing
// the book where it opened would then overwrite the other device's position as a current write.
TEST_F(ClientTest, UnmappableForeignPositionStaysPending) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}}));
  EXPECT_FALSE(c.jumpToApply("d", "v1", 3, uncountable, nullptr));
  EXPECT_EQ(c.positionToApply("d"), pos(0.7));
  EXPECT_EQ(d().positionRev, 3);
  EXPECT_EQ(d().localPosition, pos(0.1));
}

TEST_F(ClientTest, ForeignPositionOutOfSpineRangeStaysPending) {
  for (const int spine : {9, 3, -1}) {
    c = ReaderHubClient{seqId, &ids};
    reading();
    AdoptedState foreign = state(1, "reading", 0.7, 4, "other");
    foreign.position.spine = spine;
    applyJson(c, reply({{"d", foreign}}));
    int calls = 0;
    EXPECT_FALSE(c.jumpToApply("d", "v1", 3, countedCall, &calls)) << "spine " << spine;
    EXPECT_EQ(calls, 0) << "spine " << spine << " is not counted";
    EXPECT_TRUE(c.positionToApply("d"));
    EXPECT_EQ(d().positionRev, 3);
  }
}

TEST_F(ClientTest, LocalWriteSupersedesUnappliedPosition) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}}));
  c.queueSetPosition("d", pos(0.2));
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(c.queue[0].baseRev, 3) << "the server decides between 0.2 and 0.7";
}

TEST_F(ClientTest, NewerCycleResetsLocalPositionAndStatus) {
  reading();
  const ApplyResult r = applyJson(c, reply({{"d", state(2, "unread", 0.0, 4, "other")}}));
  EXPECT_EQ(d().cycle, 2);
  EXPECT_EQ(d().status, "unread");
  EXPECT_EQ(c.status("d"), "unread");
  EXPECT_EQ(d().localPosition, std::nullopt);
  ASSERT_TRUE(r.accepted);
  EXPECT_EQ(c.positionToApply("d"), pos(0.0));
  c.queueMarkRead("d");
  EXPECT_EQ(c.queue[0].cycle, 2);
}

TEST_F(ClientTest, OwnUnreadIsNotANewerCycle) {
  reading();
  c.queueMarkUnread("d");
  c.queueSetPosition("d", pos(0.2));
  std::vector<std::string> sent{c.queue[0].id};  // only the unread was sent
  const Update unread = c.queue[0];
  const ApplyResult r =
      applyJson(c, reply({{"d", state(2, "unread", 0.0, 4, unread.id)}}, Tokens{{unread.newCycleToken, 2}}), sent);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d().localPosition, pos(0.2));
  EXPECT_EQ(d().cycle, 2);
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].cycle, 2);
  EXPECT_EQ(c.queue[0].cycleToken, "");
}

TEST_F(ClientTest, OwnUnreadAdoptedSilently) {
  reading();
  c.queueMarkUnread("d");
  const Update unread = c.queue[0];
  const ApplyResult r = applyJson(
      c, reply({{"d", state(2, "unread", 0.0, 4, unread.id)}}, Tokens{{unread.newCycleToken, 2}}), {unread.id});
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_EQ(d().status, "unread");
}

TEST_F(ClientTest, UnreadMarkedDuringSyncIgnoresTheSentPosition) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueMarkUnread("d");  // marked while the position was in flight
  ASSERT_TRUE(applyJson(c, reply({{"d", state(1, "reading", 0.4, 4, sent[0])}}), sent).accepted);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(c.status("d"), "unread");
}

TEST_F(ClientTest, ForeignPositionWaitsForAQueuedUnread) {
  reading();
  c.queueMarkUnread("d");
  ASSERT_TRUE(applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}})).accepted);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
}

// The restored server cases (reader-hub's spec, "Server restored from a backup"), one row each: what the device holds
// for document "d", what the server answers, what is expected. Plain data, to be fed from a file one day.
struct RestoreCase {
  const char* name;
  // Local state.
  int cycle;
  const char* status;
  int64_t baseRev;
  std::optional<std::string> adoptedWrite;
  const char* lastWrite;
  std::optional<double> here, queued;  // fractions of the last page read and of an unsent position
  bool open;                           // the document is open in the reader
  // The server's answer.
  AdoptedState server;
  // Expected.
  std::optional<double> sent;  // the queued position, if any
  int64_t sentBase;
  int sentCycle;
  std::optional<double> toApply;
  int64_t newBase;
  bool inFlight = false;  // the queued position is in the request this answer replies to
};

const std::optional<double> NONE;
const std::optional<std::string> UNKNOWN;

const RestoreCase RESTORE_CASES[] = {
    {"older revision: ours goes back without a base", 1, "reading", 3, "w1", "w1", 0.3, NONE, false,
     state(1, "reading", 0.8, 2, "other"), 0.3, 0, 1, NONE, 0},
    {"older revision, position already queued", 1, "reading", 3, "w0", "w0", NONE, 0.4, false,
     state(1, "reading", 0.8, 2, "other"), 0.4, 0, 1, NONE, 0},
    {"backup holds our write, a further page adopted since", 1, "reading", 4, "other", "w1", 0.8, NONE, false,
     state(1, "reading", 0.3, 2, "w1"), 0.8, 0, 1, NONE, 0},
    {"same revision, another write", 1, "reading", 3, "w1", "w1", 0.3, NONE, false,
     state(1, "reading", 0.8, 3, "other"), 0.3, 0, 1, NONE, 0},
    {"same revision, same write: not a restore", 1, "reading", 3, "w1", "w1", 0.3, NONE, false,
     state(1, "reading", 0.3, 3, "w1"), NONE, 0, 0, NONE, 3},
    {"same revision, adopted write unknown: not a restore", 1, "reading", 3, UNKNOWN, "w1", 0.3, NONE, false,
     state(1, "reading", 0.3, 3, "w1"), NONE, 0, 0, NONE, 3},
    {"server never written", 1, "reading", 3, "w1", "w1", 0.3, NONE, false, state(1, "unread", 0.0, 0, ""), 0.3, 0, 1,
     NONE, 0},
    {"marked unread here, read elsewhere: theirs", 1, "unread", 3, "u", "u", NONE, NONE, false,
     state(1, "reading", 0.5, 2, "other"), NONE, 0, 0, 0.5, 0},
    {"marked unread here, earlier cycle there: theirs", 2, "unread", 3, "u", "u", NONE, NONE, false,
     state(1, "reading", 0.5, 2, "other"), NONE, 0, 0, 0.5, 0},
    {"only the start page seen here: theirs", 2, "unread", 3, "u", "u", 0.0, NONE, false,
     state(1, "reading", 0.5, 2, "other"), NONE, 0, 0, 0.5, 0},
    {"page read here since the unread, earlier cycle there: ours is current", 2, "unread", 4, "w1", "w1", 0.81, NONE,
     false, state(1, "reading", 0.25, 2, "other"), 0.81, 2, 1, NONE, 2},
    {"page sent since the unread, earlier cycle there: ours is current", 2, "unread", 4, "w0", "w0", NONE, 0.81, false,
     state(1, "reading", 0.25, 2, "other"), 0.81, 2, 1, NONE, 2, true},
    {"earlier cycle there: ours is current", 2, "reading", 4, "w1", "w1", 0.2, NONE, false,
     state(1, "reading", 0.9, 2, "other"), 0.2, 2, 1, NONE, 2},
    {"earlier cycle there, position already queued", 2, "reading", 4, "w0", "w0", NONE, 0.4, false,
     state(1, "reading", 0.9, 2, "other"), 0.4, 2, 1, NONE, 2},
    {"later cycle there: theirs", 1, "reading", 4, "w1", "w1", 0.2, NONE, false, state(2, "unread", 0.0, 2, "other"),
     NONE, 0, 0, 0.0, 0},
    {"open document: ours goes back without a base", 1, "reading", 3, "w1", "w1", 0.3, NONE, true,
     state(1, "reading", 0.8, 2, "other"), 0.3, 0, 1, NONE, 0},
    {"open document, position already queued", 1, "reading", 3, "w0", "w0", NONE, 0.4, true,
     state(1, "reading", 0.8, 2, "other"), 0.4, 0, 1, NONE, 0},
    {"open document, earlier cycle there: untouched", 2, "reading", 4, "w1", "w1", 0.2, NONE, true,
     state(1, "reading", 0.9, 2, "other"), NONE, 0, 0, NONE, 4},
};

TEST(RestoredServer, Cases) {
  for (const RestoreCase& t : RESTORE_CASES) {
    SCOPED_TRACE(t.name);
    int ids = 0;
    ReaderHubClient c{seqId, &ids};
    c.held["d"] = "v1";
    DocState start{t.cycle, t.status, t.baseRev, t.lastWrite, std::nullopt, ""};
    if (t.here) start.localPosition = pos(*t.here);
    start.positionWriteId = t.adoptedWrite;
    c.docs["d"] = start;
    if (t.queued) c.queueSetPosition("d", pos(*t.queued));

    std::vector<std::string> inFlight;
    if (t.inFlight) c.buildRequest(inFlight);

    applyJson(c, reply({{"d", t.server}}), inFlight, t.open ? std::set<std::string>{"d"} : std::set<std::string>{});

    if (t.sent) {
      ASSERT_EQ(c.queue.size(), 1u);
      EXPECT_EQ(c.queue[0].position, pos(*t.sent));
      EXPECT_EQ(c.queue[0].baseRev, t.sentBase);
      EXPECT_EQ(c.queue[0].cycle, t.sentCycle);
      EXPECT_EQ(c.docs.at("d").lastWriteId, c.queue[0].id);
    } else {
      EXPECT_TRUE(c.queue.empty());
    }
    EXPECT_EQ(c.positionToApply("d"), t.toApply ? std::optional<Position>(pos(*t.toApply)) : std::nullopt);
    EXPECT_EQ(c.docs.at("d").positionRev, t.newBase);
    EXPECT_FALSE(c.candidate);
  }
}

// The furthest wins on the restored server: theirs is then applied here, and nothing loops.
TEST_F(ClientTest, RestoredServerKeepsAFurtherPositionAndItIsAdopted) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.8, 2, "other")}}));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(1, "reading", 0.8, 2, "other")}}), sent);
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(c.positionToApply("d"), pos(0.8));
  EXPECT_TRUE(c.positionLanded("d", 2));
  applyJson(c, reply({{"d", state(1, "reading", 0.8, 2, "other")}}));
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(d().positionRev, 2);
}

// A server restored to an earlier cycle refuses the marks of the later one, and ignores their ids from then on.
TEST_F(ClientTest, UnreadRefusedByARestoredServerIsSentAgainWithThePagesReadSince) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueSetPosition("d", pos(0.2));
  const std::string token = d().pendingCycleToken;
  std::vector<std::string> refused;
  c.buildRequest(refused);
  c.queueSetPosition("d", pos(0.3));  // queued while the request was in flight

  applyJson(c, reply({{"d", state(1, "reading", 0.5, 2, "other")}}), refused);
  ASSERT_EQ(c.queue.size(), 3u);
  const Update unread = c.queue[0];
  EXPECT_EQ(unread.kind, Update::MarkUnread);
  EXPECT_EQ(unread.cycle, 1);
  EXPECT_EQ(unread.newCycleToken, token);
  EXPECT_EQ(c.queue[1].position, pos(0.2));
  EXPECT_EQ(c.queue[1].prevWriteId, unread.id);
  EXPECT_EQ(c.queue[2].position, pos(0.3));
  EXPECT_EQ(c.queue[2].prevWriteId, c.queue[1].id);
  for (const Update& u : c.queue) {
    EXPECT_EQ(std::count(refused.begin(), refused.end(), u.id), 0);
    EXPECT_FALSE(u.sent);
  }
  EXPECT_EQ(d().lastWriteId, c.queue[2].id);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);

  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(2, "reading", 0.3, 5, sent[2])}}, Tokens{{token, 2}}), sent);
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(d().pendingCycleToken, "");
  EXPECT_EQ(d().cycle, 2);
  EXPECT_EQ(d().positionRev, 5);
  c.queueSetPosition("d", pos(0.4));
  EXPECT_EQ(c.queue[0].cycle, 2);
}

TEST_F(ClientTest, ReadRefusedByARestoredServerIsSentAgain) {
  c.docs["d"] = DocState{2, "reading", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkRead("d");
  std::vector<std::string> refused;
  c.buildRequest(refused);
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 2, "other")}}), refused);
  ASSERT_EQ(c.queue.size(), 2u);
  EXPECT_EQ(c.queue[0].kind, Update::MarkRead);
  EXPECT_EQ(c.queue[0].cycle, 1);
  EXPECT_NE(c.queue[0].id, refused[0]);
  EXPECT_EQ(c.queue[1].position, pos(0.9));
  EXPECT_EQ(c.queue[1].cycle, 1);
  EXPECT_EQ(c.queue[1].baseRev, 2) << "ours, of the later cycle, is current";
  EXPECT_EQ(c.status("d"), "read");

  // What is queued from now on cites the cycle the server has reached.
  EXPECT_EQ(d().cycle, 1);
}

TEST_F(ClientTest, MarkMadeDuringTheSyncCitesTheRestoredCycle) {
  c.docs["d"] = DocState{2, "reading", 4, "w1", std::nullopt, "", "w1"};
  c.held["d"] = "v1";
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueMarkRead("d");
  const std::string id = c.queue[0].id;
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 2, "other")}}), sent);
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].id, id);
  EXPECT_EQ(c.queue[0].cycle, 1);
}

// Marked unread and read again in one go, then the book opened before the sync.
TEST_F(ClientTest, RefusedMarksOfAnOpenDocumentAreSentAgainInOrder) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueMarkRead("d");
  c.queueMarkUnread("d");
  std::vector<std::string> refused;
  c.buildRequest(refused);
  openSync(state(1, "reading", 0.5, 2, "other"), refused);
  ASSERT_EQ(c.queue.size(), 3u);
  EXPECT_EQ(c.queue[0].cycle, 1);
  EXPECT_EQ(c.queue[1].kind, Update::MarkRead);
  EXPECT_EQ(c.queue[1].cycleToken, c.queue[0].newCycleToken);
  EXPECT_EQ(c.queue[2].cycleToken, c.queue[0].newCycleToken);
  EXPECT_EQ(d().pendingCycleToken, c.queue[2].newCycleToken);
  EXPECT_EQ(d().lastWriteId, c.queue[2].id);
}

// The server refuses the first unread, then takes the second, citing a token it does not know, as already done: it
// answers that token with the earlier cycle.
TEST_F(ClientTest, TokenAnsweredForARefusedUnreadIsNotAdopted) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueSetPosition("d", pos(0.2));
  c.queueMarkUnread("d");
  c.queueSetPosition("d", pos(0.4));
  const std::string first = c.queue[0].newCycleToken;
  const std::string second = d().pendingCycleToken;
  std::vector<std::string> refused;
  c.buildRequest(refused);
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 2, "other")}}, Tokens{{second, 1}}), refused);
  ASSERT_EQ(c.queue.size(), 4u);
  EXPECT_EQ(c.queue[3].cycleToken, second);
  EXPECT_EQ(d().pendingCycleToken, second);

  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(3, "reading", 0.4, 6, sent[3])}}, Tokens{{first, 2}, {second, 3}}), sent);
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(d().cycle, 3);
  EXPECT_EQ(d().localPosition, pos(0.4));
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
}

TEST_F(ClientTest, PageTurnedBackAfterARefusalReplacesTheLatestOne) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> refused;
  c.buildRequest(refused);
  c.queueSetPosition("d", pos(0.6));
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 2, "other")}}), refused);

  c.queueSetPosition("d", pos(0.5));
  ASSERT_EQ(c.queue.size(), 3u);
  EXPECT_EQ(c.queue[1].position, pos(0.4));
  EXPECT_EQ(c.queue[2].position, pos(0.5));
  EXPECT_EQ(c.queue[2].prevWriteId, c.queue[1].id);
}

// The reply refusing the unread was lost, and another device reached our cycle before the next sync: the server ignores
// the id it has seen, and only the missing token tells that it never took the unread. Sent again, it would erase what
// the other device read since: this device joins the server's cycle instead, as it does for an unread made in an older
// one. The page queued under the token goes too: it may be older than what the other device did.
TEST_F(ClientTest, UnreadWhoseTokenTheServerDoesNotKnowJoinsItsCycle) {
  for (const bool open : {false, true}) {
    SCOPED_TRACE(open ? "open" : "closed");
    c.queue.clear();
    c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
    c.held["d"] = "v1";
    c.queueMarkUnread("d");
    c.queueSetPosition("d", pos(0.2));
    std::vector<std::string> sent;
    c.buildRequest(sent);
    // The same revision as ours, by chance: our page must not pass for written over it.
    applyJson(c, reply({{"d", state(2, "reading", 0.6, 4, "other")}}), sent,
              open ? std::set<std::string>{"d"} : std::set<std::string>{});
    EXPECT_EQ(d().pendingCycleToken, "");
    EXPECT_EQ(d().cycle, 2);
    EXPECT_EQ(c.status("d"), "reading");
    EXPECT_TRUE(c.queue.empty());
    if (open) {
      ASSERT_TRUE(c.candidate);
      EXPECT_EQ(c.candidate->position.fraction, 0.6);
    } else {
      ASSERT_TRUE(c.positionToApply("d"));
      EXPECT_EQ(c.positionToApply("d")->fraction, 0.6);
    }

    // The next page reaches the server, not as written over its position.
    c.queueSetPosition("d", pos(0.25));
    ASSERT_EQ(c.queue.size(), 1u);
    EXPECT_EQ(c.queue[0].cycle, 2);
    EXPECT_EQ(c.queue[0].cycleToken, "");
    EXPECT_EQ(c.queue[0].baseRev, 0);
  }
}

// Turned during the sync whose reply does not know the token.
TEST_F(ClientTest, PageTurnedDuringTheSyncUnderAnUnknownTokenIsDropped) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueMarkRead("d");
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueSetPosition("d", pos(0.8));
  applyJson(c, reply({{"d", state(2, "unread", 0, 7, "other")}}), sent);
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].kind, Update::MarkRead);
  EXPECT_EQ(c.queue[0].cycle, 2);
  EXPECT_EQ(c.queue[0].cycleToken, "");
}

// Its token was absorbed in the server's cycle, so the page stays, but at equal revisions its base must not pass for the
// server's: the page would replace the one the other device read.
TEST_F(ClientTest, PageTurnedDuringTheSyncThatJoinsACycleHasNoBase) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueMarkRead("d");
  c.queueMarkUnread("d");
  const std::string second = d().pendingCycleToken;
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueSetPosition("d", pos(0.2));
  applyJson(c, reply({{"d", state(2, "reading", 0.6, 4, "other")}}, Tokens{{second, 2}}), sent);
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].position, pos(0.2));
  EXPECT_EQ(c.queue[0].baseRev, 0);
}

// The second unread cites the first one's token: the server absorbs it, and it must not open a cycle either.
TEST_F(ClientTest, UnreadAfterOneTheServerDoesNotKnowIsNotSentAgain) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  c.queueMarkRead("d");
  c.queueMarkUnread("d");
  const std::string second = d().pendingCycleToken;
  c.queueSetPosition("d", pos(0.2));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(2, "reading", 0.6, 7, "other")}}, Tokens{{second, 2}}), sent);
  for (const Update& u : c.queue) {
    EXPECT_NE(u.kind, Update::MarkUnread);
    EXPECT_NE(u.kind, Update::MarkRead);
  }
  EXPECT_EQ(d().pendingCycleToken, "");
  EXPECT_EQ(d().cycle, 2);
  EXPECT_EQ(c.status("d"), "reading");
}

// Saved by a firmware that dropped the refused unread and kept its token: no page was recorded since.
TEST_F(ClientTest, TokenNoQueuedUnreadCarriesIsForgotten) {
  for (const bool pageQueued : {false, true}) {
    SCOPED_TRACE(pageQueued ? "page queued" : "nothing queued");
    c.queue.clear();
    c.docs["d"] = DocState{2, "read", 4, "w1", std::nullopt, "dead", "w1"};
    c.held["d"] = "v1";
    if (pageQueued) c.queueSetPosition("d", pos(0.3));
    std::vector<std::string> sent;
    c.buildRequest(sent);
    applyJson(c, reply({{"d", state(1, "reading", 0.1, 5, "other")}}), sent);
    EXPECT_EQ(d().pendingCycleToken, "");
    EXPECT_EQ(d().cycle, 1);
    EXPECT_EQ(c.status("d"), "reading");
    EXPECT_TRUE(c.queue.empty());
    ASSERT_TRUE(c.positionToApply("d"));
    EXPECT_EQ(c.positionToApply("d")->fraction, 0.1);
  }
}

// The cycle alone tells the restore: the server's revision may have reached or passed ours since.
TEST_F(ClientTest, EarlierCycleAtTheSameOrAHigherRevisionIsARestoredServer) {
  for (const int rev : {4, 6}) {
    SCOPED_TRACE(rev);
    c.queue.clear();
    c.docs["d"] = DocState{2, "reading", 4, "w1", pos(0.3), "", "w1"};
    c.held["d"] = "v1";
    applyJson(c, reply({{"d", state(1, "reading", 0.9, rev, "other")}}));
    ASSERT_EQ(c.queue.size(), 1u);
    EXPECT_EQ(c.queue[0].position, pos(0.3));
    EXPECT_EQ(c.queue[0].cycle, 1);
    EXPECT_EQ(c.queue[0].baseRev, rev);
    EXPECT_EQ(d().cycle, 1);
    EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  }
}

// Marked read in the list: no page was read here, the server's position stays.
TEST_F(ClientTest, ReadNeverOpenedHereKeepsTheRestoredPosition) {
  for (const int rev : {2, 6}) {
    SCOPED_TRACE(rev);
    c.queue.clear();
    c.toApply.clear();
    c.docs["d"] = DocState{2, "read", 4, "", std::nullopt, "", "other"};
    c.held["d"] = "v1";
    applyJson(c, reply({{"d", state(1, "reading", 0.5, rev, "before")}}));
    ASSERT_EQ(c.queue.size(), 1u);
    EXPECT_EQ(c.queue[0].kind, Update::MarkRead);
    EXPECT_EQ(c.queue[0].cycle, 1);
    ASSERT_TRUE(c.positionToApply("d"));
    EXPECT_EQ(c.positionToApply("d")->fraction, 0.5);
  }
}

// The server had taken the mark, then went back to a backup made before it. The position's revision may be the same.
TEST_F(ClientTest, ReadLostByARestoredServerIsSentAgain) {
  for (const bool open : {false, true}) {
    SCOPED_TRACE(open ? "open" : "closed");
    c.queue.clear();
    c.docs["d"] = DocState{1, "read", 4, "w1", pos(0.9), "", "w1"};
    c.held["d"] = "v1";
    const std::string json = reply({{"d", state(1, "reading", 0.9, 4, "w1")}});
    applyJson(c, json, {}, open ? std::set<std::string>{"d"} : std::set<std::string>{});
    ASSERT_EQ(c.queue.size(), 1u);
    EXPECT_EQ(c.queue[0].kind, Update::MarkRead);
    EXPECT_EQ(c.queue[0].cycle, 1);
    EXPECT_EQ(c.status("d"), "read");

    std::vector<std::string> sent;
    c.buildRequest(sent);
    applyJson(c, reply({{"d", state(1, "read", 0.9, 4, "w1")}}), sent);
    EXPECT_TRUE(c.queue.empty());
    EXPECT_EQ(d().status, "read");
  }
}

TEST_F(ClientTest, ReadLostWithItsCycleIsSentAgainInTheServersCycle) {
  c.docs["d"] = DocState{2, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  const std::string json = reply({{"d", state(1, "reading", 0.5, 2, "other")}});
  // Open, in an earlier cycle: left to the sync with the book closed.
  applyJson(c, json, {}, {"d"});
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(c.status("d"), "read");

  applyJson(c, json);
  ASSERT_EQ(c.queue.size(), 2u);
  for (const Update& u : c.queue) EXPECT_EQ(u.cycle, 1);
  EXPECT_EQ(c.queue[0].position, pos(0.9));
  EXPECT_EQ(c.queue[1].kind, Update::MarkRead);
  EXPECT_EQ(c.status("d"), "read");
}

TEST_F(ClientTest, ReadIsNotSentAgainOverAnUnread) {
  // Made here, and answered by this very reply.
  c.docs["d"] = DocState{1, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  const std::string token = d().pendingCycleToken;
  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(2, "unread", 0, 5, sent[0])}}, Tokens{{token, 2}}), sent);
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(c.status("d"), "unread");

  // Made elsewhere.
  c.docs["d"] = DocState{1, "read", 4, "w1", pos(0.9), "", "w1"};
  applyJson(c, reply({{"d", state(2, "unread", 0, 5, "other")}}));
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(c.status("d"), "unread");
}

// Marked unread, then open during the sync, in a library without unread documents: the reply does not list it.
TEST_F(ClientTest, UnreadOfAnUnlistedOpenDocumentIsNotUndone) {
  c.docs["d"] = DocState{1, "read", 4, "w1", pos(0.9), "", "w1"};
  c.held["d"] = "v1";
  c.queueMarkUnread("d");
  const std::string token = d().pendingCycleToken;
  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({}, Tokens{{token, 2}}), sent, {"d"});
  EXPECT_EQ(c.status("d"), "unread");

  c.queueSetPosition("d", pos(0.2));
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(2, "reading", 0.2, 6, sent[0])}}), sent);
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(c.status("d"), "reading");
}

TEST_F(ClientTest, RestoreAfterForeignPositionResendsApproximate) {
  reading();
  AdoptedState foreign = state(1, "reading", 0.7, 4, "other");
  foreign.position.format = 2;
  foreign.position.approximate = false;
  applyJson(c, reply({{"d", foreign}}));
  EXPECT_TRUE(c.positionLanded("d", 4));
  applyJson(c, reply({{"d", state(1, "reading", 0.05, 1, "old")}}));
  ASSERT_EQ(c.queue.size(), 1u);
  const Position& p = *c.queue[0].position;
  EXPECT_EQ(p.format, 1);
  EXPECT_TRUE(p.approximate);
  EXPECT_EQ(p.fraction, 0.7);
}

// An opening without CrossPoint's own reading position (cache cleared): issue 126.
TEST_F(ClientTest, LastReadPositionIsFoundAgain) {
  reading();
  c.docs["d"].localPosition = pos(0.4, "v0");  // read in an earlier version of the file
  const auto jump = c.jumpToLastRead("d", 1, thousand, nullptr);
  ASSERT_TRUE(jump);
  EXPECT_EQ(jump->jump.offset, offsetFromFraction(0.4, 1000));
  EXPECT_EQ(jump->rev, 0);
  EXPECT_FALSE(c.jumpToLastRead("d", 0, thousand, nullptr)) << "not mappable";
  c.queueMarkUnread("d");
  EXPECT_FALSE(c.jumpToLastRead("d", 1, thousand, nullptr));
}

TEST_F(ClientTest, DownloadsMissingAndOlderFiles) {
  c.held = {{"old", "v0"}, {"same", "v1"}, {"gone", "v0"}};
  const AdoptedState s = state(1, "unread", 0.0, 0, "");
  const ApplyResult r = applyJson(c, reply({{"old", s}, {"same", s}, {"new", s}}));
  using P = std::pair<std::string, std::string>;
  EXPECT_EQ(r.downloads, (std::vector<P>{{"old", "v1"}, {"new", "v1"}}));
  EXPECT_EQ(r.deletes, std::vector<std::string>{"gone"});
  EXPECT_EQ(c.docs.count("new"), 1u);
  EXPECT_EQ(c.manifest.documents.size(), 3u);
}

TEST_F(ClientTest, NewDocumentWrittenElsewhereOffersItsPosition) {
  const ApplyResult r = applyJson(c, reply({{"n", state(1, "reading", 0.6, 4, "other")}}));
  EXPECT_EQ(c.docs.at("n").status, "reading");
  EXPECT_EQ(c.docs.at("n").positionRev, 0);
  ASSERT_TRUE(r.accepted);
  EXPECT_EQ(c.positionToApply("n"), pos(0.6));
}

TEST_F(ClientTest, UnlistedDocumentIsForgotten) {
  reading();
  c.queueMarkRead("d");
  const ApplyResult r = applyJson(c, reply({}));
  EXPECT_EQ(r.deletes, std::vector<std::string>{"d"});
  EXPECT_EQ(c.docs.count("d"), 0u);
  EXPECT_EQ(c.queue.size(), 1u) << "its unsent update is still sent";
}

TEST_F(ClientTest, ProtectedDocumentIsNotDeleted) {
  reading();
  const DocState before = d();
  const ApplyResult r = applyJson(c, reply({}), {}, {"d"});
  EXPECT_TRUE(r.deletes.empty());
  EXPECT_EQ(d(), before);
  // Once closed, the next sync deletes it.
  EXPECT_EQ(applyJson(c, reply({})).deletes, std::vector<std::string>{"d"});
}

TEST_F(ClientTest, ProtectedDocumentIsNotReversionedOrRepositioned) {
  reading();
  const DocState before = d();
  const Doc next{"d", state(2, "read", 0.7, 4, "other"), "v2"};
  ApplyResult r = applyJson(c, reply({next}), {}, {"d"});
  EXPECT_TRUE(r.downloads.empty());
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d(), before);
  EXPECT_EQ(c.status("d"), "reading");

  r = applyJson(c, reply({next}));
  using P = std::pair<std::string, std::string>;
  EXPECT_EQ(r.downloads, (std::vector<P>{{"d", "v2"}}));
  EXPECT_EQ(c.positionToApply("d"), pos(0.7));
  EXPECT_EQ(d().cycle, 2);
  EXPECT_EQ(c.status("d"), "read");
}

// Issue 92: a book never read before is open during the sync that sends its first position.
TEST_F(ClientTest, ProtectedNewBookKeepsReadingStatus) {
  c.docs["d"] = DocState{1, "unread", 0, "", std::nullopt, ""};
  c.held["d"] = "v1";
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  ASSERT_TRUE(applyJson(c, reply({{"d", state(1, "reading", 0.4, 1, sent[0])}}), sent, {"d"}).accepted);
  EXPECT_EQ(c.status("d"), "reading");
}

TEST_F(ClientTest, ProtectedStatusIsAdoptedWithoutThePosition) {
  reading();
  const DocState before = d();
  ASSERT_TRUE(applyJson(c, reply({{"d", state(1, "read", 0.7, 4, "other")}}), {}, {"d"}).accepted);
  DocState expected = before;
  expected.status = "read";
  EXPECT_EQ(d(), expected);
}

TEST_F(ClientTest, ProtectedStatusOfAnotherCycleIsNotAdopted) {
  reading();
  applyJson(c, reply({{"d", state(2, "read", 0.7, 4, "other")}}), {}, {"d"});
  EXPECT_EQ(d().status, "reading");
  EXPECT_EQ(d().cycle, 1);
}

TEST_F(ClientTest, ProtectedStatusWaitsForAQueuedMarkRead) {
  reading();
  c.queueMarkRead("d");
  applyJson(c, reply({{"d", state(1, "unread", 0.1, 3, "w0")}}), {}, {"d"});
  EXPECT_EQ(d().status, "reading");
  EXPECT_EQ(c.status("d"), "read");
}

// --- The open book's candidate ---

TEST_F(ClientTest, CandidateIsSetForAForeignWrite) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  ASSERT_TRUE(c.candidate);
  EXPECT_EQ(c.candidate->doc, "d");
  EXPECT_EQ(c.candidate->position, pos(0.7));
  EXPECT_EQ(c.candidate->rev, 4);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt) << "never applied unasked";
  EXPECT_EQ(d().positionRev, 3);
}

TEST_F(ClientTest, CandidateGivesAJumpForItsFileAndStays) {
  reading();
  openSync(state(1, "reading", 0.5, 4, "other"));
  const Snapshot before = snap(c);
  const auto received = c.candidateJump("d", "v1", 3, thousand, nullptr);
  ASSERT_TRUE(received);
  EXPECT_EQ(received->jump.spine, 0);
  EXPECT_EQ(received->jump.offset, 500u);
  EXPECT_EQ(received->rev, 4);
  EXPECT_TRUE(c.candidate);
  EXPECT_EQ(snap(c), before);
}

TEST_F(ClientTest, CandidateForAnotherBookOrFileIsKeptAndNotMapped) {
  reading();
  openSync(state(1, "reading", 0.5, 4, "other"));
  int calls = 0;
  EXPECT_FALSE(c.candidateJump("e", "v1", 3, countedCall, &calls));
  EXPECT_FALSE(c.candidateJump("d", "v0", 3, countedCall, &calls));
  EXPECT_EQ(calls, 0);
  EXPECT_TRUE(c.candidate);
}

TEST_F(ClientTest, CandidateTheBaseHasPassedIsNotMapped) {
  reading();
  openSync(state(1, "reading", 0.5, 4, "other"));
  d().positionRev = 5;
  EXPECT_FALSE(c.candidateJump("d", "v1", 3, thousand, nullptr));
}

TEST_F(ClientTest, UnmappableCandidateIsForgotten) {
  for (const int spine : {3, -1, 0}) {  // 0: in range, not counted
    c = ReaderHubClient{seqId, &ids};
    reading();
    AdoptedState foreign = state(1, "reading", 0.7, 4, "other");
    foreign.position.spine = spine;
    openSync(foreign);
    ASSERT_TRUE(c.candidate) << "spine " << spine;
    EXPECT_FALSE(c.candidateJump("d", "v1", 3, uncountable, nullptr)) << "spine " << spine;
    EXPECT_FALSE(c.candidate) << "spine " << spine;
    EXPECT_EQ(d().positionRev, 3);
  }
}

TEST_F(ClientTest, CandidateIsSetWithAPositionQueued) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  openSync(state(1, "reading", 0.7, 4, "other"));
  ASSERT_TRUE(c.candidate);
  EXPECT_EQ(c.queue.size(), 1u);
}

TEST_F(ClientTest, CandidateIsSetWithAMarkReadQueued) {
  reading();
  c.queueMarkRead("d");
  openSync(state(1, "reading", 0.7, 4, "other"));
  EXPECT_TRUE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForAnotherVersionInTheManifest) {
  reading();
  AdoptedState translated = state(1, "reading", 0.7, 4, "other");
  translated.position.file = "v2";
  openSync(translated, {}, "v2");
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForAnotherVersionInThePosition) {
  reading();
  AdoptedState s = state(1, "reading", 0.7, 4, "other");
  s.position.file = "v2";
  openSync(s);
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetInANewCycle) {
  reading();
  openSync(state(2, "reading", 0.7, 4, "other"));
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForALowerRevision) {
  reading();
  openSync(state(1, "reading", 0.7, 2, "other"));
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForRevisionZero) {
  reading();
  d().positionRev = 0;
  openSync(state(1, "reading", 0.0, 0, ""));
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForTheLastWrite) {
  reading();
  d().lastWriteId = "w0";
  openSync(state(1, "reading", 0.7, 4, "w0"));
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForAWriteSentBeforeAPageTurnedDuringTheSync) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueSetPosition("d", pos(0.5));
  openSync(state(1, "reading", 0.4, 4, sent[0]), sent);
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsNotSetForThePreviousWriteOfThisDevice) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> first;
  c.buildRequest(first);
  openSync(state(1, "reading", 0.4, 4, first[0]), first);
  restart();
  std::vector<std::string> second;
  c.buildRequest(second);
  c.queueSetPosition("d", pos(0.5));  // turned during the second sync
  restart();
  openSync(state(1, "reading", 0.4, 4, first[0]), second);
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, ProtectedUnreadMarkedDuringTheSyncWaits) {
  reading();
  std::vector<std::string> sent;
  c.buildRequest(sent);
  c.queueMarkUnread("d");
  openSync(state(1, "read", 0.7, 4, "other"), sent);
  EXPECT_EQ(d().status, "reading");
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, ProtectedUnreadTheServerNeverTookIsProposedItsPosition) {
  reading();
  c.queueMarkUnread("d");
  std::vector<std::string> sent;
  c.buildRequest(sent);
  openSync(state(1, "read", 0.7, 4, "other"), sent);  // no token in the reply
  EXPECT_EQ(d().pendingCycleToken, "");
  EXPECT_EQ(d().status, "read");
  ASSERT_TRUE(c.candidate);
  EXPECT_EQ(c.candidate->rev, 4);
}

TEST_F(ClientTest, CandidateIsNotSetForABookThatIsNotProtected) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.7, 4, "other")}}));
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, CandidateIsGoneAfterTheNextReply) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  ASSERT_TRUE(c.candidate);
  applyJson(c, reply({}), {}, {"d"});
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, LandingTheCandidateDropsTheQueuedPosition) {
  reading();
  c.docs["e"] = DocState{1, "reading", 2, "", pos(0.1), ""};
  c.queueSetPosition("e", pos(0.2));
  c.queueSetPosition("d", pos(0.4));
  openSync(state(1, "reading", 0.7, 4, "other"));
  ASSERT_TRUE(c.positionLanded("d", 4));
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].documentId, "e");
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_EQ(d().localPosition, pos(0.7));
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, LandingTheCandidateDropsAnOlderPositionToApply) {
  reading();
  applyJson(c, reply({{"d", state(1, "reading", 0.5, 4, "other")}}));
  openSync(state(1, "reading", 0.7, 5, "other"));
  ASSERT_TRUE(c.positionLanded("d", 5));
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d().localPosition, pos(0.7));
}

TEST_F(ClientTest, LandingAnotherRevisionChangesNothing) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  const Snapshot before = snap(c);
  EXPECT_FALSE(c.positionLanded("d", 5));
  EXPECT_FALSE(c.positionLanded("e", 4));
  EXPECT_EQ(snap(c), before);
}

TEST_F(ClientTest, LandingACandidateTheBaseHasPassedChangesNothing) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  d().positionRev = 5;
  const Snapshot before = snap(c);
  EXPECT_FALSE(c.positionLanded("d", 4));
  EXPECT_EQ(snap(c), before);
}

TEST_F(ClientTest, StayHereQueuesThePageOnTheReceivedRevision) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  ASSERT_TRUE(c.stayHere("d", 4, pos(0.1))) << "also the last position known here";
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].position, pos(0.1));
  EXPECT_EQ(c.queue[0].baseRev, 4);
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, StayHereReplacesAPositionQueuedOnTheOldBase) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  openSync(state(1, "reading", 0.7, 4, "other"));
  ASSERT_TRUE(c.stayHere("d", 4, pos(0.4)));
  ASSERT_EQ(c.queue.size(), 1u);
  EXPECT_EQ(c.queue[0].position, pos(0.4));
  EXPECT_EQ(c.queue[0].baseRev, 4);
}

TEST_F(ClientTest, StayHereKeepsAQueuedMarkRead) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  c.queueMarkRead("d");
  ASSERT_TRUE(c.stayHere("d", 4, pos(0.4)));
  ASSERT_EQ(c.queue.size(), 2u);
  EXPECT_EQ(c.queue[0].kind, Update::MarkRead);
  EXPECT_EQ(c.queue[1].kind, Update::SetPosition);
}

TEST_F(ClientTest, StayHereAfterFailedSyncsChangesNothing) {
  const std::vector<std::string> pages = failedSyncsBehindACandidate();
  const Snapshot before = snap(c);
  EXPECT_FALSE(c.stayHere("d", 4, pos(0.3)));
  EXPECT_EQ(snap(c), before);

  std::vector<std::string> sent;
  c.buildRequest(sent);
  EXPECT_EQ(sent, pages);
  ASSERT_EQ(c.queue.size(), 2u);
  EXPECT_TRUE(current(c.queue[1], 5, pages[0]));
  openSync(state(1, "reading", 0.3, 6, pages[1]), sent);
  EXPECT_FALSE(c.candidate);
}

TEST_F(ClientTest, LandingAfterFailedSyncsChangesNothing) {
  const std::vector<std::string> pages = failedSyncsBehindACandidate();
  const Snapshot before = snap(c);
  EXPECT_FALSE(c.positionLanded("d", 4));
  EXPECT_EQ(snap(c), before);

  std::vector<std::string> sent;
  c.buildRequest(sent);
  applyJson(c, reply({{"d", state(1, "reading", 0.3, 6, pages[1])}}), sent);
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
  EXPECT_EQ(d().localPosition, pos(0.3));
}

TEST_F(ClientTest, DroppingAnUnsentPageRestoresThePreviousWrite) {
  reading();
  d().lastWriteId = "w0";
  openSync(state(1, "reading", 0.7, 4, "other"));
  c.queueSetPosition("d", pos(0.4));
  ASSERT_TRUE(c.positionLanded("d", 4));
  EXPECT_EQ(d().lastWriteId, "w0");
}

TEST_F(ClientTest, StaleStayHereChangesNothing) {
  reading();
  openSync(state(1, "reading", 0.7, 4, "other"));
  const Snapshot other = snap(c);
  EXPECT_FALSE(c.stayHere("d", 5, pos(0.4)));
  EXPECT_EQ(snap(c), other);

  c.queueMarkUnread("d");
  const Snapshot unread = snap(c);
  EXPECT_FALSE(c.stayHere("d", 4, pos(0.4)));
  EXPECT_FALSE(c.positionLanded("d", 4));
  EXPECT_EQ(snap(c), unread);
}

// The server moved to a new file version and translated our own last write into it without a new
// revision. CrossPoint's progress is kept per file path, so the new file opens without it: the
// manifest's position is applied there, even across syncs before it is opened.
TEST_F(ClientTest, OwnWriteTranslatedToANewVersionIsApplied) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  AdoptedState translated = state(1, "reading", 0.4, 4, sent[0]);
  translated.position.file = "v2";
  ApplyResult r = applyJson(c, reply({{"d", translated, "v2"}}), sent);
  using P = std::pair<std::string, std::string>;
  EXPECT_EQ(r.downloads, (std::vector<P>{{"d", "v2"}}));
  EXPECT_EQ(c.positionToApply("d"), pos(0.4, "v2"));
  EXPECT_EQ(d().positionRev, 3) << "not applied yet: the base stays";

  // Downloaded, not opened yet: the next sync keeps it.
  c.held["d"] = "v2";
  r = applyJson(c, reply({{"d", translated, "v2"}}));
  EXPECT_EQ(c.positionToApply("d"), pos(0.4, "v2"));
  EXPECT_EQ(d().positionRev, 3);

  EXPECT_TRUE(c.positionLanded("d", 4));
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_EQ(d().localPosition, pos(0.4, "v2"));
  // Opened since: CrossPoint's progress for v2 holds it from now on.
  applyJson(c, reply({{"d", translated, "v2"}}));
  EXPECT_EQ(c.positionToApply("d"), std::nullopt);
}

TEST_F(ClientTest, NeverWrittenPositionIsNotApplied) {
  const ApplyResult r = applyJson(c, reply({{"n", state(1, "unread", 0.0, 0, "")}}));
  ASSERT_EQ(r.downloads.size(), 1u);
  EXPECT_EQ(c.positionToApply("n"), std::nullopt) << "CrossPoint's first opening lands on the text";
}

TEST_F(ClientTest, ProtectedDocumentStillLearnsItsUnreadCycle) {
  reading();
  c.queueMarkUnread("d");
  c.queueSetPosition("d", pos(0.2));
  const Update unread = c.queue[0];
  applyJson(c, reply({{"d", state(2, "unread", 0.0, 4, unread.id)}}, Tokens{{unread.newCycleToken, 2}}), {unread.id},
            {"d"});
  EXPECT_EQ(c.queue[0].cycle, 2);
  EXPECT_EQ(d().pendingCycleToken, "");
  c.queueMarkRead("d");
  EXPECT_EQ(c.queue[1].cycle, 2);
}

// Review Focus 3: the Kobo wrote a position while the X4 Pro had its own queued. The server's
// reconciliation decides; the device adopts its answer without losing its own position.
TEST_F(ClientTest, ConcurrentKoboWriteIsOfferedAndLocalPositionKept) {
  reading();
  d().lastWriteId = "w0";
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  const std::string body = c.buildRequest(sent);
  EXPECT_NE(body.find(R"("base_rev":3,"prev_write_id":"w0")"), std::string::npos);
  // The Kobo's 0.6 (rev 4) was there first; ours was concurrent and behind: the furthest wins.
  const ApplyResult r = applyJson(c, reply({{"d", state(1, "reading", 0.6, 4, "kobo-write")}}), sent);
  ASSERT_TRUE(r.accepted);
  EXPECT_TRUE(c.queue.empty());
  EXPECT_EQ(c.positionToApply("d"), pos(0.6));
  EXPECT_EQ(d().localPosition, pos(0.4));
  EXPECT_EQ(d().positionRev, 3);
  EXPECT_TRUE(c.positionLanded("d", 4));
  EXPECT_EQ(d().positionRev, 4);
  EXPECT_EQ(d().localPosition, pos(0.6));
}

// --- Reply checks (Review Focus 1) ---

TEST_F(ClientTest, RejectedRepliesChangeNothing) {
  reading();
  c.queueSetPosition("d", pos(0.4));
  std::vector<std::string> sent;
  c.buildRequest(sent);
  ASSERT_TRUE(applyJson(c,
                        reply({{"d", state(1, "reading", 0.4, 4, sent[0])},
                               {"e", state(1, "unread", 0, 0, "")},
                               {"f", state(1, "reading", 0.5, 2, "elsewhere")}}),
                        {})
                  .accepted);
  ASSERT_EQ(c.toApply.size(), 1u);
  const Snapshot before = snap(c);
  const std::vector<Doc> docs{{"e", state(1, "unread", 0, 0, "")}};  // "d" left: would be deleted
  std::string stringTrue = reply(docs);
  stringTrue.replace(stringTrue.rfind("true"), 4, "\"true\"");
  for (const std::string& bad : {reply(docs, {}, -1, false), reply(docs, {}, 2), reply(docs, {}, 0), stringTrue,
                                 std::string(R"({"documents":[]})"), std::string("not json"), std::string()}) {
    const ApplyResult r = applyJson(c, bad, sent);
    EXPECT_FALSE(r.accepted) << bad;
    EXPECT_TRUE(r.deletes.empty());
    EXPECT_TRUE(snap(c) == before) << bad;
  }
}

TEST_F(ClientTest, UpdatesOfAFailedRequestAreResent) {
  // A sync stopped or cut before its reply was adopted: the next request carries the same updates.
  reading();
  c.queueMarkRead("d");
  std::vector<std::string> first;
  c.buildRequest(first);
  ASSERT_FALSE(applyJson(c, reply({{"d", state(1, "read", 0.1, 3, "w0")}}).substr(0, 40), first).accepted);
  std::vector<std::string> second;
  const std::string body = c.buildRequest(second);
  EXPECT_EQ(second, first);
  EXPECT_NE(body.find(first[0]), std::string::npos);
}

TEST_F(ClientTest, TruncatedReplyAtAnyByteIsRejected) {
  reading();
  c.queueMarkRead("d");
  std::vector<std::string> sent;
  c.buildRequest(sent);
  const Snapshot before = snap(c);
  const std::string full = readFixture("manifest.json");
  ASSERT_FALSE(full.empty());
  for (size_t cut = 0; cut <= full.find_last_of('}'); cut++) {
    const ApplyResult r = applyJson(c, full.substr(0, cut), sent);
    ASSERT_FALSE(r.accepted) << "cut at " << cut;
    ASSERT_TRUE(snap(c) == before) << "cut at " << cut;
  }
  EXPECT_TRUE(applyJson(c, full, sent).accepted);
}

// --- Manifest parsing ---

TEST(ManifestReader, ParsesTheCompactManifest) {
  const std::string json = readFixture("manifest.json");
  for (const size_t chunk : {size_t{1}, size_t{3}, size_t{64}, json.size()}) {
    ManifestReader r;
    feed(r, json, chunk);
    ASSERT_TRUE(r.accepted()) << chunk;
    const Manifest& m = r.manifest;
    ASSERT_EQ(m.libraries.size(), 3u);
    EXPECT_EQ(m.libraries[0], (Library{"books", "Livres", ""}));
    EXPECT_EQ(m.libraries[1], (Library{"series:Dune", "Dune", "series"}));
    EXPECT_EQ(m.libraries[2].id, "articles");
    EXPECT_EQ(m.groups, (std::vector<Group>{{"series", "Séries"}}));
    ASSERT_EQ(m.documents.size(), 3u);
    const Document& b = m.documents[0];
    EXPECT_EQ(b.id, "b1");
    EXPECT_EQ(b.title, "Dune");
    EXPECT_EQ(b.authors, "Frank Herbert, Michel Demuth");
    EXPECT_EQ(b.site, "");
    EXPECT_EQ(b.file, "9f2c1e0a7b3d4c5e6f708192a3b4c5d6e7f80912a3b4c5d6e7f8091a2b3c4d5e");
    EXPECT_EQ(b.fileSize, 1048576);
    EXPECT_EQ(b.series, "Dune #1");
    EXPECT_EQ(b.ranks, (std::vector<Rank>{{0, 0}, {1, 0}}));
    EXPECT_EQ(r.states[0], (AdoptedState{2, "reading", Position{1, b.file, 7, 0.4375, true}, 12,
                                         "0b9c5c1e-4a6f-4f0e-9a43-1d2f3e4a5b6c"}));
    const Document& a = m.documents[1];
    EXPECT_EQ(a.title, "L’été \xF0\x9F\x8C\x9E");
    EXPECT_EQ(a.site, "example.org");
    EXPECT_EQ(a.authors, "");
    EXPECT_EQ(a.series, "");
    EXPECT_EQ(a.ranks, (std::vector<Rank>{{2, 1}}));
    EXPECT_EQ(r.states[1].position, (Position{1, "aa01", 0, 0.0, false}));
    EXPECT_EQ(r.states[2].status, "read");
    EXPECT_EQ(r.states[2].position.fraction, 1.0);
    EXPECT_EQ(r.tokens, (std::map<std::string, int>{{"5d0f3a2e-1111-4222-8333-944455556666", 3}}));
  }
}

TEST(ManifestReader, SeriesIsListedAfterTheTitle) {
  const struct {
    const char* fields;
    const char* listed;
  } cases[] = {
      {R"("series":"Arsène Lupin","series_index":2.5)", "T (Ars\xc3\xa8ne Lupin #2.5)"},
      {R"("series_index":10,"series":"Saga")", "T (Saga #10)"},
      {R"("series":"Saga","series_index":0)", "T (Saga)"},
      {R"("series":"","series_index":3)", "T"},
      {R"("series":null,"series_index":null)", "T"},
  };
  for (const auto& c : cases) {
    ManifestReader r;
    feed(r, std::string(R"({"documents":[{"id":"d","title":"T","file":"f",)") + c.fields + "}],\"complete\":true}", 1);
    ASSERT_EQ(r.manifest.documents.size(), 1u) << c.fields;
    std::string listed = "previous row";
    listTitle(r.manifest.documents[0], listed);
    EXPECT_EQ(listed, c.listed) << c.fields;
  }
}

TEST(ManifestReader, DocumentWithoutIdOrFileIsRejected) {
  std::string json = reply({{"x", state(1, "unread", 0, 0, "")}});
  ManifestReader ok;
  feed(ok, json);
  ASSERT_TRUE(ok.accepted());
  for (const char* field : {R"("id":"x",)", R"("file":"v1",)"}) {
    std::string bad = json;
    bad.erase(bad.find(field), std::string(field).size());
    ManifestReader r;
    feed(r, bad);
    EXPECT_FALSE(r.accepted()) << field;
  }
}
