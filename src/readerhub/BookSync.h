#pragma once
#include <CrossPointPosition.h>

#include <memory>
#include <optional>
#include <string>

#include "ReaderHooks.h"

class GfxRenderer;
class Section;

namespace readerhub {

// The sync of the open book, asked from the menu entry or started by opening it (a wake included), up to its notice or
// question. A member of the reader, so it goes with the book. Main task, except draw().
class BookSync {
 public:
  void ask() { wanted = true; }
  // The reader is loading this book.
  void opened(const std::string& path);
  // There is something for step() to do.
  bool due() const;
  // True when the notice just ran out: redraw. "Syncing" lasts as long as the sync.
  bool expire();
  // The pass's result as a notice. Under the render lock.
  void tellResult() { say(bookSyncResult()); }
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

  bool wanted = false;              // chosen in the menu, not started
  Opening pending = Opening::None;  // its own sync, not started
  bool interrupted = false;         // a sync was running as the book opened
  bool asked = false;               // started, its result not handled
  std::optional<Received> found;
  std::string notice;
  unsigned long noticeAt = 0;
  bool noticeOnScreen = false;
  int shownSpine = -1;
  int shownPage = -1;
  bool shownSaved = false;
};

}  // namespace readerhub
