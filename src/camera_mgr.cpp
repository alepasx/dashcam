#include "camera_mgr.h"
#include "settings.h"
#include <Wire.h>
#include <cstdio>
#include <cstring>

static bool s_camReady = false;
static char s_modelName[32] = "Unknown";
static char s_lastError[128] = "";
static char s_sccbFound[64] = "";
static esp_err_t s_lastErrCode = ESP_OK;

static const char* pidToModelName(uint16_t pid) {
    switch (pid) {
        case OV2640_PID:   return "OV2640";
        case OV3660_PID:   return "OV3660";
        case OV5640_PID:   return "OV5640";
        case OV7725_PID:   return "OV7725";
        case OV7670_PID:   return "OV7670";
        case OV9650_PID:   return "OV9650";
        case NT99141_PID:  return "NT99141";
        case GC2145_PID:   return "GC2145";
        case GC032A_PID:   return "GC032A";
        case GC0308_PID:   return "GC0308";
        case BF3005_PID:   return "BF3005";
        case BF20A6_PID:   return "BF20A6";
        case SC101IOT_PID: return "SC101IOT";
        case SC030IOT_PID: return "SC030IOT";
        case SC031GS_PID:  return "SC031GS";
        default:           return "Unknown";
    }
}

static void cameraDiagnoseSCCB() {
    s_sccbFound[0] = '\0';
    pinMode(PWDN_GPIO_NUM, OUTPUT);
    digitalWrite(PWDN_GPIO_NUM, LOW);
    delay(20);

    Wire.begin(SIOD_GPIO_NUM, SIOC_GPIO_NUM, 100000);
    Wire.setTimeOut(50);

    size_t pos = 0;
    int count = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        Wire.beginTransmission(addr);
        uint8_t err = Wire.endTransmission();
        if (err == 0) {
            int n = snprintf(s_sccbFound + pos, sizeof(s_sccbFound) - pos,
                             "%s0x%02X", (count > 0 ? ", " : ""), addr);
            if (n > 0 && pos + (size_t)n < sizeof(s_sccbFound)) {
                pos += (size_t)n;
            }
            count++;
        }
    }
    Wire.end();

    if (count == 0) {
        strlcpy(s_sccbFound, "none", sizeof(s_sccbFound));
        Serial.println("[CAM] SCCB scan (GPIO26/27): no I2C devices responded");
    } else {
        Serial.printf("[CAM] SCCB scan (GPIO26/27): found %s\n", s_sccbFound);
    }
}

static camera_config_t buildCameraConfig(int xclkHz) {
    camera_config_t config = {};
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer   = LEDC_TIMER_0;
    config.pin_d0       = Y2_GPIO_NUM;
    config.pin_d1       = Y3_GPIO_NUM;
    config.pin_d2       = Y4_GPIO_NUM;
    config.pin_d3       = Y5_GPIO_NUM;
    config.pin_d4       = Y6_GPIO_NUM;
    config.pin_d5       = Y7_GPIO_NUM;
    config.pin_d6       = Y8_GPIO_NUM;
    config.pin_d7       = Y9_GPIO_NUM;
    config.pin_xclk     = XCLK_GPIO_NUM;
    config.pin_pclk     = PCLK_GPIO_NUM;
    config.pin_vsync    = VSYNC_GPIO_NUM;
    config.pin_href     = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn     = PWDN_GPIO_NUM;
    config.pin_reset    = RESET_GPIO_NUM;
    config.xclk_freq_hz = xclkHz;
    config.pixel_format = PIXFORMAT_JPEG;

    if (psramFound()) {
        // Allocate buffers at HD ceiling so runtime switches QVGA..HD never overflow
        config.frame_size   = FRAMESIZE_HD;
        config.jpeg_quality = 12;
        config.fb_count     = 2;
        config.fb_location  = CAMERA_FB_IN_PSRAM;
        config.grab_mode    = CAMERA_GRAB_LATEST;
    } else {
        config.frame_size   = FRAMESIZE_VGA;
        config.jpeg_quality = 15;
        config.fb_count     = 1;
        config.fb_location  = CAMERA_FB_IN_DRAM;
        config.grab_mode    = CAMERA_GRAB_WHEN_EMPTY;
    }

    return config;
}

