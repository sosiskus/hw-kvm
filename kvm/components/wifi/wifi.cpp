#include "wifi.h"

#include "lwip/ip4_addr.h"
#include <esp_check.h>
#include <esp_wifi.h>

#include <cstring>

#define EVENT_HANDLER_PROXY(func)                                                                  \
  [](void *ar, esp_event_base_t event_base, int32_t event_id, void *event_data)                    \
  {                                                                                                \
    ((WiFi *)ar)->func(event_base, event_id, event_data);                                          \
  };

esp_err_t WiFi::init()
{

  wifi_init_config_t init_conf = WIFI_INIT_CONFIG_DEFAULT();

  if (esp_wifi_init(&init_conf) != ESP_OK)
    return ESP_FAIL;

  // set def mode to station
  if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK)
    return ESP_FAIL;

  // init disconnect callback
  esp_event_handler_instance_register(
      WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
      [](void *arg, esp_event_base_t, int32_t, void *)
      {
        auto *self = static_cast<WiFi *>(arg);

        // launch callback only if STA was connected
        if (self->wifi_state_ != IP_EVENT_STA_GOT_IP)
          return;
        self->wifi_state_ = WIFI_EVENT_STA_DISCONNECTED;

        if (self->dissconnect_callback_)
          self->dissconnect_callback_();
      },
      this, nullptr);

  return ESP_OK;
}

IRAM_ATTR void
WiFi::staEventHandler(esp_event_base_t event_base, int32_t event_id, void *event_data)
{
  ESP_LOGI("WiFi", "WiFi event captured: %ld", event_id);

  wifi_state_ = event_id;

  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
  {

    // start connecting to the AP
    ESP_LOGI("WiFi", "connecting......");
    ESP_LOGI("WiFi", "esp_wifi_connect: %s", esp_wifi_connect() == ESP_OK ? "OK" : "ERR");
  }
  else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
  {

    const auto *disconn = reinterpret_cast<wifi_event_sta_disconnected_t *>(event_data);
    ESP_LOGI("WiFi", "Disconnected from AP, reason: %d", disconn->reason);

    // set event bits based on the reason
    switch (disconn->reason)
    {
    case WIFI_REASON_ASSOC_LEAVE:
    case WIFI_REASON_STA_LEAVING:
      // our own esp_wifi_disconnect(), not a connection failure
      break;
    case WIFI_REASON_NO_AP_FOUND:
      ESP_LOGI("WiFi", "WiFi AP not found");
      xEventGroupSetBits(wifi_state_event_group_, WiFiEventBits::NoApFound);
      break;
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
      ESP_LOGI("WiFi", "WiFi authentication failed");
      xEventGroupSetBits(this->wifi_state_event_group_, WiFiEventBits::AuthFail);
      break;
    default:
      ESP_LOGE("WiFi", "Other disconnect reason: %d", disconn->reason);
      xEventGroupSetBits(this->wifi_state_event_group_, WiFiEventBits::Fail);
      break;
    }
  }
  else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
  {

    // parse ip and show it
    auto *event = reinterpret_cast<ip_event_got_ip_t *>(event_data);
    ESP_LOGI("WiFi", "ip_info.ip=" IPSTR, IP2STR(&event->ip_info.ip));

    xEventGroupSetBits(wifi_state_event_group_, WiFiEventBits::Connected);
  }
}

IRAM_ATTR void
WiFi::noneEventHandler(esp_event_base_t event_base, int32_t event_id, void *event_data)
{
  ESP_LOGI("WiFi None", "WiFi event captured: %ld", event_id);
  wifi_state_ = event_id;

  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
  {
    ESP_LOGI("WiFi None", "connecting......");
    ESP_LOGI("WiFi None", "esp_wifi_connect: %s", esp_wifi_connect() == ESP_OK ? "OK" : "ERR");
    xEventGroupSetBits(wifi_state_event_group_, WiFiEventBits::Connected);
  }
  else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
  {
    xEventGroupSetBits(this->wifi_state_event_group_, WiFiEventBits::Fail);
    ESP_LOGE("WiFi None", "connect to the AP failed");
  }
  else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
  {
    xEventGroupSetBits(wifi_state_event_group_, WiFiEventBits::Connected);
    ESP_LOGI("WiFi None", "got ip");
  }
}

IRAM_ATTR void WiFi::apEventHandler(esp_event_base_t eventBase, int32_t eventId, void *eventData)
{
  // TODO: Implement AP event handling, if WiFi is lost
}

