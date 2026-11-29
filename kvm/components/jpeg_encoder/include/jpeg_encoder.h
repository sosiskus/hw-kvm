#pragma once
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <span>
#include <vector>

#include "driver/jpeg_encode.h"
#include "esp_log.h"

#include "jpeg_hw_encoder.h"
#include "packed_sum_hash.h"
#include "simple_hash.h"
#include "sum_hash.h"

class JpegEncoder
{

public:
  JpegEncoder()
  {
    // allocate tile buffer for max frame size
    const jpeg_encode_memory_alloc_cfg_t in_cfg = {.buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER};

    // // alloc tile buffer queue
    // for (auto &buf : tile_buffer_)
    // {
    //   size_t size = 0;
    //   auto mem = jpeg_alloc_encoder_mem(1280 * 720 * sizeof(uint16_t), &in_cfg, &size);
    //   if (mem)
    //   {
    //     buf = {static_cast<uint16_t *>(mem), size / sizeof(uint16_t)};
    //   }
    //   else
    //   {
    //     assert(false && "Failed to allocate tile buffer");
    //   }
    // }

    sum_hash_.set_equality_threshold(15, 48); // 15 for block, 48 for tile

    // createa task on core 1 to encode jpeg asyncly
    xTaskCreatePinnedToCore(
        [](void *arg)
        {
          auto *encoder = static_cast<JpegEncoder *>(arg);
          encoder->hw_encoder_.task();
        },
        "jpeg_encoder_task", 8192, this, 5, nullptr, 1);
  }
  ~JpegEncoder()
  {
    // free(tile_buffer_.data());
  }

  // Encodes a frame of RGB data into JPEG format
  void encode(common::Frame frame)
  {

    // calc tiles per frame
    const int tiles_x = frame.width / tile_size_;
    const int tiles_y = frame.height / tile_size_;
    const int tiles_total = tiles_x * tiles_y;
    // frames_to_encode_.clear(); // keeps capacity, no allocation per frame
    // frames_to_encode_.reserve(tiles_x * tiles_y);
    dirty_frame_.tile_count = 0;
    dirty_frame_.frame = frame;

    // STATISTICS: debug only
    int tiles_changed = 0;

    if (!prev_frame_tile_hashes_.empty())
    {
      // calc hash of each tile in frame
      for (int tile_y = 0; tile_y < tiles_y; tile_y++)
      {
        for (int tile_x = 0; tile_x < tiles_x; tile_x++)
        {
          if (dirty_frame_.tile_count >= (double)tiles_total / 1.65)
            break; // half of the frame is dirty, encode the whole frame instead of tiles

          // const auto hash = SimpleHash::calc(frame, tile_x, tile_y, tile_size_);
          const auto hash = sum_hash_.calc(frame, tile_x, tile_y);

          // find hash in previous frame hashes
          auto &prev_hash = prev_frame_tile_hashes_[tile_y * tiles_x + tile_x];
          if (!sum_hash_.is_equal(hash, prev_hash))
          {
            dirty_frame_.tiles[dirty_frame_.tile_count++] = tile_y * tiles_x + tile_x;
            tiles_changed++;
            prev_hash = hash; // update only if changed
          }
        }
      }
    }
    else
    {
      // first frame, encode all tiles
      prev_frame_tile_hashes_.resize(tiles_x * tiles_y);
      for (int tile_y = 0; tile_y < tiles_y; tile_y++)
      {
        for (int tile_x = 0; tile_x < tiles_x; tile_x++)
        {
          dirty_frame_.tiles[dirty_frame_.tile_count++] = tile_y * tiles_x + tile_x;
          prev_frame_tile_hashes_[tile_y * tiles_x + tile_x] =
              sum_hash_.calc(frame, tile_x, tile_y);
        }
      }
    }

    // STATISTICS: debug only
    // each 5 seconds, print how many tiles changed
    static int frames = 0;
    static int changed = 0;
    frames++;
    changed += tiles_changed;
    if (frames >= 5 * 30) // 5 seconds at 30 fps
    {
      ESP_LOGI(
          "JpegEncoder", "Tiles changed TOTAL: %d/%d (%.2f%%)", changed, tiles_total,
          (float)changed / tiles_total * 100.0f);
      ESP_LOGI(
          "JpegEncoder", "Tiles changed THIS FRAME: %d/%d (%.2f%%)", tiles_changed, tiles_total,
          (float)tiles_changed / tiles_total * 100.0f);
      frames = 0;
      changed = 0;
    }

    // nothing changed, nothing to encode
    if (dirty_frame_.tile_count == 0){
      frame.unlock();
      return;
    }

    // half of the frame is dirty, encode the whole frame instead of tiles
    if (dirty_frame_.tile_count >= (double)tiles_total / 1.65)
    {
      // dirty_frame_.tile_count = 0;
      // for (int tile_y = 0; tile_y < frame.height / tile_size_; tile_y++)
      // {
      //   for (int tile_x = 0; tile_x < frame.width / tile_size_; tile_x++)
      //     dirty_frame_.tiles[dirty_frame_.tile_count++] = tile_y * tiles_x + tile_x;
      // }
      dirty_frame_.tile_count = 0;
      dirty_frame_.frame = frame;

      // if (!encode_jpeg(frame))
      //   ESP_LOGE("JpegEncoder", "Failed to encode full frame into jpeg");
    }
    // else
    // {
    //   // encode tiles into jpeg
    //   if (!encode_tiles_jpeg(frame))
    //     ESP_LOGE("JpegEncoder", "Failed to encode tiles into jpeg");
    // }

    if (!encode_jpeg(dirty_frame_))
      ESP_LOGE("JpegEncoder", "Failed to encode dirty tiles into jpeg");
  }

