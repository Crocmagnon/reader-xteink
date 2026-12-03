#include <gtest/gtest.h>

#include "Screens.h"

using namespace readerhub;

TEST(ScreensTest, ClassifiesScreens) {
  for (const char* name : {"Home", "ReaderHub", "Library", "Settings", "SettingsList", "KeyboardEntry"}) {
    EXPECT_EQ(classifyScreen(name), Screen::SyncFriendly) << name;
  }
  for (const char* name : {"EpubReader", "EpubReaderMenu", "XtcReader", "XtcReaderChapterSelection"}) {
    EXPECT_EQ(classifyScreen(name), Screen::Reading) << name;
  }
  EXPECT_EQ(classifyScreen("UsbDrive"), Screen::UsbDrive);
  for (const char* name : {"OpdsBookBrowser", "WifiSelection", "FileBrowser", "HomeX", ""}) {
    EXPECT_EQ(classifyScreen(name), Screen::Busy) << name;
  }
}
