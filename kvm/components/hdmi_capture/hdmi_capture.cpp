#include "hdmi_capture.h"
#include "consts.h"

#include "esp_cam_ctlr_dvp.h"
#include "esp_log.h"
#include "esp_private/esp_cam_dvp.h"
#include "esp_private/gpio.h"
#include "esp_rom_gpio.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "hal/cam_ll.h"
#include "hdmi_capture.h"
#include "soc/gpio_sig_map.h"

#include <algorithm>

bool HdmiCapture::init(Pins pins, uint16_t width, uint16_t height)
{
  if (initialized_)
    return true;

  width_ = width;
  height_ = height;
  // set the frame dimensions
  for (auto &buf : frame_buffers_)
  {
    buf.width = width;
    buf.height = height;
  }

  // create a queue to hold frame buffers
  frame_queue_ = xQueueCreate(queue_size_, sizeof(common::Frame *));
  if (frame_queue_ == nullptr)
  {
    ESP_LOGE("HdmiCapture", "Failed to create frame queue");
    return false;
  }

  esp_cam_ctlr_dvp_pin_config_t pin_cfg{};
  pin_cfg.data_width = CAM_CTLR_DATA_WIDTH_8;
  std::copy_n(pins.data.begin(), 8, pin_cfg.data_io);
  pin_cfg.vsync_io = pins.vsync;
  pin_cfg.de_io = pins.de;
  pin_cfg.pclk_io = pins.pclk;
  pin_cfg.xclk_io = GPIO_NUM_NC;

  // esp_cam_ctlr_dvp_init accepts only 8 data lines (D0-D7)
  if (esp_cam_ctlr_dvp_init(0, CAM_CLK_SRC_DEFAULT, &pin_cfg) != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "Failed to init DVP controller");
    return false;
  }

  // other 8 data lines (D8-D15), must be routed to the CAM_DATA0_IN_PAD_IN_IDX
  // + i thrgh matrx
  for (int i = 8; i < 16; ++i)
  {
    gpio_func_sel(pins.data[i], PIN_FUNC_GPIO);
    gpio_input_enable(pins.data[i]);
    esp_rom_gpio_connect_in_signal(pins.data[i], CAM_DATA0_IN_PAD_IN_IDX + i, false);
  }

  esp_cam_ctlr_dvp_config_t cfg{};
  cfg.ctlr_id = 0;
  cfg.clk_src = CAM_CLK_SRC_DEFAULT;
  cfg.h_res = width;
  cfg.v_res = height;
  cfg.input_data_color_type = CAM_CTLR_COLOR_RGB565;
  cfg.output_data_color_type = CAM_CTLR_COLOR_RGB565;
  cfg.cam_data_width = 16;
  cfg.pin_dont_init = 1;
  cfg.external_xtal = 1; // clock comes from the TFP401A
  cfg.dma_burst_size = 64;
  if (esp_cam_new_dvp_ctlr(&cfg, &cam_) != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "Failed to create DVP controller");
    return false;
  }
  cam_ll_set_input_data_width(CAM_LL_GET_HW(0), 16); // set input to 16bits
  cam_ll_enable_rgb_yuv_convert(CAM_LL_GET_HW(0),
                                false); // disable to yuv conversion

  if (esp_cam_ctlr_get_frame_buffer_len(cam_, &frame_buffer_len_) != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "Failed to get frame buffer length");
    return false;
  }

  // maloc the frame buffers
  for (auto &buf : frame_buffers_)
  {
    auto *p = static_cast<uint16_t *>(
        esp_cam_ctlr_alloc_buffer(cam_, frame_buffer_len_, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA));
    if (p == nullptr)
    {
      ESP_LOGE("HdmiCapture", "Failed to allocate frame buffer");
      return false;
    }

    buf = {p, frame_buffer_len_ / sizeof(uint16_t)};
  }

  esp_cam_ctlr_evt_cbs_t cbs{};
  cbs.on_get_new_trans = on_frame_start;
  cbs.on_trans_finished = on_frame_end;
  if (esp_cam_ctlr_register_event_callbacks(cam_, &cbs, this) != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "Failed to register event callbacks");
    return false;
  }
  if (esp_cam_ctlr_enable(cam_) != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "Failed to enable DVP controller");
    return false;
  }

  // register link change ISR
  gpio_config_t io = {
      .pin_bit_mask = 1ULL << common::tfpLinkActivePin,
      .mode = GPIO_MODE_INPUT,
      .pull_up_en = GPIO_PULLUP_DISABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_ANYEDGE,
  };
  auto err = gpio_config(&io);
  if (err != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "GPIO config failed: %s", esp_err_to_name(err));
    return false;
  }

  err = gpio_install_isr_service(0);
  // already installed
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
  {
    ESP_LOGE("HdmiCapture", "GPIO ISR service failed: %s", esp_err_to_name(err));
    return false;
  }

  err = gpio_isr_handler_add(common::tfpLinkActivePin, &HdmiCapture::on_hdmi_link_change, this);
  if (err != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "GPIO ISR handler add failed: %s", esp_err_to_name(err));
    return false;
  }

  initialized_ = true;

  return true;
}

