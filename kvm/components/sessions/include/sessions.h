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

class SessionManager
{
public:
  // delete copy and move constructors and assign operators
  SessionManager(SessionManager &other) = delete;
  void operator=(const SessionManager &) = delete;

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

  static SessionManager &get()
  {
    static SessionManager instance;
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

  // role of the session, Role::NONE if there is no such session or it is expired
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

private:
  static constexpr int64_t sessionTimeoutUs = 15LL * 60 * 1000000; // 15 min of inactivity
  static constexpr size_t hash_len = 32;                           // for now SHA-256 (32 bytes)

  std::array<uint8_t, hash_len> hash(const std::string &password);


  SessionManager() = default;
  ~SessionManager() = default;

  std::mutex session_mutex_;
  std::map<std::string, Session> sessions_;
};
