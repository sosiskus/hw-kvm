#pragma once

#include "supervisor.h"

#define su Supervisor::get()

// To create state that accepts some arguments for transition, tinyfsm::state_type_trait must be
// created. This trait forward declares state and argument type
struct stInitial;
struct stFirstConfig;
struct stWifiLost;
struct stWiFiConnectI;
using stWiFiConnect = tinyfsm::state_type_trait<stWiFiConnectI, common::WiFiCreds>;
struct stRiseAPI;
using stRiseAP = tinyfsm::state_type_trait<stRiseAPI, bool>;
struct stWifiSearch;
struct stStreaming;

// init NVS, netif, event loop, start EDID, load saved creds
struct stInitial : SupervisorStates
{
  // load saved creds
  void react(STA_GOT_CREDENTIALS const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  // first config
  void react(FIRST_TIME_CONFIG const &s) override
  {
    transit<stFirstConfig>();
  }

  void react(FAIL const &s) override
  {
    transit<stRiseAP>(false);
  }

  void entry() override
  {
    su.initSystems();

    if (!su.getModel().exists(DataModel::FIRST_CONFIG) ||
      std::get<bool>(su.getModel().loadEntity(DataModel::FIRST_CONFIG)))
    {
      dispatchs(FIRST_TIME_CONFIG);
    }
    else
    {
      auto creds = std::get<common::WiFiCreds>(su.getModel().loadEntity(DataModel::WIFI_CREDENTIALS));
      if (!creds.ssid.empty())
      {
        dispatchs(STA_GOT_CREDENTIALS, .creds = creds);
      }
      else
      {
        dispatchs(FAIL);
      }
    }
  }
};

// FOR FIRST CONFIG ONLY
// creates main admin profule
struct stFirstConfig : SupervisorStates
{
  void react(GOT_FIRST_CONFIG const &s) override
  {
    if (su.connectToWiFi(s.wifi) != ESP_OK)
    {
      su.getHttpServer().set_connect_status(common::errWiFiConnect);
      return;
    }

    // save admin user/pass to NVS
    if (!ViewController::get().storeAccount(
            s.admin_user, s.admin_pass, SessionManager::Role::ADMIN))
    {
      su.getHttpServer().set_connect_status(common::errStoreFailed);
      return;
    }

    if (su.getModel().saveEntity(DataModel::WIFI_CREDENTIALS, s.wifi) != ESP_OK)
    {
      su.getHttpServer().set_connect_status(common::errStoreFailed);
      return;
    }

    // set first config status to done
    if (su.getModel().saveEntity(DataModel::FIRST_CONFIG, false) != ESP_OK)
    {
      su.getHttpServer().set_connect_status(common::errStoreFailed);
      return;
    }

    su.getHttpServer().set_connect_status(common::statusSuccess);

    vTaskDelay(pdMS_TO_TICKS(2000)); // wait web to read
    esp_restart();
  }

  void entry() override
  {
    if (!su.startFirstConfig())
    {
      ESP_LOGE("stFirstConfig", "Failed to start AP / config server");
      su.getHttpServer().set_connect_status(common::errUnknown);
      return;
    }
  }
};

// STA lost, turn AP up and scan for the saved net
struct stWifiLost : SupervisorStates
{
  // saved net is back
  void react(STA_FOUND const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  // saved net not found , wait and retry
  void react(STA_NOT_FOUND const &s) override
  {
    vTaskDelay(pdMS_TO_TICKS(common::wifiSearchIntervalMs));
    su.wifiScanOnce();
  }

  // new creds via the AP page
  void react(STA_GOT_CREDENTIALS const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  // AP did not start, try again
  void react(FAIL const &s) override
  {
    ESP_LOGE("stWifiLost", "AP start failed: %s, retrying", esp_err_to_name(s.err));
    vTaskDelay(pdMS_TO_TICKS(1000));
    transit<stWifiLost>();
  }

  void entry() override
  {
    ESP_LOGI("stWifiLost", "STA lost, starting AP and scanning for saved net");
    auto err = su.startAP();
    if (err != ESP_OK)
    {
      dispatchs(FAIL, .err = err);
      return;
    }

    su.wifiScanOnce();
  }
};

// connect(creds)
struct stWiFiConnectI : SupervisorStatesArg<common::WiFiCreds>
{
  void react(SUCCESS const &s) override
  {
    auto *creds = std::any_cast<common::WiFiCreds>(&s.arg);
    if (creds)
    {
      // save creds to NVS
      auto err = su.getModel().saveEntity(DataModel::WIFI_CREDENTIALS, *creds);
      if (err != ESP_OK)
        ESP_LOGE(
            "SupervisorStates", "Failed to save WiFi credentials to NVS:%s", esp_err_to_name(err));
    }

    su.getHttpServer().set_connect_status(common::statusSuccess);
    transit<stStreaming>();
  }

  void react(FAIL const &s) override
  {
    su.getHttpServer().set_connect_status(common::errWiFiConnect);
    transit<stRiseAP>(true); // AP + search
  }

  void react(WRONG_CREDENTIALS const &s) override
  {
    su.getHttpServer().set_connect_status(common::errWiFiConnect);
    transit<stRiseAP>(false); // AP only
  }

  void entry(common::WiFiCreds creds) override
  {
    auto err = su.connectToWiFi(creds);
    if (err == ESP_OK)
      dispatchs(SUCCESS, .arg = creds);
    else if (err == ESP_ERR_WIFI_PASSWORD)
      dispatchs(WRONG_CREDENTIALS, .err = err);
    else
      dispatchs(FAIL, .err = err);
  }
};

// switch to APSTA and start the AP
struct stRiseAPI : SupervisorStatesArg<bool>
{
  void react(SUCCESS const &s) override
  {
    // wrong wifi pass, no search, rise ap and wait for new creds
    if (search_)
      transit<stWifiSearch>();
  }

  // AP did not start, try again
  void react(FAIL const &s) override
  {
    ESP_LOGE("stRiseAP", "AP start failed: %s, retrying", esp_err_to_name(s.err));
    vTaskDelay(pdMS_TO_TICKS(common::apStartRetryIntervalMs));
    transit<stRiseAP>(search_);
  }

  // new creds via the AP page
  void react(STA_GOT_CREDENTIALS const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  void entry(bool search) override
  {
    search_ = search;

    auto err = su.startAP();
    if (err == ESP_OK)
      dispatchs(SUCCESS);
    else
      dispatchs(FAIL, .err = err);
  }

private:
  bool search_ = true;
};

// scan for the saved net periodically, AP stays up
struct stWifiSearch : SupervisorStates
{
  void react(STA_FOUND const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  // wifi sta not found, wait and scan again
  void react(STA_NOT_FOUND const &s) override
  {
    vTaskDelay(pdMS_TO_TICKS(common::wifiSearchIntervalMs));
    su.wifiScanOnce();
  }

  // new creds via the AP page
  void react(STA_GOT_CREDENTIALS const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  void entry() override
  {
    su.wifiScanOnce();
  }
};

//  only in sta mode
// performc all hdmi capture pipeline
struct stStreaming : SupervisorStates
{
  void react(STA_DISCONNECTED const &s) override
  {
    transit<stWifiLost>();
  }

  void react(STA_GOT_CREDENTIALS const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  void entry() override
  {
    auto err = su.startStreaming();
    if (err != ESP_OK)
      ESP_LOGE("stStreaming", "Streaming start failed: %s", esp_err_to_name(err));
  }
};
