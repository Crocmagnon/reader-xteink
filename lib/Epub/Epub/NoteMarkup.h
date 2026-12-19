#pragma once

#include <expat.h>

#include <cstring>

// Recognises note markup (EPUB 3 epub:type and DPUB-ARIA role) from expat attributes.
namespace NoteMarkup {

inline bool hasToken(const char* list, const char* token) {
  if (!list || !token) return false;
  const size_t len = strlen(token);
  if (len == 0) return false;
  const char* p = list;
  while (*p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    const char* start = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') ++p;
    if (static_cast<size_t>(p - start) == len && strncmp(start, token, len) == 0) return true;
  }
  return false;
}

inline const char* attribute(const XML_Char** atts, const char* name) {
  if (!atts) return nullptr;
  for (int i = 0; atts[i]; i += 2) {
    if (strcmp(atts[i], name) == 0) return atts[i + 1];
  }
  return nullptr;
}

inline bool isNote(const XML_Char** atts) {
  const char* type = attribute(atts, "epub:type");
  const char* role = attribute(atts, "role");
  return hasToken(type, "footnote") || hasToken(type, "endnote") || hasToken(type, "rearnote") ||
         hasToken(type, "note") || hasToken(role, "doc-footnote") || hasToken(role, "doc-endnote") ||
         hasToken(role, "doc-note");
}

inline bool isHiddenFootnote(const XML_Char** atts) {
  const char* type = attribute(atts, "epub:type");
  return hasToken(type, "footnote") || hasToken(type, "footnotes") || hasToken(attribute(atts, "role"), "doc-footnote");
}

inline bool isNoteRef(const XML_Char** atts) {
  return hasToken(attribute(atts, "epub:type"), "noteref") || hasToken(attribute(atts, "role"), "doc-noteref");
}

inline bool isBacklink(const XML_Char** atts) {
  return hasToken(attribute(atts, "epub:type"), "referrer") || hasToken(attribute(atts, "role"), "doc-backlink");
}

}  // namespace NoteMarkup
