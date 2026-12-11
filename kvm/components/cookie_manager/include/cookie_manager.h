#pragma once
#include <esp_http_server.h>
#include <string>

#include "common.h"
#include "consts.h"
#include "sessions.h"

class CookieManager
{
public:
  esp_err_t setToken(httpd_req_t *req, const std::string &username, SessionManager::Role role)
  {
    auto tok = SessionManager::get().createSession(username, role);
    cookie_ = std::string(common::sidCookieName) + "=" + tok +
              "; Path=" + std::string(common::sidCookiePath) + "; HttpOnly; Secure; SameSite=Strict";
    if (httpd_resp_set_hdr(req, "Set-Cookie", cookie_.c_str()) != ESP_OK)
      return ESP_FAIL;

    // NO HttpOnly, cos JS needs to read it
    role_cookie_ = std::string(common::roleCookieName) + "=" +
                   std::string(
                       role == SessionManager::Role::ADMIN ? common::roleCookieAdmin
                                                           : common::roleCookieUser) +
                   "; Path=" + std::string(common::sidCookiePath) + "; Secure; SameSite=Strict";
    return httpd_resp_set_hdr(req, "Set-Cookie", role_cookie_.c_str());
  }

  esp_err_t expireToken(httpd_req_t *req)
  {
    // expire both cookies
    const std::string tail = std::string("=; Path=") + std::string(common::sidCookiePath) +
                             "; Max-Age=0; Secure; SameSite=Strict";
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

private:
  // httpd_resp_set_hdr does not copy the value, so the strings must outlive the response
  std::string cookie_;
  std::string role_cookie_;
};
