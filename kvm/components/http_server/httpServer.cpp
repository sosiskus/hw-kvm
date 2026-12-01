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

constexpr std::string_view HttpServer::firstConfigPage = R"V0G0N(<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>KVM first configuration</title>
</head>
<body>
  <h1>KVM first configuration</h1>
  <form method="post" action="/first-config">
    <h2>Wi-Fi network</h2>
    <p>
      <label for="wifi-name">Network name (SSID)</label><br>
      <input id="wifi-name" name="wifi-name" type="text" required maxlength="32">
    </p>
    <p>
      <label for="wifi-pass">Password (empty for an open network)</label><br>
      <input id="wifi-pass" name="wifi-pass" type="password" minlength="8" maxlength="63">
    </p>
    <h2>Administrator account</h2>
    <p>
      <label for="admin-user">Username (3-32 characters: letters, digits, "_", "-")</label><br>
      <input id="admin-user" name="admin-user" type="text" required minlength="3" maxlength="32" pattern="[A-Za-z0-9_\-]+">
    </p>
    <p>
      <label for="admin-pass">Password (8-64 characters, cannot be changed later)</label><br>
      <input id="admin-pass" name="admin-pass" type="password" required minlength="8" maxlength="64">
    </p>
    <p>
      <label for="admin-pass2">Repeat password</label><br>
      <input id="admin-pass2" name="admin-pass2" type="password" required minlength="8" maxlength="64">
    </p>
    <button type="submit">Save and connect</button>
  </form>
</body>
</html>
)V0G0N";

constexpr std::string_view HttpServer::mainPageLanding = R"V0G0N(<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <title>KVM Video</title>
  <style>
    body    { margin: 0; background: #000; overflow: hidden; }
    canvas  { display: block; width: 100vw; height: 100vh; object-fit: contain; }
    #status { position: fixed; top: 8px; left: 8px; padding: 4px 8px; border-radius: 4px;
              font: 12px monospace; color: #fff; background: rgba(0, 0, 0, 0.6); }
  </style>
</head>
<body>
  <canvas id="screen" width="1280" height="720"></canvas>
  <div id="status">connecting...</div>
  <script>
    // Binary WebSocket messages from /ws:
    //   [u16 count][count x u16 tile index][JPEG], little endian
    //   count == 0xFFFF: JPEG is a full frame
    //   otherwise:       JPEG is an atlas of `count` 16x16 tiles, slot n -> tile_index[n]
    const kTile = 16;
    const kFullFrame = 0xFFFF;

    const canvas = document.getElementById("screen");
    const ctx = canvas.getContext("2d");
    const status = document.getElementById("status");

    let chain = Promise.resolve(); // draw in arrival order, decode in parallel
    let frames = 0;
    let have_full_frame = false;

    function draw_full(img)
    {
      if (canvas.width !== img.width || canvas.height !== img.height)
      {
        canvas.width = img.width;
        canvas.height = img.height;
      }
      ctx.drawImage(img, 0, 0);
      have_full_frame = true;
    }

    function draw_tiles(atlas, indices)
    {
      if (!have_full_frame)
        return; // tiles are only meaningful on top of a full frame

      const tiles_x = canvas.width / kTile;
      const slots_per_row = atlas.width / kTile;

      for (let n = 0; n < indices.length; n++)
      {
        const sx = (n % slots_per_row) * kTile;
        const sy = Math.floor(n / slots_per_row) * kTile;
        const dx = (indices[n] % tiles_x) * kTile;
        const dy = Math.floor(indices[n] / tiles_x) * kTile;
        ctx.drawImage(atlas, sx, sy, kTile, kTile, dx, dy, kTile, kTile);
      }
    }

    function on_message(data)
    {
      const view = new DataView(data);
      const count = view.getUint16(0, true);
      const full = count === kFullFrame;
      const header = full ? 2 : 2 + count * 2;

      const indices = [];
      for (let n = 0; !full && n < count; n++)
        indices.push(view.getUint16(2 + n * 2, true));

      const jpeg = new Blob([new Uint8Array(data, header)], { type: "image/jpeg" });
      const decoded = createImageBitmap(jpeg);

      chain = chain
        .then(() => decoded)
        .then((img) =>
        {
          if (full)
            draw_full(img);
          else
            draw_tiles(img, indices);
          img.close();
          frames++;
        })
        .catch((err) => console.warn("bad frame", err)); // one broken JPEG must not stop the chain
    }

    function connect()
    {
      const ws = new WebSocket(`ws://${location.host}/ws`);
      ws.binaryType = "arraybuffer";

      ws.onopen = () => { status.textContent = "connected"; };
      ws.onmessage = (event) => on_message(event.data);
      ws.onclose = () =>
      {
        status.textContent = "disconnected, retrying...";
        have_full_frame = false;    // ESP sends a full frame again after reconnect
        setTimeout(connect, 1000);
      };
    }

    setInterval(() =>
    {
      if (status.textContent.startsWith("connected"))
        status.textContent = `connected - ${frames} fps`;
      frames = 0;
    }, 1000);

    connect();
  </script>
</body>
</html>
)V0G0N";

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

  REGISTER_URI_HANDLER(main_page);
  REGISTER_URI_HANDLER(video_websocket);

  return server_;
}

httpd_handle_t HttpServer::start_first_config_server()
{
  // Set URI handlers
  ESP_LOGI("HttpServer::start_server", "Registering URI handlers");

  REGISTER_URI_HANDLER(first_config_post);
  REGISTER_URI_HANDLER(first_config_page);

  return server_;
}

esp_err_t HttpServer::main_page_get_handler(httpd_req_t *req)
{
  if (httpd_resp_send(req, mainPageLanding.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::main_page_get_handler", "Error sending main page");
    return ESP_FAIL;
  }

  return ESP_OK;
}

esp_err_t HttpServer::first_config_handler(httpd_req_t *req)
{
  if (httpd_resp_send(req, firstConfigPage.data(), HTTPD_RESP_USE_STRLEN) != ESP_OK)
  {
    ESP_LOGE("HttpServer::first_config_handler", "Error sending first config page");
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