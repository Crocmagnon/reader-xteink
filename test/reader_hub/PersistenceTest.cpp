// The state file, config and file-name formats of the reader-hub client (Task 3).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>

#include "Persistence.h"

using namespace readerhub;

namespace {

std::string seqId(void*) { return "id"; }

Position pos(double f, const std::string& file = "v1") { return Position{1, file, 3, f, false}; }

std::string save(const ReaderHubClient& c, const SyncStatus& s) {
  std::string out;
  EXPECT_TRUE(writeState(c, s, [&](const void* d, size_t n) {
    out.append(static_cast<const char*>(d), n);
    return true;
  }));
  return out;
}

StateLoad load(const std::string& bytes, ReaderHubClient& c, SyncStatus& s, size_t chunk = 7) {
  size_t at = 0;
  return readState(
      [&](void* d, size_t n) {
        n = std::min({n, chunk, bytes.size() - at});
        std::memcpy(d, bytes.data() + at, n);
        at += n;
        return n;
      },
      c, s);
}

ReaderHubClient filled() {
  ReaderHubClient c(seqId, nullptr);
  c.docs["d1"] = DocState{2, "reading", 5, "w9", pos(0.4), "tok"};
  c.docs["d2"] = DocState{1, "unread", 0, "", std::nullopt, ""};
  c.toApply["d1"] = PendingPosition{pos(0.9, "v2"), 7};
  Update sent;
  sent.id = "u1";
  sent.documentId = "d1";
  sent.cycle = 2;
  sent.position = pos(0.4);
  sent.baseRev = 5;
  sent.prevWriteId = "w9";
  sent.sent = true;
  Update unread;
  unread.id = "u2";
  unread.documentId = "d2";
  unread.kind = Update::MarkUnread;
  unread.cycleToken = "tok";
  unread.newCycleToken = "tok2";
  c.queue = {sent, unread};
  c.manifest.libraries = {{"L1", "Books \xc3\xa9", "G"}, {"L2", "Articles", ""}};
  c.manifest.groups = {{"G", "Group"}};
  c.manifest.documents = {{"d1", "T", "", "A, B", std::string(64, 'a'), 123456789012, {{0, 1}, {1, 2}}},
                          {"d2", "U", "site", "", "v2", 0, {}}};
  return c;
}

}  // namespace

TEST(Persistence, RoundTripKeepsEverythingButHeld) {
  ReaderHubClient a = filled();
  a.held["d1"] = "v1";  // not persisted
  const SyncStatus st{1700000000, "offline"};
  const std::string bytes = save(a, st);

  ReaderHubClient b(seqId, nullptr);
  SyncStatus st2;
  ASSERT_EQ(load(bytes, b, st2), StateLoad::Ok);
  EXPECT_EQ(b.queue, a.queue);
  EXPECT_TRUE(b.queue[0].sent);  // a sent update stays sent across a reboot
  EXPECT_FALSE(b.queue[1].sent);
  EXPECT_EQ(b.docs, a.docs);
  EXPECT_EQ(b.toApply, a.toApply);
  EXPECT_EQ(b.manifest, a.manifest);
  EXPECT_EQ(st2, st);
  EXPECT_TRUE(b.held.empty());
}

TEST(Persistence, StateRoundTripsLastAttempt) {
  const SyncStatus st{1700000000, "offline", 1700003600, "token"};
  ReaderHubClient a = filled(), b(seqId, nullptr);
  SyncStatus st2;
  ASSERT_EQ(load(save(a, st), b, st2), StateLoad::Ok);
  EXPECT_EQ(st2, st);
}

