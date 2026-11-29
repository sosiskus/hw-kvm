#pragma once
#include <array>
#include <cstdint>
#include <cstdlib>

#include "common.h"

template <int TileSize, int BlockSize>
class SumHash
{
public:
  static constexpr int blocks_ = TileSize / BlockSize; // blocks per tile row

  using Hash = std::array<common::Pixel, blocks_ * blocks_>;

  void set_equality_threshold(int block_threshold, int tile_threshold)
  {
    block_threshold_ = block_threshold;
    tile_threshold_ = tile_threshold;
  }

  Hash calc(common::Frame data, int tile_x, int tile_y)
  {
    Hash sums{};
    for (int y = 0; y < TileSize; y++)
    {
      for (int x = 0; x < TileSize; x++)
      {

        // get RGB565 pixel value
        const uint16_t pixel =
            data.data().subspan((tile_y * TileSize + y) * data.width + (tile_x * TileSize + x), 1)[0];

        // calc to which block pixel belongs
        const int sum_idx = (y / BlockSize) * blocks_ + (x / BlockSize);

        auto &sum = sums[sum_idx];
        sum.r += pixel >> 11;         // top 5 bits
        sum.g += (pixel >> 5) & 0x3F; // middle 6 bits
        sum.b += pixel & 0x1F;        // low 5 bits
      }
    }

    return sums;
  }

  bool is_equal(const Hash &a, const Hash &b)
  {
    int tile_r = 0, tile_g = 0, tile_b = 0;
    for (size_t i = 0; i < a.size(); i++)
    {
      const int diff_r = a[i].r - b[i].r;
      // green have additional bit, so scale it down
      const int diff_g = (a[i].g - b[i].g) / 2;
      const int diff_b = a[i].b - b[i].b;

      // compare local 4x4 blocks sum first
      if (std::abs(diff_r) > block_threshold_ || std::abs(diff_g) > block_threshold_ ||
          std::abs(diff_b) > block_threshold_)
        return false;

      tile_r += diff_r;
      tile_g += diff_g;
      tile_b += diff_b;
    }

    // compare whole tile sum
    return !(
        (std::abs(tile_r) > tile_threshold_ || std::abs(tile_g) > tile_threshold_ ||
         std::abs(tile_b) > tile_threshold_));
  }

private:
  int block_threshold_ = 0, tile_threshold_ = 0;
};
