#include "recorder.h"
#include "config.h"
#include "settings.h"
#include "camera_mgr.h"
#include "sd_mgr.h"
#include "avi_writer.h"
#include "esp_camera.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <cstring>

static TaskHandle_t      s_taskHandle    = nullptr;
static SemaphoreHandle_t s_frameMutex    = nullptr;
static SemaphoreHandle_t s_stateMutex    = nullptr;

static uint8_t* s_sharedBuf     = nullptr;
static size_t   s_sharedCap     = 0;
static size_t   s_sharedLen     = 0;
static uint32_t s_frameSeq      = 0;

static volatile bool s_wantRecording      = false;
static volatile bool s_splitRequested     = false;
static volatile bool s_lockActiveReq      = false;
static volatile bool s_applySettingsReq   = false;
static volatile bool s_resChangedReq      = false;
static volatile bool s_shutdownReq        = false;

static AviWriter s_avi;

static bool     s_isRecording         = false;
static bool     s_lockedCurrent       = false;
static String   s_activeFile          = "";
static uint32_t s_totalFramesRecorded = 0;
static uint32_t s_segmentsCompleted   = 0;
static float    s_liveFps             = 0.0f;
static String   s_lastError           = "";

static uint32_t s_fpsWindowStartMs    = 0;
static uint32_t s_fpsWindowFrames     = 0;

static void setLastError(const char* msg) {
    if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
    s_lastError = msg ? msg : "";
    if (s_stateMutex) xSemaphoreGive(s_stateMutex);
}

static void updateStatusLed(bool recording, bool hasError) {
    static uint32_t lastToggle = 0;
    static bool ledOn = false;

    uint32_t now = millis();
    if (hasError) {
        if (now - lastToggle >= 150) {
            lastToggle = now;
            ledOn = !ledOn;
            digitalWrite(STATUS_LED_PIN, ledOn ? LOW : HIGH);
        }
    } else if (recording) {
        if (now - lastToggle >= 500) {
            lastToggle = now;
            ledOn = !ledOn;
            digitalWrite(STATUS_LED_PIN, ledOn ? LOW : HIGH);
        }
    } else {
        ledOn = false;
        digitalWrite(STATUS_LED_PIN, HIGH); // OFF (active LOW)
    }
}

static void closeActiveSegment(bool countSegment) {
    if (!s_avi.isOpen()) return;

    uint32_t frames = s_avi.frameCount();
    uint32_t bytes  = s_avi.bytesWritten();
    bool closedOk   = s_avi.close();

    String closedName;
    bool wasLocked = false;
    if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
    closedName = s_activeFile;
    wasLocked  = s_lockedCurrent;
    s_isRecording   = false;
    s_activeFile    = "";
    s_lockedCurrent = false;
    if (countSegment && frames > 0) {
        s_segmentsCompleted++;
    }
    if (s_stateMutex) xSemaphoreGive(s_stateMutex);

    if (!closedOk) {
        Serial.printf("[REC] WARNING: close failed for %s\n", closedName.c_str());
    } else {
        Serial.printf("[REC] Closed %s (%lu frames, %lu bytes)\n",
                      closedName.c_str(), (unsigned long)frames, (unsigned long)bytes);
    }

    if (wasLocked && closedName.length() > 0) {
        String renamed;
        if (sdSetFileLocked(closedName.c_str(), true, "", renamed)) {
            Serial.printf("[REC] Locked clip renamed: %s -> %s\n",
                          closedName.c_str(), renamed.c_str());
        }
    }
}

static bool openNewSegment() {
    if (!sdIsMounted()) {
        setLastError("SD card not mounted");
        return false;
    }

    const DashcamSettings& cfg = getSettings();
    if (cfg.loopRecord) {
        if (!sdEnsureFreeSpace(0, "")) {
            setLastError("SD card full (no unlocked clips left to recycle)");
            return false;
        }
    } else {
        if (sdFreeBytes() < (16ULL * 1024ULL * 1024ULL)) {
            setLastError("SD card full (loop recording disabled)");
            return false;
        }
    }

    uint32_t seq = sdNextSequenceNumber();
    String fname = sdMakeFilename(seq, false);
    String path  = sdFullPath(fname.c_str());

    uint16_t w = 800, h = 600;
    cameraFrameSizeDimensions(cfg.frameSize, w, h);

    if (!s_avi.open(path.c_str(), w, h, cfg.targetFps)) {
        setLastError("Failed to open AVI file on SD card");
        return false;
    }

    if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
    s_activeFile    = fname;
    s_lockedCurrent = false;
    s_isRecording   = true;
    s_lastError     = "";
    if (s_stateMutex) xSemaphoreGive(s_stateMutex);

    Serial.printf("[REC] Opened %s (%ux%u @ %u fps)\n",
                  fname.c_str(), (unsigned)w, (unsigned)h, (unsigned)cfg.targetFps);
    return true;
}

