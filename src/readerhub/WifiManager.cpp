#include "WifiManager.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <atomic>
#include <ctime>
#include <string>
#include <vector>

#include "Storage.h"
#include "SyncLog.h"
#include "SyncWorker.h"
#include "WifiCredentialStore.h"
#include "activities/ActivityManager.h"

// main.cpp: the saved networks to try, best first (the sleep path's choice).
std::vector<WifiCredential> pickSleepNetworks();

#define TAG "RHUB"

namespace readerhub::wifi {
namespace {

// Survives deep sleep and restarts, not a power loss: the pause ends with it.
RTC_NOINIT_ATTR uint32_t wifiPauseMagic;
RTC_NOINIT_ATTR uint32_t wifiPaused;
RTC_NOINIT_ATTR int64_t wifiPausedSince;

constexpr unsigned long CHECK_MS = 3000;
constexpr unsigned long JOIN_TIMEOUT_MS = 10000;  // per network, as the sleep path
constexpr size_t MAX_SETTINGS_BYTES = 512;

// Under the mutex.
WifiSettings saved;
WifiPolicy policy(saved, false);
bool switchedOnByManager = false;
bool acquireSwitchedOn = false;   // by the latest acquire()
const char* afterUseReason = "";  // what wifi off is logged as, given to wakeSyncEnded()
Radio seenRadio = Radio::Off;
int seenLevel = 0;
// From beginJoin() to the end of joinOwned(), our code calls the Wi-Fi driver only from the joining task (upstream's
// loop still reads WiFi.getMode()): the radio shown is the one it publishes.
bool joinInProgress = false;

// Set by any task when the radio changed: the main task's next tick() reads it.
std::atomic<bool> checkNow{true};

// Main task only.
// The reason of tick()'s next switch-on in "always": the boot join until a join pass starts.
const char* switchOnReason = "boot";

void requestJoin(const char* reason) {
  if (worker::requestJoin(reason)) switchOnReason = "auto";
}

SemaphoreHandle_t mutex() {
  static SemaphoreHandle_t m = xSemaphoreCreateMutex();
  return m;
}

// Never held across a join: only the radio's reads and its switch-off, so the check and the act are one step. During a
// join (joinInProgress) our code calls the driver only from the joining task, outside it.
struct Guard {
  Guard() { xSemaphoreTake(mutex(), portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(mutex()); }
  Guard(const Guard&) = delete;
  Guard& operator=(const Guard&) = delete;
};

std::string settingsPath() { return std::string(DIR) + "/settings.json"; }

Radio readRadio() {
  if (WiFi.getMode() == WIFI_MODE_NULL) return Radio::Off;
  return WiFi.status() == WL_CONNECTED ? Radio::Connected : Radio::On;
}

// Under the mutex, once the caller may join with the radio not connected. True when the join switches it on.
bool beginJoin(const Radio current) {
  policy.useStarted(millis());
  const bool switchingOn = current == Radio::Off;
  if (switchingOn) switchedOnByManager = true;
  joinInProgress = true;
  seenRadio = Radio::On;
  seenLevel = 0;
  return switchingOn;
}

// Not trustedNow(): it never goes back, and it is 0 on a clock never set.
int64_t wallClock() { return int64_t(time(nullptr)); }

void keepPause() {
  wifiPausedSince = policy.pausedSince();
  wifiPaused = policy.paused() ? 1 : 0;
  wifiPauseMagic = PAUSE_FLAG_MAGIC;
}

void switchOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  switchedOnByManager = false;
}

// The card belongs to the computer while the USB drive is shown: serial only then.
void logEvent(const std::string& text, const bool toCard = true) {
  LOG_INF(TAG, "%s", text.c_str());
  if (toCard) appendSyncLog(syncLogLine(localNow(), text));
}

void logResumed(const char* why) {
  logEvent(std::string("automatic syncs resumed: ") + why, currentScreen() != Screen::UsbDrive);
}

// Under the mutex; the caller logs once out of it.
bool expirePause() {
  const bool expired = policy.expirePause(wallClock());
  keepPause();  // the date too may have moved
  return expired;
}

void logExpired(const bool expired) {
  if (expired) logResumed("4 h passed");
}

// An upstream network screen or the USB drive: the radio is theirs.
bool screenOwnsRadio() {
  const Screen screen = currentScreen();
  return screen == Screen::Busy || screen == Screen::UsbDrive;
}

// Joins a saved network as the sleep path does (main.cpp joinWifiForSleep), bounded per network. A failed
// join leaves the radio on, not connected, and not trying further; one stopped for a screen that owns the
// radio leaves it as it is.
bool joinSaved(const StopCheck& stop) {
  WiFi.mode(WIFI_STA);
  const std::vector<WifiCredential> networks = pickSleepNetworks();
  WiFi.persistent(false);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  for (const WifiCredential& network : networks) {
    LOG_INF(TAG, "joining %s", network.ssid.c_str());
    WiFi.disconnect(true, true);
    delay(100);
    WiFi.begin(network.ssid.c_str(), network.password.c_str());
    const unsigned long deadline = millis() + JOIN_TIMEOUT_MS;
    while (WiFi.status() != WL_CONNECTED && millis() < deadline && !stop()) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
      trustedtime::startSync();
      return true;
    }
    if (stop()) break;
  }
  if (!(stop() && screenOwnsRadio())) WiFi.disconnect();
  LOG_INF(TAG, "no saved network joined (%u saved in range)", unsigned(networks.size()));
  return false;
}

// After beginJoin(), outside the mutex: logs a switch-on and joins. The caller ends the use (release()).
bool joinOwned(const bool switchingOn, const char* reason, const StopCheck& stop) {
  if (switchingOn) logEvent(std::string("wifi on: ") + reason);
  checkNow = true;  // the indicator shows the search
  const bool joined = joinSaved(stop);
  {
    Guard guard;
    joinInProgress = false;
    seenRadio = readRadio();
    seenLevel = seenRadio == Radio::Connected ? wifiLevel(WiFi.RSSI(), 0) : 0;
  }
  checkNow = true;
  return joined;
}

// tick()'s reading of the radio and the policy, under the mutex.
void applyPolicy(const unsigned long now, const Screen screen, const char*& offReason, bool& switchOn,
                 bool& connectedElsewhere) {
  Radio current = readRadio();
  // A radio of ours not connected (a failed join) is the screen's from here: a connection it makes is not ours to
  // idle off, and it lifts the pause. Ours, connected, stays ours (tick() runs at once on a screen change).
  if (screen == Screen::Busy && current != Radio::Connected) switchedOnByManager = false;
  connectedElsewhere = current == Radio::Connected && !switchedOnByManager && policy.paused();
  const bool forSetting = policy.offPending();
  const bool forWake = policy.offAfterUsePending();
  switch (policy.tick(now, current, screen, switchedOnByManager)) {
    case RadioAction::SwitchOff:
      offReason = screen == Screen::UsbDrive ? "usb" : forSetting ? "setting" : forWake ? afterUseReason : "idle";
      switchOff();
      current = Radio::Off;
      break;
    case RadioAction::SwitchOn:
      switchOn = true;
      break;
    case RadioAction::None:
      break;
  }
  keepPause();
  seenLevel = current == Radio::Connected ? wifiLevel(WiFi.RSSI(), seenLevel) : 0;
  seenRadio = current;
}

}  // namespace

