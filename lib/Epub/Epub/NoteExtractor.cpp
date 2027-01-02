#include "NoteExtractor.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Utf8.h>
#include <expat.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

#include "NoteMarkup.h"
#include "htmlEntities.h"
#include "hyphenation/HyphenationCommon.h"

namespace {

constexpr size_t READ_CHUNK_BYTES = 1024;
constexpr char WRAPPER_OPEN[] = "<html><body>";
constexpr char WRAPPER_CLOSE[] = "</body></html>";
constexpr size_t WRAPPER_OPEN_BYTES = sizeof(WRAPPER_OPEN) - 1;
constexpr size_t WRAPPER_BYTES = WRAPPER_OPEN_BYTES + sizeof(WRAPPER_CLOSE) - 1;

constexpr const char* HEADINGS[] = {"h1", "h2", "h3", "h4", "h5", "h6"};
constexpr const char* BLOCKS[] = {"p",     "div", "li", "blockquote", "section", "article",
                                  "aside", "dd",  "dt", "td",         "th"};

template <size_t N>
bool isOneOf(const char* name, const char* const (&names)[N]) {
  return std::any_of(std::begin(names), std::end(names), [name](const char* n) { return strcmp(name, n) == 0; });
}

// ASCII whitespace or U+00A0 at `p`: its length in bytes, 0 for anything else.
size_t spaceLength(const char* p, const char* end) {
  if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') return 1;
  return end - p >= 2 && p[0] == '\xC2' && p[1] == '\xA0' ? 2 : 0;
}

bool isBlank(const char* p, const size_t len) {
  const char* const end = p + len;
  while (p < end) {
    const size_t space = spaceLength(p, end);
    if (space == 0) return false;
    p += space;
  }
  return true;
}

// Expat hands over whole characters only, so a piece of text never ends inside one.
bool hasLetter(const char* text, const size_t len) {
  const auto* p = reinterpret_cast<const unsigned char*>(text);
  const auto* const end = p + len;
  while (p < end) {
    if (isAlphabetic(utf8NextCodepoint(&p))) return true;
  }
  return false;
}

bool hasLetterOrDigit(const char* text, const size_t len) {
  return std::any_of(text, text + len, [](const char c) { return c >= '0' && c <= '9'; }) || hasLetter(text, len);
}

// Decodes an entity expat does not know (HTML ones such as &nbsp; under an XHTML 1.1 DOCTYPE) from its default
// handler. False when `text` is not an entity reference.
bool decodeEntity(const char*& text, size_t& len) {
  if (len < 3 || text[0] != '&' || text[len - 1] != ';') return false;
  if (const char* utf8 = lookupHtmlEntity(text, len)) {
    text = utf8;
    len = strlen(utf8);
  }
  return true;
}

// Feeds `file` to the parser until its end or until `finished`. False on a read or parse error.
bool parseFile(HalFile& file, XML_Parser parser, const bool& finished, const std::string& path) {
  bool done = false;
  while (!done && !finished) {
    void* const buffer = XML_GetBuffer(parser, READ_CHUNK_BYTES);
    if (!buffer) {
      LOG_ERR("NOTE", "Out of memory reading %s", path.c_str());
      return false;
    }
    const int length = file.read(buffer, READ_CHUNK_BYTES);
    if (length < 0 || (length == 0 && file.available() > 0)) {
      LOG_ERR("NOTE", "Read error in %s", path.c_str());
      return false;
    }
    done = file.available() == 0;
    if (XML_ParseBuffer(parser, length, done) == XML_STATUS_ERROR && !finished) {
      LOG_ERR("NOTE", "Parse error in %s: %s", path.c_str(), XML_ErrorString(XML_GetErrorCode(parser)));
      return false;
    }
  }
  return true;
}

// Streaming state: only one element is buffered at a time, either the outermost marked-up note or a candidate for a
// note without markup (the latest block still able to be one), dropped as soon as it cannot be the target's.
struct ExtractState {
  XML_Parser parser = nullptr;
  const char* id = nullptr;
  size_t maxBytes = 0;

  std::string note;
  bool capturing = false;
  // The capture is a candidate without note markup.
  bool candidate = false;
  // Its first link, empty until met: any content before it ends the candidate.
  std::string backHref;
  // Depth of that link while it is open.
  int backLinkDepth = 0;
  // Letters or digits outside that link.
  bool hasText = false;
  bool overflowed = false;
  bool found = false;
  int depth = 0;
  // One bit per open element of the capture: its tags were dropped (backlink).
  std::vector<bool> droppedTag;

  bool finished = false;
  NoteExtractStatus status = NoteExtractStatus::IdNotFound;

