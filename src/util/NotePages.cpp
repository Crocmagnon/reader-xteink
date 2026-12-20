#include "NotePages.h"

#include <Arduino.h>
#include <Epub.h>
#include <Epub/parsers/ChapterHtmlSlimParser.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "CrossPointSettings.h"

namespace {

// The note's XHTML staged here for the file-driven parser; removed after the parse.
constexpr const char* TMP_NOTE_PATH = "/.crosspoint/notehtml.tmp";

// Same gate as the dictionary's styled definitions: the parser's working set plus layout headroom on entry, room for
// the next page's SD-font scratch while retaining pages.
constexpr size_t MIN_NOTE_FREE_HEAP = 64 * 1024;
constexpr size_t MIN_NOTE_MAX_ALLOC = 40 * 1024;
constexpr size_t MIN_NOTE_RETAIN_HEAP = 40 * 1024;
constexpr size_t MIN_NOTE_RETAIN_ALLOC = 32 * 1024;

constexpr size_t MAX_NOTE_PAGES = 64;
constexpr size_t MAX_NOTE_PAGE_ELEMENTS = 512;

}  // namespace

const char* notePagesStatusName(const NotePagesStatus status) {
  switch (status) {
    case NotePagesStatus::Ok:
      return "Ok";
    case NotePagesStatus::LowMemory:
      return "LowMemory";
    case NotePagesStatus::LayoutFailed:
      return "LayoutFailed";
    case NotePagesStatus::Empty:
      return "Empty";
  }
  return "?";
}

std::string noteImageBasePath(const std::string& cachePath, const std::string& imageKey) {
  return cachePath + "/img_note_" + imageKey + "_";
}

NotePagesStatus buildNotePages(GfxRenderer& renderer, const std::shared_ptr<Epub>& epub, std::string&& xhtml,
                               const std::string& noteFileHref, const std::string& imageKey,
                               const uint16_t viewportWidth, const uint16_t viewportHeight,
                               std::vector<std::unique_ptr<Page>>& pagesOut) {
  pagesOut.clear();
  {
    HalFile tmp = Storage.open(TMP_NOTE_PATH, O_WRITE | O_CREAT | O_TRUNC);
    if (!tmp) {
      LOG_ERR("NOTE", "Cannot create %s", TMP_NOTE_PATH);
      return NotePagesStatus::LayoutFailed;
    }
    if (tmp.write(xhtml.data(), xhtml.size()) != xhtml.size()) {
      LOG_ERR("NOTE", "Short write to %s", TMP_NOTE_PATH);
      tmp.close();
      Storage.remove(TMP_NOTE_PATH);
      return NotePagesStatus::LayoutFailed;
    }
    std::string().swap(xhtml);
  }  // closed before the parser reopens the same path

  // Checked once the note string is released: it held its reserve until now.
  if (ESP.getFreeHeap() < MIN_NOTE_FREE_HEAP || ESP.getMaxAllocHeap() < MIN_NOTE_MAX_ALLOC) {
    LOG_ERR("NOTE", "Low heap for note layout (%u free, %u max block)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    Storage.remove(TMP_NOTE_PATH);
    return NotePagesStatus::LowMemory;
  }

  // One fixed allocation; the pages must outlive the parser.
  pagesOut.reserve(MAX_NOTE_PAGES);

  const size_t slash = noteFileHref.find_last_of('/');
  const std::string contentBase = slash == std::string::npos ? std::string() : noteFileHref.substr(0, slash + 1);
  const std::string imageBasePath = epub ? noteImageBasePath(epub->getCachePath(), imageKey) : std::string();

  bool ok = false;
  bool lowMemory = false;
  const char* limitReason = nullptr;
  size_t retainedElements = 0;
  {
    const std::string tmpPath = TMP_NOTE_PATH;  // the parser stores a reference
    // Heap-allocated as Section does: the parser object is too large for the stack.
    std::unique_ptr<ChapterHtmlSlimParser> parser;
    parser = makeUniqueNoThrow<ChapterHtmlSlimParser>(
        epub, tmpPath, renderer, SETTINGS.getReaderFontId(), SETTINGS.getReaderLineCompression(),
        SETTINGS.extraParagraphSpacing, SETTINGS.paragraphAlignment, viewportWidth, viewportHeight,
        SETTINGS.hyphenationEnabled, SETTINGS.focusReadingEnabled,
        [&pagesOut, &parser, &retainedElements, &limitReason](std::unique_ptr<Page> page, uint16_t, uint16_t,
                                                              uint32_t) {
          if (limitReason) return;
          const size_t pageElements = page->elements.size();
          if (pagesOut.size() >= MAX_NOTE_PAGES) {
            limitReason = "page count";
          } else if (pageElements > MAX_NOTE_PAGE_ELEMENTS - retainedElements) {
            limitReason = "element count";
          } else if (ESP.getFreeHeap() < MIN_NOTE_RETAIN_HEAP || ESP.getMaxAllocHeap() < MIN_NOTE_RETAIN_ALLOC) {
            limitReason = "free heap";
          }
          if (limitReason != nullptr) {
            LOG_ERR("NOTE", "Note layout stopped on %s (pages=%u elements=%u free=%u contig=%u)", limitReason,
                    static_cast<unsigned>(pagesOut.size()), static_cast<unsigned>(retainedElements + pageElements),
                    ESP.getFreeHeap(), ESP.getMaxAllocHeap());
            pagesOut.clear();
            parser->requestStop();
            return;
          }
          retainedElements += pageElements;
          pagesOut.push_back(std::move(page));
        },
        /*embeddedStyle=*/false, contentBase, imageBasePath,
        /*imageRendering=*/epub ? SETTINGS.imageRendering : static_cast<uint8_t>(2));
    if (!parser) {
      LOG_ERR("NOTE", "OOM: ChapterHtmlSlimParser");
      lowMemory = true;
    } else {
      parser->setTextSpacing(SETTINGS.getCharacterSpacing(), SETTINGS.wordSpacing);
      parser->setParagraphIndentSpaces(SETTINGS.paragraphIndentSpaces);
      ok = parser->parseAndBuildPages();  // closes the file on both outcomes
    }
  }
  Storage.remove(TMP_NOTE_PATH);

  if (limitReason || lowMemory) {
    pagesOut.clear();
    return NotePagesStatus::LowMemory;
  }
  if (!ok) {
    LOG_ERR("NOTE", "Note parse/layout failed");
    pagesOut.clear();
    return NotePagesStatus::LayoutFailed;
  }
  if (std::none_of(pagesOut.begin(), pagesOut.end(), [](const auto& page) { return !page->elements.empty(); })) {
    pagesOut.clear();
    return NotePagesStatus::Empty;
  }
  return NotePagesStatus::Ok;
}
