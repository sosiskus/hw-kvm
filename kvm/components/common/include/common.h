#pragma once
#include <cstdint>
#include <span>


namespace common {
  struct Frame {
    const std::span<uint16_t> data;
    uint16_t width, height;
  };

  struct Point {
    int x, y;
  };

  struct Pixel {
    uint16_t r, g, b;
  };
}