esp_err_t WiFi::connect(const std::string &ssid, const std::string &pass, uint32_t timeout_ms)
{
  if (ssid.empty() || (!pass.empty() && pass.length() < 8))
    return ESP_ERR_INVALID_ARG;

  wifi_config_t wifi_conf{};
  if (pass.empty())
    wifi_conf.sta.threshold.authmode = WIFI_AUTH_OPEN;
  else
    wifi_conf.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

  // WPA3 support
  wifi_conf.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

  if (ssid.length() > sizeof(wifi_conf.sta.ssid) || pass.length() >= sizeof(wifi_conf.sta.password))
    return ESP_ERR_INVALID_ARG;

  // copy ssid and password to config struct
  memcpy(wifi_conf.sta.ssid, ssid.data(), ssid.length());
  memcpy(wifi_conf.sta.password, pass.data(), pass.length());

  esp_event_handler_instance_t instance_any_id;
  esp_event_handler_instance_t instance_got_ip;
  ESP_LOGI("WiFi", "connecting to %s", wifi_conf.sta.ssid);
  esp_event_handler_t event_handler_proxy = EVENT_HANDLER_PROXY(staEventHandler);

  if (esp_event_handler_instance_register(
          WIFI_EVENT, ESP_EVENT_ANY_ID, event_handler_proxy, this, &instance_any_id) != ESP_OK)
  {
    ESP_LOGE("WiFi None", "Failed to register WIFI_EVENT handler");
    return ESP_ERR_INVALID_STATE;
  }

  if (esp_event_handler_instance_register(
          IP_EVENT, IP_EVENT_STA_GOT_IP, event_handler_proxy, this, &instance_got_ip) != ESP_OK)
  {
    ESP_LOGE("WiFi None", "Failed to register IP_EVENT handler");
    esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, instance_any_id);
    return ESP_ERR_INVALID_STATE;
  }

  // late events of a previous attempt
  xEventGroupClearBits(
      wifi_state_event_group_, WiFiEventBits::Connected | WiFiEventBits::Fail |
                                   WiFiEventBits::NoApFound | WiFiEventBits::AuthFail);

  wifi_mode_t mode = WIFI_MODE_NULL;
  esp_wifi_get_mode(&mode);
  const bool keep_ap = (mode == WIFI_MODE_APSTA);

  if (!keep_ap)
    esp_wifi_stop(); // restart ALL in STA only mode
  else
    esp_wifi_disconnect(); // keep AP while reconnecting

  auto err = esp_wifi_set_config(WIFI_IF_STA, &wifi_conf);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi", "ESP wifi set config error: %s", esp_err_to_name(err));
    handlerCleanup(instance_any_id, instance_got_ip);
    return err;
  }

  if (!keep_ap)
    err = esp_wifi_start();
  else
    err = esp_wifi_connect();

  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi", "ESP wifi start or connect error: %s", esp_err_to_name(err));
    handlerCleanup(instance_any_id, instance_got_ip);
    return err;
  }

  // dis power saving
  if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK)
    ESP_LOGE("WiFi", "Failed to disable power saving");

  ESP_LOGI("WiFi", "================================");
  // wait for connection or failure
  EventBits_t bits = xEventGroupWaitBits(
      wifi_state_event_group_,
      WiFiEventBits::Connected | WiFiEventBits::Fail | WiFiEventBits::NoApFound |
          WiFiEventBits::AuthFail,
      pdTRUE, pdFALSE, pdMS_TO_TICKS(timeout_ms));

  if (bits == 0)
  {
    ESP_LOGE("WiFi", "Connect timeout");
    esp_wifi_disconnect();
    handlerCleanup(instance_any_id, instance_got_ip);
    return ESP_ERR_TIMEOUT;
  }

  handlerCleanup(instance_any_id, instance_got_ip);

  ESP_LOGI("WiFi", "wifi: %s ", (bits == WiFiEventBits::Connected ? "CONNECTED" : "FAILED"));
  if (bits == WiFiEventBits::Connected)
  {
    ESP_LOGI("WiFi", "Connected to %s", wifi_conf.sta.ssid);
    return ESP_OK;
  }
  if (bits & WiFiEventBits::NoApFound)
  {
    ESP_LOGE("WiFi", "No AP found");
    return ESP_ERR_WIFI_TIMEOUT;
  }
  if (bits & WiFiEventBits::AuthFail)
  {
    ESP_LOGE("WiFi", "Authentication failed");
    return ESP_ERR_WIFI_PASSWORD;
  }

  return ESP_ERR_WIFI_BASE;
}

esp_err_t WiFi::startAp(const std::string &ssid, const std::string &pass)
{
  if (ssid.empty())
    return ESP_ERR_INVALID_ARG;

  wifi_config_t wifi_conf{};
  if (pass.empty())
    wifi_conf.ap.authmode = WIFI_AUTH_OPEN;
  else
    wifi_conf.ap.authmode = WIFI_AUTH_WPA2_PSK;

  if (ssid.length() > sizeof(wifi_conf.ap.ssid) || pass.length() >= sizeof(wifi_conf.ap.password))
    return ESP_ERR_INVALID_ARG;

  // copy ssid and password to config struct
  memcpy(wifi_conf.ap.ssid, ssid.data(), ssid.length());
  wifi_conf.ap.ssid_len = ssid.length();
  memcpy(wifi_conf.ap.password, pass.data(), pass.length());

  // set max connections and channel
  // ONLY one connection for safety
  wifi_conf.ap.max_connection = 1;
  wifi_conf.ap.channel = 1;

  // AP needs its own netif
  if (!esp_netif_get_handle_from_ifkey("WIFI_AP_DEF") && !esp_netif_create_default_wifi_ap())
  {
    ESP_LOGE("WiFi AP", "Failed to create AP netif");
    return ESP_FAIL;
  }

  esp_wifi_stop();

  // set config and start wifi in ap+sta mode, sta is kept for scanning
  auto err = esp_wifi_set_mode(WIFI_MODE_APSTA);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi AP", "ESP wifi set mode error: %s", esp_err_to_name(err));
    return err;
  }

  err = esp_wifi_set_config(WIFI_IF_AP, &wifi_conf);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi AP", "ESP wifi set config error: %s", esp_err_to_name(err));
    return err;
  }

  err = esp_wifi_start();
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi AP", "ESP wifi start error: %s", esp_err_to_name(err));
    return err;
  }

  ESP_LOGI("WiFi AP", "AP started with SSID: %s", ssid.c_str());
  return ESP_OK;
}

