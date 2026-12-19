#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "Persistence.h"
#include "Position.h"
#include "WireJson.h"

using namespace readerhub;

TEST(Position, FractionClampedAndRoundTrips) {
  EXPECT_EQ(fractionFromOffset(0, 1000), 0.0);
  EXPECT_DOUBLE_EQ(fractionFromOffset(500, 1000), 0.5);
  EXPECT_EQ(fractionFromOffset(2000, 1000), 1.0);
  EXPECT_EQ(fractionFromOffset(5, 0), 0.0);
  for (const uint32_t total : {1u, 7u, 1000u, 99991u, 3000000u}) {
    for (const uint32_t off : {0u, total / 2, total - 1}) {
      EXPECT_EQ(offsetFromFraction(fractionFromOffset(off, total), total), off) << off << "/" << total;
    }
  }
}

TEST(Position, OffsetFromFractionClamps) {
  EXPECT_EQ(offsetFromFraction(-0.5, 100), 0u);
  EXPECT_EQ(offsetFromFraction(1.0, 100), 99u);
  EXPECT_EQ(offsetFromFraction(7.0, 100), 99u);
  EXPECT_EQ(offsetFromFraction(0.5, 0), 0u);
  EXPECT_EQ(offsetFromFraction(0.256, 100), 25u);
}

TEST(Wire, EmptyRequest) { EXPECT_EQ(encodeSyncRequest({}, {}, {}), R"({"updates":[],"held":{},"saves":[]})"); }

TEST(Wire, SetPositionWithCycleNumber) {
  Update u;
  u.id = "u1";
  u.documentId = "d1";
  u.cycle = 2;
  u.position = Position{1, "v1", 3, 0.25, true};
  u.newCycleToken = "";
  u.baseRev = 5;
  u.prevWriteId = "w0";
  EXPECT_EQ(encodeSyncRequest({u}, {{"d1", "v1"}, {"d2", "v9"}}, {}),
            R"({"updates":[{"id":"u1","document_id":"d1","cycle":2,"kind":"set_position",)"
            R"("position":{"format":1,"file":"v1","spine":3,"fraction":0.25,"approximate":true},)"
            R"("new_cycle_token":"","base_rev":5,"prev_write_id":"w0"}],)"
            R"("held":{"d1":"v1","d2":"v9"},"saves":[]})");
}

