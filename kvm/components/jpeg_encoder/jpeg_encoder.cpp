#include "jpeg_hw_encoder.h"

JpegHwEncoder::JpegHwEncoder()
{
  // create a queue to hold frame buffers
  frame_queue_ = xQueueCreate(3, sizeof(common::DirtyFrame *));
  if (frame_queue_ == nullptr)
  {
    ESP_LOGE("JpegHwEncoder", "Failed to create frame queue");
    assert(false);
  }

  // queue_mutex_ = xSemaphoreCreateBinary();
  // if (queue_mutex_ == nullptr)
  // {
  //   ESP_LOGE("JpegHwEncoder", "Failed to create queue mutex");
  //   assert(false);
  // }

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
  const jpeg_encode_memory_alloc_cfg_t in_cfg = {.buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER};
  size_t tile_mem_size = 0;
  auto tile_mem = jpeg_alloc_encoder_mem(1280 * 720 * sizeof(uint16_t), &in_cfg, &tile_mem_size);
  if (tile_mem)
  {
    tile_buffer_ = {static_cast<uint16_t *>(tile_mem), tile_mem_size / sizeof(uint16_t)};
  }
  else
  {
    assert(false && "Failed to allocate tile buffer");
  }

  // allocate jpeg output buffer for max frame size
  size_t size = 0;
  const jpeg_encode_memory_alloc_cfg_t out_cfg = {.buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER};
  auto mem = jpeg_alloc_encoder_mem(1280 * 720 * sizeof(uint8_t), &out_cfg, &size);
  if (mem)
  {
    jpeg_outbuf_ = {static_cast<uint8_t *>(mem), size / sizeof(uint8_t)};
  }
  else
  {
    assert(false && "Failed to allocate jpeg output buffer");
  }
}