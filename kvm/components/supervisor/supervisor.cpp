#include "supervisor.h"

#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "httpServer.h"

Supervisor &Supervisor::get()
{
  static Supervisor instance;
  return instance;
}

void Supervisor::runEventLoop()
{
  while (true)
  {
    std::function<void()> *action = nullptr;
    if (xQueueReceive(event_queue_, &action, portMAX_DELAY) == pdTRUE)
    {
      (*action)();
      delete action;
    }
  }
}

void Supervisor::initSystems()
{
  ViewController::get().setModel(&data_model_);
  ESP_ERROR_CHECK(data_model_.init());

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());

  esp_netif_create_default_wifi_sta();

  wifi_.set_disconnect_callback(
      []()
      {
        ESP_LOGI("Supervisor", "WiFi disconnected");
        dispatchs(STA_DISCONNECTED);
      });

  // FIXME: MOVE TO HW
  gpio_set_direction(common::tfpPowerDownPin, GPIO_MODE_OUTPUT);
  gpio_set_level(common::tfpPowerDownPin, 1);
  gpio_set_direction(common::hotPlugPin, GPIO_MODE_OUTPUT);
  gpio_set_level(common::hotPlugPin, 0);
  gpio_set_direction(common::tfpLinkActivePin, GPIO_MODE_INPUT);

  // start EDID
  auto ok = edid_.start_advertise(common::edidImage, common::edidSdaPin, common::edidSclPin);
  if (!ok)
    ESP_LOGE("Supervisor", "Failed to start EDID");

  // FIXME: MOVE TO HW
  vTaskDelay(pdMS_TO_TICKS(200));
  gpio_set_level(common::hotPlugPin, 1);

  http_server_.set_wifi_change_post_callback([](common::WiFiCreds wifi)
                                             { dispatchs(STA_GOT_CREDENTIALS, .creds = wifi); });

  http_server_.set_change_name_callback(
      [this](const std::string &name) -> bool
      {
        if (name.empty())
          return false;

        if(!data_model_.saveEntity(
            DataModel::DEVICE_NAME, DataModel::EntityData{DataModel::DeviceName{name}}))
          return false;

        return mdns_.setName(name) == ESP_OK;
      });

      
  if (!http_server_.start_server())
    ESP_LOGE("Supervisor", "Failed to start HTTP server");

  // init WiFi
  ESP_ERROR_CHECK(wifi_.init());

  // reserver websocket data buff
  websock_buff_.reserve(2 + common::tilesTotal * 2 + common::captureWidth * common::captureHeight);

  // start mdns
  ESP_ERROR_CHECK(
      mdns_.start(std::get<DataModel::DeviceName>(data_model_.loadEntity(DataModel::DEVICE_NAME))));
  if (!mdns_.startWatch())
  {
    ESP_LOGE("Supervisor", "Failed to start mDNS watch");
  }
  http_server_.setMdnsManager(&mdns_);
}

// bool Supervisor::is_first_config()
// {
//   // check first config flag
//   auto [flag, err] = kvs_.loadInt(common::nvsFirstConfigFlag.data(), 1);
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to load first config flag from NVS: %s",
//     esp_err_to_name(err)); return true;
//   }

//   return flag == 1;
// }

// common::WiFiCreds Supervisor::loadSavedCreds()
// {
//   auto [name, err] = kvs_.loadString(common::nvsWiFiStaName.data());
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to load WiFi sta name from NVS: %s", esp_err_to_name(err));
//     return {};
//   }

//   auto [pass, err2] = kvs_.loadString(common::nvsWiFiStaPass.data());
//   if (err2 != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to load WiFi sta pass from NVS:%s", esp_err_to_name(err2));
//     return {};
//   }

//   return {name, pass};
// }

// esp_err_t Supervisor::setFirstConfigValue(int value)
// {
//   auto err = kvs_.save(common::nvsFirstConfigFlag.data(), (int64_t)value);
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to save first config flag to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   err = kvs_.flush();
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to commit first config flag to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   return ESP_OK;
// }

// std::string Supervisor::getDeviceName()
// {
//   std::lock_guard lock(device_name_mutex_);
//   return device_name_;
// }

// esp_err_t Supervisor::setDeviceName(const std::string &name)
// {
//   std::lock_guard lock(device_name_mutex_);
//   if (name == device_name_)
//     return ESP_OK;

//   // NVS first, RAM only if saved
//   auto err = kvs_.save(common::nvsDeviceName.data(), name);
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to save device name to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   err = kvs_.flush();
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to commit device name to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   device_name_ = name;
//   return ESP_OK;
// }

bool Supervisor::startFirstConfig()
{
  // start server
  http_server_.stop_server();
  http_server_.start_server(true);

  http_server_.set_first_config_post_callback(
      [](common::WiFiCreds wifi, std::string user, std::string pass)
      { dispatchs(GOT_FIRST_CONFIG, .wifi = wifi, .admin_user = user, .admin_pass = pass); });

  return startAP() == ESP_OK;
}

