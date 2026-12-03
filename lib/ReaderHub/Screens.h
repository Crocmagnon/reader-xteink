#pragma once
#include <string_view>

// What the screen in front means for a background sync (the sync worker's stop check).
namespace readerhub {

enum class Screen {
  SyncFriendly,  // Home, the reader-hub screen, the Library, the settings, the search keyboard: the sync goes on
  Reading,       // a book or one of its menus
  UsbDrive,      // the SD card is handed to the computer
  Busy,          // anything else: may need the network or the card
};

// From the activity's name (Activity::getName()). An allow-list: an unknown screen is Busy.
Screen classifyScreen(std::string_view activityName);

}  // namespace readerhub
