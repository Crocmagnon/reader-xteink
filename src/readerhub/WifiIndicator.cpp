#include "WifiIndicator.h"

#include "WifiManager.h"
#include "wifiIcons.h"

namespace readerhub {

namespace {
constexpr int16_t SIZE = 20;  // the icons' (wifiIcons.manifest) and the status strip's height
constexpr int16_t GAP = 6;    // to the battery's label
}  // namespace

const freeink::Icon& wifiIcon(const Radio radio, const int level) {
  switch (radio) {
    case Radio::Off:
      return icon_wifi_off_20;
    case Radio::On:
      return icon_wifi_searching_20;
    case Radio::Connected:
      break;
  }
  if (level == 1) return icon_wifi_low_20;
  if (level == 2) return icon_wifi_high_20;
  return icon_wifi_full_20;
}

freeink::ui::Rect wifiIndicatorRect(const freeink::ui::DrawTarget& target, const freeink::ui::Rect& band,
                                    const freeink::ui::HeaderProps& header) {
  // The battery's place as fui::header() computes it (freeink-sdk's header.h): check it again when the SDK changes.
  const freeink::ui::HeaderStatusProps& status = header.status;
  const int16_t sidePad = header.sidePadding < 0 ? 6 : header.sidePadding;
  const int16_t inset = status.edgeInset < 0 ? sidePad : status.edgeInset;
  int reserve = status.battery.glyphWidth + 2;
  if (status.battery.label)
    reserve += status.battery.gap +
               target.measureText(status.battery.text.font, status.battery.label, status.battery.text).width;
  const int batteryX = band.right() - inset - reserve;
  return freeink::ui::Rect{static_cast<int16_t>(batteryX - GAP - SIZE),
                           static_cast<int16_t>(band.y + (status.stripHeight - SIZE) / 2), SIZE, SIZE};
}

void drawWifiIndicator(freeink::ui::DrawTarget& target, const freeink::ui::Rect& band,
                       const freeink::ui::HeaderProps& header) {
  target.bitmap(wifiIndicatorRect(target, band, header),
                freeink::ui::bitmapFromIcon(wifiIcon(wifi::radio(), wifi::level())), freeink::ui::BitmapMode::Center);
}

}  // namespace readerhub
