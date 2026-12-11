#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "esp_netif_ip_addr.h"
#include "lwip/ip_addr.h"

namespace common
{
class Frame
{
public:
  Frame()
  {
    lock_ = std::make_shared<LockGuard>();
    lock_->locked_ = false;
  }
  Frame(std::span<uint16_t> data, uint16_t width, uint16_t height) : Frame()
  {
    data_ = data;
    this->width = width;
    this->height = height;
  }
  ~Frame() = default;

  std::span<uint16_t> data() const
  {
    return data_;
  }

  // lock/unlock are plain atomics: non-blocking, safe from an ISR
  // false if the frame is already locked
  bool try_lock()
  {
    bool expected = false;
    return lock_->locked_.compare_exchange_strong(expected, true);
  }

  void unlock()
  {
    lock_->locked_ = false;
  }

  Frame &operator=(const std::span<uint16_t> &other)
  {
    data_ = other;
    return *this;
  }

  uint16_t width, height;

private:
  struct LockGuard
  {
    std::atomic<bool> locked_;
  };

  std::span<uint16_t> data_;
  std::shared_ptr<LockGuard> lock_;
};

struct WiFiCreds
{
  std::string ssid;
  std::string pass;

  bool operator==(const WiFiCreds &other) const
  {
    return ssid == other.ssid && pass == other.pass;
  }
};

struct Ip
{
  esp_ip_addr_t ip;

  std::string ipToString() const
  {
    char buf[IPADDR_STRLEN_MAX];
    ipaddr_ntoa_r(reinterpret_cast<const ip_addr_t *>(&ip), buf, sizeof(buf));
    return std::string(buf);
  }
};

struct Point
{
  int x, y;
};

struct Pixel
{
  uint16_t r, g, b;
};

struct DirtyFrame
{
  common::Frame frame;
  int tile_count;
  // max tiles per frame: 1280*720/16/16 = 3600
  std::array<uint16_t, 3600> tiles;
};
} // namespace common