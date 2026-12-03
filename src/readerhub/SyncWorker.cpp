#include "SyncWorker.h"

#include <Arduino.h>
#include <Logging.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>

#include "HubSession.h"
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
const char* joinReason = nullptr;  // the task's first pass is a join

std::atomic<bool> syncPass{false};
// Not in `shown`: a join at boot must not load the hub session (HubLock) for nothing.
std::atomic<bool> joinPass{false};
std::atomic<unsigned long> joinStartedMs{0};

std::atomic<bool> stopRequested{false};

// Under the session lock.
Snapshot shown{};

bool mustStop() { return stopRequested.load() || currentScreen() != Screen::SyncFriendly; }

const char* screenName(const Screen screen) {
  switch (screen) {
    case Screen::Reading:
      return "a book";
    case Screen::UsbDrive:
      return "the USB drive";
    case Screen::Busy:
      return "another screen";
    case Screen::SyncFriendly:
      break;
  }
  return "the sync's screen";
}

void runJoin(const char* reason) {
  joinStartedMs.store(millis());
  joinPass.store(true);
  wifi::joinPass(reason, [] { return stopRequested.load(); });
  joinPass.store(false);
}

void runPass(const SyncTrigger trigger) {
  HubConfig config;
  {
    HubLock lock;
    shown = Snapshot{SyncPhase::Requesting, millis(), 0, 0, std::nullopt};
    if (!lock.config() || !lock.usable()) {
      LOG_ERR(TAG, "sync worker: no config, or the state is unusable");
      shown.outcome = SyncOutcome::Error;
      return;
    }
    config = *lock.config();
  }
  bool stopped = false;
  const SyncOutcome outcome =
      sync(config, hub(), {},
           {.trigger = trigger,
            .stop =
                [&] {
                  if (!stopped && mustStop()) {
                    stopped = true;
                    LOG_INF(TAG, "sync worker: stop (%s)", stopRequested.load() ? "asked" : "screen");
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
                }});
  HubLock lock;
  shown.outcome = outcome;
}

void taskMain(void*) {
  for (;;) {
    portENTER_CRITICAL(&passLock);
    const SyncTrigger trigger = nextTrigger;
    const char* join = joinReason;
    joinReason = nullptr;
    again = false;
    portEXIT_CRITICAL(&passLock);

    if (join) {
      runJoin(join);
    } else if (mustStop()) {
      // A pass asked before the screen changed: it would start with a book or a busy screen in front.
      LOG_INF(TAG, "sync worker: pass dropped, %s in front",
              stopRequested.load() ? "a stop asked" : screenName(currentScreen()));
    } else {
      syncPass.store(true);
      runPass(trigger);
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
      break;
    }
    LOG_INF(TAG, "sync worker: one more pass");
  }
  vTaskDelete(nullptr);
}

}  // namespace

void request(const SyncTrigger trigger) {
  publishScreen(Screen::SyncFriendly);
  portENTER_CRITICAL(&passLock);
  const bool start = !taskRunning.load();
  // An automatic request never turns a pending manual pass into an automatic one (which may not join).
  if (start || !again || trigger == SyncTrigger::Manual) nextTrigger = trigger;
  if (start) {
    taskRunning.store(true);
  } else {
    again = true;
  }
  portEXIT_CRITICAL(&passLock);
  if (!start) {
    LOG_INF(TAG, "sync worker: running, one more pass after it");
    return;
  }
  stopRequested.store(false);
  TaskHandle_t created = nullptr;  // only to tell a failure: the task deletes itself
  xTaskCreate(taskMain, "readerhub-sync", STACK_BYTES, nullptr, PRIORITY, &created);
  if (!created) {
    taskRunning.store(false);
    LOG_ERR(TAG, "OOM: sync worker task (%u bytes of stack)", unsigned(STACK_BYTES));
    HubLock lock;
    shown.outcome = SyncOutcome::Error;
  }
}

bool requestJoin(const char* reason) {
  portENTER_CRITICAL(&passLock);
  const bool start = !taskRunning.load();
  if (start) {
    taskRunning.store(true);
    joinReason = reason;
  }
  portEXIT_CRITICAL(&passLock);
  if (!start) return false;
  stopRequested.store(false);
  TaskHandle_t created = nullptr;
  xTaskCreate(taskMain, "readerhub-sync", STACK_BYTES, nullptr, PRIORITY, &created);
  if (!created) {
    portENTER_CRITICAL(&passLock);
    taskRunning.store(false);
    joinReason = nullptr;
    portEXIT_CRITICAL(&passLock);
    LOG_ERR(TAG, "OOM: sync worker task (%u bytes of stack), no join", unsigned(STACK_BYTES));
    return false;
  }
  return true;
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
