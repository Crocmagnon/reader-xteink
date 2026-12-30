// A build without BLE links NoRadio.cpp: every call answers, nothing ever starts.

#include <gtest/gtest.h>

#include <cstring>

#include "BlePageTurner.h"
#include "Runtime.h"

TEST(BlePageTurnerNoRadioTest, NothingStartsAndEveryCallAnswers) {
  bleturner::detail::resetForTests();
  // Hosts without the radio may never call begin(): the module answers with its defaults.
  EXPECT_FALSE(bleturner::switchOn());
  EXPECT_TRUE(bleturner::beforeScreenChange());
  EXPECT_TRUE(bleturner::beforeSleep(100));
  EXPECT_FALSE(bleturner::holdsHeap());
  EXPECT_EQ(bleturner::beforeChapterBuild(), bleturner::BuildRelease::NotHeld);
  const bleturner::Status st = bleturner::status();
  EXPECT_FALSE(st.compiledIn);
  EXPECT_FALSE(st.running || st.starting || st.stopping);
}

// Settings saved by a firmware with the radio: enabled, with a chosen remote.
TEST(BlePageTurnerNoRadioTest, ASavedOptInActsAsOffAndIsLeftAlone) {
  bleturner::detail::resetForTests();
  static const bleturner::Host host{[] { return bleturner::Heap{200000, 100000}; },
                                    [] { return true; },
                                    [](bleturner::Action) { return false; },
                                    [] { return true; },
                                    [] { return false; },
                                    [] {},
                                    [](bool) {},
                                    [](bool, const char*, va_list) {},
                                    nullptr};
  bleturner::Config config;
  config.enabled = 1;
  std::strcpy(config.peerAddr, "7d:de:5c:bd:ae:ca");
  bleturner::begin(host, config);

  bleturner::Scene book{};
  book.where = bleturner::Where::Reader;
  book.visit = 1;
  book.pageShown = true;
  bleturner::tick(book);
  bleturner::tick(book);

  EXPECT_FALSE(bleturner::holdsHeap());
  EXPECT_FALSE(bleturner::status().readerDeferred);
  EXPECT_EQ(bleturner::beforeChapterBuild(), bleturner::BuildRelease::NotHeld);
  EXPECT_EQ(bleturner::linkNote(), bleturner::LinkNote::None);
  EXPECT_EQ(config.enabled, 1);
  EXPECT_STREQ(config.peerAddr, "7d:de:5c:bd:ae:ca");
}
