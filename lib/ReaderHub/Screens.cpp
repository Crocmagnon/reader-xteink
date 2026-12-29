#include "Screens.h"

namespace readerhub {

Screen classifyScreen(const std::string_view activityName, const Screen behind) {
  if (activityName == "FrontlightPanel") return behind;
  for (const std::string_view friendly :
       {"Home", "ReaderHub", "Library", "Settings", "SettingsList", "KeyboardEntry"}) {
    if (activityName == friendly) return Screen::SyncFriendly;
  }
  for (const std::string_view reader : {"EpubReader", "XtcReader"}) {
    if (activityName.substr(0, reader.size()) == reader) return Screen::Reading;
  }
  for (const std::string_view bookScreen :
       {"ClipSelection", "DictionaryDefinition", "DictionaryWordSelect", "FootnotePopup", "TextSettings", "QrDisplay",
        "LinkQr", "PositionQuestion"}) {
    if (activityName == bookScreen) return Screen::Reading;
  }
  for (const std::string_view offline :
       {"FileBrowser", "BmpViewer", "About", "ButtonRemap", "ClearCache", "HomeButtonSettings", "KeyboardLayouts",
        "LanguageSelect", "StatusBarSettings", "TapZonesSettings", "TimezonePicker"}) {
    if (activityName == offline) return Screen::Offline;
  }
  if (activityName == "UsbDrive") return Screen::UsbDrive;
  return Screen::Busy;
}

bool passStops(const Screen front, const uint32_t passBook, const uint32_t openedBook) {
  if (passBook != 0 && passBook != openedBook) return true;
  if (front == Screen::Reading) return passBook == 0;
  return front != Screen::SyncFriendly;
}

}  // namespace readerhub
