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
#include "data_model.h"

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

  // non-owning, the model must outlive the ViewController
  void setModel(DataModel *model)
  {
    model_ = model;
  }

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

  ViewController() = default;
  ~ViewController() = default;

  DataModel *model_ = nullptr;
};