static void recorderTask(void* arg) {
    (void)arg;
    s_fpsWindowStartMs = millis();
    uint32_t nextCaptureMs = 0;

    while (true) {
        if (s_shutdownReq) {
            closeActiveSegment(true);
            s_wantRecording = false;
            updateStatusLed(false, false);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        if (s_applySettingsReq) {
            bool resChanged = s_resChangedReq;
            s_applySettingsReq = false;
            s_resChangedReq = false;
            if (resChanged && s_avi.isOpen()) {
                closeActiveSegment(true);
            }
            cameraApplySettings(getSettings());
            nextCaptureMs = 0;
        }

        bool camReady = cameraIsReady();
        bool sdReady  = sdIsMounted();

        if (!camReady) {
            if (s_avi.isOpen()) {
                closeActiveSegment(true);
            }
            updateStatusLed(false, true);
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) {
            updateStatusLed(s_avi.isOpen(), true);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        uint32_t nowMs = millis();
        uint8_t fps = getSettings().targetFps;
        if (fps < 1) fps = 1;
        uint32_t framePeriodMs = 1000U / fps;
        uint32_t jitterTolMs   = framePeriodMs / 8U;
        if (jitterTolMs > 12U) jitterTolMs = 12U;

        // Drain sensor frames continuously to avoid cam_hal EV-EOF-OVF, pacing publish/AVI to targetFps
        if (nextCaptureMs != 0 && (nowMs + jitterTolMs) < nextCaptureMs) {
            esp_camera_fb_return(fb);
            vTaskDelay(1);
            continue;
        }
        if (nextCaptureMs == 0) {
            nextCaptureMs = nowMs + framePeriodMs;
        } else {
            nextCaptureMs += framePeriodMs;
            if (nextCaptureMs <= nowMs) {
                nextCaptureMs = nowMs + framePeriodMs;
            }
        }

        // Update live FPS counter
        s_fpsWindowFrames++;
        uint32_t fpsElapsed = millis() - s_fpsWindowStartMs;
        if (fpsElapsed >= 1000) {
            s_liveFps = (static_cast<float>(s_fpsWindowFrames) * 1000.0f) /
                        static_cast<float>(fpsElapsed);
            s_fpsWindowFrames  = 0;
            s_fpsWindowStartMs = millis();
        }

        // Publish latest JPEG to shared PSRAM buffer
        if (s_sharedBuf && fb->len > 0 && fb->len <= s_sharedCap) {
            if (xSemaphoreTake(s_frameMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                memcpy(s_sharedBuf, fb->buf, fb->len);
                s_sharedLen = fb->len;
                s_frameSeq++;
                xSemaphoreGive(s_frameMutex);
            }
        }

        // Handle pending lock flag on active segment
        if (s_lockActiveReq) {
            s_lockActiveReq = false;
            if (s_avi.isOpen()) {
                if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
                s_lockedCurrent = true;
                if (s_stateMutex) xSemaphoreGive(s_stateMutex);
                Serial.printf("[REC] Active clip marked LOCKED: %s\n", s_activeFile.c_str());
            }
        }

        // Recording state machine
        if (s_wantRecording && sdReady) {
            if (!s_avi.isOpen()) {
                if (!openNewSegment()) {
                    s_wantRecording = false;
                }
            }

            if (s_avi.isOpen()) {
                const DashcamSettings& cfg = getSettings();
                if (!s_avi.writeFrame(fb->buf, fb->len)) {
                    setLastError("SD write failed during recording");
                    Serial.println("[REC] ERROR: SD write failed, closing segment");
                    closeActiveSegment(true);
                    s_wantRecording = false;
                } else {
                    if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
                    s_totalFramesRecorded++;
                    if (s_stateMutex) xSemaphoreGive(s_stateMutex);

                    uint32_t clipMaxMs = static_cast<uint32_t>(cfg.clipDurationSec) * 1000UL;
                    if (s_avi.elapsedMs() >= clipMaxMs || s_avi.isFull() || s_splitRequested) {
                        s_splitRequested = false;
                        closeActiveSegment(true);
                    }
                }
            }
        } else {
            s_splitRequested = false;
            if (s_avi.isOpen()) {
                closeActiveSegment(true);
            }
            if (s_wantRecording && !sdReady) {
                s_wantRecording = false;
                setLastError("Cannot record: SD card not mounted");
            }
        }

        esp_camera_fb_return(fb);

        bool hasErr = (!camReady || !sdReady || s_lastError.length() > 0);
        updateStatusLed(s_avi.isOpen(), hasErr);
        vTaskDelay(1);
    }
}

bool recorderStartTask() {
    if (s_taskHandle) return true;

    s_frameMutex = xSemaphoreCreateMutex();
    s_stateMutex = xSemaphoreCreateMutex();

    if (psramFound()) {
        s_sharedCap = MAX_FRAME_BUF_SIZE;
        s_sharedBuf = static_cast<uint8_t*>(ps_malloc(s_sharedCap));
    }
    if (!s_sharedBuf) {
        s_sharedCap = 64 * 1024;
        s_sharedBuf = static_cast<uint8_t*>(malloc(s_sharedCap));
    }
    if (!s_sharedBuf) {
        Serial.println("[REC] ERROR: failed to allocate shared frame buffer");
        return false;
    }

    s_avi.init();

    const DashcamSettings& cfg = getSettings();
    if (cfg.autoRecord && cameraIsReady() && sdIsMounted()) {
        s_wantRecording = true;
    } else if (!cameraIsReady()) {
        setLastError(cameraGetLastError());
    } else if (!sdIsMounted()) {
        setLastError(sdGetLastError());
    }

    BaseType_t res = xTaskCreatePinnedToCore(
        recorderTask,
        "recorder",
        8192,
        nullptr,
        2,
        &s_taskHandle,
        1
    );

    if (res != pdPASS) {
        Serial.println("[REC] ERROR: failed to create recorder task");
        return false;
    }

    Serial.printf("[REC] Task started on Core 1 (autoRecord=%s)\n",
                  s_wantRecording ? "ON" : "OFF");
    return true;
}

bool recorderCopyLatestFrame(uint8_t* dst, size_t dstCap, size_t& outLen,
                             uint32_t& inOutSeq, uint32_t timeoutMs) {
    if (!dst || dstCap == 0 || !s_sharedBuf || !s_frameMutex) return false;

    uint32_t start = millis();
    while (true) {
        if (xSemaphoreTake(s_frameMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            if (s_frameSeq != inOutSeq && s_sharedLen > 0) {
                if (s_sharedLen <= dstCap) {
                    memcpy(dst, s_sharedBuf, s_sharedLen);
                    outLen   = s_sharedLen;
                    inOutSeq = s_frameSeq;
                    xSemaphoreGive(s_frameMutex);
                    return true;
                } else {
                    xSemaphoreGive(s_frameMutex);
                    return false;
                }
            }
            xSemaphoreGive(s_frameMutex);
        }
        if (millis() - start >= timeoutMs) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void recorderRequestStart() {
    if (!cameraIsReady()) {
        setLastError("Cannot record: camera not ready");
        return;
    }
    if (!sdIsMounted()) {
        setLastError("Cannot record: SD card not mounted");
        return;
    }
    setLastError("");
    s_wantRecording = true;
}

void recorderRequestStop() {
    s_wantRecording = false;
}

void recorderRequestSplit() {
    if (s_isRecording) {
        s_splitRequested = true;
    }
}

void recorderRequestLockCurrent() {
    if (s_isRecording) {
        s_lockActiveReq = true;
    }
}

void recorderNotifySettingsChanged(bool resolutionChanged) {
    if (resolutionChanged) {
        s_resChangedReq = true;
    }
    s_applySettingsReq = true;
}

bool recorderStopAndWait(uint32_t timeoutMs) {
    s_wantRecording = false;
    s_shutdownReq   = true;
    uint32_t start = millis();
    while (millis() - start < timeoutMs) {
        bool active = false;
        if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
        active = s_isRecording || s_avi.isOpen();
        if (s_stateMutex) xSemaphoreGive(s_stateMutex);
        if (!active) return true;
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    return false;
}

void recorderGetStatus(RecorderStatus& out) {
    if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
    out.recording           = s_isRecording;
    out.lockedCurrent       = s_lockedCurrent;
    out.activeFile          = s_activeFile;
    out.segmentFrames       = s_avi.isOpen() ? s_avi.frameCount() : 0;
    out.segmentBytes        = s_avi.isOpen() ? s_avi.bytesWritten() : 0;
    out.segmentElapsedSec   = s_avi.isOpen() ? (s_avi.elapsedMs() / 1000U) : 0;
    out.actualFps           = s_avi.isOpen() && s_avi.currentFps() > 0.0f
                              ? s_avi.currentFps()
                              : s_liveFps;
    out.totalFramesRecorded = s_totalFramesRecorded;
    out.segmentsCompleted   = s_segmentsCompleted;
    out.lastError           = s_lastError;
    if (s_stateMutex) xSemaphoreGive(s_stateMutex);
}

String recorderGetActiveFilename() {
    String name;
    if (s_stateMutex) xSemaphoreTake(s_stateMutex, portMAX_DELAY);
    name = s_activeFile;
    if (s_stateMutex) xSemaphoreGive(s_stateMutex);
    return name;
}
