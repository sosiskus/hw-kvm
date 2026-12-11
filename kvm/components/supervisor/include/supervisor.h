#pragma once

#include <any>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "common.h"
#include "consts.h"
#include "edid.h"
#include "hdmi_capture.h"
#include "httpServer.h"
#include "jpeg_encoder.h"
#include "key_value.h"
#include "tinyFsm.h"
#include "wifi.h"
#include "data_model.h"
#include "mdns_manager.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define DEFINE_DEFAULT_REACT(x)                                                                    \
  virtual void react(x const &s)                                                                   \
  {                                                                                                \
    ESP_LOGE("SupervisorStates", "Unhandled event %s!", #x);                                       \
  };

// queue events
#define dispatchs(X, ...) Supervisor::get().send_to_queue(SupervisorStates::X{__VA_ARGS__})

class Supervisor
{
public:
  static Supervisor &get();

  // send event to the queue, it will be dispatched on the same task that called runEventLoop()
  // thread safe, but CANNOT be called from ISRs
  template <typename E> void send_to_queue(const E &event);

  // dispatches events one by one
  // must be called on the same task that SupervisorStates::start()
  void runEventLoop();

  void initSystems();

  // bool is_first_config();
  bool startFirstConfig();

  // empty ssid == no saved creds
  // common::WiFiCreds loadSavedCreds();
  // esp_err_t saveCredsToNVS(common::WiFiCreds creds);
  // esp_err_t setFirstConfigValue(int value);

  // device name
  // std::string getDeviceName();

  esp_err_t connectToWiFi(common::WiFiCreds creds);
  esp_err_t startAP();
  void wifiScanOnce();

  esp_err_t startStreaming();

  DataModel &getModel()
  {
    return data_model_;
  }

  HttpServer &getHttpServer()
  {
    return http_server_;
  }

private:
  Supervisor() = default;
  ~Supervisor() = default;

  // no copy or assignment
  Supervisor(const Supervisor &) = delete;
  Supervisor &operator=(const Supervisor &) = delete;

  // save name to NVS, then to RAM
  // esp_err_t setDeviceName(const std::string &name);

  // KeyValueStorage kvs_;
  DataModel data_model_;
  Edid edid_;
  WiFi wifi_;
  HttpServer http_server_;
  HdmiCapture hdmi_;
  JpegEncoder encoder_;
  MdnsManager mdns_;

  std::vector<uint8_t> websock_buff_;
  bool pipeline_started_ = false;
  common::WiFiCreds connected_sta_creds_;

  std::mutex device_name_mutex_;
  std::string device_name_{common::defaultDeviceName};

  // queue for FSM events
  QueueHandle_t event_queue_ =
      xQueueCreate(common::fsmEventQueueSize, sizeof(std::function<void()> *));
};

class SupervisorStates : public tinyfsm::Fsm<SupervisorStates>
{
  friend class Supervisor;

protected:
  // FSM transition states
  struct STA_FOUND : tinyfsm::Event
  {
    common::WiFiCreds creds;
  };

  struct STA_NOT_FOUND : tinyfsm::Event
  {
    esp_err_t err;
  };

  struct STA_DISCONNECTED : tinyfsm::Event
  {
  };

  struct STA_GOT_CREDENTIALS : tinyfsm::Event
  {
    common::WiFiCreds creds;
  };

  struct SUCCESS : tinyfsm::Event
  {
    std::any arg;
  };

  struct FIRST_TIME_CONFIG : tinyfsm::Event
  {
  };

  struct FAIL : tinyfsm::Event
  {
    esp_err_t err;
  };

  struct WRONG_CREDENTIALS : tinyfsm::Event
  {
    esp_err_t err;
  };

  struct TIMEOUT : tinyfsm::Event
  {
    esp_err_t err;
  };

  struct START_AP : tinyfsm::Event
  {
    common::WiFiCreds creds;
  };

  struct STOP_AP : tinyfsm::Event
  {
    esp_err_t err;
  };

  struct GOT_FIRST_CONFIG : tinyfsm::Event
  {
    common::WiFiCreds wifi;
    std::string admin_user;
    std::string admin_pass;
  };

public:
  // default reaction for unhandled events
  virtual void react(tinyfsm::Event const &)
  {
    ESP_LOGE("SupervisorStates", "Unhandled event!");
  };

  DEFINE_DEFAULT_REACT(STA_FOUND)
  DEFINE_DEFAULT_REACT(STA_NOT_FOUND)
  DEFINE_DEFAULT_REACT(STA_DISCONNECTED)
  DEFINE_DEFAULT_REACT(START_AP)
  DEFINE_DEFAULT_REACT(STOP_AP)
  DEFINE_DEFAULT_REACT(FIRST_TIME_CONFIG)

  DEFINE_DEFAULT_REACT(SUCCESS)
  DEFINE_DEFAULT_REACT(FAIL)
  DEFINE_DEFAULT_REACT(WRONG_CREDENTIALS)
  DEFINE_DEFAULT_REACT(TIMEOUT)

  DEFINE_DEFAULT_REACT(STA_GOT_CREDENTIALS)
  DEFINE_DEFAULT_REACT(GOT_FIRST_CONFIG)

  virtual void entry()
  {
    ESP_LOGI("SupervisorStates", "No entry action provided");
  };
  virtual void exit()
  {
    ESP_LOGI("SupervisorStates", "No exit action provided");
  };
};

template <class ARG> class SupervisorStatesArg : public SupervisorStates
{
public:
  void entry() override {};

  virtual void entry(ARG)
  {
    ESP_LOGI("SupervisorStatesArg", "No entry action provided");
  };
};

template <typename E> void Supervisor::send_to_queue(const E &event)
{
  auto *action = new std::function<void()>([event] { SupervisorStates::dispatch(event); });
  if (xQueueSend(event_queue_, &action, pdMS_TO_TICKS(100)) != pdTRUE)
  {
    ESP_LOGE("Supervisor", "Event queue full, event dropped");
    delete action;
  }
}