// Written by the version 1 writer, before the last attempt was added.
TEST(Persistence, ReadsVersionOneState) {
  std::ifstream f(std::string(READER_HUB_FIXTURES) + "/state-v1.bin", std::ios::binary);
  std::stringstream bytes;
  bytes << f.rdbuf();
  ASSERT_FALSE(bytes.str().empty());

  const ReaderHubClient a = filled();
  ReaderHubClient b(seqId, nullptr);
  SyncStatus st;
  ASSERT_EQ(load(bytes.str(), b, st), StateLoad::Ok);
  EXPECT_EQ(st, (SyncStatus{1700000000, "offline", 0, ""}));
  EXPECT_EQ(b.queue, a.queue);
  EXPECT_EQ(b.docs, a.docs);
  EXPECT_EQ(b.toApply, a.toApply);
  EXPECT_EQ(b.manifest, a.manifest);
}

// Written by the version 3 writer, before the adopted write ids were added.
TEST(Persistence, ReadsFormat3WithoutWriteIds) {
  std::ifstream f(std::string(READER_HUB_FIXTURES) + "/state-v3.bin", std::ios::binary);
  std::stringstream bytes;
  bytes << f.rdbuf();
  ASSERT_FALSE(bytes.str().empty());

  ReaderHubClient a = filled();
  a.saves = {{"s1", "https://e.com/a"}};
  ReaderHubClient b(seqId, nullptr);
  SyncStatus st;
  ASSERT_EQ(load(bytes.str(), b, st), StateLoad::Ok);
  EXPECT_EQ(st, (SyncStatus{1700000000, "offline", 1700003600, "token"}));
  EXPECT_EQ(b.saves, a.saves);
  EXPECT_EQ(b.queue, a.queue);
  EXPECT_EQ(b.docs, a.docs);
  EXPECT_EQ(b.toApply, a.toApply);
  EXPECT_EQ(b.manifest, a.manifest);
  EXPECT_EQ(b.docs.at("d1").positionWriteId, std::nullopt);
}

// Unknown, a source's ("") and a device's write are three different things.
TEST(Persistence, WriteIdsRoundTrip) {
  ReaderHubClient a = filled(), b(seqId, nullptr);
  a.docs["d1"].positionWriteId = "w1";
  a.docs["d2"].positionWriteId = "";
  a.toApply["d1"].writeId = "w2";
  SyncStatus st;
  ASSERT_EQ(load(save(a, {}), b, st), StateLoad::Ok);
  EXPECT_EQ(b.docs, a.docs);
  EXPECT_EQ(b.toApply, a.toApply);
}

// Written by the version 4 writer, before the series were added.
TEST(Persistence, ReadsFormat4WithoutSeries) {
  std::ifstream f(std::string(READER_HUB_FIXTURES) + "/state-v4.bin", std::ios::binary);
  std::stringstream bytes;
  bytes << f.rdbuf();
  ASSERT_FALSE(bytes.str().empty());

  ReaderHubClient a = filled();
  a.saves = {{"s1", "https://e.com/a"}};
  a.docs["d1"].positionWriteId = "w10";
  a.toApply["d1"].writeId = "w11";
  ReaderHubClient b(seqId, nullptr);
  SyncStatus st;
  ASSERT_EQ(load(bytes.str(), b, st), StateLoad::Ok);
  EXPECT_EQ(st, (SyncStatus{1700000000, "offline", 1700003600, "token"}));
  EXPECT_EQ(b.saves, a.saves);
  EXPECT_EQ(b.queue, a.queue);
  EXPECT_EQ(b.docs, a.docs);
  EXPECT_EQ(b.toApply, a.toApply);
  EXPECT_EQ(b.manifest, a.manifest);
}

TEST(Persistence, SeriesRoundTrips) {
  ReaderHubClient a = filled(), b(seqId, nullptr);
  a.manifest.documents[0].series = "Ars\xc3\xa8ne Lupin #2.5";
  SyncStatus st;
  ASSERT_EQ(load(save(a, {}), b, st), StateLoad::Ok);
  EXPECT_EQ(b.manifest, a.manifest);
}

TEST(Persistence, SavesRoundTrip) {
  ReaderHubClient a = filled(), b(seqId, nullptr);
  a.saves = {{"s1", "https://e.com/a"}, {"s2", "https://e.com/b?x=\xc3\xa9"}};
  SyncStatus st;
  ASSERT_EQ(load(save(a, {}), b, st), StateLoad::Ok);
  EXPECT_EQ(b.saves, a.saves);
}

