#pragma once
#include <functional>

#include "SyncRunner.h"
#include "WifiPolicy.h"

// The only owner of the radio outside upstream's network screens: the Wi-Fi position, the pause, the
// switches on and off (each logged to sync.log with its reason), over WifiPolicy. Any task may call it
// unless said otherwise.
namespace readerhub::wifi {

// Main task, in setup(): reads settings.json, the saved networks and the pause kept across a wake. In
// "always", the first tick() on a screen that does not own the radio hands the boot join to the sync worker
// (the boot screen counts as one that does).
void begin();
// Main task, every loop(): reads the radio every few seconds, when the screen changes and after a join, applies the
// policy (idle, USB drive, "always"), and asks for a redraw when the indicator changed (the radio, the level).
void tick();

Radio radio();
int level();  // 0 = unknown, 1 to 3
WifiMode mode();
// Main task. Saves settings.json, lifts the pause and switches the radio as the new position says. False, doing
// nothing, for the position already in place.
bool setMode(WifiMode mode);
bool paused();

enum class Acquire { Connected, NotAllowed, NoNetwork, Stopped };
// The network for a sync: the connected radio, or a join when the policy allows it. joining is called
// right before a join. Every result but NotAllowed must be followed by release() once the network is
// no longer used.
Acquire acquire(Actor actor, const StopCheck& stop, const std::function<void()>& joining = nullptr);
// acquire() for an extra automatic use that is not worth a join: false, nothing to release, unless the radio is
// already connected and the policy allows it.
bool acquireIfConnected();
void release();
// The wake or opening sync's last word, after release(): offAfterUse() when its own acquire() switched the radio on,
// connected or not. Only after a sync() that ran as Wake or Open: else the latest acquire() is an older sync's.
// reason ("wake", "open"), a literal, is logged with the switch-off. Any task.
void wakeSyncEnded(const char* reason);
// A manual sync, a join, a connection made elsewhere: lifts the pause, logged to sync.log with why when there was one.
void liftPause(const char* why);
// An automatic sync ended as "no network": pauses automatic actions.
void automaticNoNetwork();

// The sync worker's join pass ("always"): reason "boot", "auto" or "setting". Stops at stop() and when an
// upstream network screen or the USB drive is in front, leaving the radio to it.
void joinPass(const char* reason, const StopCheck& stop);

// Upstream's sleep-path join (main.cpp joinWifiForSleep), the sleep sync and the wake sync: asked before they use the
// network. Upstream's join is told how it ended (a skip for low battery is not a join: not told).
bool allowAutomaticJoin();
void automaticJoinResult(bool joined);

// Main task, in the sleep path once its network work is done.
void beforeSleep();

}  // namespace readerhub::wifi