  void finish(NoteExtractStatus result) {
    status = result;
    finished = true;
    XML_StopParser(parser, XML_FALSE);
  }

  void append(const char* s, size_t len) {
    if (overflowed) return;
    if (note.size() + len > maxBytes + WRAPPER_OPEN_BYTES) {
      overflowed = true;
      note.clear();
      return;
    }
    note.append(s, len);
  }

  void appendEscaped(const char* s) {
    for (; *s; ++s) {
      switch (*s) {
        case '&':
          append("&amp;", 5);
          break;
        case '<':
          append("&lt;", 4);
          break;
        case '>':
          append("&gt;", 4);
          break;
        case '"':
          append("&quot;", 6);
          break;
        default:
          append(s, 1);
      }
    }
  }

  void appendText(const char* text, size_t len) {
    for (size_t i = 0; i < len; ++i) {
      switch (text[i]) {
        case '&':
          append("&amp;", 5);
          break;
        case '<':
          append("&lt;", 4);
          break;
        case '>':
          append("&gt;", 4);
          break;
        default:
          append(text + i, 1);
      }
    }
  }

  // The note's own epub:type and role are left out so that the layout parser does not hide the note again.
  void appendStartTag(const XML_Char* name, const XML_Char** atts, bool dropNoteMarkers = false) {
    append("<", 1);
    append(name, strlen(name));
    for (int i = 0; atts[i]; i += 2) {
      if (dropNoteMarkers && (strcmp(atts[i], "epub:type") == 0 || strcmp(atts[i], "role") == 0)) continue;
      append(" ", 1);
      append(atts[i], strlen(atts[i]));
      append("=\"", 2);
      appendEscaped(atts[i + 1]);
      append("\"", 1);
    }
    append(">", 1);
  }

  void startCapture(const XML_Char* name, const XML_Char** atts, bool isCandidate) {
    resetCapture();
    capturing = true;
    candidate = isCandidate;
    depth = 1;
    droppedTag.push_back(false);
    // One allocation for all the captures: appends never reallocate.
    note.reserve(maxBytes + WRAPPER_BYTES);
    append(WRAPPER_OPEN, WRAPPER_OPEN_BYTES);
    appendStartTag(name, atts, /*dropNoteMarkers=*/true);
  }

  void resetCapture() {
    note.clear();
    capturing = false;
    candidate = false;
    backHref.clear();
    backLinkDepth = 0;
    hasText = false;
    overflowed = false;
    depth = 0;
    droppedTag.clear();
  }

  // The candidate cannot be a note: drop it, and stop here if it holds the target.
  void rejectCandidate() {
    if (found) {
      finish(NoteExtractStatus::NotANote);
    } else {
      resetCapture();
    }
  }

  void onElement(const XML_Char* name, const XML_Char** atts) {
    depth++;
    bool dropTag = NoteMarkup::isBacklink(atts);
    if (candidate && backHref.empty()) {
      const char* href = strcmp(name, "a") == 0 ? NoteMarkup::attribute(atts, "href") : nullptr;
      if (href && *href) {
        backHref = href;
        backLinkDepth = depth;
        dropTag = true;
      } else if (strcmp(name, "img") == 0 || strcmp(name, "image") == 0) {
        rejectCandidate();
        return;
      }
    }
    droppedTag.push_back(dropTag);
    if (!dropTag) appendStartTag(name, atts);
  }

  void onContent(const char* text, size_t len) {
    if (candidate) {
      if (backHref.empty()) {
        if (!isBlank(text, len)) {
          rejectCandidate();
          return;
        }
      } else if (backLinkDepth == 0) {
        if (!hasText) hasText = hasLetterOrDigit(text, len);
      } else if (hasLetter(text, len)) {
        // A link with words is not a number leading back: a contents entry or a bibliography.
        rejectCandidate();
        return;
      }
    }
    appendText(text, len);
  }
};

void XMLCALL onStart(void* userData, const XML_Char* name, const XML_Char** atts) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished) return;

  const bool inNote = s->capturing && !s->candidate;
  // The candidate holds the target: it is not replaced any more.
  const bool keepCandidate = s->candidate && s->found;
  if (!inNote && !keepCandidate && NoteMarkup::isNote(atts)) {
    s->startCapture(name, atts, /*isCandidate=*/false);
  } else if (!inNote && isOneOf(name, HEADINGS)) {
    if (s->candidate) s->rejectCandidate();
  } else if (!inNote && !keepCandidate && isOneOf(name, BLOCKS)) {
    s->startCapture(name, atts, /*isCandidate=*/true);
  } else if (s->capturing) {
    s->onElement(name, atts);
  }
  if (s->finished) return;

  const char* elementId = NoteMarkup::attribute(atts, "id");
  if (elementId && strcmp(elementId, s->id) == 0) {
    s->found = true;
    if (!s->capturing) s->finish(NoteExtractStatus::NotANote);
  }
}