// Written by the version 2 writer, before the saves were added.
TEST(Persistence, ReadsFormat2WithoutSaves) {
  std::ifstream f(std::string(READER_HUB_FIXTURES) + "/state-v2.bin", std::ios::binary);
  std::stringstream bytes;
  bytes << f.rdbuf();
  ASSERT_FALSE(bytes.str().empty());

  const ReaderHubClient a = filled();
  ReaderHubClient b(seqId, nullptr);
  b.saves = {{"stale", "https://e.com/"}};
  SyncStatus st;
  ASSERT_EQ(load(bytes.str(), b, st), StateLoad::Ok);
  EXPECT_EQ(st, (SyncStatus{1700000000, "offline", 1700003600, "token"}));
  EXPECT_TRUE(b.saves.empty());
  EXPECT_EQ(b.queue, a.queue);
  EXPECT_EQ(b.docs, a.docs);
  EXPECT_EQ(b.toApply, a.toApply);
  EXPECT_EQ(b.manifest, a.manifest);
}

TEST(Persistence, EmptyClientRoundTrips) {
  ReaderHubClient a(seqId, nullptr), b(seqId, nullptr);
  SyncStatus s;
  ASSERT_EQ(load(save(a, {}), b, s), StateLoad::Ok);
}

TEST(Persistence, EveryTruncationIsCorrupt) {
  const std::string bytes = save(filled(), {1, "ok"});
  for (size_t n = 0; n < bytes.size(); n++) {
    ReaderHubClient b(seqId, nullptr);
    SyncStatus s;
    EXPECT_EQ(load(bytes.substr(0, n), b, s), StateLoad::Corrupt) << n;
    EXPECT_TRUE(b.queue.empty());
  }
}

TEST(Persistence, FlippedByteIsCorrupt) {
  std::string bytes = save(filled(), {1, "ok"});
  bytes[bytes.size() / 2] ^= 0x01;
  ReaderHubClient b(seqId, nullptr);
  SyncStatus s;
  EXPECT_EQ(load(bytes, b, s), StateLoad::Corrupt);
  EXPECT_TRUE(b.docs.empty());
  EXPECT_TRUE(b.manifest.documents.empty());
}

TEST(Persistence, TrailingGarbageHeaderAndChecksumFlipsAreCorrupt) {
  const std::string good = save(filled(), {1, "ok"});
  for (const size_t at : {size_t(0), size_t(5), good.size() - 1, good.size() - 4}) {
    std::string bytes = good;
    bytes[at] ^= 0x40;
    ReaderHubClient b(seqId, nullptr);
    SyncStatus s;
    const StateLoad r = load(bytes, b, s);
    EXPECT_NE(r, StateLoad::Ok) << at;
    EXPECT_TRUE(b.queue.empty());
  }
  ReaderHubClient b(seqId, nullptr);
  SyncStatus s;
  EXPECT_EQ(load(good + "x", b, s), StateLoad::Corrupt);
}

TEST(Persistence, CorruptCountsAndLengthsAreRejectedWithoutHugeAllocations) {
  std::string bytes = save(filled(), {1, "ok"});
  // outcome length (offset 16) -> 0x00FFFFFF
  bytes[16] = char(0xff);
  bytes[17] = char(0xff);
  bytes[18] = char(0xff);
  ReaderHubClient b(seqId, nullptr);
  SyncStatus s;
  EXPECT_EQ(load(bytes, b, s), StateLoad::Corrupt);
}

TEST(Persistence, OtherVersionIsReported) {
  std::string bytes = save(filled(), {});
  bytes[4] = 99;
  ReaderHubClient b(seqId, nullptr);
  SyncStatus s;
  EXPECT_EQ(load(bytes, b, s), StateLoad::WrongVersion);
  EXPECT_EQ(load("not a state file", b, s), StateLoad::Corrupt);
}