esp_err_t WiFi::stopAp()
{
  auto err = esp_wifi_set_mode(WIFI_MODE_STA);
  if (err != ESP_OK)
    ESP_LOGE("WiFi AP", "ESP wifi set mode error: %s", esp_err_to_name(err));
  return err;
}

std::expected<std::vector<wifi_ap_record_t>, esp_err_t> WiFi::activeScan()
{
  wifi_scan_config_t scan_conf = {
      .show_hidden = false,
      .scan_type = WIFI_SCAN_TYPE_ACTIVE,
      .scan_time =
          {
              .active =
                  {
                      .min = 0,
                      .max = 120,
                  },
              .passive = 500,
          },
  };

  auto err = esp_wifi_scan_start(&scan_conf, true);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi", "esp_wifi_scan_start: %s", esp_err_to_name(err));
    return std::unexpected(err);
  }

  uint16_t ap_count;
  err = esp_wifi_scan_get_ap_num(&ap_count);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi", "esp_wifi_scan_get_ap_num: %s", esp_err_to_name(err));
    return std::unexpected(err);
  }

  std::vector<wifi_ap_record_t> records(ap_count);

  err = esp_wifi_scan_get_ap_records(&ap_count, records.data());
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi", "esp_wifi_scan_get_ap_records: %s", esp_err_to_name(err));
    return std::unexpected(err);
  }

  err = esp_wifi_clear_ap_list();
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi", "esp_wifi_clear_ap_list: %s", esp_err_to_name(err));
    return std::unexpected(err);
  }

  // ap_count is updated to the number of records actually returned
  records.resize(ap_count);
  return records;
}

esp_err_t WiFi::startNone()
{
  wifi_config_t wifi_conf = {
      .sta =
          {
              .ssid = "",
              .password = "",
              .threshold =
                  {
                      .authmode = WIFI_AUTH_WPA2_PSK,

                  },
              .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
              .sae_h2e_identifier = "",
          },
  };

  esp_event_handler_instance_t instance_any_id;
  esp_event_handler_instance_t instance_got_ip;

  esp_event_handler_t eventHandlerProxy = EVENT_HANDLER_PROXY(noneEventHandler);

  auto err = esp_event_handler_instance_register(
      WIFI_EVENT, ESP_EVENT_ANY_ID, eventHandlerProxy, this, &instance_any_id);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi None", "esp_event_handler_instance_register: %s", esp_err_to_name(err));
    return err;
  }

  err = esp_event_handler_instance_register(
      IP_EVENT, IP_EVENT_STA_GOT_IP, eventHandlerProxy, this, &instance_got_ip);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi None", "esp_event_handler_instance_register: %s", esp_err_to_name(err));
    esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, instance_any_id);
    return err;
  }

  err = esp_wifi_stop();
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi None", "ESP wifi stop error: %s", esp_err_to_name(err));
    handlerCleanup(instance_any_id, instance_got_ip);
    return err;
  }

  err = esp_wifi_set_config(WIFI_IF_STA, &wifi_conf);
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi None", "ESP wifi set config error: %s", esp_err_to_name(err));
    handlerCleanup(instance_any_id, instance_got_ip);
    return err;
  }

  err = esp_wifi_start();
  if (err != ESP_OK)
  {
    ESP_LOGE("WiFi None", "ESP wifi start error: %s", esp_err_to_name(err));
    handlerCleanup(instance_any_id, instance_got_ip);
    return err;
  }

  // dis power saving
  if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK)
    ESP_LOGE("WiFi None", "Failed to disable power saving");

  ESP_LOGI("WiFi None", "================================");
  EventBits_t bits = xEventGroupWaitBits(
      wifi_state_event_group_, WiFiEventBits::Connected | WiFiEventBits::Fail, pdTRUE, pdFALSE,
      portMAX_DELAY);

  ESP_LOGI("WiFi None", "wifi: %s ", (bits == WiFiEventBits::Connected ? "CONNECTED" : "FAILED"));

  handlerCleanup(instance_any_id, instance_got_ip);

  return ESP_OK;
}

esp_err_t WiFi::disconnect()
{
  return esp_wifi_disconnect();
}

uint32_t WiFi::getWifiState()
{
  return wifi_state_;
}

void WiFi::handlerCleanup(esp_event_handler_instance_t any_id, esp_event_handler_instance_t got_ip)
{
  esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, any_id);
  esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, got_ip);
}