void begin() {
  // Loaded here, on the main task, once: joins on the worker only read the store, which the Wi-Fi screen may
  // change meanwhile (it keeps the store in memory up to date).
  WIFI_STORE.loadFromFile();
  WifiSettings settings;
  std::string json;
  const std::string path = settingsPath();
  if (Storage.exists(path.c_str()) && Storage.readFileToString(TAG, path, MAX_SETTINGS_BYTES, json)) {
    settings = parseWifiSettings(json);
  }
  const bool pausedAtBoot = pauseFlagValid(wifiPauseMagic) && wifiPaused != 0;
  {
    Guard guard;
    saved = settings;
    policy = WifiPolicy(settings, pausedAtBoot, pausedAtBoot ? wifiPausedSince : 0);
    keepPause();
  }
  LOG_INF(TAG, "wifi position %s, idle off after %lu s%s", wifiModeName(settings.mode),
          (unsigned long)(settings.idleOffMs / 1000), pausedAtBoot ? ", automatic syncs paused" : "");
}

void tick() {
  static unsigned long lastCheck = 0;
  static Screen lastScreen = Screen::SyncFriendly;
  const Screen screen = currentScreen();
  const unsigned long now = millis();
  if (!checkNow && screen == lastScreen && now - lastCheck < CHECK_MS) return;
  checkNow = false;
  lastCheck = now;
  lastScreen = screen;

  const char* offReason = nullptr;
  bool switchOn = false;
  bool connectedElsewhere = false;
  bool changed;
  bool expired;
  {
    static Radio shownRadio = Radio::Off;
    static int shownLevel = 0;
    Guard guard;
    expired = expirePause();
    if (!joinInProgress) applyPolicy(now, screen, offReason, switchOn, connectedElsewhere);
    changed = seenRadio != shownRadio || seenLevel != shownLevel;  // what the indicator shows
    shownRadio = seenRadio;
    shownLevel = seenLevel;
  }
  logExpired(expired);
  if (connectedElsewhere) liftPause("connected by another screen");
  if (offReason) logEvent(std::string("wifi off: ") + offReason, screen != Screen::UsbDrive);
  if (switchOn) requestJoin(switchOnReason);
  // Headers show the indicator, but only the screens where a sync may run redraw for it (a refresh costs); the others
  // keep the state of their last redraw.
  if (changed && screen == Screen::SyncFriendly) activityManager.requestUpdate();
}

Radio radio() {
  Guard guard;
  return seenRadio;
}

int level() {
  Guard guard;
  return seenLevel;
}

WifiMode mode() {
  Guard guard;
  return policy.mode();
}

bool paused() {
  Guard guard;
  return policy.paused();
}

