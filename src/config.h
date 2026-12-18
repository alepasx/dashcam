#pragma once

#include <Arduino.h>
#include "esp_camera.h"

// Firmware metadata
static constexpr const char* FW_VERSION = "1.0.0";

// AI-Thinker ESP32-CAM pinout
static constexpr int PWDN_GPIO_NUM  = 32;
static constexpr int RESET_GPIO_NUM = -1;
static constexpr int XCLK_GPIO_NUM  = 0;
static constexpr int SIOD_GPIO_NUM  = 26;
static constexpr int SIOC_GPIO_NUM  = 27;

static constexpr int Y9_GPIO_NUM    = 35;
static constexpr int Y8_GPIO_NUM    = 34;
static constexpr int Y7_GPIO_NUM    = 39;
static constexpr int Y6_GPIO_NUM    = 36;
static constexpr int Y5_GPIO_NUM    = 21;
static constexpr int Y4_GPIO_NUM    = 19;
static constexpr int Y3_GPIO_NUM    = 18;
static constexpr int Y2_GPIO_NUM    = 5;
static constexpr int VSYNC_GPIO_NUM = 25;
static constexpr int HREF_GPIO_NUM  = 23;
static constexpr int PCLK_GPIO_NUM  = 22;

static constexpr int FLASH_LED_PIN  = 4;   // Active HIGH
static constexpr int STATUS_LED_PIN = 33;  // Active LOW (LOW = ON, HIGH = OFF)

// Network & Storage defaults
static constexpr const char* DEFAULT_AP_SSID = "ESP32-Dashcam";
static constexpr const char* DEFAULT_AP_PASS = "dashcam1234";
static constexpr const char* MDNS_HOST       = "dashcam";
static constexpr const char* RECORD_DIR      = "/dashcam";

static constexpr uint16_t HTTP_PORT   = 80;
static constexpr uint16_t STREAM_PORT = 81;

static constexpr size_t   MAX_FRAME_BUF_SIZE         = 256 * 1024;
static constexpr uint32_t AVI_MAX_INDEX_FRAMES       = 9000;
static constexpr uint32_t AVI_CHECKPOINT_INTERVAL_MS = 10000;

struct DashcamSettings {
    uint8_t  frameSize;
    uint8_t  jpegQuality;
    uint8_t  targetFps;
    uint16_t clipDurationSec;
    bool     vflip;
    bool     hmirror;
    bool     autoRecord;
    bool     loopRecord;
    bool     flashLed;
    char     apSsid[33];
    char     apPass[65];
    char     staSsid[33];
    char     staPass[65];
};
