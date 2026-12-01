#pragma once

// Rollback of a bad OTA image (docs/superpowers/specs/2026-12-01-ota-via-reader-hub-design.md, "Rollback").
// OtaValidity.cpp overrides the core's weak verifyRollbackLater(), so a new image stays PENDING_VERIFY
// until markFirmwareValid(); one that never gets there is rolled back by the bootloader at the next boot.
// Both are no-ops in the simulator.
namespace readerhub {

// Logs the running slot and its OTA state ([OTA]).
void logBootSlot();
// Marks the running image valid if it is pending verification. Once per boot: call it after the first
// screen is painted and before deep sleep (a wake resets through the bootloader).
void markFirmwareValid();

}  // namespace readerhub