TEST(Persistence, WriteFailureIsReported) {
  EXPECT_FALSE(writeState(filled(), {}, [](const void*, size_t) { return false; }));
}

TEST(Persistence, LongStringsCrossTheBuffer) {
  ReaderHubClient a(seqId, nullptr), b(seqId, nullptr);
  a.manifest.documents = {{"d", std::string(5000, 'x'), "", "", "v", 1, {}}};
  SyncStatus s;
  ASSERT_EQ(load(save(a, {}), b, s, 4096), StateLoad::Ok);
  EXPECT_EQ(b.manifest, a.manifest);
}

TEST(Config, Parses) {
  const auto c = parseConfig(R"({"url":"https://hub.example/d/abc","token":"t0k","extra":{"url":"x"}})");
  ASSERT_TRUE(c);
  EXPECT_EQ(c->url, "https://hub.example/d/abc");
  EXPECT_EQ(c->token, "t0k");
}

TEST(Config, MissingOrInvalidIsNullopt) {
  EXPECT_FALSE(parseConfig(""));
  EXPECT_FALSE(parseConfig("{"));
  EXPECT_FALSE(parseConfig("not json"));
  EXPECT_FALSE(parseConfig(R"({"url":"u"})"));
  EXPECT_FALSE(parseConfig(R"({"url":"","token":"t"})"));
  EXPECT_FALSE(parseConfig(R"({"url":1,"token":"t"})"));
  EXPECT_FALSE(parseConfig(R"({"a":{"url":"u","token":"t"}})"));
  EXPECT_FALSE(parseConfig(R"([{"url":"u","token":"t"}])"));
}

TEST(FileName, RoundTripAndRejects) {
  const std::string doc = "0b5c1e2a4a6f4f0e9a431d2f3e4a5b6c", ver(64, 'f');
  const std::string name = documentFileName(doc, ver);
  EXPECT_EQ(name, doc + "-" + ver + ".epub");
  std::string d, v;
  ASSERT_TRUE(parseDocumentFileName(name, d, v));
  EXPECT_EQ(d, doc);
  EXPECT_EQ(v, ver);

  EXPECT_EQ(documentFileName("../x", ver), "");
  EXPECT_EQ(documentFileName(doc, "a-b"), "");
  EXPECT_EQ(documentFileName(doc, ""), "");
  EXPECT_FALSE(parseDocumentFileName(name + ".part", d, v));
  EXPECT_FALSE(parseDocumentFileName("book.epub", d, v));
  EXPECT_FALSE(parseDocumentFileName("state.bin", d, v));
  EXPECT_FALSE(parseDocumentFileName("a-b.epub.tmp", d, v));
}

TEST(PersistenceTest, OutcomeCodesRoundTrip) {
  for (const SyncOutcome outcome : SYNC_OUTCOMES) {
    EXPECT_EQ(outcomeFromCode(outcomeCode(outcome)), outcome) << outcomeCode(outcome);
  }
  EXPECT_EQ(outcomeFromCode(""), std::nullopt);
  EXPECT_EQ(outcomeFromCode(SLEEP_DOWNLOADS_LEFT), std::nullopt);
}

// Kept in state.bin: a rename reads an older file's attempt as none.
TEST(PersistenceTest, OutcomeCodesAreTheStoredOnes) {
  EXPECT_STREQ(outcomeCode(SyncOutcome::Ok), "ok");
  EXPECT_STREQ(outcomeCode(SyncOutcome::Offline), "offline");
  EXPECT_STREQ(outcomeCode(SyncOutcome::Unreachable), "unreachable");
  EXPECT_STREQ(outcomeCode(SyncOutcome::TokenRefused), "token");
  EXPECT_STREQ(outcomeCode(SyncOutcome::Error), "error");
  EXPECT_STREQ(outcomeCode(SyncOutcome::Stopped), "stopped");
  EXPECT_STREQ(outcomeCode(SyncOutcome::NotAllowed), "not-allowed");
}
