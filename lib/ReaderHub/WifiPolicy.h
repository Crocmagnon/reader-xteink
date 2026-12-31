#pragma once
#include <cstdint>
#include <string>
#include <string_view>

#include "Screens.h"

// The Wi-Fi position (/.reader-hub/settings.json) and the rules that say when the radio may be
// switched on or must go off. Pure: the clock and the radio state come in as arguments.
namespace readerhub {

enum class WifiMode { Always, OnDemand, Off };

struct WifiSettings {
  WifiMode mode = WifiMode::OnDemand;
  uint32_t idleOffMs = 180000;
};

// "always", "on-demand", "off": the file's values.
const char* wifiModeName(WifiMode mode);

// Defaults for anything missing, unreadable or invalid.
WifiSettings parseWifiSettings(std::string_view json);
// {"wifi": "on-demand", "wifi-idle-off": 3.0}, the idle delay in minutes.
std::string formatWifiSettings(const WifiSettings& settings);

// The pause survives a wake in RTC memory, which holds garbage after a power loss: the flag and its date count only
// next to this value.
constexpr uint32_t PAUSE_FLAG_MAGIC = 0x52485032;  // "RHP2"
bool pauseFlagValid(uint32_t magic);

// Then automatic actions are tried again; deep sleep counts.
constexpr int64_t PAUSE_RETRY_SECONDS = 4 * 3600;

// Signal bars, 1 to 3, from the RSSI in dBm; 0 (no reading) gives 0. A level changes only once the RSSI
// is past its threshold by a few dB, so a signal near a threshold does not redraw the screen at each check.
int wifiLevel(int rssi, int previous);

enum class Radio { Off, On, Connected };  // On: switched on, not connected
enum class Actor { Gesture, Automatic };
enum class RadioAction { None, SwitchOn, SwitchOff };

class WifiPolicy {
 public:
  // pausedSince and every `now` below: the wall clock in epoch seconds, set or not.
  WifiPolicy(WifiSettings settings, bool paused, int64_t pausedSince = 0)
      : settings(settings), pausedNow(paused), since(pausedSince) {}

  bool mayUseNetwork(Actor actor, Radio radio) const;

  // A sync using the radio. The idle countdown restarts at each call; the manager calls useStarted()
  // before switching the radio on for a use.
  void useStarted(uint32_t nowMs);
  void useEnded(uint32_t nowMs);

  // The use that just ended was the only reason for the radio: tick() switches it off without the idle
  // delay. Nothing in "always" or while a use runs; forgotten at the next use, at a change of position, and once a
  // screen that owns the radio is in front.
  void offAfterUse() {
    if (settings.mode != WifiMode::Always && !inUse) offAfterUseNow = true;
  }
  bool offAfterUsePending() const { return offAfterUseNow; }

  // An automatic sync ended as "no network": no automatic action until the pause is lifted.
  void automaticNoNetwork(int64_t now);
  // True when the pause ends here, being PAUSE_RETRY_SECONDS old. A clock set back restarts the count.
  bool expirePause(int64_t now);
  // A manual sync, a join, a connection made by another screen. True when automatic actions were paused.
  bool liftPause() {
    const bool was = pausedNow;
    pausedNow = false;
    return was;
  }

  RadioAction setMode(WifiMode mode, Radio radio);
  // switchedOnByManager: the manager, not an upstream screen, switched the radio on. In "always", the first call
  // on a quiet screen is the boot join.
  RadioAction tick(uint32_t nowMs, Radio radio, Screen screen, bool switchedOnByManager);

  bool paused() const { return pausedNow; }
  int64_t pausedSince() const { return since; }
  // "Off" was chosen while a sync used the radio: tick()'s next switch-off is the setting's.
  bool offPending() const { return offWhenUnused; }
  WifiMode mode() const { return settings.mode; }

 private:
  WifiSettings settings;
  bool pausedNow;
  int64_t since;
  bool inUse = false;
  bool offWhenUnused = false;
  bool offAfterUseNow = false;
  uint32_t lastUseMs = 0;
};

}  // namespace readerhub