void XMLCALL onEnd(void* userData, const XML_Char* name) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished || !s->capturing) return;

  if (s->depth == s->backLinkDepth) s->backLinkDepth = 0;
  s->depth--;
  const bool dropped = s->droppedTag.back();
  s->droppedTag.pop_back();
  if (!dropped) {
    s->append("</", 2);
    s->append(name, strlen(name));
    s->append(">", 1);
  }

  if (s->depth > 0) return;
  if (!s->found) {
    s->resetCapture();
  } else if (s->candidate && (s->backHref.empty() || !s->hasText)) {
    s->finish(NoteExtractStatus::NotANote);
  } else if (s->overflowed) {
    s->finish(NoteExtractStatus::TooLarge);
  } else {
    s->finish(NoteExtractStatus::Ok);
  }
}

void XMLCALL onText(void* userData, const XML_Char* text, int len) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished || !s->capturing) return;
  s->onContent(text, static_cast<size_t>(len));
}

void XMLCALL onDefault(void* userData, const XML_Char* text, int len) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished || !s->capturing) return;
  size_t length = static_cast<size_t>(len);
  if (decodeEntity(text, length)) s->onContent(text, length);
}

// Looks for the call of a note without markup: the <a href> tied to the anchor id.
struct CallState {
  XML_Parser parser = nullptr;
  const char* anchorId = nullptr;
  const char* href = nullptr;

  int depth = 0;
  // Depth of the open anchor element and of the open <a href>, 0 when not open.
  int anchorDepth = 0;
  int linkDepth = 0;
  bool anchored = false;
  // The link's text, each run of whitespace as one space; a longer one is no number.
  char text[32] = {};
  size_t textLength = 0;
  bool textOverflowed = false;

  // One bit per open block: whether it has letters so far.
  std::vector<bool> blockHasLetters;
  // Number of open blocks around the numbered call once met, 0 before.
  size_t callLevel = 0;

  bool finished = false;
  bool matched = false;

  void finish(bool result) {
    matched = result;
    finished = true;
    XML_StopParser(parser, XML_FALSE);
  }

  bool isNumber() const {
    if (textOverflowed) return false;
    const char* p = text;
    const char* end = text + textLength;
    const auto isAround = [](char c) { return c == ' ' || c == '(' || c == ')' || c == '[' || c == ']'; };
    while (p < end && isAround(*p)) ++p;
    while (p < end && isAround(end[-1])) --end;
    if (p == end) return false;
    const bool digits = std::all_of(p, end, [](char c) { return c >= '0' && c <= '9'; });
    return digits || std::all_of(p, end, [](char c) { return c == '*'; });
  }

  void appendLinkText(const char* p, const char* end) {
    while (p < end) {
      const size_t space = spaceLength(p, end);
      const char c = space ? ' ' : *p;
      p += space ? space : 1;
      if (space && textLength && text[textLength - 1] == ' ') continue;
      if (textLength == sizeof(text)) {
        textOverflowed = true;
        return;
      }
      text[textLength++] = c;
    }
  }

  void onContent(const char* s, size_t len) {
    if (linkDepth) appendLinkText(s, s + len);
    if (blockHasLetters.empty() || !hasLetter(s, len)) return;
    blockHasLetters.back() = true;
    if (callLevel && blockHasLetters.size() >= callLevel) finish(true);
  }
};

void XMLCALL onCallStart(void* userData, const XML_Char* name, const XML_Char** atts) {
  auto* s = static_cast<CallState*>(userData);
  if (s->finished) return;
  s->depth++;
  if (isOneOf(name, BLOCKS) || isOneOf(name, HEADINGS)) s->blockHasLetters.push_back(false);

  const char* href = strcmp(name, "a") == 0 ? NoteMarkup::attribute(atts, "href") : nullptr;
  if (href && !s->linkDepth && strcmp(href, s->href) == 0) {
    s->linkDepth = s->depth;
    s->anchored = s->anchorDepth != 0;
    s->textLength = 0;
    s->textOverflowed = false;
  }
  const char* elementId = NoteMarkup::attribute(atts, "id");
  if (elementId && strcmp(elementId, s->anchorId) == 0) {
    s->anchorDepth = s->depth;
    if (s->linkDepth) s->anchored = true;
  }
}