TEST(Wire, SavesAreEncodedAndEscaped) {
  EXPECT_EQ(encodeSyncRequest({}, {}, {{"s1", "https://e.com/a"}, {"s2", "https://e.com/\"q\\"}}),
            R"({"updates":[],"held":{},"saves":[{"id":"s1","url":"https://e.com/a"},)"
            R"({"id":"s2","url":"https://e.com/\"q\\"}]})");
}

TEST(Wire, CycleTokenReplacesCycle) {
  Update u;
  u.id = "u2";
  u.documentId = "d1";
  u.cycle = 3;
  u.cycleToken = "tok";
  u.kind = Update::MarkRead;
  u.newCycleToken = "new";
  const std::string json = encodeSyncRequest({u}, {}, {});
  EXPECT_NE(json.find(R"("cycle_token":"tok")"), std::string::npos);
  EXPECT_EQ(json.find(R"("cycle":)"), std::string::npos);
  EXPECT_NE(json.find(R"("kind":"mark_read","position":null,"new_cycle_token":"new")"), std::string::npos);
}

TEST(Wire, MarkUnreadKind) {
  Update u;
  u.kind = Update::MarkUnread;
  EXPECT_NE(encodeSyncRequest({u}, {}, {}).find(R"("kind":"mark_unread")"), std::string::npos);
}

TEST(Wire, EscapesStrings) {
  EXPECT_EQ(encodeSyncRequest({}, {{"a\"b\\c\n\t\x01 é", "v"}}, {}),
            "{\"updates\":[],\"held\":{\"a\\\"b\\\\c\\n\\t\\u0001 é\":\"v\"},\"saves\":[]}");
}

TEST(Wire, NonFiniteFractionStaysValidJson) {
  for (const double f :
       {std::nan(""), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()}) {
    Update u;
    u.cycle = 1;
    u.position = Position{1, "v", 0, f, true};
    const std::string json = encodeSyncRequest({u}, {}, {});
    EXPECT_EQ(json.find("nan"), std::string::npos);
    EXPECT_EQ(json.find("inf"), std::string::npos);
    EXPECT_NE(json.find(R"("fraction":0,)"), std::string::npos) << f;
  }
  Update u;
  u.cycle = 1;
  u.position = Position{1, "v", 0, 1.5, true};
  EXPECT_NE(encodeSyncRequest({u}, {}, {}).find(R"("fraction":1,)"), std::string::npos);
}

TEST(SleepSync, DueAfterAnHourOrWithDownloadsPending) {
  const int64_t last = 1'800'000'000;
  const SyncStatus synced{last, "ok"};
  EXPECT_FALSE(sleepSyncDue(synced, last + 60, 0));
  EXPECT_FALSE(sleepSyncDue(synced, last + SLEEP_SYNC_INTERVAL_S - 1, 0));
  EXPECT_TRUE(sleepSyncDue(synced, last + SLEEP_SYNC_INTERVAL_S, 0));
  EXPECT_FALSE(sleepSyncDue(synced, last + 60, 2));  // files to download: not before 10 minutes
  EXPECT_FALSE(sleepSyncDue(synced, last + SLEEP_RETRY_S - 1, 2));
  EXPECT_TRUE(sleepSyncDue(synced, last + SLEEP_RETRY_S, 2));
  // A sleep sync left files undownloaded (failing, too big for the budget): only the hour retries.
  const SyncStatus left{last, SLEEP_DOWNLOADS_LEFT};
  EXPECT_FALSE(sleepSyncDue(left, last + SLEEP_RETRY_S, 2));
  EXPECT_FALSE(sleepSyncDue(left, last + SLEEP_SYNC_INTERVAL_S - 1, 2));
  EXPECT_TRUE(sleepSyncDue(left, last + SLEEP_SYNC_INTERVAL_S, 2));
  EXPECT_TRUE(sleepSyncDue(SyncStatus{}, last, 0));  // never synced
  EXPECT_TRUE(sleepSyncDue(synced, 0, 0));           // clock not trusted
  EXPECT_TRUE(sleepSyncDue(synced, last - 10, 0));   // clock behind the last sync
}

TEST(SleepSync, DueAtOnceAfterAStoppedPassLeftFiles) {
  const int64_t last = 1'800'000'000;
  const SyncStatus stopped{last, "ok", last, ATTEMPT_STOPPED};
  EXPECT_TRUE(sleepSyncDue(stopped, last + 3, 2));
  EXPECT_FALSE(sleepSyncDue(stopped, last + 3, 0));  // nothing left to download
  // The sleep sync itself was stopped with files left: only the hour retries.
  const SyncStatus sleepLeft{last, SLEEP_DOWNLOADS_LEFT, last, ATTEMPT_STOPPED};
  EXPECT_FALSE(sleepSyncDue(sleepLeft, last + SLEEP_RETRY_S, 2));
}

TEST(SleepSync, PendingDownloadsCountsMissingAndOutdatedFiles) {
  ReaderHubClient client(nullptr, nullptr);
  for (const char* id : {"a", "b", "c", "d"}) {
    Document d;
    d.id = id;
    d.file = std::string("v-") + id;
    client.manifest.documents.push_back(d);
  }
  client.held = {{"a", "v-a"}, {"b", "old"}, {"x", "v-x"}};  // c, d missing; b outdated; x not listed
  EXPECT_EQ(client.pendingDownloads(), 3u);
  EXPECT_EQ(client.pendingDownloads("b"), 2u);  // the book open at sleep is not downloaded
}
