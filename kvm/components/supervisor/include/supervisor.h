#pragma once

#include "common.h"
#include "consts.h"
#include "edid.h"
#include "key_value.h"
#include "tinyFsm.h"
#include "wifi.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"


#define DEFINE_DEFAULT_REACT(x)                                                                    \
  virtual void react(x const &s)                                                                   \
  {                                                                                                \
    ESP_LOGE("SupervisorStates", "Unhandled event %s!", #x);                                       \
  };
#define dispatchs(X, ...) SupervisorStates::dispatch(SupervisorStates::X{__VA_ARGS__})

class Supervisor
{
public:
  static Supervisor &get()
  {
    static Supervisor instance;
    return instance;
  }

  void initSystems()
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

  bool firstConfig()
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

  // empty ssid = no saved creds
  common::WiFiCreds loadSavedCreds()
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

  esp_err_t saveCredsToNVS(common::WiFiCreds creds){
    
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
    err = kvs.save(common::nvsFirstConfigFlag.data(), int64_t(0));
    if (err != ESP_OK)
    {
      ESP_LOGE("Supervisor", "Failed to save first config flag to NVS:%s", esp_err_to_name(err));
      return err;
    }

    connected_sta_creds_ = creds;

    return ESP_OK;
  }

  esp_err_t connectToWiFi(common::WiFiCreds creds)
  {
    return wifi.connect(creds.ssid, creds.pass);
  }

  esp_err_t startAP()
  {
    return wifi.startAp(common::defaultApSsid.data(), common::defaultApPass.data());
  }

  void startWiFiSearch()
  {
    while(true)
    {
      auto scanResult = WiFi::activeScan();
      if (!scanResult)
      {
        ESP_LOGE("Supervisor", "WiFi scan failed: %s", esp_err_to_name(scanResult.error()));
        vTaskDelay(pdMS_TO_TICKS(5000));
        continue;
      }

      for (const auto &ap : scanResult.value())
      {
        std::string ssid(reinterpret_cast<const char *>(ap.ssid));
        if (ssid == connected_sta_creds_.ssid)
        {
          dispatchs(STA_FOUND, .creds = connected_sta_creds_);
          return;
        }
      }

      vTaskDelay(pdMS_TO_TICKS(1000));
    }
  }

private:
  Supervisor() = default;
  ~Supervisor() = default;

  // no copy or assignment
  Supervisor(const Supervisor &) = delete;
  Supervisor &operator=(const Supervisor &) = delete;

  KeyValueStorage kvs;
  Edid edid;
  WiFi wifi;

  common::WiFiCreds connected_sta_creds_;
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