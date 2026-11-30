#pragma once
#include <esp_err.h>
#include <string>
#include <vector>
#include <utility>
#include "nvs.h"

class KeyValueStorage
{
public:
    KeyValueStorage();
    ~KeyValueStorage() = default;

    esp_err_t init(bool eraseInCaseError = false);

    esp_err_t open(const std::string& storageName, nvs_open_mode_t mode);
    esp_err_t flush() const;

    esp_err_t save(const std::string& key, const std::vector<uint8_t>& value);
    esp_err_t save(const std::string& key, const std::vector<float>& value);
    // String must be less than 4000 bytes
    esp_err_t save(const std::string& key, const std::string& value);
    esp_err_t save(const std::string& key, const std::vector<std::string>& value);
    esp_err_t save(const std::string& key, int64_t value) const;
    esp_err_t save(const std::string& key, float value) const;

    std::pair<std::vector<uint8_t>, esp_err_t> loadBytes(const std::string& key, const std::vector<uint8_t>& defaultReturn = {}) const;
    std::pair<std::vector<float>, esp_err_t> loadFloatArray(const std::string& key, const std::vector<float>& defaultReturn = {}) const;
    std::pair<std::string, esp_err_t> loadString(const std::string& key, const std::string& defaultReturn = {}) const;
    std::pair<std::vector<std::string>, esp_err_t> loadStringsArray(const std::string& key, const std::vector<std::string>& defaultReturn = {}) const;
    std::pair<int64_t, esp_err_t> loadInt(const std::string& key, int64_t defaultReturn = 0) const;
    std::pair<float, esp_err_t> loadFloat(const std::string& key, float defaultReturn = 0.0) const;


private:
    nvs_handle_t nvsHandle;
};