bool cameraInit() {
    s_camReady = false;
    s_lastErrCode = ESP_OK;
    s_lastError[0] = '\0';
    s_sccbFound[0] = '\0';

    bool hasPsram = psramFound();
    Serial.printf("[CAM] PSRAM: %s (%u bytes)\n",
                  hasPsram ? "detected" : "NOT found",
                  hasPsram ? (unsigned)ESP.getPsramSize() : 0U);

    camera_config_t config = buildCameraConfig(20000000);
    esp_err_t err = esp_camera_init(&config);

    if (err != ESP_OK) {
        Serial.printf("[CAM] Init at 20MHz failed: 0x%x (%s). Power-cycling PWDN and retrying at 10MHz...\n",
                      (unsigned)err, esp_err_to_name(err));
        esp_camera_deinit();
        pinMode(PWDN_GPIO_NUM, OUTPUT);
        digitalWrite(PWDN_GPIO_NUM, HIGH);
        delay(20);
        digitalWrite(PWDN_GPIO_NUM, LOW);
        delay(20);

        config = buildCameraConfig(10000000);
        err = esp_camera_init(&config);
    }

    if (err != ESP_OK) {
        s_lastErrCode = err;
        esp_camera_deinit();
        cameraDiagnoseSCCB();
        snprintf(s_lastError, sizeof(s_lastError),
                 "Camera init failed: 0x%x (%s); SCCB: %s",
                 (unsigned)err, esp_err_to_name(err), s_sccbFound);
        Serial.printf("[CAM] ERROR: %s\n", s_lastError);
        return false;
    }

    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        const char* name = pidToModelName(s->id.PID);
        snprintf(s_modelName, sizeof(s_modelName), "%s (0x%04X)", name, (unsigned)s->id.PID);
        if (s->id.PID == OV3660_PID) {
            s->set_vflip(s, 1);
            s->set_brightness(s, 1);
            s->set_saturation(s, -2);
        }
    } else {
        strlcpy(s_modelName, "Unknown", sizeof(s_modelName));
    }

    s_camReady = true;
    cameraApplySettings(getSettings());
    Serial.printf("[CAM] Ready: %s, frame=%s, quality=%u\n",
                  s_modelName,
                  cameraFrameSizeName(getSettings().frameSize),
                  (unsigned)getSettings().jpegQuality);
    return true;
}

bool cameraIsReady() {
    return s_camReady;
}

const char* cameraGetModelName() {
    return s_modelName;
}

const char* cameraGetLastError() {
    return s_lastError;
}

esp_err_t cameraGetLastErrCode() {
    return s_lastErrCode;
}

const char* cameraGetSccbFound() {
    return s_sccbFound;
}

bool cameraApplySettings(const DashcamSettings& s) {
    if (!s_camReady) return false;
    sensor_t* sensor = esp_camera_sensor_get();
    if (!sensor) return false;

    uint8_t targetSize = s.frameSize;
    if (!psramFound() && targetSize > FRAMESIZE_VGA) {
        targetSize = FRAMESIZE_VGA;
    }

    if (sensor->set_framesize) {
        sensor->set_framesize(sensor, static_cast<framesize_t>(targetSize));
    }
    if (sensor->set_quality) {
        sensor->set_quality(sensor, s.jpegQuality);
    }
    if (sensor->set_vflip) {
        int vflipVal = s.vflip ? 1 : 0;
        if (sensor->id.PID == OV3660_PID) {
            vflipVal = s.vflip ? 0 : 1;
        }
        sensor->set_vflip(sensor, vflipVal);
    }
    if (sensor->set_hmirror) {
        sensor->set_hmirror(sensor, s.hmirror ? 1 : 0);
    }
    return true;
}

const char* cameraFrameSizeName(uint8_t frameSize) {
    switch (frameSize) {
        case FRAMESIZE_QVGA: return "QVGA (320x240)";
        case FRAMESIZE_VGA:  return "VGA (640x480)";
        case FRAMESIZE_SVGA: return "SVGA (800x600)";
        case FRAMESIZE_XGA:  return "XGA (1024x768)";
        case FRAMESIZE_HD:   return "HD (1280x720)";
        default:             return "SVGA (800x600)";
    }
}

void cameraFrameSizeDimensions(uint8_t frameSize, uint16_t& w, uint16_t& h) {
    switch (frameSize) {
        case FRAMESIZE_QVGA: w = 320;  h = 240; break;
        case FRAMESIZE_VGA:  w = 640;  h = 480; break;
        case FRAMESIZE_SVGA: w = 800;  h = 600; break;
        case FRAMESIZE_XGA:  w = 1024; h = 768; break;
        case FRAMESIZE_HD:   w = 1280; h = 720; break;
        default:             w = 800;  h = 600; break;
    }
}
