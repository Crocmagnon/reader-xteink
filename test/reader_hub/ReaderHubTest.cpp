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

TEST(OpenSync, NotAgainForAMinuteAfterASuccess) {
  SyncStatus status;
  status.lastAttemptTime = 1800000000;
  status.lastAttemptOutcome = "ok";
  EXPECT_TRUE(syncedRecently(status, 1800000000));
  EXPECT_TRUE(syncedRecently(status, 1800000000 + 60));
  EXPECT_FALSE(syncedRecently(status, 1800000000 + 61));
  EXPECT_FALSE(syncedRecently(status, 1800000000 - 1));  // the clock went back
  status.lastAttemptOutcome = "stopped";
  EXPECT_FALSE(syncedRecently(status, 1800000000));
  EXPECT_FALSE(syncedRecently(SyncStatus{}, 0));
}

TEST(OpenSync, NotAgainForAMinuteAfterAReplyThatKeptTheStoppedAttempt) {
  SyncStatus status;
  status.lastAttemptOutcome = "stopped";  // the list sync, stopped during its downloads
  recordAdoption(status, 1800000000, false, 2);
  EXPECT_EQ(status.lastAttemptOutcome, "stopped");
  EXPECT_TRUE(syncedRecently(status, 1800000000 + 60));
  EXPECT_FALSE(syncedRecently(status, 1800000000 + 61));
  EXPECT_FALSE(syncedRecently(status, 1800000000 - 1));
}

TEST(SleepSync, DueAfterAnHourOrWithDownloadsPending) {
  const int64_t last = 1'800'000'000;
  const SyncStatus synced{last, "ok"};
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 0, 0), SleepSync::None);
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_SYNC_INTERVAL_S - 1, 0, 0), SleepSync::None);
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_SYNC_INTERVAL_S, 0, 0), SleepSync::Age);
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 2, 0), SleepSync::None);  // files to download: not before 10 minutes
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_RETRY_S - 1, 2, 0), SleepSync::None);
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_RETRY_S, 2, 0), SleepSync::Files);
  // A sleep sync left files undownloaded (failing, too big for the budget): only the hour retries.
  const SyncStatus left{last, SLEEP_DOWNLOADS_LEFT};
  EXPECT_EQ(sleepSyncKind(left, last + SLEEP_RETRY_S, 2, 0), SleepSync::None);
  EXPECT_EQ(sleepSyncKind(left, last + SLEEP_SYNC_INTERVAL_S - 1, 2, 0), SleepSync::None);
  EXPECT_EQ(sleepSyncKind(left, last + SLEEP_SYNC_INTERVAL_S, 2, 0), SleepSync::Age);
  EXPECT_EQ(sleepSyncKind(SyncStatus{}, last, 0, 0), SleepSync::Age);  // never synced
  EXPECT_EQ(sleepSyncKind(synced, 0, 0, 0), SleepSync::Age);           // clock not trusted
  EXPECT_EQ(sleepSyncKind(synced, last - 10, 0, 0), SleepSync::Age);   // clock behind the last sync
}

TEST(SleepSync, DueAtOnceAfterAStoppedPassLeftFiles) {
  const int64_t last = 1'800'000'000;
  const SyncStatus stopped{last, "ok", last, ATTEMPT_STOPPED};
  EXPECT_EQ(sleepSyncKind(stopped, last + 3, 2, 0), SleepSync::Files);
  EXPECT_EQ(sleepSyncKind(stopped, last + 3, 0, 0), SleepSync::None);  // nothing left to download
  // The sleep sync itself was stopped with files left: only the hour retries.
  const SyncStatus sleepLeft{last, SLEEP_DOWNLOADS_LEFT, last, ATTEMPT_STOPPED};
  EXPECT_EQ(sleepSyncKind(sleepLeft, last + SLEEP_RETRY_S, 2, 0), SleepSync::None);
}

TEST(SleepSync, ALinkAloneLeavesAtSleep) {
  const int64_t last = 1'800'000'000;
  const SyncStatus synced{last, "ok"};
  ReaderHubClient client{[](void*) { return std::string("s1"); }, nullptr};
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 0, client.pendingSends()), SleepSync::None);
  client.queueSave("https://example.org/a");
  EXPECT_EQ(client.pendingSends(), 1u);
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 0, client.pendingSends()), SleepSync::Queue);
}

