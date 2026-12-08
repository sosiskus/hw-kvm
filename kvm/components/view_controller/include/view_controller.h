#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "key_value.h"

#include "esp_random.h"
#include "esp_timer.h"

// must be singleton FROM ITS CORE
class ViewController
{
public:
  // delete copy and move constructors and assign operators
  ViewController(ViewController &other) = delete;
  void operator=(const ViewController &) = delete;

  enum Role : uint8_t
  {
    NONE = 0,
    ADMIN = 1,
    USER = 2,
  };

  struct Session
  {
    std::string username;
    Role role;
    int64_t expires_at_us;
  };

  static ViewController &get()
  {
    static ViewController instance;
    return instance;
  }

  std::string createSession(const std::string &username, Role role)
  {
    clearExpiredSessions();

    unsigned int rnd[4];
    esp_fill_random(rnd, sizeof(rnd));

    char token[33];
    snprintf(token, sizeof(token), "%08x%08x%08x%08x", rnd[0], rnd[1], rnd[2], rnd[3]);

    std::lock_guard lock(session_mutex_);
    sessions_[token] = {username, role, esp_timer_get_time() + sessionTimeoutUs};

    return token;
  }

  // revoke this usser sessions
  // returns the revoked tokens
  std::vector<std::string> revokeSessions(const std::string &username)
  {
    std::vector<std::string> tokens;
    std::lock_guard lock(session_mutex_);
    for (auto it = sessions_.begin(); it != sessions_.end();)
    {
      if (it->second.username == username)
      {
        tokens.push_back(it->first);
        it = sessions_.erase(it);
      }
      else
        it++;
    }
    return tokens;
  }

  void feedSession(const std::string &token)
  {
    std::lock_guard lock(session_mutex_);
    auto it = sessions_.find(token);
    if (it != sessions_.end())
      it->second.expires_at_us = esp_timer_get_time() + sessionTimeoutUs;
  }

  void deleteSession(const std::string &token)
  {
    std::lock_guard lock(session_mutex_);
    sessions_.erase(token);
  }

  void clearExpiredSessions()
  {
    std::lock_guard lock(session_mutex_);
    auto now = esp_timer_get_time();
    for (auto it = sessions_.begin(); it != sessions_.end();)
    {
      if (it->second.expires_at_us < now)
        it = sessions_.erase(it);
      else
        it++;
    }
  }

  void setKvs(std::unique_ptr<KeyValueStorage> nvs)
  {
    nvs_ = std::move(nvs);
  }

  esp_err_t init();

  // save account creds to NVS
  bool storeAccount(const std::string &username, const std::string &password, Role role);
  // returns the stored role if the login is correct, otherwise Role::NONE
  Role checkLogin(const std::string &username, const std::string &password);

  Role getRole(const std::string &token)
  {
    std::lock_guard lock(session_mutex_);
    auto it = sessions_.find(token);
    if (it == sessions_.end())
      return Role::NONE;

    if (esp_timer_get_time() > it->second.expires_at_us)
    {
      sessions_.erase(it);
      return Role::NONE;
    }

    return it->second.role;
  }

  // guard role, if not allowed, call on_unallowed callback
  // allowed is a bitmask of allowed roles
  bool roleGuard(const std::string &token, uint8_t allowed, std::function<void()> on_unallowed)
  {
    // allow for bitmasking
    if ((getRole(token) & allowed) == 0)
    {
      on_unallowed();
      return false;
    }

    feedSession(token);
    return true;
  }

  std::vector<std::string> getAllUsers(const std::string &token);

  // remove account, run on_revoked for every token that was removed
  bool removeAccount(
      const std::string &token, const std::string &username, std::function<void(std::string)> on_revoked);

private:
  static constexpr int64_t sessionTimeoutUs = 15LL * 60 * 1000000; // 15 min of inactivity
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
  std::mutex session_mutex_;
  std::map<std::string, Session> sessions_;

  std::mutex users_mutex_;
  std::vector<std::string> users_;
  std::vector<uint8_t> users_hash_;
  std::vector<uint8_t> users_roles_;
};
