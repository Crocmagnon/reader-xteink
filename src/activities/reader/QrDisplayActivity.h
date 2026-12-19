#pragma once
#include <I18n.h>

#include <string>
#include <utility>

#include "activities/Activity.h"

class QrDisplayActivity final : public Activity {
 public:
  // caption: drawn under the code, truncated to the screen width; nothing when empty.
  explicit QrDisplayActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& textPayload,
                             std::string caption = "", StrId title = StrId::STR_DISPLAY_QR)
      : Activity("QrDisplay", renderer, mappedInput),
        textPayload(textPayload),
        caption(std::move(caption)),
        title(title) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  std::string textPayload;
  std::string caption;
  StrId title;
};
