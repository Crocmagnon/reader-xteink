#include <gtest/gtest.h>

#include "Screens.h"

using namespace readerhub;

TEST(ScreensTest, ClassifiesScreens) {
  for (const char* name : {"Home", "ReaderHub", "Library", "Settings", "SettingsList", "KeyboardEntry"}) {
    EXPECT_EQ(classifyScreen(name), Screen::SyncFriendly) << name;
  }
  for (const char* name : {"EpubReader", "EpubReaderMenu", "XtcReader", "XtcReaderChapterSelection", "ClipSelection",
                           "DictionaryDefinition", "DictionaryWordSelect", "FootnotePopup", "TextSettings", "QrDisplay",
                           "LinkQr", "PositionQuestion"}) {
    EXPECT_EQ(classifyScreen(name), Screen::Reading) << name;
  }
  EXPECT_EQ(classifyScreen("UsbDrive"), Screen::UsbDrive);
  for (const char* name :
       {"FileBrowser", "BmpViewer", "About", "ButtonRemap", "ClearCache", "HomeButtonSettings", "KeyboardLayouts",
        "LanguageSelect", "StatusBarSettings", "TapZonesSettings", "TimezonePicker"}) {
    EXPECT_EQ(classifyScreen(name), Screen::Offline) << name;
  }
  for (const char* name : {"OpdsBookBrowser", "WifiSelection", "BleSettings", "Confirmation", "Details",
                           "FullScreenMessage", "FileBrowserX", "HomeX", ""}) {
    EXPECT_EQ(classifyScreen(name), Screen::Busy) << name;
  }
}

TEST(ScreensTest, ScreenStopsAnOrdinaryPassUnlessSyncFriendly) {
  EXPECT_FALSE(passStops(Screen::SyncFriendly, 0, 3));
  for (const Screen screen : {Screen::Reading, Screen::UsbDrive, Screen::Offline, Screen::Busy}) {
    EXPECT_TRUE(passStops(screen, 0, 3)) << static_cast<int>(screen);
  }
}

TEST(ScreensTest, ReadingDoesNotStopThePassOfTheOpenBook) {
  EXPECT_FALSE(passStops(Screen::Reading, 3, 3));
  EXPECT_FALSE(passStops(Screen::SyncFriendly, 3, 3));
  EXPECT_TRUE(passStops(Screen::UsbDrive, 3, 3));
  EXPECT_TRUE(passStops(Screen::Offline, 3, 3));
  EXPECT_TRUE(passStops(Screen::Busy, 3, 3));
}

TEST(ScreensTest, AnotherBookStopsABookPassOnAnyScreen) {
  EXPECT_TRUE(passStops(Screen::Reading, 3, 4));
  EXPECT_TRUE(passStops(Screen::SyncFriendly, 3, 4));
}

TEST(ScreensTest, FrontlightPanelKeepsTheScreenBeneath) {
  for (const Screen behind : {Screen::SyncFriendly, Screen::Reading, Screen::UsbDrive, Screen::Offline, Screen::Busy}) {
    EXPECT_EQ(classifyScreen("FrontlightPanel", behind), behind) << static_cast<int>(behind);
  }
}
