#pragma once
#include <functional>
#include <optional>
#include <string>

// /.reader-hub/firmware-check: the daily update check after a sync, and what the status line announces from it
// (rules in lib/ReaderHub/FirmwareOffer.h). Kept out of state.bin. Not under a HubLock: it takes it.
namespace readerhub {

// A check was sent: dates it. latest: the version the server offers, "" for none, nullopt when it did not say.
void recordFirmwareCheck(const std::optional<std::string>& latest);
// This version was written to the other slot: after a rollback it is not announced again.
void recordFirmwareInstall(const std::string& version);
bool firmwareUpdateAnnounced();
// Sync worker: asks reader-hub for its firmware when the last check is a day old.
void checkFirmwareDaily(const std::function<bool()>& stop);

}  // namespace readerhub
