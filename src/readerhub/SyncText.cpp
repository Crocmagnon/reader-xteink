#include "SyncText.h"

#include <I18n.h>

#include <cstdio>
#include <ctime>

namespace readerhub {

std::string outcomeText(const SyncOutcome outcome, const bool paused, const unsigned queued) {
  char text[96];
  if (paused && (outcome == SyncOutcome::Offline || outcome == SyncOutcome::NotAllowed)) {
    snprintf(text, sizeof(text), tr(STR_RH_PAUSED), queued);
    return text;
  }
  switch (outcome) {
    case SyncOutcome::Offline:
      snprintf(text, sizeof(text), tr(STR_RH_OFFLINE), queued);
      return text;
    case SyncOutcome::Unreachable:
      return tr(STR_RH_UNREACHABLE);
    case SyncOutcome::TokenRefused:
      return tr(STR_RH_TOKEN_REFUSED);
    case SyncOutcome::Error:
      return tr(STR_RH_SYNC_FAILED);
    case SyncOutcome::Stopped:
      snprintf(text, sizeof(text), tr(STR_RH_STOPPED), queued);
      return text;
    case SyncOutcome::NotAllowed:
      snprintf(text, sizeof(text), tr(STR_RH_WIFI_OFF), queued);
      return text;
    case SyncOutcome::Ok:
      break;
  }
  return "";
}

std::string batteryLowText(const unsigned queued) {
  char text[96];
  snprintf(text, sizeof(text), tr(STR_RH_BATTERY_LOW), queued);
  return text;
}

std::string syncedAtText(const int64_t at) {
  if (at < MIN_PLAUSIBLE_EPOCH) return tr(STR_RH_SYNCED);
  const time_t t = time_t(at);
  tm local{};
  localtime_r(&t, &local);
  char text[64];
  snprintf(text, sizeof(text), tr(STR_RH_SYNCED_AT), local.tm_hour, local.tm_min);
  return text;
}

}  // namespace readerhub
