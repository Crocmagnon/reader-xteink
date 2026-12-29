#include <gtest/gtest.h>

#include "SyncLog.h"

using namespace readerhub;

namespace {
tm at20261202() {
  tm t{};
  t.tm_year = 2026 - 1900;
  t.tm_mon = 11;
  t.tm_mday = 2;
  t.tm_hour = 19;
  t.tm_min = 3;
  t.tm_sec = 48;
  return t;
}
}  // namespace

TEST(SyncLogTest, FormatsStartLine) {
  EXPECT_EQ(syncLogStart(at20261202(), SyncTrigger::Auto), "2026-12-02 19:03:48 sync auto");
  EXPECT_EQ(syncLogStart(at20261202(), SyncTrigger::Manual), "2026-12-02 19:03:48 sync manual");
  EXPECT_EQ(syncLogStart(at20261202(), SyncTrigger::Sleep), "2026-12-02 19:03:48 sync sleep");
  EXPECT_EQ(syncLogStart(at20261202(), SyncTrigger::Sleep, "queue, no downloads"),
            "2026-12-02 19:03:48 sync sleep (queue, no downloads)");
  EXPECT_EQ(syncLogStart(at20261202(), SyncTrigger::Wake, "book open, no downloads"),
            "2026-12-02 19:03:48 sync wake (book open, no downloads)");
}

TEST(SyncLogTest, FormatsEndLineWithWifiAsked) {
  EXPECT_EQ(syncLogEnd(at20261202(), SyncTrigger::Auto, "offline", 24, true),
            "2026-12-02 19:03:48 sync auto: offline after 24 s, Wi-Fi asked");
}

TEST(SyncLogTest, FormatsWakeEndLine) {
  EXPECT_EQ(syncLogEnd(at20261202(), SyncTrigger::Wake, "ok", 3, true),
            "2026-12-02 19:03:48 sync wake: ok after 3 s, Wi-Fi asked");
}

TEST(SyncLogTest, FormatsEndLineWithoutWifi) {
  EXPECT_EQ(syncLogEnd(at20261202(), SyncTrigger::Manual, "ok", 3, false),
            "2026-12-02 19:03:48 sync manual: ok after 3 s");
}

TEST(SyncLogTest, FormatsFreeLine) { EXPECT_EQ(syncLogLine(at20261202(), "hello"), "2026-12-02 19:03:48 hello"); }

TEST(SyncLogTest, RotatesOnlyPastLimit) {
  EXPECT_FALSE(shouldRotate(65536 - 10, 10));
  EXPECT_TRUE(shouldRotate(65536 - 10, 11));
}
