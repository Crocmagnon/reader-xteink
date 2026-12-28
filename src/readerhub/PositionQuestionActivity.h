#pragma once
#include <Epub/ReaderRenderSpec.h>

#include <atomic>
#include <memory>
#include <string>

#include "ReaderHooks.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"

class Epub;
class Section;

namespace readerhub {

// Asks over the page shown whether to go to the position received. Result: PositionAnswer, or cancelled when
// dismissed.
class PositionQuestionActivity final : public Activity {
 public:
  PositionQuestionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string here,
                           std::string received)
      : Activity("PositionQuestion", renderer, mappedInput), here(std::move(here)), received(std::move(received)) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  bool inputUnderWay() const;

  const std::string here;
  const std::string received;
  OptionPopup popup;
  bool answered = false;
  bool pageStored = false;
  std::atomic<bool> shown{false};  // render task: the first refresh is over
  bool listening = false;
};

// The question about `received`, over the page of `section` (spine item `spine`, `percent` the status bar's).
// Another chapter's page number is read from its section file, when complete for `spec`: nothing is laid out.
// Under the render lock. Null when out of memory.
std::unique_ptr<Activity> makePositionQuestion(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                               const std::shared_ptr<Epub>& epub, const Section& section, int spine,
                                               int percent, const ReaderRenderSpec& spec, const Received& received);

// The answer, logged and applied, except the jump: true when the reader is to go to the position.
bool answerPosition(const std::shared_ptr<Epub>& epub, const ActivityResult& result, const CrossPointPosition& here,
                    int64_t rev);

}  // namespace readerhub
