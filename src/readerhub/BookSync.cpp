#include "BookSync.h"

#include <Epub/Section.h>
#include <I18n.h>

#include <utility>

#include "Band.h"
#include "SyncWorker.h"
#include "activities/RenderLock.h"
#include "activities/reader/ReaderUtils.h"

namespace readerhub {
namespace {

bool onPage(const Section& section, const int spine, const Jump& jump) {
  return spine == jump.spine &&
         section.getPageForVisibleTextOffset(jump.offset) == std::optional<uint16_t>(section.currentPage);
}

}  // namespace

void BookSync::opened(const std::string& path) {
  pending = takeOpening(path);
  interrupted = worker::running();
}

bool BookSync::due() const { return wanted || ((pending != Opening::None || asked) && !worker::running()); }

bool BookSync::expire() {
  if (notice.empty() || millis() - noticeAt < ReaderUtils::BOOKMARK_MESSAGE_DURATION_MS) return false;
  if (asked) return false;
  RenderLock lock(RenderLock::Mode::Try);  // draw() reads the notice
  if (!lock.ownsLock()) return false;
  notice.clear();
  return true;
}

void BookSync::draw(const GfxRenderer& renderer, const int spine, const int page, const bool saved) {
  shownSpine = spine;
  shownPage = page;
  shownSaved = saved;
  noticeOnScreen = !notice.empty();
  if (!noticeOnScreen) return;
  drawBand(renderer, notice.c_str());
  const ReaderUtils::ReaderRefreshScope readerRefresh;
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void BookSync::say(std::string text) {
  notice = std::move(text);
  noticeAt = millis();
}

BookSync::Step BookSync::step(const std::shared_ptr<Epub>& epub, const Section& section, const int spine,
                              const CrossPointPosition& here) {
  if (spine != shownSpine || section.currentPage != shownPage) return {};
  if (wanted) {
    wanted = false;
    pending = Opening::None;
    asked = true;
    found.reset();
    syncFromBook(epub, &section, here);
    say(tr(STR_RH_SYNCING));
    return {true, std::nullopt};
  }
  if (worker::running()) return {};
  if (pending != Opening::None) {
    // The page is not queued: it was at sleep, or at the last closing.
    if (!syncOnOpening(std::exchange(pending, Opening::None), interrupted)) return {};
    asked = true;
    found.reset();
    say(tr(STR_RH_SYNCING));
    return {true, std::nullopt};
  }
  if (!asked) return {};
  if (!found) found = receivedPosition(epub);
  if (found && !onPage(section, spine, found->to.jump)) {
    // The question is drawn over the page: the notice leaves the screen first.
    if (!notice.empty()) {
      notice.clear();
      return {true, std::nullopt};
    }
    if (noticeOnScreen) return {};
    asked = false;
    return {false, std::exchange(found, std::nullopt)};
  }
  // Nothing to ask: it is the page shown. Unsaved, it stays for a later sync to bring back.
  if (found && shownSaved) positionLanded(epub, found->to.rev);
  found.reset();
  asked = false;
  say(bookSyncResult());
  return {true, std::nullopt};
}

}  // namespace readerhub
