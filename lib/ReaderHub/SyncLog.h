#pragma once
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>

// The sync log, /.reader-hub/sync.log: one line per event, the device's local time first.
namespace readerhub {

enum class SyncTrigger { Manual, Auto, Sleep, Wake, Open };

constexpr size_t SYNC_LOG_MAX_BYTES = 65536;

// "2026-12-02 19:03:48 sync auto"; detail, when not empty, follows in brackets.
std::string syncLogStart(const struct tm& local, SyncTrigger trigger, std::string_view detail = {});
// "2026-12-02 19:04:12 sync auto: offline after 24 s, Wi-Fi asked"
std::string syncLogEnd(const struct tm& local, SyncTrigger trigger, const char* outcome, uint32_t seconds,
                       bool wifiAsked);
// "2026-12-02 19:04:12 <text>"
std::string syncLogLine(const struct tm& local, std::string_view text);
// True when appending a line of lineSize bytes would take the file past SYNC_LOG_MAX_BYTES.
bool shouldRotate(size_t currentSize, size_t lineSize);

// Device only (src/readerhub/SyncLog.cpp). Opens, appends the line and its newline, closes; past the
// limit, sync.log is first renamed to sync.log.1, replacing the older one.
// Any task may call it.
void appendSyncLog(const std::string& line);
// Device only: appendSyncLog() of the line, stamped with the local time.
void logToCard(const std::string& text);
// Device only: unix seconds, TrustedTime's when it has them, else the system clock's.
int64_t nowSeconds();
// Device only: nowSeconds() in local time (the timezone setting applies), for the lines above.
struct tm localNow();

}  // namespace readerhub
