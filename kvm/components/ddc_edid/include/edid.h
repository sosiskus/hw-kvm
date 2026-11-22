#pragma once

#include "driver/gpio.h"
#include <cstdint>
#include <span>

class Edid {
public:
  Edid() = default;
  ~Edid() = default;

  // no copy or assignment
  Edid(const Edid &) = delete;
  Edid &operator=(const Edid &) = delete;

  static bool start_advertise(std::span<const uint8_t, 128> img, gpio_num_t sda, gpio_num_t scl);
};