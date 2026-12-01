#pragma once
#include "common.h"

#include "driver/jpeg_encode.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include <atomic>
#include <functional>
#include <span>

// TODO: moce tile_buffer here!!!!!!!!!!!!!!!!!!!!!
// TODO: MAKE FRAME SMTH LIKE FREE MECHANISM! SO I CAN LOCK IT AND FREE IT WHEN I AM DONE WITH IT
class JpegHwEncoder
{
public:
  JpegHwEncoder();
  explicit JpegHwEncoder(int tile_size) : JpegHwEncoder()
  {
    tile_size_ = tile_size;
  }
  ~JpegHwEncoder()
  {
    jpeg_del_encoder_engine(hw_encoder_);
    free(jpeg_outbuf_.data());
  }

  std::span<const uint8_t> get_jpeg_outbuf()
  {
    // // wait for semaphore to be available
    // xSemaphoreTake(queue_mutex_, portMAX_DELAY);

    // if (!encode_success_)
    // {
    //   ESP_LOGE("JpegHwEncoder", "Failed to encode jpeg");
    //   return {};
    // }

    return jpeg_outbuf_.first(jpeg_size_);
  }

  bool send_to_queue(const common::DirtyFrame &frame)
  {
    // make copy before the send
    auto *frame_copy = new common::DirtyFrame(frame);

    if (xQueueSend(frame_queue_, &frame_copy, 0) != pdTRUE)
    {
      ESP_LOGE("JpegHwEncoder", "Failed to send frame to queue");
      // encoder is busy, drop the frame
      frame_copy->frame.unlock();
      delete frame_copy;
      return false;
    }
    return true;
  }

  void set_encode_callback(std::function<void(std::span<const uint8_t>, std::span<const uint16_t>)> callback)
  {
    encode_callback_ = std::move(callback);
  }

  void task()
  {
    jpeg_encode_cfg_t cfg = {};
    common::DirtyFrame *frame;
    while (true)
    {
      if (xQueueReceive(frame_queue_, &frame, portMAX_DELAY) == pdTRUE)
      {
        // copy dirty tiles to new buffer to send
        const int tiles_per_row_ = frame->frame.width / tile_size_;

        // copy tile data into tile buffer and encode
        int tile_idx = 0;
        uint32_t rows = 0;
        for (int i = 0; i < frame->tile_count; i++)
        {
          const int src_tile_x = frame->tiles[i] % tiles_per_row_;
          const int src_tile_y = frame->tiles[i] / tiles_per_row_;
          const int tile_offset_x = (tile_idx % tiles_per_row_) * tile_size_;
          const int tile_offset_y = (tile_idx / tiles_per_row_) * tile_size_;

          // copy tile data into tile buffer
          for (int y = 0; y < tile_size_; y++)
          {
            auto src_row = frame->frame.data().subspan(
                (src_tile_y * tile_size_ + y) * frame->frame.width + src_tile_x * tile_size_,
                tile_size_);
            auto dst_row = tile_buffer_.subspan(
                ((tile_offset_y + y) * frame->frame.width + tile_offset_x), tile_size_);
            std::copy(src_row.begin(), src_row.end(), dst_row.begin());
          }
          tile_idx++;
          rows = tile_offset_y + tile_size_;
        }

        std::span<uint16_t> enc_buf;
        uint32_t enc_height, enc_width;
        if (frame->tile_count == 0)
        {
          enc_buf = frame->frame.data();
          enc_height = frame->frame.height;
          enc_width = frame->frame.width;
        }
        else
        {
          enc_buf = tile_buffer_.first(rows * frame->frame.width);
          enc_height = rows;
          enc_width = frame->frame.width;
        }

        cfg = {
            .height = enc_height,
            .width = enc_width,
            .src_type = JPEG_ENCODE_IN_FORMAT_RGB565,
            .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
            .image_quality = 80,
            .pixel_reverse = false,
        };

        // encode the frame to jpeg
        auto ret = jpeg_encoder_process(
            hw_encoder_, &cfg, reinterpret_cast<uint8_t *>(enc_buf.data()),
            enc_width * enc_height * sizeof(uint16_t), jpeg_outbuf_.data(),
            jpeg_outbuf_.size(), &jpeg_size_);
        if (ret != ESP_OK)
        {
          ESP_LOGE("JpegHwEncoder", "Failed to encode jpeg: %d", ret);
        }
        else
        {
          if (encode_callback_)
            encode_callback_(
                jpeg_outbuf_.first(jpeg_size_),
                std::span<const uint16_t>(frame->tiles.data(), frame->tile_count));
        }

        // release the frame buffer
        frame->frame.unlock();

        // free the frame copy
        delete frame;
      }
    }
  }

private:
  int tile_size_ = 16;
  std::span<uint16_t> tile_buffer_{};

  QueueHandle_t frame_queue_{};

  std::span<uint8_t> jpeg_outbuf_{};
  uint32_t jpeg_size_ = 0;

  jpeg_encoder_handle_t hw_encoder_{};

  std::function<void(std::span<const uint8_t>, std::span<const uint16_t>)> encode_callback_;
};
