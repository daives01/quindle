#include "OtaHealth.h"

#include <Logging.h>
#include <esp_ota_ops.h>

// Arduino's weak default confirms a pending image before setup() runs, so an
// update that crashes in setup() would be kept and boot-loop. Defer it.
extern "C" bool verifyRollbackLater() { return true; }

void otahealth::confirmOnce(const bool healthy) {
  static bool done = false;
  if (done || !healthy) return;
  done = true;
  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
      state != ESP_OTA_IMG_PENDING_VERIFY) {
    return;
  }
  const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
  if (err == ESP_OK) {
    LOG_INF("OTA", "Update confirmed after first screen");
  } else {
    LOG_ERR("OTA", "Update confirmation failed: %s", esp_err_to_name(err));
  }
}
