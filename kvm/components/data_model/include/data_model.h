#pragma once
#include "common.h"
#include "consts.h"
#include "key_value.h"

#include "nvs_flash.h"

#include <any>
#include <map>
#include <mutex>
#include <ranges>
#include <string>
#include <variant>
#include <vector>

class DataModel
{
public:
  // register all entity types and their NVS keys and loaders
  DataModel()
  {
    entity_data_.try_emplace(
        DEVICE_NAME, common::defaultDeviceName.data(), [this]() { return loadDeviceName(); });
    entity_data_.try_emplace(
        WIFI_CREDENTIALS, EntityData{}, [this]() { return loadWiFiCredentials(); });
    entity_data_.try_emplace(ACCOUNT_DATA, EntityData{}, [this]() { return loadAccountData(); });
    entity_data_.try_emplace(FIRST_CONFIG, EntityData{}, [this]() { return loadFirstConfig(); });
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
    std::array<uint8_t, 32> pass_hash;
    uint8_t role;
  };

  using DeviceName = std::string;
  using WiFiCredentials = common::WiFiCreds;
  using AccountData = std::vector<UserData>;
  using FirstConfig = bool;

  using EntityData = std::variant<DeviceName, WiFiCredentials, AccountData, FirstConfig>;

  EntityData getData(EntityType type)
  {
    return {};
  }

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
    bool created = false;
    for (const auto &[type, key] : entity_keys_)
    {
      auto [exists, err] = kvs_.exists(key.data());
      if (err != ESP_OK)
      {
        ESP_LOGE(
            "DataModel", "Failed to check existence of key '%s': %s", key.data(),
            esp_err_to_name(err));
        return err;
      }
      if (!exists)
      {
        saveEntity(type, entity_data_.at(type).data);
        created = true;
      }
    }
    if (created)
    {
      auto err = kvs_.flush();
      if (err != ESP_OK)
        return err;
    }

    // load all entities into RAM
    for (const auto &[type, key] : entity_keys_)
      loadEntity(type);

    return ESP_OK;
  }

  EntityData loadEntity(EntityType type)
  {
    auto it = entity_data_.find(type);
    if (it == entity_data_.end())
      return {};

    // run the loader function for the entity type
    auto data = it->second.loader();
    // update RAM copy
    it->second.data = data;
    return data;
  }

  bool saveEntity(EntityType type, const EntityData &data)
  {
    auto it = entity_data_.find(type);
    if (it == entity_data_.end())
      return false;

    // convert the data to bytes
    auto bytes = std::visit(
        [](const auto &value)
        {
          const auto *begin = reinterpret_cast<const uint8_t *>(&value);
          return std::vector<uint8_t>(begin, begin + sizeof(value));
        },
        data);

    // save to NVS
    auto err = kvs_.save(entity_keys_.at(type), bytes);
    if (err != ESP_OK)
      return false;

    err = kvs_.flush();
    if (err != ESP_OK)
      return false;

    // update RAM copy
    it->second.data = data;
    return true;
  }

  bool operate(EntityType type, std::function<void(EntityData &)> op)
  {
    auto it = entity_data_.find(type);
    if (it == entity_data_.end())
      return false;

    auto &[mutex, data, loader] = it->second;
    std::lock_guard lock(mutex);
    loadEntity(type);
    op(data);
    return saveEntity(type, data);
  }

  // fast RAM only method
  bool exists(EntityType type)
  {
    return entity_keys_.find(type) != entity_keys_.end();
  }

private:
  KeyValueStorage kvs_;

  DeviceName loadDeviceName()
  {
    auto [data, err] = kvs_.loadString(common::nvsDeviceName.data());
    if (err != ESP_OK)
      return common::defaultDeviceName.data();

    return data;
  }

  AccountData loadAccountData()
  {
    auto [data, err] = kvs_.loadBytes(common::nvsAuthAccount.data());
    if (err != ESP_OK)
      return {};

    if (data.size() % sizeof(UserData) != 0)
      return {};

    AccountData users;
    for (size_t i = 0; i < data.size(); i += sizeof(UserData))
    {
      const UserData *user_ptr = reinterpret_cast<const UserData *>(data.data() + i);
      users.push_back(*user_ptr);
    }
    return users;
  }

  WiFiCredentials loadWiFiCredentials()
  {
    auto [data, err] = kvs_.loadBytes(common::nvsWiFiCreds.data());
    if (err != ESP_OK)
      return {};

    if (data.size() != sizeof(WiFiCredentials))
      return {};

    return *reinterpret_cast<const WiFiCredentials *>(data.data());
  }

  FirstConfig loadFirstConfig()
  {
    auto [data, err] = kvs_.loadBytes(common::nvsFirstConfigFlag.data());
    if (err != ESP_OK)
      return false;

    if (data.size() != sizeof(FirstConfig))
      return false;

    return *reinterpret_cast<const FirstConfig *>(data.data());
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
    std::function<EntityData()> loader;

    EntityEntry(EntityData initialData, std::function<EntityData()> load)
        : data(std::move(initialData)), loader(std::move(load))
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