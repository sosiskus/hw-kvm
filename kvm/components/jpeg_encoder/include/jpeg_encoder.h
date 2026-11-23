#pragma once
#include <cstdint>
#include <set>
#include <span>
#include <vector>

#include "driver/jpeg_encode.h"
#include "esp_log.h"

#include "simple_hash.h"

class JpegEncoder {

public:
  JpegEncoder() {
    const jpeg_encode_engine_cfg_t eng_cfg = {
        .intr_priority = 0,
        .timeout_ms = 100, // must be larger that FPS
        .flags =
            {
                .allow_pd = 0,
            },
    };
    ESP_ERROR_CHECK(jpeg_new_encoder_engine(&eng_cfg, &hw_encoder_));

    // allocate tile buffer for max frame size
    const jpeg_encode_memory_alloc_cfg_t in_cfg = {
        .buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER};

    size_t size = 0;
    auto mem =
        jpeg_alloc_encoder_mem(1280 * 720 * sizeof(uint16_t), &in_cfg, &size);
    if (mem)
      tile_buffer_ = {static_cast<uint16_t *>(mem), size / sizeof(uint16_t)};

    // allocate jpeg output buffer for max frame size
    const jpeg_encode_memory_alloc_cfg_t out_cfg = {
        .buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER};
    mem = jpeg_alloc_encoder_mem(1280 * 720 * sizeof(uint8_t), &out_cfg, &size);
    if (mem)
      jpeg_outbuf_ = {static_cast<uint8_t *>(mem), size / sizeof(uint8_t)};
  }
  ~JpegEncoder() {
    jpeg_del_encoder_engine(hw_encoder_);
    free(tile_buffer_.data());
  }

  // Encodes a frame of RGB data into JPEG format.
  // rgb_bits: An array of 3 uint8_t values representing the RGB color depth.
  void encode(common::Frame frame) {

    // calc tiles per frame
    auto tiles_x = frame.width / tile_size_;
    auto tiles_y = frame.height / tile_size_;
    current_frame_tile_hashes_.resize(tiles_x * tiles_y);
    frames_to_encode_.resize(tiles_x * tiles_y);

    if (!prev_frame_tile_hashes_.empty()) {
      // calc hash of each tile in frame
      for (int tile_y = 0; tile_y < tiles_y; tile_y++) {
        for (int tile_x = 0; tile_x < tiles_x; tile_x++) {
          const auto hash = SimpleHash::calc(frame, tile_x, tile_y, tile_size_);

          // find hash in previous frame hashes
          auto &prev_hash = prev_frame_tile_hashes_[tile_y * tiles_x + tile_x];
          if (hash != prev_hash)
            frames_to_encode_.push_back({tile_x, tile_y});

          current_frame_tile_hashes_[tile_y * tiles_x + tile_x] = hash;
        }
      }
    } else {
      // first frame, encode all tiles
      for (int tile_y = 0; tile_y < tiles_y; tile_y++) {
        for (int tile_x = 0; tile_x < tiles_x; tile_x++) {
          frames_to_encode_.push_back({tile_x, tile_y});
        }
      }
    }

    // store new hash for next frame comparison
    prev_frame_tile_hashes_ = current_frame_tile_hashes_;

    // encode tiles into jpeg
    if (!encode_tiles_jpeg(frame))
      ESP_LOGE("JpegEncoder", "Failed to encode tiles into jpeg");
  }

  std::span<const uint8_t> get_jpeg_outbuf() { return jpeg_outbuf_; }
  std::span<const common::Point> get_dirty_tiles() { return frames_to_encode_; }

private:
  static constexpr int tile_size_ = 16;

  bool encode_tiles_jpeg(const common::Frame frame) {

    const int tiles_per_row_ = frame.width / tile_size_;

    // copy tile data into tile buffer and encode
    int tile_idx = 0;
    uint32_t rows = 0;
    for (const auto &tile : frames_to_encode_) {
      const int tile_offset_x = (tile_idx % tiles_per_row_) * tile_size_;
      const int tile_offset_y = (tile_idx / tiles_per_row_) * tile_size_;

      // copy tile data into tile buffer
      for (int y = 0; y < tile_size_; y++) {
        auto src_row = frame.data.subspan(
            (tile.y * tile_size_ + y) * frame.width + tile.x * tile_size_,
            tile_size_);
        auto dst_row = tile_buffer_.subspan(
            ((tile_offset_y + y) * frame.width + tile_offset_x), tile_size_);
        std::copy(src_row.begin(), src_row.end(), dst_row.begin());
      }
      tile_idx++;
      rows = tile_offset_y + tile_size_;
    }

    jpeg_encode_cfg_t cfg = {
        .height = rows,
        .width = frame.width,
        .src_type = JPEG_ENCODE_IN_FORMAT_RGB565,
        .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
        .image_quality = 80,
        .pixel_reverse = false,
    };

    // encode tile buffer into jpeg
    uint32_t jpeg_size = 0;
    auto ret = jpeg_encoder_process(
        hw_encoder_, &cfg, reinterpret_cast<uint8_t *>(tile_buffer_.data()),
        rows * frame.width * sizeof(uint16_t), jpeg_outbuf_.data(),
        jpeg_outbuf_.size(), &jpeg_size);
    if (ret != ESP_OK) {
      ESP_LOGE("JpegEncoder", "Failed to encode jpeg: %d", ret);
      return false;
    }

    return true;
  }

  std::vector<uint32_t> prev_frame_tile_hashes_;
  std::vector<uint32_t> current_frame_tile_hashes_;
  std::vector<common::Point> frames_to_encode_;

  // tile buffer is same width as frame.width and at most frame.height height in
  // bytes
  std::span<uint16_t> tile_buffer_;
  std::span<uint8_t> jpeg_outbuf_;

  jpeg_encoder_handle_t hw_encoder_ = nullptr;
};