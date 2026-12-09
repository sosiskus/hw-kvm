#include "view_controller.h"
#include "consts.h"

#include <algorithm>
#include <cstring>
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

bool ViewController::storeAccount(
    const std::string &username, const std::string &password, SessionManager::Role role)
{
  if (!model_)
    return false;

  // username is stored in a fixed size buffer with a terminating zero
  if (username.empty() || username.size() >= sizeof(DataModel::UserData::username))
    return false;

  const auto hash_arr = hash(password);

  bool added = false;
  const bool saved = model_->operate(
      DataModel::ACCOUNT_DATA,
      [&](DataModel::EntityData &data)
      {
        auto *users = std::get_if<DataModel::AccountData>(&data);
        if (!users || users->size() >= common::maxUsers)
          return;

        const auto it = std::find_if(
            users->begin(), users->end(),
            [&](const DataModel::UserData &u) { return username == u.username; });
        if (it != users->end())
          return;

        DataModel::UserData user{};
        std::memcpy(user.username, username.data(), username.size());
        std::memcpy(user.pass_hash, hash_arr.data(), sizeof(user.pass_hash));
        user.role = role;
        users->push_back(user);
        added = true;
      });

  return saved && added;
}

SessionManager::Role
ViewController::checkLogin(const std::string &username, const std::string &password)
{
  if (!model_)
    return SessionManager::Role::NONE;

  const auto got = hash(password);

  const auto data = model_->loadEntity(DataModel::ACCOUNT_DATA);
  const auto *users = std::get_if<DataModel::AccountData>(&data);
  if (!users)
    return SessionManager::Role::NONE;

  const auto it = std::find_if(
      users->begin(), users->end(),
      [&](const DataModel::UserData &u) { return username == u.username; });
  if (it == users->end())
    return SessionManager::Role::NONE;

  // constant time compare, the hash is always compared
  uint8_t diff = 0;
  for (size_t i = 0; i < hash_len; i++)
    diff |= got[i] ^ it->pass_hash[i];

  if (diff != 0 || it->role > SessionManager::Role::USER)
    return SessionManager::Role::NONE;

  return static_cast<SessionManager::Role>(it->role);
}

std::vector<std::string> ViewController::getAllUsers(const std::string &token)
{
  // check once again for ADMIN role
  if (!roleGuard(
          token, SessionManager::Role::ADMIN, []() { ESP_LOGW("ViewController", "getAllUsers: unallowed"); }))
    return {};

  if (!model_)
    return {};

  const auto data = model_->loadEntity(DataModel::ACCOUNT_DATA);
  std::vector<std::string> names;
  if (const auto *users = std::get_if<DataModel::AccountData>(&data))
    for (const auto &u : *users)
      names.emplace_back(u.username);
  return names;
}

bool ViewController::removeAccount(
    const std::string &token, const std::string &username, std::function<void(std::string)> on_revoked)
{
  // role guard just in case
  if (!roleGuard(
          token, SessionManager::Role::ADMIN, []() { ESP_LOGW("ViewController", "removeAccount: unallowed"); }))
    return false;

  if (!model_)
    return false;

  bool removed = false;
  const bool saved = model_->operate(
      DataModel::ACCOUNT_DATA,
      [&](DataModel::EntityData &data)
      {
        auto *users = std::get_if<DataModel::AccountData>(&data);
        if (!users)
          return;

        const auto it = std::find_if(
            users->begin(), users->end(),
            [&](const DataModel::UserData &u) { return username == u.username; });
        if (it == users->end())
          return; // user not found

        // the admin account can not be deleted
        if (it->role == SessionManager::Role::ADMIN)
          return;

        users->erase(it);
        removed = true;
      });

  if (!saved || !removed)
    return false;

  // revoke all sessions for this user
  auto revoked = SessionManager::get().revokeSessions(username);
  for (const auto &t : revoked)
    on_revoked(t);

  return true;
}
