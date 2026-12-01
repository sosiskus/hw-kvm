#pragma once

#include "supervisor.h"

#define su Supervisor::get()

// To create state that accepts some arguments for transition, tinyfsm::state_type_trait must be
// created. This trait forward declares state and argument type
struct stInitial;
struct stFirstConfig;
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

    if (su.firstConfig())
    {
      dispatchs(FIRST_TIME_CONFIG);
    }
    else
    {
      auto creds = su.loadSavedCreds();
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

// first boot: AP + web page to enter WiFi creds
struct stFirstConfig : SupervisorStates
{
  void react(STA_GOT_CREDENTIALS const &s) override
  {
    transit<stWiFiConnect>(s.creds);
  }

  void entry() override
  {
    // TODO: start AP and web server
  }
};

// connect(creds)
struct stWiFiConnectI : SupervisorStatesArg<common::WiFiCreds>
{
  void react(SUCCESS const &s) override
  {
    auto creds = std::any_cast<common::WiFiCreds>(s.arg);
    
    // save creds to NVS
    auto err = su.saveCredsToNVS(creds);
    if (err != ESP_OK)
    {
        ESP_LOGE("SupervisorStates", "Failed to save WiFi credentials to NVS:%s", esp_err_to_name(err));
    }
    transit<stStreaming>();
  }

  void react(FAIL const &s) override
  {
    transit<stRiseAP>(true); // AP + search
  }

  void react(WRONG_CREDENTIALS const &s) override
  {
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
    if (search_)
      transit<stWifiSearch>();

    //FIXME: wait for creds from the AP page
    // idk how to impl this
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

// scan for the saved SSID periodically, AP stays up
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

// STA only (AP off), HTTP server up, capture runs while a viewer is connected
struct stStreaming : SupervisorStates
{
  void react(STA_DISCONNECTED const &s) override
  {
    transit<stRiseAP>(true);
  }

  void entry() override
  {

    // TODO: start streaming
  }
};
