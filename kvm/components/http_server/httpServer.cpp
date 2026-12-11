#include "httpServer.h"
#include "common.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sys/param.h>

#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define REGISTER_URI_HANDLER(uri)                                                                  \
  if (httpd_register_uri_handler(server_, &uri) != ESP_OK)                                         \
  {                                                                                                \
    ESP_LOGE("HttpServer::start_server", "Error registering URI handler: %s", #uri);               \
    httpd_stop(server_);                                                                           \
    return nullptr;                                                                                \
  }

void HttpServer::decodeUri(char *decoded, const char *encoded, size_t len)
{
  char a = 0;
  char b = 0;
  size_t i, j;
  for (i = 0, j = 0; i < len; i++, j++)
  {
    if ((encoded[i] == '%') && (((a = encoded[i + 1])) && ((b = encoded[i + 2]))) &&
        (isxdigit(a) && isxdigit(b)))
    {
      if (a >= 'a')
        a -= 'a' - 'A';
      if (a >= 'A')
        a -= ('A' - 10);
      else
        a -= '0';
      if (b >= 'a')
        b -= 'a' - 'A';
      if (b >= 'A')
        b -= ('A' - 10);
      else
        b -= '0';
      decoded[j] = (a << 4) | b;
      i += 2;
    }
    else if (encoded[i] == '+')
    {
      decoded[j] = ' ';
    }
    else
    {
      decoded[j] = encoded[i];
    }
  }
  decoded[j] = '\0';
}

httpd_handle_t HttpServer::start_main_server()
{
  // Set URI handlers
  ESP_LOGI("HttpServer::start_server", "Registering URI handlers");

  REGISTER_URI_HANDLER(main_page_);
  REGISTER_URI_HANDLER(login_page_);
  REGISTER_URI_HANDLER(video_websocket_);
  REGISTER_URI_HANDLER(login_post_);
  REGISTER_URI_HANDLER(logout_post_);
  REGISTER_URI_HANDLER(change_wifi_post_);
  REGISTER_URI_HANDLER(change_name_post_);
  REGISTER_URI_HANDLER(admin_page_);
  REGISTER_URI_HANDLER(get_users_);
  REGISTER_URI_HANDLER(create_account_post_);
  REGISTER_URI_HANDLER(delete_account_);
  REGISTER_URI_HANDLER(connect_page_);
  REGISTER_URI_HANDLER(connect_status_);
  REGISTER_URI_HANDLER(get_hostnames_);

  return server_;
}

httpd_handle_t HttpServer::start_first_config_server()
{
  // Set URI handlers
  ESP_LOGI("HttpServer::start_server", "Registering URI handlers");

  REGISTER_URI_HANDLER(first_config_post_);
  REGISTER_URI_HANDLER(first_config_page_);
  REGISTER_URI_HANDLER(connect_page_);
  REGISTER_URI_HANDLER(connect_status_);

  return server_;
}

esp_err_t HttpServer::main_page_get_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN or USER
  const auto token = httpServ->cookie_manager_.getToken(req);
  if (!ViewController::get().roleGuard(
          token, SessionManager::Role::ADMIN | SessionManager::Role::USER, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  if (httpd_resp_send(req, main_page.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::main_page_get_handler", "Error sending main page");
    return ESP_FAIL;
  }

  return ESP_OK;
}

esp_err_t HttpServer::admin_page_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN
  if (!ViewController::get().roleGuard(
          httpServ->cookie_manager_.getToken(req), SessionManager::Role::ADMIN, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  return httpd_resp_send(req, admin_main_page.data(), HTTPD_RESP_USE_STRLEN);
}

esp_err_t HttpServer::first_config_handler(httpd_req_t *req)
{
  if (httpd_resp_send(req, first_config_page.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::first_config_handler", "Error sending first config page");
    return ESP_FAIL;
  }

  return ESP_OK;
}

esp_err_t HttpServer::connect_page_handler(httpd_req_t *req)
{
  return httpd_resp_send(req, connect_page.data(), HTTPD_RESP_USE_STRLEN);
}

// "pending", "success" or an error code
esp_err_t HttpServer::connect_status_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_sendstr(req, httpServ->connect_result_.load().data());
}

esp_err_t HttpServer::login_page_handler(httpd_req_t *req)
{
  if (httpd_resp_send(req, login_page.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::login_page_handler", "Error sending login page");
    return ESP_FAIL;
  }

  return ESP_OK;
}

esp_err_t HttpServer::login_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // body: username=...&password=...
  char buf[common::queryMaxLength];
  if (req->content_len >= sizeof(buf))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too long");

  size_t received = 0;
  while (received < req->content_len)
  {
    const int ret = httpd_req_recv(req, buf + received, req->content_len - received);
    if (ret == HTTPD_SOCK_ERR_TIMEOUT)
      continue;
    if (ret <= 0)
      return ESP_FAIL;
    received += ret;
  }
  buf[received] = '\0';

  char param[common::queryMaxLength], dec_param[common::queryMaxLength];
  std::string username, password;
  if (httpd_query_key_value(buf, common::uriPostUsername.data(), param, sizeof(param)) == ESP_OK)
  {
    memset(dec_param, 0, sizeof(dec_param));
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    username = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostPassword.data(), param, sizeof(param)) == ESP_OK)
  {
    memset(dec_param, 0, sizeof(dec_param));
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    password = dec_param;
  }

  const auto valid = Validator::account(username, password);
  if (valid != Validator::Result::OK)
    return httpServ->redirect_err(req, common::uriLogin.data(), Validator::errorCode(valid));

  const auto role = ViewController::get().checkLogin(username, password);
  if (role == SessionManager::Role::NONE)
  {
    return httpServ->redirect_err(req, common::uriLogin.data(), common::errInvalidCreds.data());
  }

  if (httpServ->cookie_manager_.setToken(req, username, role) != ESP_OK)
    return ESP_FAIL;

  return httpServ->redirect(req, common::uriMain.data());
}

esp_err_t HttpServer::logout_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  const auto token = httpServ->cookie_manager_.getToken(req);
  httpServ->close_clients(token);
  SessionManager::get().deleteSession(token);

  httpServ->cookie_manager_.expireToken(req);

  return httpServ->redirect_err(req, common::uriLogin.data(), common::errLoggedOut.data());
}

esp_err_t HttpServer::change_wifi_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN
  if (!ViewController::get().roleGuard(
          httpServ->cookie_manager_.getToken(req), SessionManager::Role::ADMIN, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  // body: wifi-name=...&wifi-pass=...
  char buf[common::queryMaxLength * 2];
  if (req->content_len >= sizeof(buf))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too long");

  size_t received = 0;
  while (received < req->content_len)
  {
    const int ret = httpd_req_recv(req, buf + received, req->content_len - received);
    if (ret == HTTPD_SOCK_ERR_TIMEOUT)
      continue;
    if (ret <= 0)
      return ESP_FAIL;
    received += ret;
  }
  buf[received] = '\0';

  common::WiFiCreds wifi;

  char param[common::queryMaxLength], dec_param[common::queryMaxLength] = {0};
  if (httpd_query_key_value(buf, common::uriPostWifiName.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    wifi.ssid = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostWifiPass.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    wifi.pass = dec_param;
  }

  const auto valid = Validator::wifi(wifi.ssid, wifi.pass);
  if (valid != Validator::Result::OK)
    return httpServ->redirect_err(req, common::uriMain.data(), Validator::errorCode(valid));

  httpServ->set_connect_status(common::statusPending);
  if (httpServ->post_change_wifi_callback_)
    httpServ->post_change_wifi_callback_(wifi);

  // the /connect page polls /connect-status for the result
  return httpServ->redirect(req, common::uriConnect.data());
}

esp_err_t HttpServer::change_name_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN
  if (!ViewController::get().roleGuard(
          httpServ->cookie_manager_.getToken(req), SessionManager::Role::ADMIN, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  // body: device-name=...
  char buf[common::queryMaxLength];
  if (req->content_len >= sizeof(buf))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too long");

  size_t received = 0;
  while (received < req->content_len)
  {
    const int ret = httpd_req_recv(req, buf + received, req->content_len - received);
    if (ret == HTTPD_SOCK_ERR_TIMEOUT)
      continue;
    if (ret <= 0)
      return ESP_FAIL;
    received += ret;
  }
  buf[received] = '\0';

  std::string name;
  char param[common::queryMaxLength], dec_param[common::queryMaxLength] = {0};
  if (httpd_query_key_value(buf, common::uriPostDeviceName.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    name = dec_param;
  }

  const auto valid = Validator::deviceName(name);
  if (valid != Validator::Result::OK)
    return httpServ->redirect_err(req, common::uriMain.data(), Validator::errorCode(valid));

  // save the name
  if (!httpServ->post_change_name_callback_ || !httpServ->post_change_name_callback_(name))
    return httpServ->redirect_err(req, common::uriMain.data(), common::errStoreFailed.data());

  return httpServ->redirect_err(req, common::uriMain.data(), common::statusSuccess.data());
}

esp_err_t HttpServer::first_config_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // body: wifi-name=...&wifi-pass=...&admin-user=...&admin-pass=...&admin-pass2=...
  char buf[common::queryMaxLength * 2];
  if (req->content_len >= sizeof(buf))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too long");

  size_t received = 0;
  while (received < req->content_len)
  {
    const int ret = httpd_req_recv(req, buf + received, req->content_len - received);
    if (ret == HTTPD_SOCK_ERR_TIMEOUT)
      continue;
    if (ret <= 0)
      return ESP_FAIL;
    received += ret;
  }
  buf[received] = '\0';

  std::string admin_user, admin_pass, admin_pass2;
  common::WiFiCreds wifi;

  char param[common::queryMaxLength], dec_param[common::queryMaxLength] = {0};
  if (httpd_query_key_value(buf, common::uriPostWifiName.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    wifi.ssid = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostWifiPass.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    wifi.pass = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostAdminUser.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    admin_user = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostAdminPass.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    admin_pass = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostAdminPass2.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    admin_pass2 = dec_param;
  }

  const auto valid = Validator::firstConfig(wifi.ssid, wifi.pass, admin_user, admin_pass, admin_pass2);
  if (valid != Validator::Result::OK)
    return httpServ->redirect_err(req, common::uriMain.data(), Validator::errorCode(valid));

  // the account is stored by the supervisor once the WiFi connection is verified
  httpServ->set_connect_status(common::statusPending);
  if (httpServ->post_config_callback_)
    httpServ->post_config_callback_(wifi, admin_user, admin_pass);

  // the /connect page polls /connect-status for the result
  return httpServ->redirect(req, common::uriConnect.data());
}

esp_err_t HttpServer::video_websocket_connected(httpd_req_t *req)
{
  auto &self = *static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN or USER
  const auto token = self.cookie_manager_.getToken(req);
  if (SessionManager::get().getRole(token) == SessionManager::Role::NONE)
    return ESP_FAIL;

  const int fd = httpd_req_to_sockfd(req);
  bool limit_reached;
  {
    std::lock_guard lock(self.clients_mutex_);

    // remove any closed sockets from the list
    for (auto it = self.websocket_client_fds_.begin(); it != self.websocket_client_fds_.end();)
    {
      if (httpd_ws_get_fd_info(self.server_, it->first) != HTTPD_WS_CLIENT_WEBSOCKET)
        it = self.websocket_client_fds_.erase(it);
      else
        ++it;
    }

    // check if viewers limit reached
    limit_reached = self.websocket_client_fds_.size() >= common::maxViewers;
    if (!limit_reached)
      self.websocket_client_fds_[fd] = token;
  }

  // if new limit reached, send INFO message
  if (limit_reached)
  {
    const std::string msg = std::string(common::wsMsgPrefix) + std::string(common::wsMsgViewLimit);

    httpd_ws_frame_t pkt = {};
    pkt.type = HTTPD_WS_TYPE_TEXT;
    pkt.payload = reinterpret_cast<uint8_t *>(const_cast<char *>(msg.data()));
    pkt.len = msg.size();
    
    httpd_ws_send_frame(req, &pkt);

    ESP_LOGW("HttpServer::video_websocket_connected", "viewer limit reached, client %d refused", fd);
    return ESP_FAIL;
  }
  self.new_client_ = true;

  ESP_LOGI("HttpServer::video_websocket_connected", "WebSocket client %d connected", fd);
  return ESP_OK;
}

esp_err_t HttpServer::video_websocket_handler(httpd_req_t *req)
{
  // we dont expect any messages from the client
  return ESP_OK;
}

esp_err_t HttpServer::get_users_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN
  const auto token = httpServ->cookie_manager_.getToken(req);
  if (!ViewController::get().roleGuard(
          token, SessionManager::Role::ADMIN, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  const auto users = ViewController::get().getAllUsers(token);
  std::string json = "{\"users\":[";
  for (size_t i = 0; i < users.size(); i++)
  {
    json += "\"" + users[i] + "\"";
    if (i < users.size() - 1)
      json += ",";
  }
  json += "]}";

  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json.c_str(), json.size());
}

esp_err_t HttpServer::create_account_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN
  const auto token = httpServ->cookie_manager_.getToken(req);
  if (!ViewController::get().roleGuard(
          token, SessionManager::Role::ADMIN, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  // body: username=...&password=...
  char buf[common::queryMaxLength * 2];
  if (req->content_len >= sizeof(buf))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too long");

  size_t received = 0;
  while (received < req->content_len)
  {
    const int ret = httpd_req_recv(req, buf + received, req->content_len - received);
    if (ret == HTTPD_SOCK_ERR_TIMEOUT)
      continue;
    if (ret <= 0)
      return ESP_FAIL;
    received += ret;
  }
  buf[received] = '\0';

  std::string username, password;

  char param[common::queryMaxLength], dec_param[common::queryMaxLength] = {0};
  if (httpd_query_key_value(buf, common::uriPostUsername.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    username = dec_param;
  }
  if (httpd_query_key_value(buf, common::uriPostPassword.data(), param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, common::queryMaxLength));
    password = dec_param;
  }

  const auto valid = Validator::account(username, password);
  if (valid != Validator::Result::OK)
    return httpServ->redirect_err(req, common::uriAdmin.data(), Validator::errorCode(valid));

  if (!ViewController::get().storeAccount(username, password, SessionManager::Role::USER))
    return httpServ->redirect_err(req, common::uriAdmin.data(), common::errStoreFailed.data());

  return httpServ->redirect(req, common::uriAdmin.data());
}

esp_err_t HttpServer::delete_account_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if ADMIN
  const auto token = httpServ->cookie_manager_.getToken(req);
  if (!ViewController::get().roleGuard(
          token, SessionManager::Role::ADMIN, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  const char *username = req->uri + strlen(common::uriGetUsers.data()) + 1; // +1 for the slash

  char dec_username[common::queryMaxLength] = {0};
  httpServ->decodeUri(dec_username, username, strlen(username));

  std::string username_str = dec_username;

  // remove the user account
  if (!ViewController::get().removeAccount(
          token, username_str, [&httpServ](std::string t) { httpServ->close_clients(t); }))
    return httpServ->redirect_err(req, common::uriAdmin.data(), common::errStoreFailed.data());

  return httpServ->redirect(req, common::uriAdmin.data());
}

esp_err_t HttpServer::get_hostnames_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // check if USER or ADMIn
  const auto token = httpServ->cookie_manager_.getToken(req);
  if (!ViewController::get().roleGuard(
          token, SessionManager::Role::ADMIN | SessionManager::Role::USER, [req, httpServ]()
          { httpServ->redirect_err(req, common::uriLogin.data(), common::errUnallowed.data()); }))
    return ESP_OK;

  if (!httpServ->mdns_)
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mDNS is not available");

  // validate the hostnames and return them as JSON
  std::vector<std::string> hostnames;
  for (const auto &[name, ip] : httpServ->mdns_->getCards())
    if (Validator::deviceName(name) == Validator::Result::OK)
      hostnames.push_back(name);

  // name of this card
  auto own_name = httpServ->mdns_->getOwnName();
  if (own_name.empty())
    own_name = "Unknown";

  std::string json = std::string("{\"kvm-name\":\"") + own_name + "\",\"hostnames\":[";
  for (size_t i = 0; i < hostnames.size(); i++)
  {
    json += "\"" + hostnames[i] + "\"";
    if (i < hostnames.size() - 1)
      json += ",";
  }
  json += "]}";

  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json.c_str(), json.size());
}