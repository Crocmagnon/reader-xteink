"""Compile the production EPUB progress load/save with storage stubs."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/activities/reader/EpubReaderActivity.cpp").read_text()


def between(start, end):
    return start + source.split(start, 1)[1].split(end, 1)[0]


load = between("  bool progressLoaded = false;", "  // A finished book reopens on its last page.")
save = between("bool EpubReaderActivity::saveProgress(", "void EpubReaderActivity::rememberCurrentContentOffset(")
save_after_render = between("  bool pageSaved = true;", "  showPendingSyncSaveError();")
jump_to_position = between("void EpubReaderActivity::jumpToPosition(", "ChapterPosition EpubReaderActivity::chapterPosition(")

place_at_offset = between("    if (offsetJump.has_value()) {\n      if (const auto offsetPage", "    pendingOffsetJump.reset();")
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
  std::optional<uint16_t> offsetPage;
  std::optional<uint16_t> getPageForVisibleTextOffset(uint32_t) const { return offsetPage; }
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
std::optional<PendingJump> jumpToApply(const std::shared_ptr<Epub>&) { return std::exchange(pendingJump, std::nullopt); }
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
  struct PendingLanding {
    int spine;
    int64_t rev;
  };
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
  void clearDeferredReposition() { pendingOffsetJump.reset(); }
  void load() {
""" + load + r"""
  }
  void paint() {
    if (!section) {
      section = std::make_unique<Section>();
      section->currentPage = nextPageNumber;
    }
    const int estimatedTotalPages = section->estimatedTotalPages();
""" + save_after_render + r"""
  }
  // renderBook()'s handling of an offset jump, on a new chapter layout.
  void place(std::optional<uint32_t> offsetJump, bool explicitOffsetJump, std::optional<uint16_t> found) {
    section = std::make_unique<Section>();
    section->offsetPage = found;
""" + place_at_offset + r"""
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
""" + save + jump_to_position + r"""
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
  assert(at(reader, textSpine, 0) && reader.pendingOffsetJump == 42);
  assert(Storage.file == saved(textSpine, 0, 10));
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
  reader.pendingLanding = EpubReaderActivity::PendingLanding{3, 9};
  reader.paint();
  assert(readerhub::landings == 3 && readerhub::landedRev == 9);

  // A page of another chapter shown first drops it.
  reader.jumpToPosition({{1, 42}, 10});
  Storage.cardFails = true;
  reader.paint();
  Storage.cardFails = false;
  reader.show(2, 0);
  assert(readerhub::landings == 3 && !reader.pendingLanding);

  // Only the page at the received offset counts: one not found, or lost to a failed page load, drops it.
  reader.jumpToPosition({{3, 42}, 11});
  reader.place(42, true, 6);
  assert(reader.section->currentPage == 6 && reader.pendingLanding);
  reader.place(42, false, std::nullopt);  // the saved offset of an ordinary opening
  assert(reader.pendingLanding);
  reader.place(42, true, std::nullopt);
  assert(!reader.pendingLanding);
  reader.jumpToPosition({{3, 42}, 12});
  reader.place(42, true, 6);
  reader.failPageLoad();
  assert(!reader.section && !reader.pendingLanding);
  reader.paint();
  assert(readerhub::landings == 3);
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
