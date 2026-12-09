#pragma once
#include "esp_check.h"
#include "nvs.h"
#include <array>
#include <esp_err.h>
#include <string>
#include <utility>
#include <vector>

class KeyValueStorage
{
public:
  KeyValueStorage();
  ~KeyValueStorage() = default;

  esp_err_t init(bool eraseInCaseError = false);

  esp_err_t open(const std::string &storageName, nvs_open_mode_t mode);
  esp_err_t flush() const;

  esp_err_t save(const std::string &key, const std::vector<uint8_t> &value);
  esp_err_t save(const std::string &key, const std::vector<float> &value);
  // String must be less than 4000 bytes
  esp_err_t save(const std::string &key, const std::string &value);
  esp_err_t save(const std::string &key, const std::vector<std::string> &value);
  esp_err_t save(const std::string &key, int64_t value) const;
  esp_err_t save(const std::string &key, float value) const;

  template <int N> esp_err_t save(const std::string &key, const std::array<uint8_t, N> &value) const
  {
    auto err = nvs_set_blob(this->nvsHandle, key.c_str(), value.data(), value.size());
    ESP_RETURN_ON_ERROR(err, "FileSystem::save", "nvs_set_blob failed");
    return ESP_OK;
  }

  std::pair<std::vector<uint8_t>, esp_err_t>
  loadBytes(const std::string &key, const std::vector<uint8_t> &defaultReturn = {}) const;
  std::pair<std::vector<float>, esp_err_t>
  loadFloatArray(const std::string &key, const std::vector<float> &defaultReturn = {}) const;
  std::pair<std::string, esp_err_t>
  loadString(const std::string &key, const std::string &defaultReturn = {}) const;
  std::pair<std::vector<std::string>, esp_err_t> loadStringsArray(
      const std::string &key, const std::vector<std::string> &defaultReturn = {}) const;
  std::pair<int64_t, esp_err_t> loadInt(const std::string &key, int64_t defaultReturn = 0) const;
  std::pair<float, esp_err_t> loadFloat(const std::string &key, float defaultReturn = 0.0) const;

  std::pair<bool, esp_err_t> exists(const std::string &key) const
  {
    const auto err = nvs_find_key(nvsHandle, key.c_str(), nullptr);
    if (err == ESP_OK)
      return {true, ESP_OK};
    if (err == ESP_ERR_NVS_NOT_FOUND)
      return {false, ESP_OK};

    ESP_LOGE(
        "KeyValueStorage", "Failed to check existence of key '%s': %s", key.c_str(),
        esp_err_to_name(err));

    return {false, err};
  }

private:
  nvs_handle_t nvsHandle;
};