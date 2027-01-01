#include "WifiPolicy.h"

#include <StreamingJsonParser.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace readerhub {

namespace {

constexpr double MS_PER_MINUTE = 60000.0;
constexpr int LEVEL_2_DBM = -70;
constexpr int LEVEL_3_DBM = -60;
constexpr int LEVEL_HYSTERESIS_DB = 3;

int levelAt(const int rssi, const int shift) {
  return 1 + int(rssi >= LEVEL_2_DBM + shift) + int(rssi >= LEVEL_3_DBM + shift);
}

struct ParseState {
  WifiSettings settings;
  int depth = 0;
  std::string key;
  bool unknownMode = false;
};

void onKey(void* ctx, const char* key, size_t len) {
  auto* s = static_cast<ParseState*>(ctx);
  s->key.assign(key, len);
}

void onString(void* ctx, const char* value, size_t len) {
  auto* s = static_cast<ParseState*>(ctx);
  if (s->depth != 1 || s->key != "wifi") return;
  const std::string_view v(value, len);
  if (v == "always") {
    s->settings.mode = WifiMode::Always;
  } else if (v == "off") {
    s->settings.mode = WifiMode::Off;
  } else if (v == "on-demand") {
    s->settings.mode = WifiMode::OnDemand;
  } else {
    s->unknownMode = true;
  }
}

void onNumber(void* ctx, const char* value, size_t len) {
  auto* s = static_cast<ParseState*>(ctx);
  if (s->depth != 1 || s->key != "wifi-idle-off") return;
  const std::string text(value, len);
  const double minutes = std::strtod(text.c_str(), nullptr);
  const double ms = minutes * MS_PER_MINUTE;
  if (std::isfinite(ms) && ms >= 0 && ms <= UINT32_MAX) s->settings.idleOffMs = static_cast<uint32_t>(std::llround(ms));
}

void onBool(void*, bool) {}
void onNull(void*) {}
void onObjectStart(void* ctx) { ++static_cast<ParseState*>(ctx)->depth; }
void onObjectEnd(void* ctx) { --static_cast<ParseState*>(ctx)->depth; }
void onArrayStart(void* ctx) { ++static_cast<ParseState*>(ctx)->depth; }
void onArrayEnd(void* ctx) { --static_cast<ParseState*>(ctx)->depth; }

}  // namespace

const char* wifiModeName(const WifiMode mode) {
  switch (mode) {
    case WifiMode::Always:
      return "always";
    case WifiMode::Off:
      return "off";
    case WifiMode::OnDemand:
      break;
  }
  return "on-demand";
}

WifiSettings parseWifiSettings(std::string_view json) {
  ParseState state;
  const JsonCallbacks callbacks{&state, onKey,         onString,    onNumber,     onBool,
                                onNull, onObjectStart, onObjectEnd, onArrayStart, onArrayEnd};
  StreamingJsonParser parser(callbacks);
  parser.feed(json.data(), json.size());
  if (parser.hasError() || state.depth != 0 || state.unknownMode) return WifiSettings{};
  return state.settings;
}

std::string formatWifiSettings(const WifiSettings& settings) {
  char minutes[32];
  snprintf(minutes, sizeof(minutes), "%.2f", settings.idleOffMs / MS_PER_MINUTE);
  return std::string("{\"wifi\": \"") + wifiModeName(settings.mode) + "\", \"wifi-idle-off\": " + minutes + "}";
}

bool pauseFlagValid(const uint32_t magic) { return magic == PAUSE_FLAG_MAGIC; }

int wifiLevel(const int rssi, const int previous) {
  if (rssi == 0) return 0;
  if (previous == 0) return levelAt(rssi, 0);
  const int up = levelAt(rssi, LEVEL_HYSTERESIS_DB);
  if (up > previous) return up;
  const int down = levelAt(rssi, -LEVEL_HYSTERESIS_DB);
  return down < previous ? down : previous;
}

bool WifiPolicy::mayUseNetwork(const Actor actor, const Radio radio) const {
  if (actor == Actor::Gesture) return true;
  if (pausedNow) return false;
  if (radio == Radio::Connected) return true;
  switch (settings.mode) {
    case WifiMode::OnDemand:
      return true;
    case WifiMode::Always:
      return radio == Radio::On;  // the join is ours; a radio switched off is not ours to switch on
    case WifiMode::Off:
      break;
  }
  return false;
}

void WifiPolicy::useStarted(const uint32_t nowMs) {
  inUse = true;
  offAfterUseNow = false;
  lastUseMs = nowMs;
}

void WifiPolicy::useEnded(const uint32_t nowMs) {
  inUse = false;
  lastUseMs = nowMs;
}

void WifiPolicy::automaticNoNetwork(const int64_t now) {
  if (settings.mode == WifiMode::Off) return;
  pausedNow = true;
  since = now;
}

bool WifiPolicy::expirePause(const int64_t now) {
  if (!pausedNow) return false;
  if (now < since) since = now;
  if (now - since < PAUSE_RETRY_SECONDS) return false;
  pausedNow = false;
  return true;
}

RadioAction WifiPolicy::setMode(const WifiMode mode, const Radio radio) {
  settings.mode = mode;
  liftPause();
  offWhenUnused = false;
  offAfterUseNow = false;
  if (mode == WifiMode::Always && radio == Radio::Off) return RadioAction::SwitchOn;
  if (mode == WifiMode::Off && radio != Radio::Off) {
    if (!inUse) return RadioAction::SwitchOff;
    offWhenUnused = true;  // tick() switches it off once the sync ends
  }
  return RadioAction::None;
}

RadioAction WifiPolicy::tick(const uint32_t nowMs, const Radio radio, const Screen screen,
                             const bool switchedOnByManager) {
  if (screen == Screen::Busy || screen == Screen::UsbDrive) offAfterUseNow = false;
  if (screen == Screen::UsbDrive) return radio == Radio::Off ? RadioAction::None : RadioAction::SwitchOff;
  if (screen == Screen::Busy || inUse) return RadioAction::None;
  if (offWhenUnused) {
    offWhenUnused = false;
    if (radio != Radio::Off) return RadioAction::SwitchOff;
  }
  if (settings.mode == WifiMode::Always) return radio == Radio::Off ? RadioAction::SwitchOn : RadioAction::None;
  const bool afterUse = offAfterUseNow;
  offAfterUseNow = false;
  if (radio != Radio::Off && switchedOnByManager && (afterUse || nowMs - lastUseMs >= settings.idleOffMs)) {
    return RadioAction::SwitchOff;
  }
  return RadioAction::None;
}

}  // namespace readerhub
