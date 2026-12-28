#pragma once
#include <CrossPointPosition.h>

#include <memory>
#include <optional>
#include <string>

#include "ReaderHooks.h"

class GfxRenderer;
class Section;

namespace readerhub {

// The sync of the open book, asked from the menu entry or started by a wake, up to its notice or question. The wake's
// shows no notice. A member of the reader, so it goes with the book. Main task, except draw().
class BookSync {
 public:
  void ask() { wanted = true; }
  // The reader is loading this book.
  void opened(const std::string& path);
  // There is something for step() to do.
  bool due() const;
  // True when the notice just ran out: redraw.
  bool expire();
  // The pass's result as a notice, unless a wake asked for it. Under the render lock.
  void tellResult() {
    if (!quiet) say(bookSyncResult());
  }
  // Render task, where the reader draws its other notices: the framebuffer holds this page. saved: progress.bin
  // holds it too.
  void draw(const GfxRenderer& renderer, int spine, int page, bool saved);

  struct Step {
    bool redraw = false;
    std::optional<Received> question;  // to ask over the page, which carries no notice anymore
  };
  // Under the render lock, with no jump or page turn waiting. here: the page of `section`. Nothing happens until
  // that page is the one drawn: queueing it, or a new pass, would lose a received position not shown yet.
  Step step(const std::shared_ptr<Epub>& epub, const Section& section, int spine, const CrossPointPosition& here);

 private:
  void say(std::string text);

  bool wanted = false;  // chosen in the menu, not started
  bool wake = false;    // the wake sync, not started
  bool asked = false;   // started, its result not handled
  bool quiet = false;   // the sync started last was the wake's
  std::optional<Received> found;
  std::string notice;
  unsigned long noticeAt = 0;
  bool noticeOnScreen = false;
  int shownSpine = -1;
  int shownPage = -1;
  bool shownSaved = false;
};

}  // namespace readerhub
