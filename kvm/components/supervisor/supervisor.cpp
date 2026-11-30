#include "supervisor.h"

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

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
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
  {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);

  ESP_ERROR_CHECK(kvs.open(common::nvsStorageName.data(), NVS_READWRITE));

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());

  esp_netif_create_default_wifi_sta();

  // start EDID
  auto ok = edid.start_advertise(common::edidImage, common::edidSdaPin, common::edidSclPin);
  if (!ok)
    ESP_LOGE("Supervisor", "Failed to start EDID");

    // init WiFi
  ESP_ERROR_CHECK(wifi.init());
  

}

bool Supervisor::firstConfig()
{
  // check first config flag
  auto [flag, err] = kvs.loadInt(common::nvsFirstConfigFlag.data(), 1);
  if (err != ESP_OK)
  {
    ESP_LOGE("Supervisor", "Failed to load first config flag from NVS: %s", esp_err_to_name(err));
    return true;
  }

  return flag == 1;
}

common::WiFiCreds Supervisor::loadSavedCreds()
{
  auto [name, err] = kvs.loadString(common::nvsWiFiStaName.data());
  if (err != ESP_OK)
  {
    ESP_LOGE("Supervisor", "Failed to load WiFi sta name from NVS: %s", esp_err_to_name(err));
    return {};
  }

  auto [pass, err2] = kvs.loadString(common::nvsWiFiStaPass.data());
  if (err2 != ESP_OK)
  {
    ESP_LOGE("Supervisor", "Failed to load WiFi sta pass from NVS:%s", esp_err_to_name(err2));
    return {};
  }

  return {name, pass};
}

esp_err_t Supervisor::saveCredsToNVS(common::WiFiCreds creds)
{
  if (creds == connected_sta_creds_)
  {
    ESP_LOGI("Supervisor", "WiFi credentials already saved to NVS");
    return ESP_OK;
  }
  
  auto err = kvs.save(common::nvsWiFiStaName.data(), creds.ssid);
  if (err != ESP_OK)
  {
    ESP_LOGE("Supervisor", "Failed to save WiFi sta name to NVS:%s", esp_err_to_name(err));
    return err;
  }

  err = kvs.save(common::nvsWiFiStaPass.data(), creds.pass);
  if (err != ESP_OK)
  {
    ESP_LOGE("Supervisor", "Failed to save WiFi sta pass to NVS:%s", esp_err_to_name(err));
    return err;
  }

  // set first config flag to 0
  int64_t firstConfigFlag = 0;
  err = kvs.save(common::nvsFirstConfigFlag.data(), firstConfigFlag);
  if (err != ESP_OK)
  {
    ESP_LOGE("Supervisor", "Failed to save first config flag to NVS:%s", esp_err_to_name(err));
    return err;
  }

  connected_sta_creds_ = creds;

  return ESP_OK;
}

esp_err_t Supervisor::connectToWiFi(common::WiFiCreds creds)
{
  return wifi.connect(creds.ssid, creds.pass);
}

esp_err_t Supervisor::startAP()
{
  return wifi.startAp(common::defaultApSsid.data(), common::defaultApPass.data());
}

void Supervisor::wifiScanOnce()
{
  // saved creds, not connected_sta_creds_: after boot they are known even if never connected
  auto saved = loadSavedCreds();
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
