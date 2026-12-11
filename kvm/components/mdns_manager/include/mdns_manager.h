#pragma once
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "common.h"

#include "esp_check.h"
#include "lwip/ip4_addr.h"
#include "lwip/ip6_addr.h"
#include "lwip/ip_addr.h"
#include "mdns.h"

// broascast card name and get other cards in the net
class MdnsManager
{
public:
  MdnsManager()
  {
    instance_ = this;
  }
  ~MdnsManager() = default;

  esp_err_t start(const std::string &name)
  {
    ESP_RETURN_ON_ERROR(mdns_init(), "MdnsManager", "mdns_init failed");
    ESP_RETURN_ON_ERROR(setName(name), "MdnsManager", "set name failed");

    // https service, used by some browsers
    ESP_RETURN_ON_ERROR(
        mdns_service_add(nullptr, "_https", "_tcp", 443, nullptr, 0), "MdnsManager",
        "https service failed");

    // custom service, used ky startWatch()
    return mdns_service_add(nullptr, "_kvm", "_tcp", 443, nullptr, 0);
  }

  bool startWatch()
  {
    // start watching for other cards in the net
    return mdns_browse_new("_kvm", "_tcp", &MdnsManager::onResult) != nullptr;
  }

  esp_err_t setName(const std::string &name)
  {
    ESP_RETURN_ON_ERROR(mdns_hostname_set(name.c_str()), "MdnsManager", "hostname failed");
    ESP_RETURN_ON_ERROR(
        mdns_instance_name_set(name.c_str()), "MdnsManager", "instance name failed");
    own_name_ = name;
    return ESP_OK;
  }

  std::string getOwnName()
  {
    return own_name_;
  }

  std::map<std::string, common::Ip> getCards()
  {
    std::lock_guard lock(cards_mutex_);
    return cards_;
  }

  void stop()
  {
    mdns_free();
  }

  // remove copy and move constructors and assign operators
  MdnsManager(const MdnsManager &) = delete;
  void operator=(const MdnsManager &) = delete;
  MdnsManager(MdnsManager &&) = delete;
  void operator=(MdnsManager &&) = delete;

private:
  std::mutex cards_mutex_;
  std::map<std::string, common::Ip> cards_;
  std::string own_name_;
  static inline MdnsManager *instance_ = nullptr;

  // called when a new card is found, or existing card is updated
  static void onResult(mdns_result_t *r)
  {
    auto &self = *instance_;
    std::lock_guard lock(self.cards_mutex_);

    if (!r->hostname)
      return;

    // ttl == 0 means card is gone
    if (r->ttl == 0)
    {
      self.cards_.erase(r->hostname);
      return;
    }

    if (!r->addr)
      return;

    self.cards_[r->hostname].ip = r->addr->addr;
  }
};
