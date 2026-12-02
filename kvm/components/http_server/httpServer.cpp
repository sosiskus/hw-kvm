#include "httpServer.h"
#include "common.h"

#include <cstdlib>
#include <cstring>
#include <sys/param.h>

#include "esp_http_client.h"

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

  return server_;
}

httpd_handle_t HttpServer::start_first_config_server()
{
  // Set URI handlers
  ESP_LOGI("HttpServer::start_server", "Registering URI handlers");

  REGISTER_URI_HANDLER(first_config_post);
  REGISTER_URI_HANDLER(first_config_page_);

  return server_;
}

esp_err_t HttpServer::main_page_get_handler(httpd_req_t *req)
{
  if (httpd_resp_send(req, main_page.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::main_page_get_handler", "Error sending main page");
    return ESP_FAIL;
  }

  return ESP_OK;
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

esp_err_t HttpServer::login_page_handler(httpd_req_t *req)
{
  if (httpd_resp_send(req, login_page.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::login_page_handler", "Error sending login page");
    return ESP_FAIL;
  }

  return ESP_OK;
}

esp_err_t HttpServer::first_config_post_handler(httpd_req_t *req)
{
  const auto httpServ = static_cast<HttpServer *>(req->user_ctx);

  // body: wifi-name=...&wifi-pass=...&admin-user=...&admin-pass=...&admin-pass2=..., url encoded
  char buf[queryMaxLength * 2];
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

  char param[queryMaxLength], dec_param[queryMaxLength] = {0};
  if (httpd_query_key_value(buf, "wifi-name", param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, queryMaxLength));
    wifi.ssid = dec_param;
  }
  if (httpd_query_key_value(buf, "wifi-pass", param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, queryMaxLength));
    wifi.pass = dec_param;
  }
  if (httpd_query_key_value(buf, "admin-user", param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, queryMaxLength));
    admin_user = dec_param;
  }
  if (httpd_query_key_value(buf, "admin-pass", param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, queryMaxLength));
    admin_pass = dec_param;
  }
  if (httpd_query_key_value(buf, "admin-pass2", param, sizeof(param)) == ESP_OK)
  {
    httpServ->decodeUri(dec_param, param, strnlen(param, queryMaxLength));
    admin_pass2 = dec_param;
  }

  if (wifi.ssid.empty() || admin_user.empty() || admin_pass.empty())
    return httpd_resp_sendstr(
        req, "<!DOCTYPE html><html><body><p>Please fill in all required fields.</p>"
             "<p><a href=\"/\">Back</a></p></body></html>");

  if (admin_pass != admin_pass2)
    return httpd_resp_sendstr(
        req, "<!DOCTYPE html><html><body><p>Passwords do not match.</p>"
             "<p><a href=\"/\">Back</a></p></body></html>");

  httpd_resp_sendstr(
      req, "<!DOCTYPE html><html><body><p>Configuration sent. The KVM is connecting to the "
           "network and will restart. If this page appears again, the network name or "
           "password was wrong.</p></body></html>");

  if (httpServ->post_config_callback_)
    httpServ->post_config_callback_(wifi, admin_user, admin_pass);

  return ESP_OK;
}

esp_err_t HttpServer::video_websocket_connected(httpd_req_t *req)
{
  auto &self = *static_cast<HttpServer *>(req->user_ctx);
  const int fd = httpd_req_to_sockfd(req);
  {
    std::lock_guard lock(self.clients_mutex_);
    self.websocket_client_fds_.insert(fd);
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
