#include "SyncWorker.h"

#include <Arduino.h>
#include <Logging.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <set>

#include "FirmwareNotice.h"
#include "HubSession.h"
#include "ReaderHooks.h"
#include "WifiManager.h"

#define TAG "RHUB"

namespace readerhub {
namespace {
std::atomic<Screen> screenInFront{Screen::SyncFriendly};
}  // namespace

void publishScreen(const Screen screen) { screenInFront.store(screen, std::memory_order_relaxed); }
Screen currentScreen() { return screenInFront.load(std::memory_order_relaxed); }

namespace worker {
namespace {

// Internal RAM for the life of a pass. The TLS handshake (wolfSSL, small stack) is the deepest call chain;
// the logged high-water mark sizes it.
constexpr uint32_t STACK_BYTES = 12 * 1024;
constexpr int PRIORITY = 1;  // the loop task's
constexpr unsigned long JOIN_TIMEOUT_MS = 15000;
constexpr unsigned long JOIN_POLL_MS = 50;

// request() and the end of a pass change these together, so a request cannot fall between the last pass and
// the task's end.
portMUX_TYPE passLock = portMUX_INITIALIZER_UNLOCKED;
std::atomic<bool> taskRunning{false};  // from request() to the end of the task's last pass
bool again = false;                    // a request during a pass: one more after it
SyncTrigger nextTrigger = SyncTrigger::Manual;
uint32_t nextBook = 0;             // the book number the next pass is for, 0: an ordinary pass
const char* joinReason = nullptr;  // the task's first pass is a join

std::atomic<bool> syncPass{false};
// Changes with each other book opened. Relaxed: it publishes no data.
std::atomic<uint32_t> bookNumber{0};
// The main task writes it under a HubLock and reads it without (requestForBook()); the worker reads it under one.
std::string openPath;
// Not in `shown`: a join at boot must not load the hub session (HubLock) for nothing.
std::atomic<bool> joinPass{false};
std::atomic<unsigned long> joinStartedMs{0};

std::atomic<bool> stopRequested{false};

// Under the session lock.
Snapshot shown{};

bool mustStop(const uint32_t book) {
  return stopRequested.load() || passStops(currentScreen(), book, bookNumber.load(std::memory_order_relaxed));
}

// For the log, once mustStop().
const char* stopReason(const uint32_t book) {
  if (stopRequested.load()) return "asked to stop";
  if (book != 0 && book != bookNumber.load(std::memory_order_relaxed)) return "another book";
  switch (currentScreen()) {
    case Screen::Reading:
      return "a book in front";
    case Screen::UsbDrive:
      return "the USB drive in front";
    case Screen::Offline:
    case Screen::Busy:
      return "another screen in front";
    case Screen::SyncFriendly:
      break;
  }
  return "the sync's screen in front";
}

void runJoin(const char* reason) {
  joinStartedMs.store(millis());
  joinPass.store(true);
  wifi::joinPass(reason, [] { return stopRequested.load(); });
  joinPass.store(false);
}

// The syncs a book starts by itself: capped, and the radio their join switched on goes off after them.
bool isShort(const SyncTrigger trigger) { return trigger == SyncTrigger::Wake || trigger == SyncTrigger::Open; }

// False when it returned before sync().
bool runPass(const SyncTrigger trigger, const uint32_t book) {
  HubConfig config;
  std::set<std::string> protectedDocs;
  {
    HubLock lock;
    shown = Snapshot{SyncPhase::Requesting, millis(), 0, 0, std::nullopt};
    if (!lock.config() || !lock.usable()) {
      LOG_ERR(TAG, "sync worker: no config, or the state is unusable");
      shown.outcome = SyncOutcome::Error;
      return false;
    }
    config = *lock.config();
    // One found by an earlier pass: while syncing(), a candidate is this pass's (noteBookOpened()).
    lock.client().candidate.reset();
    std::string doc, version;
    // Another book opened since the check: mustStop() ends the pass before its request.
    if (book != 0 && parseBookPath(openPath, doc, version)) protectedDocs.insert(doc);
  }
  bool stopped = false;
  const SyncOutcome outcome = sync(config, hub(), protectedDocs,
                                   {.trigger = trigger,
                                    .stop =
                                        [&] {
                                          if (!stopped && mustStop(book)) {
                                            stopped = true;
                                            LOG_INF(TAG, "sync worker: stop (%s)", stopReason(book));
                                          }
                                          return stopped;
                                        },
                                    .progress =
                                        [](const size_t done, const size_t total) {
                                          HubLock lock;
                                          shown.done = unsigned(done);
                                          shown.total = unsigned(total);
                                        },
                                    .phase =
                                        [](const SyncPhase phase) {
                                          HubLock lock;
                                          shown.phase = phase;
                                          shown.startedMs = millis();
                                        },
                                    .deadline = isShort(trigger) ? millis() + SHORT_SYNC_BUDGET_MS : 0,
                                    .downloads = book == 0,
                                    .detail = book == 0 ? "" : "book open, no downloads"});
  // After the list's sync only: nothing more behind an open book.
  const bool check = outcome == SyncOutcome::Ok && book == 0;
  {
    // The result first: the check can take seconds.
    HubLock lock;
    shown.outcome = outcome;
    shown.checking = check;
  }
  if (check) {
    checkFirmwareDaily([book] { return mustStop(book); });
    HubLock lock;
    shown.checking = false;
  }
  return true;
}

void taskMain(void*) {
  for (;;) {
    portENTER_CRITICAL(&passLock);
    const SyncTrigger trigger = nextTrigger;
    const uint32_t book = nextBook;
    const char* join = joinReason;
    joinReason = nullptr;
    // A request made before the task got here is part of this pass; a join sends nothing, so it stays asked.
    if (!join) again = false;
    portEXIT_CRITICAL(&passLock);

    bool shortSynced = false;  // this pass was a wake's or an opening's and reached sync()
    if (join) {
      runJoin(join);
    } else if (mustStop(book)) {
      // A pass asked before the screen or the book changed: it would only be stopped.
      LOG_INF(TAG, "sync worker: pass dropped, %s", stopReason(book));
      if (book != 0) {
        // Else the reader that asked would be told the previous pass's outcome.
        HubLock lock;
        shown.outcome = SyncOutcome::Stopped;
      }
    } else {
      syncPass.store(true);
      shortSynced = runPass(trigger, book) && isShort(trigger);
      syncPass.store(false);
    }
    // Only a stop for sleep or the USB drive drops a pass asked meanwhile here; one asked before a screen stop is
    // dropped when it comes, unless the screen is back.
    const bool stopped = stopRequested.load();
    LOG_DBG(TAG, "sync worker stack: %u of %u bytes never used", unsigned(uxTaskGetStackHighWaterMark(nullptr)),
            unsigned(STACK_BYTES));

    portENTER_CRITICAL(&passLock);
    const bool asked = again;
    const bool more = asked && !stopped;
    if (!more) taskRunning.store(false);
    portEXIT_CRITICAL(&passLock);
    if (!more) {
      if (asked) LOG_INF(TAG, "sync worker: stop asked, the pass asked meanwhile is dropped");
      if (shortSynced && !asked) wifi::wakeSyncEnded(trigger == SyncTrigger::Open ? "open" : "wake");
      break;
    }
    LOG_INF(TAG, "sync worker: one more pass");
  }
  vTaskDelete(nullptr);
}

// After request() or requestJoin() claimed taskRunning. False, the claim undone, when the task could not start.
bool startTask() {
  stopRequested.store(false);
  TaskHandle_t created = nullptr;  // only to tell a failure: the task deletes itself
  xTaskCreate(taskMain, "readerhub-sync", STACK_BYTES, nullptr, PRIORITY, &created);
  if (created) return true;
  portENTER_CRITICAL(&passLock);
  taskRunning.store(false);
  joinReason = nullptr;
  portEXIT_CRITICAL(&passLock);
  LOG_ERR(TAG, "OOM: sync worker task (%u bytes of stack)", unsigned(STACK_BYTES));
  return false;
}

// Starts the task, or merges with the pass asked after the running one: the last book wins, and Manual over the others.
void enqueue(const SyncTrigger trigger, const uint32_t book) {
  portENTER_CRITICAL(&passLock);
  const bool start = !taskRunning.load();
  // An automatic request never turns a pending manual pass into an automatic one (which may not join).
  if (start || !again || trigger == SyncTrigger::Manual) nextTrigger = trigger;
  nextBook = book;
  if (start) {
    taskRunning.store(true);
  } else {
    again = true;
  }
  portEXIT_CRITICAL(&passLock);
  if (!start) {
    LOG_INF(TAG, "sync worker: running, one more pass after it");
    HubLock lock;
    // Asked during the firmware check, the last result already shown: the new pass shows from now.
    if (shown.checking) shown = Snapshot{SyncPhase::Requesting, millis(), 0, 0, std::nullopt};
    return;
  }
  if (!startTask()) {
    HubLock lock;
    shown.outcome = SyncOutcome::Error;
  }
}

}  // namespace

void request(const SyncTrigger trigger) {
  publishScreen(Screen::SyncFriendly);
  enqueue(trigger, 0);
}

void noteBookOpened(const std::string& path) {
  HubLock lock(hub(), false);  // every book comes here; a candidate only exists in a loaded state
  const bool other = path != openPath;
  if (other) {
    openPath = path;
    bookNumber.fetch_add(1, std::memory_order_relaxed);
  }
  // One left from before; the pass running for this book keeps the one it may just have found.
  if ((other || !syncing()) && lock.usable()) lock.client().candidate.reset();
}

void requestForBook(const SyncTrigger trigger) {
  if (!isHubBook(openPath)) {
    LOG_INF(TAG, "sync worker: no pass, the open book is not a reader-hub one");
    return;
  }
  publishScreen(Screen::Reading);
  enqueue(trigger, bookNumber.load(std::memory_order_relaxed));
}

bool requestJoin(const char* reason) {
  portENTER_CRITICAL(&passLock);
  const bool start = !taskRunning.load();
  if (start) {
    taskRunning.store(true);
    joinReason = reason;
    again = false;  // left set by a stop that dropped a pass
  }
  portEXIT_CRITICAL(&passLock);
  return start && startTask();
}

bool running() { return taskRunning.load(); }

bool syncing() { return syncPass.load(); }

bool stopAndJoin() {
  stopRequested.store(true);
  if (!running()) return true;
  const unsigned long start = millis();
  while (running() && millis() - start < JOIN_TIMEOUT_MS) delay(JOIN_POLL_MS);
  if (running()) {
    LOG_ERR(TAG, "sync worker still running %lu ms after the stop", JOIN_TIMEOUT_MS);
    return false;
  }
  LOG_INF(TAG, "sync worker stopped in %lu ms", millis() - start);
  return true;
}

Snapshot snapshot() {
  HubLock lock;
  Snapshot now = shown;
  if (joinPass.load()) {
    now.phase = SyncPhase::Joining;
    now.startedMs = joinStartedMs.load();
  }
  return now;
}

}  // namespace worker
}  // namespace readerhub
