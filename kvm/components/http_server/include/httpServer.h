#pragma once

#include <esp_http_server.h>

#include "esp_check.h"
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "common.h"
#include "consts.h"
#include "sessions.h"
#include "view_controller.h"

class HttpServer
{
public:
  HttpServer() = default;
  ~HttpServer() = default;

  // starts the web server
  // returned httpd_handle_t can be ignored
  httpd_handle_t start_server(bool is_first_config = false)
  {
    if (server_)
      return server_;

    httpd_handle_t server = nullptr;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = common::stackSize;
    config.max_uri_handlers = common::maxUriHandlers;
    config.uri_match_fn = httpd_uri_match_wildcard; // for DELETE /api/users/*

    // Start the httpd server
    ESP_LOGI("HttpServer::start_server", "Starting server on port: '%d'", config.server_port);
    if (httpd_start(&server, &config) != ESP_OK)
    {
      ESP_LOGE("HttpServer::start_server", "Error starting server!");
      return nullptr;
    }

    server_ = server;
    if (is_first_config)
    {
      return start_first_config_server();
    }
    return start_main_server();
  }
  bool stop_server()
  {
    if (!server_)
      return true;

    auto err = httpd_stop(server_);
    if (err != ESP_OK)
    {
      ESP_LOGE("HttpServer::stop_server", "Error stopping server: %s", esp_err_to_name(err));
      return false;
    }

    websocket_client_fds_.clear();

    server_ = nullptr;
    return true;
  }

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

    int size = 0;
    {
      std::lock_guard lock(clients_mutex_);
      if (websocket_client_fds_.empty())
        return;

      size = websocket_client_fds_.size();
    }

    std::set<int> fds_to_remove;
    for (int i = 0; i < size; i++)
    {
      // lock and get fd
      int fd = -1;
      {
        std::lock_guard lock(clients_mutex_);

        auto it = std::next(websocket_client_fds_.begin(), i);
        if (it == websocket_client_fds_.end())
          return;
        fd = it->first;
      }

      // check if client is still connected
      if (httpd_ws_get_fd_info(server_, fd) != HTTPD_WS_CLIENT_WEBSOCKET)
      {
        fds_to_remove.insert(fd);
        continue;
      }

      auto err = httpd_ws_send_frame_async(server_, fd, &ws_pkt);
      if (err != ESP_OK)
      {
        // client is disconnected, remove it
        fds_to_remove.insert(fd);
        ESP_LOGW("HTTP", "WS send failed: %s, dropping client %d", esp_err_to_name(err), fd);
      }
    }

    // remove disconnected clients
    if (!fds_to_remove.empty())
    {
      std::lock_guard lock(clients_mutex_);
      for (auto fd : fds_to_remove)
        websocket_client_fds_.erase(fd);
    }
  }

  // closes all video clients that belong to the session token
  void close_clients(const std::string &token)
  {
    if (token.empty())
      return;

    std::vector<int> fds;
    {
      std::lock_guard lock(clients_mutex_);
      for (auto it = websocket_client_fds_.begin(); it != websocket_client_fds_.end();)
      {
        if (it->second == token)
        {
          fds.push_back(it->first);
          it = websocket_client_fds_.erase(it);
        }
        else
          ++it;
      }
    }

    for (const int fd : fds)
      httpd_sess_trigger_close(server_, fd);
  }

  // true if a new client has connected
  // since last call
  bool is_new_client_connected()
  {
    return new_client_.exchange(false);
  }

  void set_first_config_post_callback(
      std::function<void(common::WiFiCreds, std::string, std::string)> on_pos)
  {
    post_config_callback_ = std::move(on_pos);
  }

  void set_wifi_change_post_callback(std::function<void(common::WiFiCreds)> on_pos)
  {
    post_change_wifi_callback_ = std::move(on_pos);
  }

  void set_change_name_callback(std::function<bool(const std::string &)> on_pos)
  {
    post_change_name_callback_ = std::move(on_pos);
  }

  void set_connect_status(const std::string_view &status)
  {
    connect_result_ = status;
  }

