#pragma once
#include <cstdint>
#include <string_view>

// What the screen in front means for a background sync (the sync worker's stop check).
namespace readerhub {

enum class Screen {
  SyncFriendly,  // Home, the reader-hub screen, the Library, the settings, the search keyboard: the sync goes on
  Reading,       // a book, or one of its menus and screens
  UsbDrive,      // the SD card is handed to the computer
  Offline,       // never uses the network: a sync stops, the radio stays the manager's
  Busy,          // anything else: may need the network or the card
};

// From the activity's name (Activity::getName()). An allow-list: an unknown screen is Busy. The frontlight panel
// opens over any screen and counts as the one beneath it: `behind`, the screen before it.
Screen classifyScreen(std::string_view activityName, Screen behind = Screen::Busy);

// Whether a sync pass stops with this screen in front. passBook: the number of the book the pass was asked from, 0
// for an ordinary one; openedBook: the number of the book opened last.
bool passStops(Screen front, uint32_t passBook, uint32_t openedBook);

}  // namespace readerhub
