#pragma once

class GfxRenderer;

namespace readerhub {

// The band's text and box into the framebuffer, in the current orientation; in a gray overlay mask, its box zeroed.
// No refresh.
void drawBand(const GfxRenderer& renderer, const char* text);

}  // namespace readerhub
