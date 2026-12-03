#pragma once
#include <FreeInkUI.h>
#include <FreeInkUIIcon.h>
#include <Icon.h>

#include "WifiPolicy.h"

// The radio's state in a header, as reader-kobo's indicator: the signal level when connected (full when unknown),
// a searching glyph when on and not connected, crossed out when off.
namespace readerhub {

const freeink::Icon& wifiIcon(Radio radio, int level);

// Its place in the header's status strip, left of the battery and its label. header: as fui::header() gets it, after
// applyHeaderStatus() and headerBand(); band: headerBand()'s. Assumes applyHeaderStatus()'s layout: the battery shown
// (showBattery) at the right end of the strip (batteryLeft false), the clock, if any, at its left end.
freeink::ui::Rect wifiIndicatorRect(const freeink::ui::DrawTarget& target, const freeink::ui::Rect& band,
                                    const freeink::ui::HeaderProps& header);

// The radio's current state there, drawn after fui::header(), not touchable: a header's one hook.
void drawWifiIndicator(freeink::ui::DrawTarget& target, const freeink::ui::Rect& band,
                       const freeink::ui::HeaderProps& header);

}  // namespace readerhub
