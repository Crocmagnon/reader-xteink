"""Compile the production EPUB progress load/save with storage stubs."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/activities/reader/EpubReaderActivity.cpp").read_text()
header = (ROOT / "src/activities/reader/EpubReaderActivity.h").read_text()


def between(start, end, text=source):
    return start + text.split(start, 1)[1].split(end, 1)[0]


load = between("  bool progressLoaded = false;", "  // A finished book reopens on its last page.")
save = between("bool EpubReaderActivity::saveProgress(", "void EpubReaderActivity::rememberCurrentContentOffset(")
save_after_render = between("  bool pageSaved = true;", "  showPendingSyncSaveError();")
jump_to_position = between("void EpubReaderActivity::jumpToPosition(", "ChapterPosition EpubReaderActivity::chapterPosition(")

place_at_offset = between("    if (offsetJump.has_value()) {\n      if (const auto offsetPage", "    pendingOffsetJump.reset();")
defers_extension = between("        if (section->isPartial() &&\n            (anchorJump", '          LOG_DBG("ERS", "Partial covers')
clear_reposition = between("void EpubReaderActivity::clearDeferredReposition() {", "bool EpubReaderActivity::saveProgress(")
pending_landing = between("  struct PendingLanding {", "  std::optional<PendingLanding> pendingLanding;", header)
load_failed = between("      LOG_ERR(\"ERS\", \"Failed to load page from SD", "      if (giveUp) {")

harness = r"""
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#define LOG_ERR(...) ((void)0)
#define LOG_INF(...) ((void)0)
#define LOG_DBG(...) ((void)0)
struct HalFile {
  std::string data;
  int read(void* out, size_t size) {
    const size_t count = std::min(size, data.size());
    std::memcpy(out, data.data(), count);
    return static_cast<int>(count);
  }
};
struct FakeStorage {
  std::optional<std::string> file;
  bool cardFails = false;
  // A card error looks the same as a missing file, as on the device.
  bool exists(const char*) const { return file && !cardFails; }
  bool openFileForRead(const char*, const std::string&, HalFile& out) const {
    if (!file || cardFails) return false;
    out.data = *file;
    return true;
  }
} Storage;
struct Epub {
  int textSpine = 0;
  std::string getCachePath() const { return "/cache"; }
  std::string getPath() const { return "/book.epub"; }
  int getSpineItemsCount() const { return 5; }
  int getSpineIndexForTextReference() const { return textSpine; }
};
std::string saved(int spine, int page, int pages = 0) {
  return std::string{static_cast<char>(spine), 0, static_cast<char>(page), 0, static_cast<char>(pages), 0};
}
namespace EpubReaderUtils {
bool saveProgress(const Epub&, int spine, int page, int pages, std::optional<uint32_t>) {
  if (Storage.cardFails) return false;
  Storage.file = saved(spine, page, pages);
  return true;
}
}  // namespace EpubReaderUtils
struct Section {
  int currentPage = 0;
  int pageCount = 10;
  int estimatedTotalPages() const { return pageCount; }
  std::optional<uint32_t> getVisibleTextOffsetForPage(uint16_t) const { return std::nullopt; }
  bool resolves = true;
  bool partial = false;
  bool isPartial() const { return partial; }
  std::optional<uint16_t> getPageForAnchor(const std::string& anchor) const {
    return anchor == "built" ? std::optional<uint16_t>(1) : std::nullopt;
  }
  std::optional<uint16_t> getPageForVisibleTextOffset(uint32_t offset) const {
    return resolves ? std::optional<uint16_t>(offset / 10) : std::nullopt;
  }
  void abandonBuild() {}
  void clearCache() {}
};
namespace readerhub {
struct Jump {
  int spine;
  uint32_t offset;
};
struct PendingJump {
  Jump jump;
  int64_t rev;
};
std::optional<PendingJump> pendingJump;
std::optional<PendingJump> jumpToApply(const std::shared_ptr<Epub>&, bool) { return std::exchange(pendingJump, std::nullopt); }
bool unplaced = false;
bool isUnplaced(const std::string&) { return unplaced; }
int64_t landedRev = 0;
int landings = 0;
void positionLanded(const std::shared_ptr<Epub>&, int64_t rev) {
  landedRev = rev;
  ++landings;
}
}  // namespace readerhub
struct EpubReaderActivity {
  std::shared_ptr<Epub> epub = std::make_shared<Epub>();
  std::unique_ptr<Section> section;
  int currentSpineIndex = 0;
  int nextPageNumber = 0;
  int cachedSpineIndex = 0;
  int cachedChapterTotalPageCount = 0;
  std::optional<uint32_t> cachedVisibleTextOffset;
  std::optional<uint32_t> currentPageVisibleOffset;
  std::optional<uint32_t> pendingOffsetJump;
  std::optional<uint16_t> pendingPageJump;
  std::string pendingAnchor;
  bool pendingPercentJump = false;
  bool bookFinished = false;
""" + pending_landing + r"""\
  std::optional<PendingLanding> pendingLanding;
  void jumpToPosition(const readerhub::PendingJump& to);
  int fallbackSpineIndex = -1;
  int lastSavedSpineIndex = -1;
  int lastSavedPage = -1;
  int lastSavedPageCount = -1;
  bool lastSavedAtEnd = false;
  bool automaticPageTurnActive = false;
  int pageLoadRetryCount = 0;
  static constexpr int MAX_PAGE_LOAD_RETRIES = 3;
  bool onLastPageOfBook() const { return currentSpineIndex == 4 && section->currentPage == 9; }
  bool saveProgress(int spineIndex, int currentPage, int pageCount);
  void clearDeferredReposition();
  void load() {
""" + load + r"""
  }
  // renderBook(): a new chapter layout, placed by the offset jump, then by a percent jump.
  void layout(bool resolves = true) {
    section = std::make_unique<Section>();
    section->resolves = resolves;
    section->currentPage = nextPageNumber;
    const bool explicitOffsetJump = pendingOffsetJump.has_value();
    const std::optional<uint32_t> offsetJump = pendingOffsetJump;
""" + place_at_offset + r"""
    pendingOffsetJump.reset();
    if (pendingPercentJump) section->currentPage = 1;
    pendingPercentJump = false;
  }
  void paint() {
    if (!section) layout();
    const int estimatedTotalPages = section->estimatedTotalPages();
""" + save_after_render + r"""
  }
  static constexpr int PARTIAL_REBUILD_START_MARGIN = 15;
  bool defers([[maybe_unused]] bool anchorJump, [[maybe_unused]] bool explicitOffsetJump,
              [[maybe_unused]] std::optional<uint32_t> offsetJump, int target) {
""" + defers_extension + r"""
      return true;
    }
    return false;
  }
  void failPageLoad() {
""" + load_failed + r"""
    (void)giveUp;
  }
  void show(int spine, int page) {
    currentSpineIndex = spine;
    section->currentPage = page;
    paint();
  }
};
""" + save + clear_reposition + jump_to_position + r"""
// The card recovers between loading the book and painting its first page.
EpubReaderActivity open(int textSpine, bool loadFails = false) {
  EpubReaderActivity reader;
  reader.epub->textSpine = textSpine;
  Storage.cardFails = loadFails;
  reader.load();
  Storage.cardFails = false;
  reader.paint();
  return reader;
}
bool at(const EpubReaderActivity& reader, int spine, int page) {
  return reader.currentSpineIndex == spine && reader.section->currentPage == page;
}
void check(const int textSpine) {
  const std::string deep = saved(3, 7, 10);

  // A new book opens at its text and saves that.
  Storage.file.reset();
  assert(at(open(textSpine), textSpine, 0));
  assert(Storage.file == saved(textSpine, 0, 10));

  // reader-hub: the start is not saved while the position read here cannot be shown, until the reader moves.
  Storage.file.reset();
  readerhub::unplaced = true;
  EpubReaderActivity lost = open(textSpine);
  assert(at(lost, textSpine, 0) && !Storage.file);
  lost.show(textSpine, 1);
  assert(Storage.file == saved(textSpine, 1, 10));
  lost.show(textSpine, 0);
  assert(Storage.file == saved(textSpine, 0, 10));
  readerhub::unplaced = false;

  // Every accepted size is restored; paging back to the opening page is saved.
  for (const size_t size : {4, 6, 10}) {
    Storage.file = deep;
    Storage.file->resize(size);
    auto reader = open(textSpine);
    assert(at(reader, 3, 7));
    reader.show(textSpine, 0);
    assert(Storage.file == saved(textSpine, 0, 10));
  }

  // A card error on open keeps the saved position, and the next open finds it.
  Storage.file = deep;
  auto reader = open(textSpine, true);
  assert(at(reader, textSpine, 0));
  reader.section->pageCount = 12;  // the chapter total grows while it is laid out
  reader.paint();
  assert(reader.saveProgress(textSpine, 0, 12));  // a sync started here goes ahead
  assert(Storage.file == deep);
  assert(at(open(textSpine), 3, 7));

  // Any move saves again, including going back to the opening page.
  reader = open(textSpine, true);
  reader.show(textSpine, 1);
  assert(Storage.file == saved(textSpine, 1, 10));
  reader.show(textSpine, 0);
  assert(Storage.file == saved(textSpine, 0, 10));
  Storage.file = deep;
  reader = open(textSpine, true);
  reader.show(textSpine + 1, 0);
  assert(Storage.file == saved(textSpine + 1, 0, 10));
  Storage.file = deep;
  reader = open(textSpine, true);
  reader.show(4, 9);
  assert(Storage.file == saved(5, 0));

  // A failed save does not count as knowing the position.
  Storage.file = deep;
  reader = open(textSpine, true);
  Storage.cardFails = true;
  reader.show(textSpine, 1);
  Storage.cardFails = false;
  assert(reader.saveProgress(textSpine, 0, 10));
  assert(Storage.file == deep);

  // Deleting the cache removes the file, so the position is saved again.
  Storage.file.reset();
  assert(reader.saveProgress(textSpine, 0, 10));
  assert(Storage.file == saved(textSpine, 0, 10));

  // A file of the wrong size is kept on open and replaced after a move.
  Storage.file = "x";
  reader = open(textSpine);
  assert(at(reader, textSpine, 0) && Storage.file == "x");
  reader.show(textSpine, 2);
  assert(Storage.file == saved(textSpine, 2, 10));

  // A reader-hub position is saved even when the local one could not be read, then adopted, once.
  Storage.file = deep;
  readerhub::landings = 0;
  readerhub::pendingJump = readerhub::PendingJump{{textSpine, 42}, 7};
  reader = open(textSpine, true);
  assert(at(reader, textSpine, 4) && !reader.pendingOffsetJump);
  assert(Storage.file == saved(textSpine, 4, 10));
  assert(readerhub::landings == 1 && readerhub::landedRev == 7);
  reader.show(textSpine, 1);
  assert(readerhub::landings == 1);

  // A jump drops whatever else was waiting to move the reader.
  reader.pendingPageJump = 9;
  reader.pendingAnchor = "a";
  reader.pendingPercentJump = reader.bookFinished = true;
  reader.jumpToPosition({{3, 42}, 8});
  assert(!reader.section && !reader.pendingPageJump && reader.pendingAnchor.empty());
  assert(!reader.pendingPercentJump && !reader.bookFinished);

  // A failed save leaves the position pending; the next save adopts it.
  Storage.cardFails = true;
  reader.paint();
  assert(readerhub::landings == 1 && reader.pendingLanding);
  Storage.cardFails = false;
  reader.paint();
  assert(readerhub::landings == 2 && readerhub::landedRev == 8 && !reader.pendingLanding);

  // A page already saved counts as saved.
  reader.jumpToPosition({{3, 42}, 9});
  reader.paint();
  assert(readerhub::landings == 3 && readerhub::landedRev == 9);

  // The same page number in another chapter drops it.
  reader.jumpToPosition({{1, 42}, 10});
  Storage.cardFails = true;
  reader.paint();
  Storage.cardFails = false;
  reader.show(2, 4);
  assert(readerhub::landings == 3 && !reader.pendingLanding);

  // So does an offset the layout does not have, and the retry of a failed page load.
  reader.jumpToPosition({{3, 42}, 11});
  reader.layout(false);
  reader.paint();
  assert(readerhub::landings == 3 && !reader.pendingLanding);
  reader.jumpToPosition({{3, 42}, 12});
  reader.layout();
  reader.failPageLoad();
  reader.paint();
  assert(at(reader, 3, 0) && readerhub::landings == 3 && !reader.pendingLanding);

  // The first layout fails, then a percent jump in the same chapter: another page, not adopted.
  reader.jumpToPosition({{3, 42}, 13});
  reader.clearDeferredReposition();
  reader.pendingPercentJump = true;
  reader.paint();
  assert(at(reader, 3, 1) && readerhub::landings == 3 && !reader.pendingLanding);

  // The first layout fails, then a jump to another chapter: it opens there, not at the received offset.
  reader.jumpToPosition({{3, 42}, 14});
  reader.clearDeferredReposition();
  reader.currentSpineIndex = 1;
  reader.nextPageNumber = 0;
  reader.paint();
  assert(at(reader, 1, 0) && readerhub::landings == 3 && !reader.pendingLanding);

  // A partial layout is resumed up to an explicit offset it lacks, whatever page 0 says.
  reader.section->partial = true;
  reader.section->pageCount = 64;
  assert(reader.defers(false, false, std::nullopt, 0));
  assert(!reader.defers(false, false, std::nullopt, 60));
  assert(reader.defers(false, true, 620, 60));
  reader.section->resolves = false;
  assert(!reader.defers(false, true, 620, 0));
  reader.pendingAnchor = "built";
  assert(reader.defers(true, false, std::nullopt, 0));
  reader.pendingAnchor = "later";
  assert(!reader.defers(true, false, std::nullopt, 0));
}
int main() {
  check(0);
  check(2);
}
"""

with tempfile.TemporaryDirectory(prefix="epub-saved-page-") as directory:
    path = Path(directory)
    (path / "test.cpp").write_text(harness)
    subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                    str(path / "test.cpp"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
print("EPUB saved page tests passed")
