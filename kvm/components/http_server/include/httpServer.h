#pragma once

#include <esp_http_server.h>

#include "esp_check.h"
#include <atomic>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <utility>

class HttpServer
{
public:
  HttpServer() = default;
  ~HttpServer() = default;

  // starts the web server
  // returned httpd_handle_t can be ignored
  httpd_handle_t start_server();

  bool has_clients()
  {
    std::lock_guard lock(clients_mutex_);
    return !websocket_client_fds_.empty();
  }

  void send_video_frame(std::span<const uint8_t> data)
  {
    httpd_ws_frame_t ws_pkt = {};
    ws_pkt.type = HTTPD_WS_TYPE_BINARY;
    ws_pkt.payload = const_cast<uint8_t *>(data.data());
    ws_pkt.len = data.size();

    int fd = -1;
    {
      std::lock_guard lock(clients_mutex_);
      if (websocket_client_fds_.empty())
        return;
      // FIXME: We send to only first connected client
      fd = *websocket_client_fds_.begin();
    }

    auto err = httpd_ws_send_frame_async(server_, fd, &ws_pkt);
    if (err != ESP_OK)
    {
      // client is disconnected, remove it
      ESP_LOGW("HTTP", "WS send failed: %s, dropping client %d", esp_err_to_name(err), fd);
      std::lock_guard lock(clients_mutex_);
      websocket_client_fds_.erase(fd);
    }
  }

  // true if a new client has connected
  // since last call
  bool is_new_client_connected()
  {
    return new_client_.exchange(false);
  }

  static HttpServer &getInstance()
  {
    static HttpServer instance;
    return instance;
  }

private:
  static const std::string_view mainPageLanding;

  // vars to manage websocket clients
  std::mutex clients_mutex_;
  std::set<int> websocket_client_fds_;
  std::atomic<bool> new_client_{false};
  httpd_handle_t server_ = nullptr;

  // HTTP GET handlers
  static esp_err_t main_page_get_handler(httpd_req_t *req);
  static esp_err_t video_websocket_handler(httpd_req_t *req);

  // websocket callbacks
  static esp_err_t video_websocket_connected(httpd_req_t *req);

  httpd_uri_t video_websocket = {
      .uri = "/ws",
      .method = HTTP_GET,
      .handler = video_websocket_handler,
      .user_ctx = nullptr,
      .is_websocket = true,
      .ws_post_handshake_cb = video_websocket_connected,
  };

  httpd_uri_t main_page = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = main_page_get_handler,
      .user_ctx = nullptr,
  };
};
