#include "view_controller.h"
#include "consts.h"

#include <esp_random.h>
#include <psa/crypto.h>

std::array<uint8_t, ViewController::hash_len> ViewController::hash(const std::string &password)
{
  std::array<uint8_t, hash_len> out{};
  size_t outLen = 0;

  psa_crypto_init();
  if (psa_hash_compute(
          PSA_ALG_SHA_256, reinterpret_cast<const uint8_t *>(password.data()), password.size(),
          out.data(), out.size(), &outLen) != PSA_SUCCESS)
    out.fill(0);
  return out;
}

bool ViewController::storeAccount(
    const std::string &username, const std::string &password, ViewController::Role role)
{
  if (!nvs_)
    return false;
  auto &nvs = *nvs_;

  auto hash_str = hash(password);
  if (hash_str.size() != hash_len)
    return false;

  if (nvs.save(common::nvsAuthUser.data(), username) != ESP_OK)
    return false;
  if (nvs.save<hash_len>(common::nvsAuthHash.data(), hash_str) != ESP_OK)
    return false;
  if (nvs.save(common::nvsAuthRole.data(), (int64_t)role) != ESP_OK)
    return false;

  return nvs.flush() == ESP_OK;
}

ViewController::Role
ViewController::checkLogin(const std::string &username, const std::string &password)
{
  if (!nvs_)
    return Role::NONE;
  auto &nvs = *nvs_;

  auto [user, e1] = nvs.loadString(common::nvsAuthUser.data());
  auto [hash_str, e3] = nvs.loadBytes(common::nvsAuthHash.data());
  auto [role, e4] = nvs.loadInt(common::nvsAuthRole.data(), 0);

  if (e1 != ESP_OK || e3 != ESP_OK || e4 != ESP_OK || hash_str.size() != hash_len)
    return Role::NONE;

  auto got = hash(password);
  if (got.size() != hash_len)
    return Role::NONE;

  // constant time compare
  uint8_t diff = (user != username);
  for (size_t i = 0; i < hash_len; i++)
    diff |= got[i] ^ hash_str[i];

  if (diff != 0 || role < 0 || role > (int)Role::USER)
    return Role::NONE;

  return static_cast<Role>(role);
}