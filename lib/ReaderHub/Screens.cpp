#include "Screens.h"

namespace readerhub {

Screen classifyScreen(const std::string_view activityName) {
  for (const std::string_view friendly :
       {"Home", "ReaderHub", "Library", "Settings", "SettingsList", "KeyboardEntry"}) {
    if (activityName == friendly) return Screen::SyncFriendly;
  }
  for (const std::string_view reader : {"EpubReader", "XtcReader"}) {
    if (activityName.substr(0, reader.size()) == reader) return Screen::Reading;
  }
  if (activityName == "UsbDrive") return Screen::UsbDrive;
  return Screen::Busy;
}

}  // namespace readerhub
