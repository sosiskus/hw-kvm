#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "key_value.h"
#include "sessions.h"


// must be singleton FROM ITS CORE
class ViewController
{
public:
  // delete copy and move constructors and assign operators
  ViewController(ViewController &other) = delete;
  void operator=(const ViewController &) = delete;

  static ViewController &get()
  {
    static ViewController instance;
    return instance;
  }

  void setKvs(std::unique_ptr<KeyValueStorage> nvs)
  {
    nvs_ = std::move(nvs);
  }

  esp_err_t init();

  // save account creds to NVS
  bool storeAccount(
      const std::string &username, const std::string &password, SessionManager::Role role);
  // returns the stored role if the login is correct, otherwise SessionManager::Role::NONE
  SessionManager::Role checkLogin(const std::string &username, const std::string &password);

  // guard role, if not allowed, call on_unallowed callback
  // allowed is a bitmask of allowed roles
  bool roleGuard(const std::string &token, uint8_t allowed, std::function<void()> on_unallowed)
  {
    // allow for bitmasking
    auto &sessions = SessionManager::get();
    if ((sessions.getRole(token) & allowed) == 0)
    {
      on_unallowed();
      return false;
    }

    sessions.feedSession(token);
    return true;
  }

  std::vector<std::string> getAllUsers(const std::string &token);

  // remove account, run on_revoked for every token that was removed
  bool removeAccount(
      const std::string &token, const std::string &username, std::function<void(std::string)> on_revoked);

private:
  static constexpr size_t hash_len = 32;                           // for now SHA-256 (32 bytes)

  std::array<uint8_t, hash_len> hash(const std::string &password);

  // saves users_, users_hash_ and users_roles_ to NVS
  // users_, users_hash_ and users_roles_ MUST be locked by users_mutex_ when calling this function
  esp_err_t saveAccounts(
      const std::vector<std::string> &users, const std::vector<uint8_t> &hashes,
      const std::vector<uint8_t> &roles);
  // users_, users_hash_ and users_roles_ MUST be locked by users_mutex_ when calling this function
  esp_err_t accountOperation(std::function<void(std::vector<std::string> &, std::vector<uint8_t> &, std::vector<uint8_t> &)> op);

  ViewController() = default;
  ~ViewController() = default;

  std::unique_ptr<KeyValueStorage> nvs_ = nullptr;
  std::mutex users_mutex_;
  std::vector<std::string> users_;
  std::vector<uint8_t> users_hash_;
  std::vector<uint8_t> users_roles_;
};