bool setMode(const WifiMode mode) {
  RadioAction action;
  WifiSettings settings;
  bool wasPaused;
  {
    Guard guard;
    if (mode == policy.mode()) {
      LOG_INF(TAG, "wifi position %s, unchanged", wifiModeName(mode));
      return false;
    }
    const Radio current = joinInProgress ? seenRadio : readRadio();
    wasPaused = policy.paused();
    action = policy.setMode(mode, current);
    if (action == RadioAction::SwitchOff) switchOff();
    keepPause();
    saved.mode = mode;
    settings = saved;
  }
  checkNow = true;
  const std::string path = settingsPath();
  Storage.mkdir(DIR);
  const bool written = Storage.writeFile(path.c_str(), String(formatWifiSettings(settings).c_str()));
  LOG_INF(TAG, "wifi position %s%s", wifiModeName(mode), written ? "" : ", settings.json NOT written");
  if (wasPaused) logResumed("setting");
  if (action == RadioAction::SwitchOff) logEvent("wifi off: setting");
  if (action == RadioAction::SwitchOn) requestJoin("setting");
  return true;
}

Acquire acquire(const Actor actor, const StopCheck& stop, const std::function<void()>& joining) {
  bool switchingOn = false;
  bool expired;
  bool allowed;
  Radio current;
  {
    Guard guard;
    acquireSwitchedOn = false;
    expired = expirePause();
    current = readRadio();
    allowed = policy.mayUseNetwork(actor, current);
    if (!allowed) {
      LOG_INF(TAG, "network not allowed: position %s%s", wifiModeName(policy.mode()),
              policy.paused() ? ", automatic syncs paused" : "");
    } else if (current == Radio::Connected) {
      policy.useStarted(millis());
    } else {
      switchingOn = beginJoin(current);
      acquireSwitchedOn = switchingOn;
    }
  }
  logExpired(expired);
  if (!allowed) return Acquire::NotAllowed;
  if (current == Radio::Connected) return Acquire::Connected;
  if (joining) joining();
  if (joinOwned(switchingOn, actor == Actor::Gesture ? "gesture" : "auto", stop)) return Acquire::Connected;
  return stop() ? Acquire::Stopped : Acquire::NoNetwork;
}

bool acquireIfConnected() {
  Guard guard;
  const Radio current = readRadio();
  if (current != Radio::Connected || !policy.mayUseNetwork(Actor::Automatic, current)) return false;
  policy.useStarted(millis());
  return true;
}

void release() {
  Guard guard;
  policy.useEnded(millis());
}

void wakeSyncEnded(const char* reason) {
  {
    Guard guard;
    afterUseReason = reason;
    if (acquireSwitchedOn) policy.offAfterUse();
  }
  checkNow = true;
}

void liftPause(const char* why) {
  bool lifted;
  {
    Guard guard;
    lifted = policy.liftPause();
    keepPause();
  }
  if (lifted) logResumed(why);
}

void automaticNoNetwork() {
  bool pausedNow;
  {
    Guard guard;
    const bool before = policy.paused();
    policy.automaticNoNetwork(wallClock());
    keepPause();
    pausedNow = !before && policy.paused();
  }
  if (pausedNow) logEvent("automatic syncs paused: no network");
}

void joinPass(const char* reason, const StopCheck& stopAsked) {
  // Another position chosen meanwhile stops it too: "off" then switches the radio off once it ends.
  const StopCheck stop = [&] { return stopAsked() || screenOwnsRadio() || mode() != WifiMode::Always; };
  bool switchingOn;
  {
    Guard guard;
    const Radio current = readRadio();
    // The position may have changed since the join was asked.
    if (policy.mode() != WifiMode::Always || current == Radio::Connected) return;
    if (stopAsked() || screenOwnsRadio()) {
      LOG_INF(TAG, "join (%s) not started: a screen owns the radio, or a stop was asked", reason);
      return;
    }
    switchingOn = beginJoin(current);
  }
  const bool joined = joinOwned(switchingOn, reason, stop);
  if (!joined && stop()) LOG_INF(TAG, "join (%s) stopped", reason);
  release();
  if (joined) liftPause("joined");
}

bool allowAutomaticJoin() {
  bool expired;
  bool allowed;
  {
    Guard guard;
    expired = expirePause();
    allowed = policy.mayUseNetwork(Actor::Automatic, readRadio());
    if (!allowed) {
      LOG_INF(TAG, "automatic join not allowed: position %s%s", wifiModeName(policy.mode()),
              policy.paused() ? ", automatic syncs paused" : "");
    }
  }
  logExpired(expired);
  return allowed;
}

void automaticJoinResult(const bool joined) {
  logEvent(joined ? "wifi on: auto (sleep path)" : "wifi on: auto (sleep path), no network joined");
  if (!joined) automaticNoNetwork();
}

void beforeSleep() {
  bool wasOn;
  {
    Guard guard;
    wasOn = readRadio() != Radio::Off;
    if (wasOn) switchOff();
  }
  if (wasOn) logEvent("wifi off: sleep");
}

}  // namespace readerhub::wifi
