#pragma once

#include <cstddef>
#include <string>

enum class NoteExtractStatus { Ok, NotANote, IdNotFound, TooLarge, Unreadable };

// Name of a status, for logs.
const char* noteExtractStatusName(NoteExtractStatus status);

constexpr size_t MAX_NOTE_BYTES = 16 * 1024;

// Reads the XHTML file at `path` (SD), finds the element with id `id` and, when it is a note, writes the note element
// as "<html><body>…</body></html>" into xhtmlOut. Backlinks inside the note lose their tag and keep their text. A note
// longer than maxBytes is TooLarge; xhtmlOut is left empty unless the status is Ok.
// A note is either the outermost marked-up note holding the id, or else the id's block when that block begins with a
// link without letters, has letters or digits besides it and holds no heading. The latter fills backHrefOut with that
// link's href (empty otherwise): it is a note only if the link leads back to a call that isNumberedCall accepts.
// maxBytes = 0 reserves almost nothing and still tells whether the id is in a note (TooLarge) or not.
NoteExtractStatus extractNote(const std::string& path, const char* id, size_t maxBytes, std::string& xhtmlOut,
                              std::string& backHrefOut);

// Whether in the file at `path` the element `anchorId` is, holds or is inside an <a href="href"> whose text is a number
// or asterisks, in a block that has letters. False when the file cannot be read.
bool isNumberedCall(const std::string& path, const char* anchorId, const char* href);
