#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "ReaderHubClient.h"

class Epub;
class GfxRenderer;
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

// At opening: the position written on another device, in this very file version, that this
// device has not applied yet (ReaderHubClient::jumpToApply). Else, without CrossPoint's own reading position
// (hasProgress false: cache cleared, new file version), the last one read here (jumpToLastRead). Changes nothing:
// the reader calls positionLanded() once the page is shown and saved, so a crash before that keeps the old base.
std::optional<PendingJump> jumpToApply(const std::shared_ptr<Epub>& epub, bool hasProgress);
// The position read here could not be shown at the last opening: the book was opened at its start.
bool isUnplaced(const std::string& path);
// Adopts that position (ReaderHubClient::positionLanded) and saves the state.
void positionLanded(const std::shared_ptr<Epub>& epub, int64_t rev);

// Removes CrossPoint's own reading position of a reader-hub file (its cache's progress.bin and links.bin): after a
// mark unread, it opens as never opened, where jumpToApply() has nothing to apply either.
void forgetReadingPosition(const std::string& path);

// On closing the reader, at sleep too: queues set_position, and mark_read at the end of the book.
// section: the current spine item's layout, or null. Nothing is queued when the reader is still
// on the page of the last known position (reopened from it, or landed on it by jumpToApply()).
void readerClosing(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position,
                   bool atEnd);

// The sync asked from the open book (requestForBook()): queues the page shown first, with readerClosing()'s rules but
// never a mark_read.
void syncFromBook(const std::shared_ptr<Epub>& epub, const Section* section, const CrossPointPosition& position);
// What that pass gave, when it brought no position: why it did not run or succeed, else the time of the sync.
std::string bookSyncResult();

// A newer position the server holds for the open book, and its place in the whole spine item.
struct Received {
  PendingJump to;
  double fraction = 0;
};
// The candidate for this file. One that cannot be mapped is forgotten, with an error line.
std::optional<Received> receivedPosition(const std::shared_ptr<Epub>& epub);
// The candidate at `rev` is declined: the page shown is queued on it (ReaderHubClient::stayHere).
void stayHere(const std::shared_ptr<Epub>& epub, const CrossPointPosition& here, int64_t rev);
// The question was dismissed: nothing is queued or moved.
void forgetReceived();

// True when /.reader-hub/config.json is present and valid (re-read at each call).
bool hubConfigured();

// Queues a link to save to Readeck and saves the state at once: one short HubLock and a rewrite of the state file (as
// readerClosing does), no sync and no Wi-Fi. True when the link is queued, also when it already was; false when
// reader-hub is not configured or the state cannot be used or saved.
bool saveLink(const std::string& url);

// setup(), or the click sleep's repaint: the device itself reopens this book, after a wake from sleep (wake) or after a
// restart, which starts no sync. Kept only for a reader-hub file.
void noteReopen(const std::string& path, bool wake);
// How this book was opened. None: not a reader-hub one, or reopened after a restart. Any call drops the note.
enum class Opening { None, Wake, Book };
Opening takeOpening(const std::string& path);
// Starts the book's short sync; false when the network is not allowed or the battery is low (both logged), or, for
// Opening::Book, when a sync succeeded a minute ago or less, unless one was running as the book opened (interrupted):
// that one stops for the book, or did not ask for it. The worker must be idle: the position "always" joins at boot, and
// the radio is read here.
bool syncOnOpening(Opening opening, bool interrupted);

// The sleep sync: when due (sleepSyncKind), the battery not low and a saved network joins, one sync with a 60 s
// ceiling, join included; due for a queued update alone, 20 s and no download.
// Before goToSleep(): the book open at sleep, or nullptr, and whether the network may be used (Bluetooth stopped).
// The path is read by planSleepSync(), once the reader has closed: closing may move a finished book. That book is
// protected: not deleted, re-versioned or repositioned.
void noteSleepBook(const std::string* book, bool networkAllowed);
// At the start of the sleep screen, the reader closed and its position queued: decides whether syncOnSleep() will
// run. band: this screen can show it, and, when the pause, "off" or the battery skips the sync, what stays unsent.
void planSleepSync(bool band);
// Runs what was planned. Any key stops it at once; returns true then: the device wakes if the power button stays held.
bool syncOnSleep();
// The band into the framebuffer, for each frame or gray plane of a sleep screen; nothing without a text to show.
void drawSleepBand(const GfxRenderer& renderer);
// The sync's result is not on the sleep screen yet.
bool sleepResultToShow();
// What the band says, "" without a band.
const std::string& sleepBandText();

}  // namespace readerhub