TEST(SleepSync, AQueuedUpdateMakesAShortOneDue) {
  const int64_t last = 1'800'000'000;
  const SyncStatus synced{last, "ok"};
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 0, 1), SleepSync::Queue);
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 2, 1), SleepSync::Queue);  // files wait for their 10 minutes
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_RETRY_S, 2, 1), SleepSync::Files);
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_SYNC_INTERVAL_S, 0, 1), SleepSync::Age);
  EXPECT_EQ(sleepSyncKind({last, SLEEP_DOWNLOADS_LEFT}, last + SLEEP_RETRY_S, 2, 1), SleepSync::Queue);
}

TEST(SleepSync, ReasonNamesTheKind) {
  EXPECT_STREQ(sleepSyncReason(SleepSync::None), "");
  EXPECT_STREQ(sleepSyncReason(SleepSync::Queue), "queue, no downloads");
  EXPECT_STREQ(sleepSyncReason(SleepSync::Files), "files");
  EXPECT_STREQ(sleepSyncReason(SleepSync::Age), "age");
}

TEST(RecordAdoption, NothingMissingIsACompleteSync) {
  const int64_t last = 1'800'000'000;
  for (const bool downloads : {true, false}) {
    SyncStatus status{last, SLEEP_DOWNLOADS_LEFT, last, ATTEMPT_STOPPED};
    recordAdoption(status, last + 60, downloads, 0);
    EXPECT_EQ(status, (SyncStatus{last + 60, "ok", last + 60, "ok", last + 60}));
  }
}

TEST(RecordAdoption, MissingFilesStayStoppedUntilTheDownloadsEnd) {
  const int64_t last = 1'800'000'000;
  SyncStatus status{last, SLEEP_DOWNLOADS_LEFT, last, "offline"};
  recordAdoption(status, last + 60, true, 2);
  EXPECT_EQ(status, (SyncStatus{last + 60, "ok", last + 60, ATTEMPT_STOPPED, last + 60}));
}

TEST(RecordAdoption, MissingFilesWithoutDownloadsKeepTheLastCompleteSync) {
  const int64_t last = 1'800'000'000;
  SyncStatus status{last, "ok", last, "offline"};
  recordAdoption(status, last + 60, false, 2);
  EXPECT_EQ(status, (SyncStatus{last, "ok", last + 60, "ok", last + 60}));
  // The files are still due 10 minutes after the last complete sync.
  EXPECT_EQ(sleepSyncKind(status, last + SLEEP_RETRY_S, 2, 0), SleepSync::Files);

  SyncStatus stopped{last, "ok", last, ATTEMPT_STOPPED};
  recordAdoption(stopped, last + 60, false, 2);
  EXPECT_EQ(stopped, (SyncStatus{last, "ok", last + 60, ATTEMPT_STOPPED, last + 60}));
}

TEST(JoinEnded, OfflineUnlessAStopWasAsked) {
  EXPECT_EQ(joinEnded(true), SyncOutcome::Stopped);
  EXPECT_EQ(joinEnded(false), SyncOutcome::Offline);
}

TEST(Download, AFileTheServerDoesNotGiveIsNotAFailureOfTheSync) {
  EXPECT_TRUE(answeredWithoutTheFile(404, true));
  EXPECT_TRUE(answeredWithoutTheFile(404, false));  // the status says enough
  EXPECT_TRUE(answeredWithoutTheFile(500, true));
  EXPECT_TRUE(answeredWithoutTheFile(200, true));  // a whole body, not the file
  EXPECT_FALSE(answeredWithoutTheFile(200, false));
  EXPECT_FALSE(answeredWithoutTheFile(-1, false));
  EXPECT_FALSE(answeredWithoutTheFile(0, false));
  EXPECT_FALSE(answeredWithoutTheFile(401, true));
  EXPECT_FALSE(answeredWithoutTheFile(403, true));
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
