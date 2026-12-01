#include "httpServer.h"

#include <cstdlib>
#include <cstring>
#include <sys/param.h>

#include "esp_http_client.h"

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

httpd_handle_t HttpServer::start_server()
{
  if (server_)
    return server_;

  httpd_handle_t server = nullptr;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 4096 * 8;
  config.lru_purge_enable = true;
  config.max_uri_handlers = 32;

  // Start the httpd server
  ESP_LOGI("HttpServer::start_server", "Starting server on port: '%d'", config.server_port);
  if (httpd_start(&server, &config) != ESP_OK)
  {
    ESP_LOGE("HttpServer::start_server", "Error starting server!");
    return nullptr;
  }

  // Set URI handlers
  ESP_LOGI("HttpServer::start_server", "Registering URI handlers");
  if (httpd_register_uri_handler(server, &main_page) != ESP_OK)
  {
    ESP_LOGE("HttpServer::start_server", "Error registering URI handler");
    httpd_stop(server);
    return nullptr;
  }

  if (httpd_register_uri_handler(server, &video_websocket) != ESP_OK)
  {
    ESP_LOGE("HttpServer::start_server", "Error registering WebSocket URI handler");
    httpd_stop(server);
    return nullptr;
  }

  server_ = server;
  return server;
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

esp_err_t HttpServer::video_websocket_connected(httpd_req_t *req)
{
  auto &self = HttpServer::getInstance();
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
 return ESP_OK; // we don't expect any messages from the client
}