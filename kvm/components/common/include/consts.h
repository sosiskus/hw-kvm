#pragma once
#include <cstdint>
#include <span>
#include <string_view>

#include "driver/gpio.h"

extern const uint8_t edid_bin_start[] asm("_binary_edid_bin_start");

namespace common
{
inline constexpr std::span<const uint8_t, 128> edidImage{edid_bin_start, 128};

// DDC (EDID) i2c pins
inline constexpr gpio_num_t edidSdaPin = GPIO_NUM_21;
inline constexpr gpio_num_t edidSclPin = GPIO_NUM_22;

// NVS storage name
inline constexpr std::string_view nvsStorageName = "storage";

// NVS entity names
inline constexpr std::string_view nvsWiFiStaName = "wifi_sta_name";
inline constexpr std::string_view nvsWiFiStaPass = "wifi_sta_pass";
inline constexpr std::string_view nvsFirstConfigFlag = "first_config";

// default AP credentials
inline constexpr std::string_view defaultApSsid = "KVM-AP";
inline constexpr std::string_view defaultApPass = "12345678";

// pause between wifi scans
inline constexpr int wifiSearchIntervalMs = 1000;
inline constexpr int fsmEventQueueSize = 16;
} // namespace common
