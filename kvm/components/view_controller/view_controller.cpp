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

  // read array from nvs to users_
  auto [users, err] = nvs.loadStringsArray(common::nvsAuthUser.data(), {});
  if (err != ESP_OK)
  {
    users_.clear();
    return false;
  }
  users_ = std::move(users);

  // read array from nvs to users_hash_
  auto [hashes, err2] = nvs.loadBytes(common::nvsAuthHash.data(), {});
  if (err2 != ESP_OK || hashes.size() % hash_len != 0 || hashes.size() / hash_len != users_.size())
  {
    users_hash_.clear();
    return false;
  }
  users_hash_.clear();

  // read role from nvs to users_roles_
  auto [roles, err3] = nvs.loadBytes(common::nvsAuthRole.data(), {});
  if (err3 != ESP_OK || roles.size() != users_.size())
  {
    users_roles_.clear();
    return false;
  }
  users_roles_ = std::move(roles);

  // check if hash to add already exists
  for (size_t i = 0; i < hashes.size(); i += hash_len)
  {
    if (std::equal(hash_str.begin(), hash_str.end(), hashes.begin() + i))
      return false;
  }

  // if user already exists, abort
  if (auto it = std::find(users_.begin(), users_.end(), username); it != users_.end())
    return false;

  // append new user if not already present
  users_.push_back(username);
  users_hash_.insert(users_hash_.end(), hash_str.begin(), hash_str.end());
  users_roles_.push_back(role);

  // save to nvs
  err = nvs.save(common::nvsAuthUser.data(), users_);
  err2 = nvs.save(common::nvsAuthHash.data(), users_hash_);
  err3 = nvs.save(common::nvsAuthRole.data(), users_roles_);
  if (err != ESP_OK || err2 != ESP_OK || err3 != ESP_OK)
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

std::vector<std::string> ViewController::getAllUsers(const std::string &token)
{
  // check once again for ADMIN role
  if (!roleGuard(
          token, Role::ADMIN, []() { ESP_LOGW("ViewController", "getAllUsers: unallowed"); }))
    return {};

  if (!nvs_)
    return {};

  auto &nvs = *nvs_;
  auto [users, err] = nvs.loadStringsArray(common::nvsAuthUser.data());
  if (err != ESP_OK)
    return {};

  return users;
}

bool ViewController::removeAccount(const std::string &token, const std::string &username)
{
  // role guard just in cas
  if (!roleGuard(
          token, Role::ADMIN, []() { ESP_LOGW("ViewController", "removeAccount: unallowed"); }))
    return false;

  if (!nvs_)
    return false;

  auto &nvs = *nvs_;

  auto [users, e1] = nvs.loadStringsArray(common::nvsAuthUser.data());
  auto [users_hash, e2] = nvs.loadBytes(common::nvsAuthHash.data());
  auto [users_roles, e3] = nvs.loadBytes(common::nvsAuthRole.data());

  if (e1 != ESP_OK || e2 != ESP_OK || e3 != ESP_OK)
    return false;

  auto it = std::find(users.begin(), users.end(), username);
  if (it == users.end())
    return false; // user not found

  size_t index = std::distance(users.begin(), it);
  users.erase(it);
  users_hash.erase(
      users_hash.begin() + index * hash_len, users_hash.begin() + (index + 1) * hash_len);
  users_roles.erase(users_roles.begin() + index);

  auto err1 = nvs.save(common::nvsAuthUser.data(), users);
  auto err2 = nvs.save(common::nvsAuthHash.data(), users_hash);
  auto err3 = nvs.save(common::nvsAuthRole.data(), users_roles);

  if (err1 != ESP_OK || err2 != ESP_OK || err3 != ESP_OK)
    return false;

  return nvs.flush() == ESP_OK;
}