  // clear prev frame hashes
  // next frame will be encoded fully
  void reset()
  {
    prev_frame_tile_hashes_.clear();
  }

  // // encoded JPEG of the last encode(), empty if nothing changed or encoding failed
  // std::span<const uint8_t> get_jpeg_outbuf()
  // {
  //   return hw_encoder_.get_jpeg_outbuf();
  // }
  // std::span<const common::Point> get_dirty_tiles()
  // {
  //   return frames_to_encode_;
  // }

  void set_encode_callback(std::function<void(std::span<const uint8_t>, std::span<const uint16_t>)> callback)
  {
    hw_encoder_.set_encode_callback(std::move(callback));
  }

private:
  // 16x16 tiles, 4x4 blocks for sum hash
  static constexpr int tile_size_ = 16;
  static constexpr int hash_block_size_ = 4;
  // static constexpr int tile_buffer_queue_size_ = 3;

   common::DirtyFrame dirty_frame_;

  bool encode_jpeg(const common::DirtyFrame &dirty_frame)
  {
    // jpeg_encode_cfg_t cfg = {
    //     .height = frame.height,
    //     .width = frame.width,
    //     .src_type = JPEG_ENCODE_IN_FORMAT_RGB565,
    //     .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
    //     .image_quality = 80,
    //     .pixel_reverse = false,
    // };

    // TODO: instead of jpeg_encoder_process(), send frame into the queue
    // and another task will read and to jpeg_encode assync
    // only one thing is if frame gets overwritten before jpeg_encode is done
    // but hdmi_capture.cpp already has a queue of 3 frames,
    // so task asyncly encodes 0th frame, encode_jpeg() can take 1st frame, and hdmi_capture.cpp can
    // take 2nd frame 3 frames take 1280*720*2*3 = 5.5MB, which is fine for 16MB we can even make
    // queue of 5 frames, which is 9MB


    if (!hw_encoder_.send_to_queue(dirty_frame))
    {
      ESP_LOGE("JpegEncoder", "Failed to send frame to queue");
      return false;
    }

    // uint32_t jpeg_size = 0;
    // auto ret = jpeg_encoder_process(
    //     hw_encoder_, &cfg, reinterpret_cast<uint8_t *>(frame.data.data()),
    //     frame.width * frame.height * sizeof(uint16_t), jpeg_outbuf_.data(), jpeg_outbuf_.size(),
    //     &jpeg_size);
    // if (ret != ESP_OK)
    // {
    //   ESP_LOGE("JpegEncoder", "Failed to encode jpeg: %d", ret);
    //   return false;
    // }
    // jpeg_size_ = jpeg_size;

    return true;
  }

  // bool encode_tiles_jpeg(const common::Frame frame)
  // {

  //   const int tiles_per_row_ = frame.width / tile_size_;

  //   // copy tile data into tile buffer and encode
  //   int tile_idx = 0;
  //   uint32_t rows = 0;
  //   for (const auto &tile : frames_to_encode_)
  //   {
  //     const int tile_offset_x = (tile_idx % tiles_per_row_) * tile_size_;
  //     const int tile_offset_y = (tile_idx / tiles_per_row_) * tile_size_;

  //     // copy tile data into tile buffer
  //     for (int y = 0; y < tile_size_; y++)
  //     {
  //       auto src_row = frame.data().subspan(
  //           (tile.y * tile_size_ + y) * frame.width + tile.x * tile_size_, tile_size_);
  //       auto dst_row =
  //           tile_buffer_.subspan(((tile_offset_y + y) * frame.width + tile_offset_x),
  //           tile_size_);
  //       std::copy(src_row.begin(), src_row.end(), dst_row.begin());
  //     }
  //     tile_idx++;
  //     rows = tile_offset_y + tile_size_;
  //   }

  //   return encode_jpeg({tile_buffer_, frame.width, static_cast<uint16_t>(rows)});
  // }

  // packed version of SumHash, x3 speed
  PackedSumHash<tile_size_, hash_block_size_> sum_hash_{};

  std::vector<PackedSumHash<tile_size_, hash_block_size_>::Hash> prev_frame_tile_hashes_;
  // std::vector<common::Point> frames_to_encode_;

  // tile buffer is same width as frame.width and at most frame.height height in
  // bytes
  // make it a circular buffer of 3 tiles
  // std::array<std::span<uint16_t>, tile_buffer_queue_size_> tile_buffer_;
  // size_t tile_buffer_idx_ = 0;
  // std::mutex tile_buffer_mutex_;
  // std::condition_variable tile_buffer_cv_;

  JpegHwEncoder hw_encoder_{tile_size_};
};