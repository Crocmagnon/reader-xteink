#pragma once

#include <cstddef>
#include <string>

enum class NoteExtractStatus { Ok, NotANote, IdNotFound, TooLarge, Unreadable };

// Name of a status, for logs.
const char* noteExtractStatusName(NoteExtractStatus status);

constexpr size_t MAX_NOTE_BYTES = 16 * 1024;

// Reads the XHTML file at `path` (SD), finds the element with id `id` and, when it is or is inside a note, writes the
// outermost note element as "<html><body>…</body></html>" into xhtmlOut. Backlinks inside the note lose their tag and
// keep their text. A note longer than maxBytes is TooLarge; xhtmlOut is left empty unless the status is Ok.
// maxBytes = 0 reserves almost nothing and still tells whether the id is in a note (TooLarge) or not.
NoteExtractStatus extractNote(const std::string& path, const char* id, size_t maxBytes, std::string& xhtmlOut);
