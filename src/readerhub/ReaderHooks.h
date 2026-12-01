#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

class Epub;
class Section;
struct CrossPointPosition;

// reader-hub's hooks in CrossPoint's reader and sleep path (reader-kobo's design, "Positions").
// Only reader-hub's files, /.reader-hub/<document>-<version>.epub, are concerned: for any other
// book each hook returns at once.
//
// Positions: spine = CrossPointPosition::spineIndex, fraction = visibleTextOffset / the spine
// item's visible codepoints, counted from its XHTML (ChapterXPathResolver::countVisibleText, the
// same counting as the section cache's offsets). Back: the offset at that fraction, and the page
// whose offset range holds it (the reader's pendingOffsetJump, as a KOSync jump).
namespace readerhub {

// The document id and file version of a reader-hub file; false for any other path.
bool parseBookPath(const std::string& path, std::string& doc, std::string& version);
bool isHubBook(const std::string& path);

struct Jump {
  int spine;
  uint32_t offset;  // visible codepoints into the spine item
};
// At opening: the position written on another device, in this very file version, that this
// device has not applied yet. It is recorded as applied (or declined, when it cannot be mapped).
std::optional<Jump> takeJump(const std::shared_ptr<Epub>& epub);

// On closing the reader, at sleep too: queues set_position, and mark_read at the end of the book.
// section: the current spine item's layout, or null. Nothing is queued when the reader is still
// on the page of the last known position (reopened from it, or landed on it by takeJump()).
void readerClosing(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position,
                   bool atEnd);

// The sleep sync, in the sleep path once the reader has closed: when due (sleepSyncDue), the battery
// not low and a saved network joins, one sync with a 60 s ceiling, join included. Any key stops it at
// once; returns true then (the user is waking the device). sleepBook (the book open at sleep, or "")
// is protected: not deleted, re-versioned or repositioned.
bool syncOnSleep(const std::string& sleepBook);

}  // namespace readerhub
