#include "view_controller.h"
#include "consts.h"

#include <algorithm>
#include <esp_random.h>
#include <initializer_list>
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

esp_err_t ViewController::init()
{
  if (!nvs_)
    return ESP_ERR_INVALID_STATE;

  // make sure every key exists
  bool created = false;
  for (const auto key : {common::nvsAuthUser, common::nvsAuthHash, common::nvsAuthRole})
  {
    auto [data, err] = nvs_->loadBytes(key.data());
    if (err == ESP_ERR_NVS_NOT_FOUND)
    {
      err = nvs_->save(key.data(), std::vector<uint8_t>{});
      created = true;
    }
    if (err != ESP_OK)
      return err;
  }
  if (created)
  {
    auto err = nvs_->flush();
    if (err != ESP_OK)
      return err;
  }

  // load accounts to RAM
  auto [users, e1] = nvs_->loadStringsArray(common::nvsAuthUser.data());
  auto [hashes, e2] = nvs_->loadBytes(common::nvsAuthHash.data());
  auto [roles, e3] = nvs_->loadBytes(common::nvsAuthRole.data());
  if (e1 != ESP_OK || e2 != ESP_OK || e3 != ESP_OK)
  {
    users_.clear();
    users_hash_.clear();
    users_roles_.clear();
    return ESP_FAIL;
  }

  std::lock_guard lock(users_mutex_);
  if (hashes.size() != users.size() * hash_len || roles.size() != users.size())
  {
    ESP_LOGE("ViewController", "Account storage is inconsistent, ignoring it");
    users_.clear();
    users_hash_.clear();
    users_roles_.clear();
    return ESP_OK;
  }

  users_ = std::move(users);
  users_hash_ = std::move(hashes);
  users_roles_ = std::move(roles);
  return ESP_OK;
}

esp_err_t ViewController::accountOperation(
    std::function<void(std::vector<std::string> &, std::vector<uint8_t> &, std::vector<uint8_t> &)>
        op)
{
  // create copy of the current state
  std::vector<std::string> users_copy = users_;
  std::vector<uint8_t> users_hash_copy = users_hash_;
  std::vector<uint8_t> users_roles_copy = users_roles_;

  // perform operation on the copy
  op(users_copy, users_hash_copy, users_roles_copy);

  // perform try to save
  if (saveAccounts(users_copy, users_hash_copy, users_roles_copy) != ESP_OK)
    return ESP_FAIL;

  // if save was successful, update the current state
  users_ = std::move(users_copy);
  users_hash_ = std::move(users_hash_copy);
  users_roles_ = std::move(users_roles_copy);
  return ESP_OK;
}

esp_err_t ViewController::saveAccounts(
    const std::vector<std::string> &users, const std::vector<uint8_t> &hashes,
    const std::vector<uint8_t> &roles)
{
  auto err = nvs_->save(common::nvsAuthUser.data(), users);
  if (err != ESP_OK)
    return err;
  err = nvs_->save(common::nvsAuthHash.data(), hashes);
  if (err != ESP_OK)
    return err;
  err = nvs_->save(common::nvsAuthRole.data(), roles);
  if (err != ESP_OK)
    return err;

  return nvs_->flush();
}

bool ViewController::storeAccount(
    const std::string &username, const std::string &password, SessionManager::Role role)
{
  if (!nvs_)
    return false;

  const auto hash_arr = hash(password);

  std::lock_guard lock(users_mutex_);

  // check if the user already exists
  if (std::find(users_.begin(), users_.end(), username) != users_.end())
    return false;

  if (users_.size() >= common::maxUsers)
    return false;

  auto err = accountOperation(
      [&](std::vector<std::string> &users, std::vector<uint8_t> &hashes,
          std::vector<uint8_t> &roles)
      {
        users.push_back(username);
        hashes.insert(hashes.end(), hash_arr.begin(), hash_arr.end());
        roles.push_back(role);
      });

  return err == ESP_OK;
}

SessionManager::Role
ViewController::checkLogin(const std::string &username, const std::string &password)
{
  const auto got = hash(password);

  std::lock_guard lock(users_mutex_);

  const auto it = std::find(users_.begin(), users_.end(), username);
  if (it == users_.end())
    return SessionManager::Role::NONE;

  const size_t index = std::distance(users_.begin(), it);

  const uint8_t *expected = users_hash_.data() + index * hash_len;

  // constant time compare, the hash is always compared
  uint8_t diff = 0;
  for (size_t i = 0; i < hash_len; i++)
    diff |= got[i] ^ expected[i];

  if (diff != 0 || users_roles_[index] > SessionManager::Role::USER)
    return SessionManager::Role::NONE;

  return static_cast<SessionManager::Role>(users_roles_[index]);
}

std::vector<std::string> ViewController::getAllUsers(const std::string &token)
{
  // check once again for ADMIN role
  if (!roleGuard(
          token, SessionManager::Role::ADMIN, []() { ESP_LOGW("ViewController", "getAllUsers: unallowed"); }))
    return {};

  std::lock_guard lock(users_mutex_);
  return users_;
}

bool ViewController::removeAccount(
    const std::string &token, const std::string &username, std::function<void(std::string)> on_revoked)
{
  // role guard just in case
  if (!roleGuard(
          token, SessionManager::Role::ADMIN, []() { ESP_LOGW("ViewController", "removeAccount: unallowed"); }))
    return false;

  if (!nvs_)
    return false;

  esp_err_t err;
  {
    std::lock_guard lock(users_mutex_);

    const auto it = std::find(users_.begin(), users_.end(), username);
    if (it == users_.end())
      return false; // user not found

    const size_t index = std::distance(users_.begin(), it);

    // the admin account can not be deleted
    if (users_roles_[index] == SessionManager::Role::ADMIN)
      return false;

    err = accountOperation(
        [&](std::vector<std::string> &users, std::vector<uint8_t> &hashes,
            std::vector<uint8_t> &roles)
        {
          users.erase(users.begin() + index);
          hashes.erase(hashes.begin() + index * hash_len, hashes.begin() + (index + 1) * hash_len);
          roles.erase(roles.begin() + index);
        });
  }

  if (err != ESP_OK)
    return false;

  // revoke all sessions for this user
  auto revoked = SessionManager::get().revokeSessions(username);
  for (const auto &t : revoked)
    on_revoked(t);

  return true;
}
