#pragma once
#include <I18n.h>

#include <string>
#include <utility>

#include "activities/Activity.h"

// Finishes with a cancelled result on Back (button or header arrow), with none on a tap or Confirm.
class QrDisplayActivity final : public Activity {
 public:
  // caption: drawn under the code, wrapped on up to three lines; nothing when empty.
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
