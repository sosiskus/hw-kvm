#pragma once

#include <esp_wifi.h>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// esp-idf wifi wrapper
class WiFi
{
public:
  WiFi() = default;
  ~WiFi() = default;

  // no copy or assignment
  WiFi(const WiFi &) = delete;
  WiFi &operator=(const WiFi &) = delete;

  esp_err_t init();

  //  Starts wifi, does not connect to any station
  esp_err_t startNone();

  // tries to connect provided station
  // ESP_ERR_TIMEOUT if not connected in timeout_m
  //  in AP mode the AP stays up until connects
  esp_err_t connect(const std::string &ssid, const std::string &pass, uint32_t timeout_ms = 20000);

  // dissconnects from current station
  esp_err_t disconnect();
  void set_disconnect_callback(std::function<void()> cb)
  {
    dissconnect_callback_ = std::move(cb);
  }

  esp_err_t startAp(const std::string &ssid, const std::string &pass);

  // AP off, STA stays connected
  esp_err_t stopAp();

  // Blocking active scan
  // Returns vector of wifi_ap_record_t and esp_err_t
  static std::expected<std::vector<wifi_ap_record_t>, esp_err_t> activeScan();

  uint32_t getWifiState();
  // FORCES to check sta status
  bool is_sta_connected()
  {
    wifi_ap_record_t ap_info;
    return esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK;
  }

private:
  struct WiFiEventBits
  {
    static constexpr EventBits_t Connected = BIT0;
    static constexpr EventBits_t Fail = BIT1;
    static constexpr EventBits_t NoApFound = BIT2;
    static constexpr EventBits_t AuthFail = BIT3;
  };

  void handlerCleanup(esp_event_handler_instance_t any_id, esp_event_handler_instance_t got_ip);

  // events for callback
  EventGroupHandle_t wifi_state_event_group_ = xEventGroupCreate();

  void staEventHandler(esp_event_base_t eventBase, int32_t eventId, void *eventData);

  void noneEventHandler(esp_event_base_t eventBase, int32_t eventId, void *eventData);

  void apEventHandler(esp_event_base_t eventBase, int32_t eventId, void *eventData);

  SemaphoreHandle_t sem = xSemaphoreCreateBinary();

  uint32_t wifi_state_ = WIFI_EVENT_STA_STOP;
  std::function<void()> dissconnect_callback_;
};
