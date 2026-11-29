#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <span>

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
    std::unique_lock<std::mutex> lock(lock_->mutex_);
    return data_;
  }

  void lock()
  {
    std::unique_lock<std::mutex> lock(lock_->mutex_);
    lock_->cv_.wait(lock, [lock_ = lock_]() { return !lock_->locked_; });
    lock_->locked_ = true;
  }

  void unlock()
  {
    std::unique_lock<std::mutex> lock(lock_->mutex_);
    lock_->locked_ = false;
    lock_->cv_.notify_one();
  }

  Frame &operator=(const std::span<uint16_t> &other)
  {
    std::unique_lock<std::mutex> lock(lock_->mutex_);
    data_ = other;
    return *this;
  }

  uint16_t width, height;

private:
  struct LockGuard
  {
    std::atomic<bool> locked_;
    std::mutex mutex_;
    std::condition_variable cv_;
  };

  std::span<uint16_t> data_;
  std::shared_ptr<LockGuard> lock_;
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
  // why 2180, cos 1280*720 = 921600 pixels, 921600/16/16 = 3600 tiles, 3600/1.65 = 2180
  std::array<uint16_t, 2180> tiles;
};
} // namespace common