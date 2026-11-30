#include <cstring>
#include <string>

#include "key_value.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_check.h"
#include "esp_log.h"

esp_err_t KeyValueStorage::init(bool eraseInCaseError) {
    const char *TAG = "FileSystem::init";

    auto err = nvs_flash_init();
    if (eraseInCaseError and (err == ESP_ERR_NVS_NO_FREE_PAGES or err == ESP_ERR_NVS_NEW_VERSION_FOUND)) {
        // NVS partition was truncated and needs to be erased
        // Retry nvs_flash_init
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "nvs_flash_erase failed");
        err = nvs_flash_init();
    }

    ESP_RETURN_ON_ERROR(err, TAG, "nvs_flash_init failed");
    return ESP_OK;
}

KeyValueStorage::KeyValueStorage() : nvsHandle() {
}

esp_err_t KeyValueStorage::open(const std::string &storageName, const nvs_open_mode_t mode) {
    auto err = nvs_open(storageName.c_str(), mode, &this->nvsHandle);
    ESP_RETURN_ON_ERROR(err, "FileSystem::open", "nvs_open failed");
    return ESP_OK;
}

esp_err_t KeyValueStorage::flush() const {
    ESP_RETURN_ON_ERROR(nvs_commit(this->nvsHandle), "FileSystem::flush", "nvs_commit failed");
    return ESP_OK;
}

esp_err_t KeyValueStorage::save(const std::string &key, const std::vector<uint8_t> &data) {
    auto err = nvs_set_blob(this->nvsHandle, key.c_str(), data.data(), data.size());
    ESP_RETURN_ON_ERROR(err, "FileSystem::save", "nvs_set_blob failed");
    return ESP_OK;
}


esp_err_t KeyValueStorage::save(const std::string &key, const std::vector<float> &value) {
    std::vector<uint8_t> data(value.size() * sizeof(float));
    std::memcpy(data.data(), value.data(), data.size());

    return this->save(key, data);
}

esp_err_t KeyValueStorage::save(const std::string &key, const std::string &value) {
    auto err = nvs_set_str(this->nvsHandle, key.c_str(), value.c_str());
    ESP_RETURN_ON_ERROR(err, "FileSystem::save", "nvs_set_str failed");
    return ESP_OK;
}

esp_err_t KeyValueStorage::save(const std::string &key, const std::vector<std::string> &value) {
    std::vector<uint8_t> rawData;
    for (const auto &str: value) {
        rawData.insert(rawData.end(), str.begin(), str.end());
        rawData.push_back('\0');
    }

    return this->save(key, rawData);
}

esp_err_t KeyValueStorage::save(const std::string &key, const int64_t value) const {
    auto err = nvs_set_i64(this->nvsHandle, key.c_str(), value);
    ESP_RETURN_ON_ERROR(err, "FileSystem::save", "nvs_set_i64 failed");
    return ESP_OK;
}

esp_err_t KeyValueStorage::save(const std::string &key, const float value) const {
    auto err = nvs_set_blob(this->nvsHandle, key.c_str(), &value, sizeof(float));
    ESP_RETURN_ON_ERROR(err, "FileSystem::save", "nvs_set_blob failed");
    return ESP_OK;
}

std::pair<std::vector<uint8_t>, esp_err_t>
KeyValueStorage::loadBytes(const std::string &key, const std::vector<uint8_t> &defaultReturn) const {
    size_t requiredSize;
    auto err = nvs_get_blob(this->nvsHandle, key.c_str(), nullptr, &requiredSize);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    std::vector<uint8_t> data(requiredSize);
    err = nvs_get_blob(this->nvsHandle, key.c_str(), data.data(), &requiredSize);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    return std::make_pair(data, ESP_OK);
}

std::pair<std::vector<float>, esp_err_t>
KeyValueStorage::loadFloatArray(const std::string &key, const std::vector<float> &defaultReturn) const {
    auto [data, err] = this->loadBytes(key);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    std::vector<float> result(data.size() / sizeof(float));
    std::memcpy(result.data(), data.data(), data.size());
    return std::make_pair(result, ESP_OK);
}

std::pair<std::string, esp_err_t>
KeyValueStorage::loadString(const std::string &key, const std::string &defaultReturn) const {
    size_t requiredSize;
    auto err = nvs_get_str(this->nvsHandle, key.c_str(), nullptr, &requiredSize);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    std::string data(requiredSize, '\0');
    err = nvs_get_str(this->nvsHandle, key.c_str(), &data[0], &requiredSize);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }
    // NOT redundant, std::string  copy and move constructors differ
    std::string d(data.c_str());

    return std::make_pair(d, ESP_OK);
}

std::pair<std::vector<std::string>, esp_err_t>
KeyValueStorage::loadStringsArray(const std::string &key, const std::vector<std::string> &defaultReturn) const {
    auto [data, err] = this->loadBytes(key);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    std::vector<std::string> result;
    size_t start = 0;
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '\0') {
            result.emplace_back(data.begin() + start, data.begin() + i);
            start = i + 1;
        }
    }

    return std::make_pair(result, ESP_OK);
}

std::pair<int64_t, esp_err_t> KeyValueStorage::loadInt(const std::string &key, int64_t defaultReturn) const {
    int64_t result;
    auto err = nvs_get_i64(this->nvsHandle, key.c_str(), &result);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    return std::make_pair(result, ESP_OK);
}

std::pair<float, esp_err_t> KeyValueStorage::loadFloat(const std::string &key, float defaultReturn) const {
    size_t requiredSize;
    auto err = nvs_get_blob(this->nvsHandle, key.c_str(), nullptr, &requiredSize);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    if (requiredSize != sizeof(float)) {
        return std::make_pair(defaultReturn, ESP_ERR_NVS_INVALID_LENGTH);
    }

    float result;
    err = nvs_get_blob(this->nvsHandle, key.c_str(), &result, &requiredSize);
    if (err != ESP_OK) {
        return std::make_pair(defaultReturn, err);
    }

    return std::make_pair(result, ESP_OK);
}