void XMLCALL onCallEnd(void* userData, const XML_Char* name) {
  auto* s = static_cast<CallState*>(userData);
  if (s->finished) return;

  if (s->depth == s->linkDepth) {
    s->linkDepth = 0;
    if (s->anchored) {
      // No block around the call, or not a number: not a note's call.
      if (!s->isNumber() || s->blockHasLetters.empty()) return s->finish(false);
      s->callLevel = s->blockHasLetters.size();
      if (s->blockHasLetters.back()) return s->finish(true);
    }
  }
  if (s->depth == s->anchorDepth) s->anchorDepth = 0;
  s->depth--;

  if (!isOneOf(name, BLOCKS) && !isOneOf(name, HEADINGS)) return;
  if (s->blockHasLetters.size() == s->callLevel) return s->finish(false);
  const bool hasLetters = s->blockHasLetters.back();
  s->blockHasLetters.pop_back();
  if (hasLetters && !s->blockHasLetters.empty()) s->blockHasLetters.back() = true;
}

void XMLCALL onCallText(void* userData, const XML_Char* text, int len) {
  auto* s = static_cast<CallState*>(userData);
  if (!s->finished) s->onContent(text, static_cast<size_t>(len));
}

void XMLCALL onCallDefault(void* userData, const XML_Char* text, int len) {
  auto* s = static_cast<CallState*>(userData);
  if (s->finished) return;
  size_t length = static_cast<size_t>(len);
  if (decodeEntity(text, length)) s->onContent(text, length);
}

}  // namespace

const char* noteExtractStatusName(NoteExtractStatus status) {
  switch (status) {
    case NoteExtractStatus::Ok:
      return "Ok";
    case NoteExtractStatus::NotANote:
      return "NotANote";
    case NoteExtractStatus::IdNotFound:
      return "IdNotFound";
    case NoteExtractStatus::TooLarge:
      return "TooLarge";
    case NoteExtractStatus::Unreadable:
      return "Unreadable";
  }
  return "Unknown";
}

NoteExtractStatus extractNote(const std::string& path, const char* id, size_t maxBytes, std::string& xhtmlOut,
                              std::string& backHrefOut) {
  xhtmlOut.clear();
  backHrefOut.clear();
  if (!id || !*id) return NoteExtractStatus::IdNotFound;

  HalFile file;
  if (!Storage.openFileForRead("NOTE", path, file)) {
    LOG_ERR("NOTE", "Cannot open %s", path.c_str());
    return NoteExtractStatus::Unreadable;
  }

  ExtractState state;
  state.id = id;
  state.maxBytes = maxBytes;
  state.parser = XML_ParserCreate(nullptr);
  if (!state.parser) {
    LOG_ERR("NOTE", "Cannot create parser");
    return NoteExtractStatus::Unreadable;
  }
  XML_SetUserData(state.parser, &state);
  XML_SetElementHandler(state.parser, onStart, onEnd);
  XML_SetCharacterDataHandler(state.parser, onText);
  XML_SetDefaultHandlerExpand(state.parser, onDefault);

  const bool parsed = parseFile(file, state.parser, state.finished, path);
  XML_ParserFree(state.parser);
  // The target is known not to be in a marked-up note: the link jumps, as it does for any other target.
  if (!parsed) return state.found && state.candidate ? NoteExtractStatus::NotANote : NoteExtractStatus::Unreadable;

  if (state.status == NoteExtractStatus::Ok || state.status == NoteExtractStatus::TooLarge) {
    backHrefOut.swap(state.backHref);
  }
  if (state.status == NoteExtractStatus::Ok) {
    state.note += WRAPPER_CLOSE;
    // Handed over, not copied: a copy would allocate while the reserve is still held, and a failed allocation aborts.
    xhtmlOut.swap(state.note);
  }
  return state.status;
}

bool isNumberedCall(const std::string& path, const char* anchorId, const char* href) {
  if (!anchorId || !*anchorId || !href || !*href) return false;

  HalFile file;
  if (!Storage.openFileForRead("NOTE", path, file)) {
    LOG_ERR("NOTE", "Cannot open %s", path.c_str());
    return false;
  }

  CallState state;
  state.anchorId = anchorId;
  state.href = href;
  state.parser = XML_ParserCreate(nullptr);
  if (!state.parser) {
    LOG_ERR("NOTE", "Cannot create parser");
    return false;
  }
  XML_SetUserData(state.parser, &state);
  XML_SetElementHandler(state.parser, onCallStart, onCallEnd);
  XML_SetCharacterDataHandler(state.parser, onCallText);
  XML_SetDefaultHandlerExpand(state.parser, onCallDefault);
  const bool parsed = parseFile(file, state.parser, state.finished, path);
  XML_ParserFree(state.parser);
  return parsed && state.matched;
}
