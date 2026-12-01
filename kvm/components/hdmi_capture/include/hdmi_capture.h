#pragma once

#include "driver/gpio.h"
#include "esp_cam_ctlr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>

#include "common.h"

class HdmiCapture {
public:
  struct Pins {
    gpio_num_t pclk, vsync, de;
    // RGB 565 data pins
    std::array<gpio_num_t, 16> data;
  };

  HdmiCapture() = default;
  ~HdmiCapture() = default;

  // no copy or assignment
  HdmiCapture(const HdmiCapture &) = delete;
  HdmiCapture &operator=(const HdmiCapture &) = delete;

  bool start_stream(std::function<void(common::Frame)> callback);
  bool restart();
  // width and height must be same as EDID advertised
  bool init(Pins pins, uint16_t width, uint16_t height);
private:
  // we need only 3 buffers
  // one for dma, one to wait in queue, and one to process
  static constexpr size_t buffer_len_ = 3; 
  static constexpr size_t queue_size_ = 1;

  static void on_hdmi_link_change(void *arg);
  static bool on_frame_start(esp_cam_ctlr_handle_t, esp_cam_ctlr_trans_t *trans, void *self);
  static bool on_frame_end(esp_cam_ctlr_handle_t, esp_cam_ctlr_trans_t *trans, void *self);

  static void consumer_task(void *arg);

  esp_cam_ctlr_handle_t cam_{};
  uint16_t width_, height_;
  size_t frame_buffer_len_ = 0;
  size_t frame_start_idx_ = buffer_len_; // buffer the DMA is writing
  size_t frame_end_idx_ = buffer_len_;   // buffer the DMA just finished

  QueueHandle_t frame_queue_{};
  std::array<common::Frame, buffer_len_> frame_buffers_{};

  TaskHandle_t consumer_task_handle_{};
  std::function<void(common::Frame)> frame_callback_{};

  std::atomic<bool> initialized_{false};
  std::atomic<bool> started_{false};
};