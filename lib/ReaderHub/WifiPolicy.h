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

// Defaults for anything missing, unreadable or invalid.
WifiSettings parseWifiSettings(std::string_view json);
// {"wifi": "on-demand", "wifi-idle-off": 3.0}, the idle delay in minutes.
std::string formatWifiSettings(const WifiSettings& settings);

enum class Radio { Off, On, Connected };  // On: switched on, not connected
enum class Actor { Gesture, Automatic };
enum class RadioAction { None, SwitchOn, SwitchOff };

class WifiPolicy {
 public:
  WifiPolicy(WifiSettings settings, bool paused) : settings(settings), pausedNow(paused) {}

  bool mayUseNetwork(Actor actor, Radio radio) const;
  bool maySwitchOn(Actor actor) const;

  // A sync using the radio. The idle countdown restarts at each call; the manager calls useStarted()
  // before switching the radio on for a use.
  void useStarted(uint32_t nowMs);
  void useEnded(uint32_t nowMs);

  // An automatic sync ended as "no network": no automatic action until the pause is lifted.
  void automaticNoNetwork();
  void manualSync() { pausedNow = false; }
  void connectedElsewhere() { pausedNow = false; }
  void bootJoinSucceeded() { pausedNow = false; }

  RadioAction setMode(WifiMode mode, Radio radio);
  RadioAction atBoot() const;
  // switchedOnByManager: the manager, not an upstream screen, switched the radio on.
  RadioAction tick(uint32_t nowMs, Radio radio, Screen screen, bool switchedOnByManager);

  bool paused() const { return pausedNow; }
  WifiMode mode() const { return settings.mode; }

 private:
  WifiSettings settings;
  bool pausedNow;
  bool inUse = false;
  bool offWhenUnused = false;  // "Off" was chosen while a sync used the radio
  uint32_t lastUseMs = 0;
};

}  // namespace readerhub
