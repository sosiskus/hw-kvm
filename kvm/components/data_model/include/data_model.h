#pragma once
#include "common.h"
#include "consts.h"
#include "key_value.h"

#include "nvs_flash.h"

#include <any>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <ranges>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

class DataModel
{
public:
  // register all entity types and their NVS keys and loaders
  DataModel()
  {
    entity_data_.try_emplace(
        DEVICE_NAME, EntityData{DeviceName{common::defaultDeviceName}},
        [this]() { return loadDeviceName(); },
        [this](const EntityData &data)
        { return DataModel::saveDeviceName(std::get<DeviceName>(data)); });
    entity_data_.try_emplace(
        WIFI_CREDENTIALS, EntityData{WiFiCredentials{}},
        [this]() { return loadWiFiCredentials(); },
        [this](const EntityData &data)
        { return DataModel::saveWiFiCredentials(std::get<WiFiCredentials>(data)); });
    entity_data_.try_emplace(
        ACCOUNT_DATA, EntityData{AccountData{}},
        [this]() { return loadAccountData(); },
        [this](const EntityData &data)
        { return DataModel::saveAccountData(std::get<AccountData>(data)); });
    entity_data_.try_emplace(
        FIRST_CONFIG, EntityData{FirstConfig{true}},
        [this]() { return loadFirstConfig(); },
        [this](const EntityData &data)
        { return DataModel::saveFirstConfig(std::get<FirstConfig>(data)); });
  }
  ~DataModel() = default;

  enum EntityType
  {
    DEVICE_NAME,
    WIFI_CREDENTIALS,
    ACCOUNT_DATA,
    FIRST_CONFIG,
  };

  struct __attribute__((packed)) UserData
  {
    char username[32];
    uint8_t pass_hash[32]; // SHA-256
    uint8_t role;
  };

  using DeviceName = std::string;
  using WiFiCredentials = common::WiFiCreds;
  using AccountData = std::vector<UserData>;
  using FirstConfig = bool;

  using EntityData = std::variant<DeviceName, WiFiCredentials, AccountData, FirstConfig>;

  // init
  esp_err_t init()
  {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
      err = nvs_flash_erase();
      err = nvs_flash_init();
    }
    if (err != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to init NVS: %s", esp_err_to_name(err));
      return err;
    }

    err = kvs_.open(common::nvsStorageName.data(), NVS_READWRITE);
    if (err != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to open NVS storage: %s", esp_err_to_name(err));
      return err;
    }

    // device name must be loaded first,
    loadEntity(DEVICE_NAME);

    // make sure every key exists
    for (const auto &[type, key] : entity_keys_)
    {
      auto [found, find_err] = kvs_.exists(key);
      if (find_err != ESP_OK)
      {
        ESP_LOGE(
            "DataModel", "Failed to check existence of key '%s': %s", key.c_str(),
            esp_err_to_name(find_err));
        return find_err;
      }
      if (!found)
      {
        // write the default value
        if (!saveEntity(type, entity_data_.at(type).data))
          return ESP_FAIL;
      }
    }

    // load all entities into RAM
    for (const auto &[type, key] : entity_keys_)
      loadEntity(type);

    return ESP_OK;
  }

  // reload from NVS, update the RAM copy and return it
  EntityData loadEntity(EntityType type)
  {
    auto it = entity_data_.find(type);
    if (it == entity_data_.end())
      return {};

    std::lock_guard lock(it->second.mutex);
    loadUnlocked(it->second);
    return it->second.data;
  }

  // true on success
  bool saveEntity(EntityType type, const EntityData &data)
  {
    auto it = entity_data_.find(type);
    if (it == entity_data_.end())
      return false;

    std::lock_guard lock(it->second.mutex);
    return saveUnlocked(it->second, data);
  }

  // load, run op on the data, save. Returns true if the data was saved
  // if NVS read failed, op is not run
  bool operate(EntityType type, std::function<void(EntityData &)> op)
  {
    auto it = entity_data_.find(type);
    if (it == entity_data_.end())
      return false;

    std::lock_guard lock(it->second.mutex);
    if (loadUnlocked(it->second) != ESP_OK)
      return false;

    op(it->second.data);
    return saveUnlocked(it->second, it->second.data);
  }

  // true if the entity is stored in NVS
  bool exists(EntityType type)
  {
    auto key = entity_keys_.find(type);
    if (key == entity_keys_.end())
      return false;

    return kvs_.exists(key->second).first;
  }

