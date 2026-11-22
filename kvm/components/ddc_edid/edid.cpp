#include "edid.h"

#include "driver/rtc_io.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ulp_lp_core.h"

#include "ulp_main.h" // generated from ulp/edid_lp.c

#include <cstring>


extern const uint8_t ulp_main_bin_start[] asm("_binary_ulp_main_bin_start");
extern const uint8_t ulp_main_bin_end[] asm("_binary_ulp_main_bin_end");

bool Edid::start_advertise(std::span<const uint8_t, 128> img, gpio_num_t sda,
                           gpio_num_t scl) {
  // hand gpios to ULP
  bool ok = true;
  for (const gpio_num_t pin : {sda, scl}) {
    ok &= rtc_gpio_init(pin) == ESP_OK;
    ok &= rtc_gpio_pullup_dis(pin) == ESP_OK;
    ok &= rtc_gpio_pulldown_dis(pin) == ESP_OK;
    ok &= rtc_gpio_set_level(pin, 1) == ESP_OK;
    ok &= rtc_gpio_set_direction(pin, RTC_GPIO_MODE_INPUT_OUTPUT_OD) == ESP_OK;
  }
  if (!ok) {
    ESP_LOGE("Edid", "Failed to initialize GPIOs for ULP");
    return false;
  }

    // load ULP binary and set up the image
    if (ulp_lp_core_load_binary(ulp_main_bin_start,
                              ulp_main_bin_end - ulp_main_bin_start) != ESP_OK) {
      ESP_LOGE("Edid", "Failed to load ULP binary");
      return false;
    }
    // copy edid to ULP memory, and set the pins
    std::memcpy(reinterpret_cast<void *>(&ulp_edid), img.data(), img.size());
    ulp_sda_pin = rtc_io_number_get(sda);
    ulp_scl_pin = rtc_io_number_get(scl);

    // start the ULP program
    ulp_lp_core_cfg_t cfg{};
    cfg.wakeup_source = ULP_LP_CORE_WAKEUP_SOURCE_HP_CPU;

    return ulp_lp_core_run(&cfg) == ESP_OK;
}