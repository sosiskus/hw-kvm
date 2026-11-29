#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>

#include "common.h"

// bits 0-10 - blue sum
// bits 11-20 - red sum
// bits 21-31 - green sum
template <int TileSize, int BlockSize> class PackedSumHash
{
public:
  static constexpr int blocks_ = TileSize / BlockSize;
  using Hash = std::array<uint32_t, blocks_ * blocks_>;

  void set_equality_threshold(int block_threshold, int tile_threshold)
  {
    block_threshold_ = block_threshold;
    tile_threshold_ = tile_threshold;
  }

  Hash calc(common::Frame data, int tile_x, int tile_y)
  {
    Hash sums{};
    // get one tile data
    std::span<const uint16_t> tile = data.data().subspan(
        (tile_y * TileSize) * data.width + (tile_x * TileSize), TileSize * data.width);

    for (int y = 0; y < TileSize; y++)
    {
      // get tile row, compacted
      const auto *row = reinterpret_cast<const uint32_t *>(tile.data() + y * data.width);
      const auto offset = (y / BlockSize) * blocks_;

      for (int i = 0; i < blocks_; i++)
      {
        // sum words so blocksize / 2
        for (int j = 0; j < BlockSize / 2; j++)
          sums[offset + i] += spread(row[i * BlockSize / 2 + j]);
      }
    }

    return sums;
  }

  bool is_equal(const Hash &a, const Hash &b)
  {
    int tile_r = 0, tile_g = 0, tile_b = 0;
    for (size_t i = 0; i < a.size(); i++)
    {
      // skip if blocks are equal
      if (a[i] == b[i])
        continue;

      const int diff_r = red(a[i]) - red(b[i]);
      // green have additional bit, scale it down
      const int diff_g = (green(a[i]) - green(b[i])) / 2;
      const int diff_b = blue(a[i]) - blue(b[i]);

      // compare local blocks sum first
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
  // takes G1 R0 B0 from R1G1B1R0G0B0
  static constexpr uint32_t spreadMask_ = 0b00000111111000001111100000011111;

  // make rgb sums spread out in a word, so they dont overflow
  static uint32_t spread(uint32_t word)
  {
    return (word & spreadMask_) + (std::rotr(word, 16) & spreadMask_);
  }

  // get color sums from word
  static int blue(uint32_t sum)
  {
    return sum & 0x7FF;
  }
  static int red(uint32_t sum)
  {
    return (sum >> 11) & 0x3FF;
  }
  static int green(uint32_t sum)
  {
    return sum >> 21;
  }

  int block_threshold_ = 0, tile_threshold_ = 0;
};
