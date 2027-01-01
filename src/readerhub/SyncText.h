#pragma once
#include <cstdint>
#include <string>

#include "Persistence.h"

// The words for a sync's result, on the reader-hub screen and in the open book.
namespace readerhub {

// Below this, the clock was never set: no time is shown.
constexpr int64_t MIN_PLAUSIBLE_EPOCH = 1735689600;  // 2025-01-01

// Why the sync did not succeed; "" for Ok. paused: the network's automatic pause, which explains a join not tried.
std::string outcomeText(SyncOutcome outcome, bool paused, unsigned queued);
// Why the sleep sync was skipped on a low battery.
std::string batteryLowText(unsigned queued);
// "Synced at 19:03"; "Synced" for a clock never set.
std::string syncedAtText(int64_t at);

}  // namespace readerhub