private:
  KeyValueStorage kvs_;

  struct EntityEntry;

  // entry.mutex MUST be held. The RAM copy is not changed on error
  esp_err_t loadUnlocked(EntityEntry &entry)
  {
    auto [loaded, err] = entry.loader();
    if (err != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to read NVS: %s", esp_err_to_name(err));
      return err;
    }

    entry.data = std::move(loaded);
    return ESP_OK;
  }

  // entry.mutex MUST be held. Updates the RAM copy only if NVS was written
  bool saveUnlocked(EntityEntry &entry, const EntityData &data)
  {
    if (!entry.saver(data))
      return false;

    auto err = kvs_.flush();
    if (err != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to flush NVS: %s", esp_err_to_name(err));
      return false;
    }

    entry.data = data;
    return true;
  }

  // loaders

  // device name: NVS string
  std::pair<DeviceName, esp_err_t> loadDeviceName()
  {
    auto [name, err] = kvs_.loadString(common::nvsDeviceName.data());
    if (err != ESP_OK)
      return {{}, err};
    if (name.empty())
      return {{}, ESP_ERR_INVALID_STATE};

    return {std::move(name), ESP_OK};
  }

  bool saveDeviceName(const DeviceName &name)
  {
    if (kvs_.save(common::nvsDeviceName.data(), name) != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to save device name to NVS");
      return false;
    }
    return true;
  }

  // accounts: blob, array of UserData
  std::pair<AccountData, esp_err_t> loadAccountData()
  {
    auto [data, err] = kvs_.loadBytes(common::nvsAuthAccount.data());
    if (err != ESP_OK)
      return {{}, err};
    if (data.size() % sizeof(UserData) != 0)
      return {{}, ESP_ERR_INVALID_SIZE};

    AccountData users(data.size() / sizeof(UserData));
    if (!users.empty())
      std::memcpy(users.data(), data.data(), data.size());
    return {std::move(users), ESP_OK};
  }

  bool saveAccountData(const AccountData &users)
  {
    std::vector<uint8_t> data(users.size() * sizeof(UserData));
    if (!users.empty())
      std::memcpy(data.data(), users.data(), data.size());

    if (kvs_.save(common::nvsAuthAccount.data(), data) != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to save account data to NVS");
      return false;
    }
    return true;
  }

  // WiFi credentials: array of strings {ssid, pass}
  std::pair<WiFiCredentials, esp_err_t> loadWiFiCredentials()
  {
    auto [strings, err] = kvs_.loadStringsArray(common::nvsWiFiCreds.data());
    if (err != ESP_OK)
      return {{}, err};
    if (strings.size() != 2)
      return {{}, ESP_ERR_INVALID_SIZE};

    return {WiFiCredentials{strings[0], strings[1]}, ESP_OK};
  }

  bool saveWiFiCredentials(const WiFiCredentials &creds)
  {
    if (kvs_.save(common::nvsWiFiCreds.data(), std::vector<std::string>{creds.ssid, creds.pass}) !=
        ESP_OK)
    {

      ESP_LOGE("DataModel", "Failed to save WiFi credentials to NVS");
      return false;
    }
    return true;
  }

  // first config flag: NVS int64
  std::pair<FirstConfig, esp_err_t> loadFirstConfig()
  {
    auto [flag, err] = kvs_.loadInt(common::nvsFirstConfigFlag.data(), 1);
    if (err != ESP_OK)
      return {{}, err};

    return {flag != 0, ESP_OK};
  }

  bool saveFirstConfig(const FirstConfig &flag)
  {
    if (kvs_.save(common::nvsFirstConfigFlag.data(), static_cast<int64_t>(flag)) != ESP_OK)
    {
      ESP_LOGE("DataModel", "Failed to save first config flag to NVS");
      return false;
    }
    return true;
  }

  std::map<EntityType, std::string> entity_keys_ = {
      {DEVICE_NAME, common::nvsDeviceName.data()},
      {WIFI_CREDENTIALS, common::nvsWiFiCreds.data()},
      {ACCOUNT_DATA, common::nvsAuthAccount.data()},
      {FIRST_CONFIG, common::nvsFirstConfigFlag.data()},
  };

  struct EntityEntry
  {
    std::mutex mutex;
    EntityData data;
    std::function<std::pair<EntityData, esp_err_t>()> loader;
    std::function<bool(const EntityData &)> saver;

    EntityEntry(
        EntityData initialData, std::function<std::pair<EntityData, esp_err_t>()> load,
        std::function<bool(const EntityData &)> save)
        : data(std::move(initialData)), loader(std::move(load)), saver(std::move(save))
    {
    }

    // due to mutex, delete copy and move constructors and assignment operators
    EntityEntry(const EntityEntry &) = delete;
    EntityEntry &operator=(const EntityEntry &) = delete;
    EntityEntry(EntityEntry &&) = delete;
    EntityEntry &operator=(EntityEntry &&) = delete;
  };

  // all data about one entity
  std::map<EntityType, EntityEntry> entity_data_;
};