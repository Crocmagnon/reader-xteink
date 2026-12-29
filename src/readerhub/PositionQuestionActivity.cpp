#include "PositionQuestionActivity.h"

#include <CrossPointPosition.h>
#include <Epub.h>
#include <Epub/Section.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>

#include "Place.h"
#include "activities/reader/ReaderUtils.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

// "Here: <chapter>, page 12/40 (31 %)", the chapter's title cut so it stays on the dialog's first line.
std::string placeLine(const GfxRenderer& renderer, const char* format, std::string chapter, const int page,
                      const int pageCount, const int percent) {
  char line[256];
  if (!chapter.empty()) {
    // OptionPopup's content width.
    const auto& metrics = UITheme::getInstance().getMetrics();
    const int width = UITheme::getInstance().getScreenSafeArea(renderer, true, false).width;
    const int content =
        std::min(width * 3 / 4, width - metrics.optionPopupDialogSideMargin * 2) - metrics.optionPopupInnerPadding * 2;
    const int font = uiScaleSpec().bodyFontId;
    snprintf(line, sizeof(line), format, ",");  // what shares the line with the title
    chapter = renderer.truncatedText(font, chapter.c_str(), content - renderer.getTextWidth(font, line));
  }
  snprintf(line, sizeof(line), format, placeText(chapter, tr(STR_RH_PAGE_OF), page, pageCount, percent).c_str());
  return line;
}

std::string chapterTitle(const Epub& epub, const int tocIndex) {
  return tocIndex < 0 ? std::string() : epub.getTocItem(tocIndex).title;
}

}  // namespace

std::unique_ptr<Activity> makePositionQuestion(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                               const std::shared_ptr<Epub>& epub, const Section& section,
                                               const int spine, const int percent, const ReaderRenderSpec& spec,
                                               const Received& received) {
  const std::string here =
      placeLine(renderer, tr(STR_RH_HERE), chapterTitle(*epub, section.getTocIndexForPage(section.currentPage)),
                section.currentPage + 1, section.estimatedTotalPages(), percent);

  const Jump& jump = received.to.jump;
  int tocIndex = epub->getTocIndexForSpineIndex(jump.spine);
  int page = 0;
  int pageCount = 0;
  const auto locate = [&](const Section& laidOut) {
    if (laidOut.isPartial() || laidOut.isBuilding()) return;
    const auto found = laidOut.getPageForVisibleTextOffset(jump.offset);
    if (!found) return;
    page = *found + 1;
    pageCount = laidOut.pageCount;
    tocIndex = laidOut.getTocIndexForPage(*found);
  };
  if (jump.spine == spine) {
    locate(section);
  } else {
    Section other(epub, jump.spine, renderer);
    if (other.loadSectionFile(spec)) locate(other);
  }
  const int receivedPercent = std::clamp(
      static_cast<int>(epub->calculateProgress(jump.spine, static_cast<float>(received.fraction)) * 100.0f + 0.5f), 0,
      100);
  std::string there =
      placeLine(renderer, tr(STR_RH_RECEIVED), chapterTitle(*epub, tocIndex), page, pageCount, receivedPercent);

  auto question = makeUniqueNoThrow<PositionQuestionActivity>(renderer, mappedInput, here, std::move(there));
  if (!question) LOG_ERR(TAG, "OOM: PositionQuestionActivity");
  return question;
}

bool answerPosition(const std::shared_ptr<Epub>& epub, const ActivityResult& result, const CrossPointPosition& here,
                    const int64_t rev) {
  const auto* answer = std::get_if<PositionAnswer>(&result.data);
  if (result.isCancelled || !answer) {
    LOG_INF(TAG, "received position, rev %lld: dismissed", static_cast<long long>(rev));
    forgetReceived();
    return false;
  }
  LOG_INF(TAG, "received position, rev %lld: %s", static_cast<long long>(rev), answer->go ? "go there" : "stay here");
  if (answer->go) return true;
  stayHere(epub, here, rev);
  return false;
}

void PositionQuestionActivity::onEnter() {
  Activity::onEnter();
  const char* const options[] = {tr(STR_RH_STAY), tr(STR_RH_GO)};
  popup.showMessage(
      tr(STR_RH_NEWER_POSITION), received.c_str(), options, 2, 0,
      [this](const int chosen) {
        answered = true;
        setResult(PositionAnswer{chosen == 1});
      },
      here.c_str());
  requestUpdate();
}

void PositionQuestionActivity::onExit() {
  if (pageStored) renderer.discardStoredBwBuffer();
  Activity::onExit();
}

bool PositionQuestionActivity::inputUnderWay() const {
  int x = 0;
  int y = 0;
  if (mappedInput.isScreenTouchHeld(x, y) || mappedInput.wasScreenTouchReleased()) return true;
  using Button = MappedInputManager::Button;
  constexpr Button buttons[] = {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down};
  return std::any_of(std::begin(buttons), std::end(buttons), [this](const Button button) {
    return mappedInput.isPressed(button) || mappedInput.wasReleased(button);
  });
}

void PositionQuestionActivity::loop() {
  // Only input started once the question is on screen may answer it: a finger or a button already down, or
  // touched during the refresh, was meant for the page.
  if (!listening) {
    listening = shown && !inputUnderWay();
    return;
  }
  popup.handleInput(mappedInput, [this] { requestUpdate(); });
  if (popup.isActive()) return;
  if (!answered) {
    ActivityResult cancelled;
    cancelled.isCancelled = true;
    setResult(std::move(cancelled));
  }
  finish();
}

void PositionQuestionActivity::render(RenderLock&&) {
  // Keeps the page under the dialog: the light panel, opened from here, paints over both.
  if (pageStored) renderer.restoreBwBuffer(/*resyncPanelBaseline=*/false);
  pageStored = renderer.storeBwBuffer();
  // Over an antialiased page, the refresh would otherwise be a flashing one.
  const ReaderUtils::ReaderRefreshScope readerRefresh;
  popup.processRender(renderer, mappedInput);
  shown = true;
}

}  // namespace readerhub
