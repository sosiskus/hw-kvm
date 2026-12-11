#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "driver/gpio.h"

extern const uint8_t edid_bin_start[] asm("_binary_edid_bin_start");

namespace common
{
inline constexpr std::span<const uint8_t, 128> edidImage{edid_bin_start, 128};

// DDC (EDID) i2c pins, served by the ULP: must be LP IO (GPIO0-7 on ESP32-S31)
inline constexpr gpio_num_t edidSdaPin = GPIO_NUM_5;
inline constexpr gpio_num_t edidSclPin = GPIO_NUM_6;

// TFP401A control pins
inline constexpr gpio_num_t tfpPowerDownPin = GPIO_NUM_2;  // PD#: 1 = running
inline constexpr gpio_num_t tfpLinkActivePin = GPIO_NUM_3; // SCDT: 1 = HDMI link active
inline constexpr gpio_num_t hotPlugPin = GPIO_NUM_4;       // HPD to the PC

// TFP401A video bus, RGB565
inline constexpr gpio_num_t videoPclkPin = GPIO_NUM_54;
inline constexpr gpio_num_t videoVsyncPin = GPIO_NUM_56;
inline constexpr gpio_num_t videoDePin = GPIO_NUM_57;
inline constexpr std::array<gpio_num_t, 16> videoDataPins = {
    GPIO_NUM_46, GPIO_NUM_47, GPIO_NUM_48, GPIO_NUM_49, GPIO_NUM_50, GPIO_NUM_51,
    GPIO_NUM_52, GPIO_NUM_53, GPIO_NUM_35, GPIO_NUM_38, GPIO_NUM_39, GPIO_NUM_40,
    GPIO_NUM_42, GPIO_NUM_43, GPIO_NUM_44, GPIO_NUM_45};

// capture resolution, must match the mode advertised in edid.bin
inline constexpr uint16_t captureWidth = 1280;
inline constexpr uint16_t captureHeight = 720;

// NVS storage name
inline constexpr std::string_view nvsStorageName = "storage";

// NVS entity names
inline constexpr std::string_view nvsWiFiCreds = "wifi_creds";
inline constexpr std::string_view nvsFirstConfigFlag = "first_config";
inline constexpr std::string_view nvsAuthAccount = "acc_auth";
inline constexpr std::string_view nvsDeviceName = "device_name";

// max accounts, admin included
inline constexpr size_t maxUsers = 32;

// device name
inline constexpr std::string_view defaultDeviceName = "kvm";
inline constexpr size_t deviceNameMinLen = 1;
inline constexpr size_t deviceNameMaxLen = 32;

// form value limits
inline constexpr size_t usernameMinLen = 3;
inline constexpr size_t usernameMaxLen = 32;
inline constexpr size_t passwordMinLen = 8;
inline constexpr size_t passwordMaxLen = 64;
inline constexpr size_t wifiNameMinLen = 1;
inline constexpr size_t wifiNameMaxLen = 32;
inline constexpr size_t wifiPassMinLen = 8;
inline constexpr size_t wifiPassMaxLen = 63;

// default AP credentials
inline constexpr std::string_view defaultApSsid = "KVM-AP";
inline constexpr std::string_view defaultApPass = "12345678";
inline constexpr int apStartRetryIntervalMs = 1000;

// pause between wifi scans
inline constexpr int wifiSearchIntervalMs = 30000;
inline constexpr int fsmEventQueueSize = 16;

// web serber
inline constexpr int maxUriHandlers = 32;
static inline constexpr int stackSize = 4096 * 8;
inline constexpr int queryMaxLength = 512;
inline constexpr std::string_view sidCookieName = "sid";
inline constexpr std::string_view sidCookiePath = "/";
// role cookie, to hide buttons in JS
inline constexpr std::string_view roleCookieName = "role";
inline constexpr std::string_view roleCookieAdmin = "admin";
inline constexpr std::string_view roleCookieUser = "user";

// web uri params
inline constexpr std::string_view uriParamError = "error";
inline constexpr std::string_view uriPostUsername = "username";
inline constexpr std::string_view uriPostPassword = "password";
inline constexpr std::string_view uriPostWifiName = "wifi-name";
inline constexpr std::string_view uriPostWifiPass = "wifi-pass";
inline constexpr std::string_view uriPostAdminUser = "admin-user";
inline constexpr std::string_view uriPostAdminPass = "admin-pass";
inline constexpr std::string_view uriPostAdminPass2 = "admin-pass2";
inline constexpr std::string_view uriPostDeviceName = "device-name";

// web uri
inline constexpr std::string_view uriFirstConfig = "/first-config";
inline constexpr std::string_view uriLogin = "/login";
inline constexpr std::string_view uriVideoWs = "/ws";
inline constexpr std::string_view uriMain = "/";
inline constexpr std::string_view uriConnect = "/connect";
inline constexpr std::string_view uriConnectStatus = "/connect-status";
inline constexpr std::string_view uriChangeWiFi = "/change-wifi";
inline constexpr std::string_view uriChangeName = "/change-name";
inline constexpr std::string_view uriAdmin = "/admin";
inline constexpr std::string_view uriLogout = "/logout";

// web api uri
inline constexpr std::string_view uriGetUsers = "/api/users";
inline constexpr std::string_view uriDeleteUser = "/api/users/*";
inline constexpr std::string_view uriGetHostnames = "/api/hostnames";

// web errors
inline constexpr std::string_view errInvalidCreds = "invalid";
inline constexpr std::string_view errUnallowed = "unallowed";
inline constexpr std::string_view errEmpty = "empty";
inline constexpr std::string_view errMismatch = "mismatch";
inline constexpr std::string_view errUnknown = "unknown";
inline constexpr std::string_view errLoggedOut = "logged_out";
inline constexpr std::string_view errStoreFailed = "store_failed";
inline constexpr std::string_view errWiFiConnect = "wifi_connect_failed";
inline constexpr std::string_view errInvalidInput = "invalid_input";

// web status
inline constexpr std::string_view statusPending = "pending";
inline constexpr std::string_view statusSuccess = "success";

// max ws video viewers
inline constexpr size_t maxViewers = 2;

// ws INFO frame, [prefix][message]
inline constexpr std::string_view wsMsgPrefix = "msg:";
inline constexpr std::string_view wsMsgViewLimit = "View limit reached";

// websocket message: [u16 count][u16 1st tile index][u16 2nd tile index]...[u16 lasttile
// index][JPEG], little endian if count == 0xFFFF it means full frame was received
inline constexpr uint16_t wsFullFrameId = 0xFFFF;
inline constexpr int tileSize = 16;
inline constexpr int tilesTotal =
    (common::captureWidth / tileSize) * (common::captureHeight / tileSize);

} // namespace common