private:
  static const std::string_view main_page;
  static const std::string_view admin_main_page;
  static const std::string_view first_config_page;
  static const std::string_view login_page;
  static const std::string_view connect_page;

  static HttpServer &getInstance()
  {
    static HttpServer instance;
    return instance;
  }

  httpd_handle_t start_main_server();
  httpd_handle_t start_first_config_server();

  void decodeUri(char *decoded, const char *encoded, size_t len);

  bool valid_wifi(const common::WiFiCreds &w)
  {
    return !w.ssid.empty() && w.ssid.size() <= 32 &&
           (w.pass.empty() || (w.pass.size() >= 8 && w.pass.size() <= 63));
  }

  bool valid_device_name(const std::string &n)
  {
    if (n.empty() || n.size() > common::deviceNameMaxLen || n.front() == '-' || n.back() == '-')
      return false;

    for (const char ch : n)
      if (!(ch >= 'a' && ch <= 'z') && !(ch >= '0' && ch <= '9') && ch != '-')
        return false;

    return true;
  }

  bool valid_user(const std::string &u)
  {
    if (u.size() < 3 || u.size() > 32)
      return false;

    // only allow alphanumeric, underscore and dash
    for (const char ch : u)
      if (!isalnum(ch) && ch != '_' && ch != '-')
        return false;

    return true;
  }

  // redirect helpers
  esp_err_t redirect(httpd_req_t *req, const std::string &uri)
  {
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", uri.c_str());
    return httpd_resp_send(req, nullptr, 0);
  }

  esp_err_t redirect_err(httpd_req_t *req, const std::string &uri, const std::string &err)
  {
    auto redirect_uri = uri + "?" + std::string(common::uriParamError) + "=" + err;
    return redirect(req, redirect_uri);
  }

  esp_err_t setToken(httpd_req_t *req, const std::string &username, SessionManager::Role role)
  {
    auto tok = SessionManager::get().createSession(username, role);
    cookie_ = std::string(common::sidCookieName) + "=" + tok +
              "; Path=" + std::string(common::sidCookiePath) + "; HttpOnly; SameSite=Strict";
    if (httpd_resp_set_hdr(req, "Set-Cookie", cookie_.c_str()) != ESP_OK)
      return ESP_FAIL;

    // NO HttpOnly, cos JS needs to read it
    role_cookie_ = std::string(common::roleCookieName) + "=" +
                   std::string(
                       role == SessionManager::Role::ADMIN ? common::roleCookieAdmin
                                                           : common::roleCookieUser) +
                   "; Path=" + std::string(common::sidCookiePath) + "; SameSite=Strict";
    return httpd_resp_set_hdr(req, "Set-Cookie", role_cookie_.c_str());
  }

  esp_err_t expireToken(httpd_req_t *req)
  {
    // expire both cookies
    const std::string tail = std::string("=; Path=") + std::string(common::sidCookiePath) +
                             "; Max-Age=0; SameSite=Strict";
    cookie_ = std::string(common::sidCookieName) + tail + "; HttpOnly";
    role_cookie_ = std::string(common::roleCookieName) + tail;
    httpd_resp_set_hdr(req, "Set-Cookie", cookie_.c_str());
    httpd_resp_set_hdr(req, "Set-Cookie", role_cookie_.c_str());

    return ESP_OK;
  }

  std::string getToken(httpd_req_t *req)
  {
    char tok[40];
    size_t len = sizeof(tok);
    if (httpd_req_get_cookie_val(req, common::sidCookieName.data(), tok, &len) != ESP_OK)
      return {};
    return tok;
  }

  // vars to manage websocket clients
  std::mutex clients_mutex_;
  std::map<int, std::string> websocket_client_fds_; // fd -> session token
  std::atomic<bool> new_client_{false};
  httpd_handle_t server_ = nullptr;
  std::string cookie_;
  std::string role_cookie_;
  std::atomic<std::string_view> connect_result_{common::statusPending};
  std::function<void(common::WiFiCreds, std::string, std::string)> post_config_callback_;
  std::function<void(common::WiFiCreds)> post_change_wifi_callback_;
  std::function<bool(const std::string &)> post_change_name_callback_;

  // HTTP GET handlers
  static esp_err_t main_page_get_handler(httpd_req_t *req);
  static esp_err_t admin_page_handler(httpd_req_t *req);
  static esp_err_t video_websocket_handler(httpd_req_t *req);
  static esp_err_t first_config_handler(httpd_req_t *req);
  static esp_err_t login_page_handler(httpd_req_t *req);
  static esp_err_t connect_page_handler(httpd_req_t *req);
  static esp_err_t connect_status_handler(httpd_req_t *req);
  static esp_err_t get_users_handler(httpd_req_t *req);

  // HTTP POST handlers
  static esp_err_t first_config_post_handler(httpd_req_t *req);
  static esp_err_t login_post_handler(httpd_req_t *req);
  static esp_err_t logout_post_handler(httpd_req_t *req);
  static esp_err_t change_wifi_post_handler(httpd_req_t *req);
  static esp_err_t change_name_post_handler(httpd_req_t *req);
  static esp_err_t create_account_post_handler(httpd_req_t *req);

  // HTTP DELETE handlers
  static esp_err_t delete_account_handler(httpd_req_t *req);

  // websocket callbacks
  static esp_err_t video_websocket_connected(httpd_req_t *req);

  httpd_uri_t video_websocket_ = {
      .uri = common::uriVideoWs.data(),
      .method = HTTP_GET,
      .handler = video_websocket_handler,
      .user_ctx = this,
      .is_websocket = true,
      .ws_post_handshake_cb = video_websocket_connected,
  };

  httpd_uri_t main_page_ = {
      .uri = common::uriMain.data(),
      .method = HTTP_GET,
      .handler = main_page_get_handler,
      .user_ctx = this,
  };

  httpd_uri_t admin_page_ = {
      .uri = common::uriAdmin.data(),
      .method = HTTP_GET,
      .handler = admin_page_handler,
      .user_ctx = this,
  };

  httpd_uri_t login_page_ = {
      .uri = common::uriLogin.data(),
      .method = HTTP_GET,
      .handler = login_page_handler,
      .user_ctx = this,
  };

  httpd_uri_t first_config_page_ = {
      .uri = common::uriMain.data(),
      .method = HTTP_GET,
      .handler = first_config_handler,
      .user_ctx = this,
  };

  httpd_uri_t connect_page_ = {
      .uri = common::uriConnect.data(),
      .method = HTTP_GET,
      .handler = connect_page_handler,
      .user_ctx = this,
  };

  httpd_uri_t connect_status_ = {
      .uri = common::uriConnectStatus.data(),
      .method = HTTP_GET,
      .handler = connect_status_handler,
      .user_ctx = this,
  };

  httpd_uri_t first_config_post_ = {
      .uri = common::uriFirstConfig.data(),
      .method = HTTP_POST,
      .handler = first_config_post_handler,
      .user_ctx = this,
  };

  httpd_uri_t login_post_ = {
      .uri = common::uriLogin.data(),
      .method = HTTP_POST,
      .handler = login_post_handler,
      .user_ctx = this,
  };

  httpd_uri_t logout_post_ = {
      .uri = common::uriLogout.data(),
      .method = HTTP_POST,
      .handler = logout_post_handler,
      .user_ctx = this,
  };

  httpd_uri_t change_wifi_post_ = {
      .uri = common::uriChangeWiFi.data(),
      .method = HTTP_POST,
      .handler = change_wifi_post_handler,
      .user_ctx = this,
  };

  httpd_uri_t change_name_post_ = {
      .uri = common::uriChangeName.data(),
      .method = HTTP_POST,
      .handler = change_name_post_handler,
      .user_ctx = this,
  };

  httpd_uri_t get_users_ = {
      .uri = common::uriGetUsers.data(),
      .method = HTTP_GET,
      .handler = get_users_handler,
      .user_ctx = this,
  };

  httpd_uri_t delete_account_ = {
      .uri = common::uriDeleteUser.data(),
      .method = HTTP_DELETE,
      .handler = delete_account_handler,
      .user_ctx = this,
  };

  httpd_uri_t create_account_post_ = {
      .uri = common::uriGetUsers.data(),
      .method = HTTP_POST,
      .handler = create_account_post_handler,
      .user_ctx = this,
  };
};
