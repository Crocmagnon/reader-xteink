#pragma once
#include <optional>
#include <string>

#include "Screens.h"
#include "SyncLog.h"
#include "SyncRunner.h"

namespace readerhub {

// The screen in front, for the worker's stop check: published by loop() at each pass, so no other task
// touches an activity.
void publishScreen(Screen screen);
Screen currentScreen();

// Every sync but the sleep sync runs here, one pass at a time, on a task of its own created per pass; so does the
// "always" position's join. A pass stops (sync()'s Stopped) when stopAndJoin() asks or passStops() says so; once
// stopped it starts no request and adopts nothing. Main task only; never call these under a HubLock.
namespace worker {

// Starts a pass, or schedules one more after the running one (several requests during a pass make one, manual if
// any was, for the book of the last one; it is dropped if it would stop as it starts).
// The caller is a SyncFriendly screen: request() publishes it, loop() may not have yet (its onEnter()).
void request(SyncTrigger trigger);
// Every reader, at opening, any format. Another path than the last one is another book.
void noteBookOpened(const std::string& path);
// A pass for the book last opened (trigger: Manual, Wake or Open): protected until the pass ends, nothing downloaded,
// and the reader does not stop it. Same merging as request(). Nothing for a book that is not a reader-hub one. A Wake
// or Open pass is capped at SHORT_SYNC_BUDGET_MS, and ends with wifi::wakeSyncEnded() unless another pass was asked
// meanwhile.
void requestForBook(SyncTrigger trigger = SyncTrigger::Manual);
// A join without a sync, for the "always" position (reason: "boot", "auto", "setting"; see wifi::joinPass). Stopped
// by stopAndJoin() and by a screen that owns the radio (an upstream network screen, the USB drive), not by a book.
// False when a pass runs (it joins itself if it needs the network) or the task could not start.
bool requestJoin(const char* reason);
// A pass or a join runs.
bool running();
// A sync pass runs (it owns the held files).
bool syncing();
// For sleep and the USB drive: stops the pass and waits for the task to end, up to one blocking HTTP read
// (15 s). False: the task still runs.
bool stopAndJoin();

struct Snapshot {
  SyncPhase phase;
  unsigned long startedMs;             // millis() when the phase began
  unsigned done, total;                // files downloaded so far, files to download
  std::optional<SyncOutcome> outcome;  // the last pass's; none while a pass runs, until its result is in
  bool checking = false;               // the result is in, the daily firmware check still runs
};
// Copied under the session lock.
Snapshot snapshot();

}  // namespace worker
}  // namespace readerhub
