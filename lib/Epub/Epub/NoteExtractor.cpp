#include "NoteExtractor.h"

#include <HalStorage.h>
#include <Logging.h>
#include <expat.h>

#include <cstring>
#include <vector>

#include "NoteMarkup.h"

namespace {

constexpr size_t READ_CHUNK_BYTES = 1024;

// Streaming state: only the outermost note being read is buffered, and it is dropped as soon as it closes without
// holding the target id.
struct ExtractState {
  XML_Parser parser = nullptr;
  const char* id = nullptr;
  size_t maxBytes = 0;

  std::string note;
  bool capturing = false;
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
    if (note.size() + len > maxBytes) {
      overflowed = true;
      note.clear();
      note.shrink_to_fit();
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

  void appendStartTag(const XML_Char* name, const XML_Char** atts) {
    append("<", 1);
    append(name, strlen(name));
    for (int i = 0; atts[i]; i += 2) {
      append(" ", 1);
      append(atts[i], strlen(atts[i]));
      append("=\"", 2);
      appendEscaped(atts[i + 1]);
      append("\"", 1);
    }
    append(">", 1);
  }

  void resetCapture() {
    note.clear();
    capturing = false;
    overflowed = false;
    depth = 0;
    droppedTag.clear();
  }
};

void XMLCALL onStart(void* userData, const XML_Char* name, const XML_Char** atts) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished) return;

  if (s->capturing) {
    const bool backlink = NoteMarkup::isBacklink(atts);
    s->droppedTag.push_back(backlink);
    if (!backlink) s->appendStartTag(name, atts);
    s->depth++;
  } else if (NoteMarkup::isNote(atts)) {
    s->capturing = true;
    s->depth = 1;
    s->droppedTag.assign(1, false);
    s->note.clear();
    s->appendStartTag(name, atts);
  }

  const char* elementId = NoteMarkup::attribute(atts, "id");
  if (elementId && strcmp(elementId, s->id) == 0) {
    s->found = true;
    if (!s->capturing) s->finish(NoteExtractStatus::NotANote);
  }
}

void XMLCALL onEnd(void* userData, const XML_Char* name) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished || !s->capturing) return;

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
  } else if (s->overflowed) {
    s->finish(NoteExtractStatus::TooLarge);
  } else {
    s->finish(NoteExtractStatus::Ok);
  }
}

void XMLCALL onText(void* userData, const XML_Char* text, int len) {
  auto* s = static_cast<ExtractState*>(userData);
  if (s->finished || !s->capturing || s->overflowed) return;
  for (int i = 0; i < len; ++i) {
    switch (text[i]) {
      case '&':
        s->append("&amp;", 5);
        break;
      case '<':
        s->append("&lt;", 4);
        break;
      case '>':
        s->append("&gt;", 4);
        break;
      default:
        s->append(text + i, 1);
    }
  }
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

NoteExtractStatus extractNote(const std::string& path, const char* id, size_t maxBytes, std::string& xhtmlOut) {
  xhtmlOut.clear();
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

  bool done = false;
  while (!done && !state.finished) {
    void* const buffer = XML_GetBuffer(state.parser, READ_CHUNK_BYTES);
    if (!buffer) {
      LOG_ERR("NOTE", "Out of memory reading %s", path.c_str());
      XML_ParserFree(state.parser);
      return NoteExtractStatus::Unreadable;
    }
    const size_t length = file.read(buffer, READ_CHUNK_BYTES);
    done = file.available() == 0;
    if (XML_ParseBuffer(state.parser, static_cast<int>(length), done) == XML_STATUS_ERROR && !state.finished) {
      LOG_ERR("NOTE", "Parse error in %s: %s", path.c_str(), XML_ErrorString(XML_GetErrorCode(state.parser)));
      XML_ParserFree(state.parser);
      return NoteExtractStatus::Unreadable;
    }
  }
  XML_ParserFree(state.parser);

  if (state.status == NoteExtractStatus::Ok) {
    xhtmlOut.reserve(state.note.size() + 32);
    xhtmlOut = "<html><body>";
    xhtmlOut += state.note;
    xhtmlOut += "</body></html>";
  }
  return state.status;
}
