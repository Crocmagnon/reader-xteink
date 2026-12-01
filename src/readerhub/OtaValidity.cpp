#include "OtaValidity.h"

#ifndef SIMULATOR
#include <Logging.h>
#include <esp_ota_ops.h>

#include <cstdlib>

// The core's weak symbol has C linkage (esp32-hal-misc.c); a C++ definition would not override it.
// Returning true stops the core from marking the image valid at start-up.
extern "C" bool verifyRollbackLater() { return true; }

namespace readerhub {
namespace {

const char* stateName(esp_ota_img_states_t state) {
  switch (state) {
    case ESP_OTA_IMG_NEW:
      return "new";
    case ESP_OTA_IMG_PENDING_VERIFY:
      return "pending-verify";
    case ESP_OTA_IMG_VALID:
      return "valid";
    case ESP_OTA_IMG_INVALID:
      return "invalid";
    case ESP_OTA_IMG_ABORTED:
      return "aborted";
    default:
      return "undefined";
  }
}

}  // namespace

void logBootSlot() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  const bool known = running && esp_ota_get_state_partition(running, &state) == ESP_OK;
  LOG_INF("OTA", "Boot slot %s, state %s, version %s", running ? running->label : "?",
          known ? stateName(state) : "none", CROSSPOINT_VERSION);
#ifdef READER_XTEINK_OTA_CRASH_TEST
  abort();  // Test build (mise run build-crash-test): never paints, so an OTA to it must roll back.
#endif
}

void markFirmwareValid() {
  static bool done = false;
  if (done) return;
  done = true;
  esp_ota_img_states_t state;
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_PENDING_VERIFY) {
    return;  // As the core does: only a pending image needs marking.
  }
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
    LOG_INF("OTA", "firmware marked valid");
  } else {
    LOG_ERR("OTA", "marking the firmware valid failed");
  }
}

}  // namespace readerhub

#else

namespace readerhub {
void logBootSlot() {}
void markFirmwareValid() {}
}  // namespace readerhub

#endif
