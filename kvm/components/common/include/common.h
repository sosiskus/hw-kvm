#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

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
  // why 2182, cos 1280*720 = 921600 pixels, 921600/16/16 = 3600 tiles, 3600/1.65 = 2182
  std::array<uint16_t, 2182> tiles;
};
} // namespace common