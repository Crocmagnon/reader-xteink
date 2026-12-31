#include "SyncLog.h"

#include <cstdio>

namespace readerhub {
namespace {

const char* triggerName(const SyncTrigger trigger) {
  switch (trigger) {
    case SyncTrigger::Manual:
      return "manual";
    case SyncTrigger::Auto:
      return "auto";
    case SyncTrigger::Wake:
      return "wake";
    case SyncTrigger::Open:
      return "open";
    case SyncTrigger::Sleep:
      break;
  }
  return "sleep";
}

}  // namespace

std::string syncLogLine(const struct tm& local, const std::string_view text) {
  char stamp[24];
  snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d ", local.tm_year + 1900, local.tm_mon + 1,
           local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
  return std::string(stamp).append(text);
}

std::string syncLogStart(const struct tm& local, const SyncTrigger trigger, const std::string_view detail) {
  std::string text = std::string("sync ") + triggerName(trigger);
  if (!detail.empty()) text.append(" (").append(detail).append(")");
  return syncLogLine(local, text);
}

std::string syncLogEnd(const struct tm& local, const SyncTrigger trigger, const char* outcome, const uint32_t seconds,
                       const bool wifiAsked) {
  std::string text =
      std::string("sync ") + triggerName(trigger) + ": " + outcome + " after " + std::to_string(seconds) + " s";
  if (wifiAsked) text += ", Wi-Fi asked";
  return syncLogLine(local, text);
}

bool shouldRotate(const size_t currentSize, const size_t lineSize) {
  return currentSize + lineSize > SYNC_LOG_MAX_BYTES;
}

}  // namespace readerhub