// esp_err_t Supervisor::saveCredsToNVS(common::WiFiCreds creds)
// {
//   if (creds == connected_sta_creds_)
//   {
//     ESP_LOGI("Supervisor", "WiFi credentials already saved to NVS");
//     return ESP_OK;
//   }

//   auto err = kvs_.save(common::nvsWiFiStaName.data(), creds.ssid);
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to save WiFi sta name to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   err = kvs_.save(common::nvsWiFiStaPass.data(), creds.pass);
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to save WiFi sta pass to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   // nvs_set_* only stages the values, commit writes them to flash
//   err = kvs_.flush();
//   if (err != ESP_OK)
//   {
//     ESP_LOGE("Supervisor", "Failed to commit WiFi credentials to NVS:%s", esp_err_to_name(err));
//     return err;
//   }

//   connected_sta_creds_ = creds;

//   return ESP_OK;
// }

esp_err_t Supervisor::connectToWiFi(common::WiFiCreds creds)
{
  return wifi_.connect(creds.ssid, creds.pass);
}

esp_err_t Supervisor::startAP()
{
  return wifi_.startAp(common::defaultApSsid.data(), common::defaultApPass.data());
}

esp_err_t Supervisor::startStreaming()
{
  auto err = wifi_.stopAp();
  if (err != ESP_OK)
    return err;

  if (!wifi_.is_sta_connected())
  {
    ESP_LOGE("Supervisor", "Failed to check WiFi station status");
    dispatchs(STA_DISCONNECTED);
    return ESP_ERR_WIFI_NOT_CONNECT;
  }

  // pipeline keeps running after reconnect, callbacks must not be replaced
  if (pipeline_started_)
    return ESP_OK;

  // init hdmi and jpeg_enc
  encoder_.init();

  const HdmiCapture::Pins pins{
      .pclk = common::videoPclkPin,
      .vsync = common::videoVsyncPin,
      .de = common::videoDePin,
      .data = common::videoDataPins,
  };
  auto ok = hdmi_.init(pins, common::captureWidth, common::captureHeight);
  if (!ok)
  {
    ESP_LOGE("Supervisor", "Failed to init HDMI capture");
    return ESP_FAIL;
  }

  // set encode callback
  encoder_.set_encode_callback(
      [this](std::span<const uint8_t> jpeg, std::span<const uint16_t> tiles)
      {
        if (jpeg.empty())
          return;

        const bool full = tiles.empty();

        const uint16_t count = full ? common::wsFullFrameId : tiles.size();
        const auto *count_bytes = reinterpret_cast<const uint8_t *>(&count);
        const auto *tile_bytes = reinterpret_cast<const uint8_t *>(tiles.data());

        websock_buff_.clear();
        websock_buff_.insert(websock_buff_.end(), count_bytes, count_bytes + sizeof(count));
        websock_buff_.insert(websock_buff_.end(), tile_bytes, tile_bytes + tiles.size_bytes());
        websock_buff_.insert(websock_buff_.end(), jpeg.begin(), jpeg.end());

        http_server_.send_video_frame(websock_buff_);
      });

  // start hdmi capture
  ok = hdmi_.start_stream(
      [this](common::Frame frame)
      {
        if (!http_server_.has_clients())
        {
          // no clients, unlock frame
          frame.unlock();
          return;
        }

        // a new browser has nothing yet: send every tile (= full frame)
        if (http_server_.is_new_client_connected())
          encoder_.reset();

        encoder_.encode(frame);
      });
  if (!ok)
  {
    ESP_LOGE("Supervisor", "HDMI stream start failed");
    return ESP_FAIL;
  }

  pipeline_started_ = true;
  return ESP_OK;
}

void Supervisor::wifiScanOnce()
{
  // saved creds, not connected_sta_creds_: after boot they are known even if never connected
  auto saved = std::get<common::WiFiCreds>(data_model_.loadEntity(DataModel::WIFI_CREDENTIALS));
  if (saved.ssid.empty())
  {
    dispatchs(STA_NOT_FOUND, .err = ESP_ERR_NOT_FOUND);
    return;
  }

  auto scanResult = WiFi::activeScan();
  if (!scanResult)
  {
    ESP_LOGE("Supervisor", "WiFi scan failed: %s", esp_err_to_name(scanResult.error()));
    dispatchs(STA_NOT_FOUND, .err = scanResult.error());
    return;
  }

  for (const auto &ap : scanResult.value())
  {
    if (saved.ssid == reinterpret_cast<const char *>(ap.ssid))
    {
      dispatchs(STA_FOUND, .creds = saved);
      return;
    }
  }

  dispatchs(STA_NOT_FOUND, .err = ESP_ERR_NOT_FOUND);
}
