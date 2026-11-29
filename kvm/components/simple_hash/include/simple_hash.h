#pragma once
#include <cstdint>
#include <span>

#include "common.h"

// Uses djb2 hash func
class SimpleHash {
public:
  SimpleHash() = default;
  ~SimpleHash() = default;

  // no copy or assignment
  SimpleHash(const SimpleHash &) = delete;
  SimpleHash &operator=(const SimpleHash &) = delete;

  // this effectively supports only 16x16 and 8x8 tiles 
  static uint32_t calc(common::Frame data, int tile_x, int tile_y, int tile_size) {
    uint32_t hash = 5381;
    for (int i = 0; i < tile_size; i++) {
      auto row = reinterpret_cast<const uint32_t*>(data.data().data() + (tile_y * tile_size + i) * data.width + tile_x * tile_size);
      
      // hash every 32bit word in the row
      for (int j = 0; j < tile_size / 2; j++) {
        hash = ((hash << 5) + hash) + row[j];
      }
    }

    return hash;
  }

};