bool HdmiCapture::start_stream(std::function<void(common::Frame)> callback)
{
  if (started_)
    return true;

  frame_callback_ = std::move(callback);

  xTaskCreatePinnedToCore(
      consumer_task, "hdmi_capture_task", 8192, this, 5, &consumer_task_handle_, 1);

  auto err = esp_cam_ctlr_start(cam_);
  if (err != ESP_OK)
  {
    ESP_LOGE("HdmiCapture", "Failed to start DVP controller: %s", esp_err_to_name(err));
    return false;
  }

  started_ = true;
  return true;
}

bool HdmiCapture::restart()
{
  esp_cam_ctlr_stop(cam_);
  esp_cam_ctlr_disable(cam_);

  // the stopped frame never finishes
  // unlock manually
  if (frame_start_idx_ < buffer_len_)
  {
    frame_buffers_[frame_start_idx_].unlock();
    frame_start_idx_ = buffer_len_;
  }
  if (esp_cam_ctlr_enable(cam_) != ESP_OK)
    return false;
  return esp_cam_ctlr_start(cam_) == ESP_OK;
}

IRAM_ATTR bool
HdmiCapture::on_frame_start(esp_cam_ctlr_handle_t, esp_cam_ctlr_trans_t *trans, void *self)
{
  auto *capture = static_cast<HdmiCapture *>(self);

  capture->frame_end_idx_ = capture->frame_start_idx_;
  capture->frame_start_idx_ = buffer_len_;
  for (size_t i = 0; i < buffer_len_; ++i)
  {
    // search for a free slot
    if (capture->frame_buffers_[i].try_lock())
    {
      capture->frame_start_idx_ = i;
      trans->buffer = capture->frame_buffers_[i].data().data();
      trans->buflen = capture->frame_buffer_len_;
      break;
    }
  }
  return false; // return false cos no tasks woken
}

IRAM_ATTR void HdmiCapture::on_hdmi_link_change(void *arg)
{
  // send to consumer queu nullptr as flag to restart the capture
  auto *capture = static_cast<HdmiCapture *>(arg);
  if (!capture->started_)
    return;

  BaseType_t woken = pdFALSE;

  // drop frame so marker fits
  common::Frame *stale = nullptr;
  if (xQueueReceiveFromISR(capture->frame_queue_, &stale, &woken) == pdTRUE && stale)
    stale->unlock();

  common::Frame *marker = nullptr;
  xQueueSendFromISR(capture->frame_queue_, &marker, &woken);
  portYIELD_FROM_ISR(woken);
}

IRAM_ATTR bool
HdmiCapture::on_frame_end(esp_cam_ctlr_handle_t, esp_cam_ctlr_trans_t *trans, void *self)
{
  auto *capture = static_cast<HdmiCapture *>(self);

  // cam driver is writing into its own intermidiate buffer
  // this is not the frame end, skip it
  if (capture->frame_end_idx_ >= buffer_len_)
    return false;

  common::Frame *frame = &capture->frame_buffers_[capture->frame_end_idx_];
  BaseType_t task_woken = pdFALSE;

  // unlock the previous frame
  // if it is not consumed yet
  common::Frame *stale = nullptr;
  if (xQueueReceiveFromISR(capture->frame_queue_, &stale, &task_woken) == pdTRUE)
  {
    if (stale == nullptr)
    {
      // link change marker has priority, the new frame is dropped
      xQueueSendFromISR(capture->frame_queue_, &stale, &task_woken);
      frame->unlock();
      return task_woken == pdTRUE;
    }
    stale->unlock();
  }

  if (xQueueSendFromISR(capture->frame_queue_, &frame, &task_woken) != pdTRUE)
  {
    ESP_LOGE("HdmiCapture", "Failed to send frame to queue from ISR");
    return false;
  }
  return task_woken == pdTRUE;
}

void HdmiCapture::consumer_task(void *arg)
{
  auto *capture = static_cast<HdmiCapture *>(arg);
  esp_task_wdt_add(nullptr);

  common::Frame *buf;
  while (true)
  {
    esp_task_wdt_reset(); // reset the watchdog timer to prevent a reset
    if (xQueueReceive(capture->frame_queue_, &buf, pdMS_TO_TICKS(1000)) != pdTRUE)
      continue;

    if (buf == nullptr)
    {
      vTaskDelay(pdMS_TO_TICKS(100)); // wait for stabil link
      ESP_LOGI("HdmiCapture", "HDMI link change detected, restarting capture");
      if (!capture->restart())
        ESP_LOGE("HdmiCapture", "Failed to restart capture");
      continue;
    }

    buf->height = capture->height_;
    buf->width = capture->width_;

    capture->frame_callback_(*buf);
    vTaskDelay(1); //  wdt
  }
}
