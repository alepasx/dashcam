#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <cstring>
#include <vector>

#include "config.h"
#include "settings.h"
#include "camera_mgr.h"
#include "sd_mgr.h"
#include "recorder.h"
#include "wifi_mgr.h"
#include "web_server.h"

static String s_serialLine;
static uint32_t s_lastTelemetryMs = 0;

static const char* resetReasonStr(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:  return "POWERON";
        case ESP_RST_EXT:      return "EXT_PIN";
        case ESP_RST_SW:       return "SW_RESET";
        case ESP_RST_PANIC:    return "PANIC";
        case ESP_RST_INT_WDT:  return "INT_WDT";
        case ESP_RST_TASK_WDT: return "TASK_WDT";
        case ESP_RST_WDT:      return "OTHER_WDT";
        case ESP_RST_DEEPSLEEP:return "DEEPSLEEP";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_SDIO:     return "SDIO";
        default:               return "UNKNOWN";
    }
}

static void printStatusReport() {
    const DashcamSettings& cfg = getSettings();
    RecorderStatus rec;
    recorderGetStatus(rec);

    Serial.println("=== DASHCAM STATUS ===");
    Serial.printf("FW: v%s | Chip: %s rev%u | Up: %lus\n",
                  FW_VERSION, ESP.getChipModel(), (unsigned)ESP.getChipRevision(),
                  (unsigned long)(millis() / 1000UL));
    Serial.printf("Camera: %s | Model: %s%s%s\n",
                  cameraIsReady() ? "READY" : "ERROR",
                  cameraGetModelName(),
                  cameraIsReady() ? "" : " | ",
                  cameraIsReady() ? "" : cameraGetLastError());
    if (sdIsMounted()) {
        Serial.printf("SD: MOUNTED (%s) | Total: %llu MB | Used: %llu MB | Free: %llu MB\n",
                      sdCardTypeName(),
                      (unsigned long long)(sdTotalBytes() / 1048576ULL),
                      (unsigned long long)(sdUsedBytes() / 1048576ULL),
                      (unsigned long long)(sdFreeBytes() / 1048576ULL));
    } else {
        Serial.printf("SD: NOT MOUNTED | %s\n", sdGetLastError());
    }
    Serial.printf("Recorder: %s | File: %s | SegFrames: %lu | SegBytes: %lu | FPS: %.1f | Completed: %lu\n",
                  rec.recording ? "RECORDING" : "IDLE",
                  rec.activeFile.length() ? rec.activeFile.c_str() : "-",
                  (unsigned long)rec.segmentFrames,
                  (unsigned long)rec.segmentBytes,
                  rec.actualFps,
                  (unsigned long)rec.segmentsCompleted);
    if (rec.lastError.length() > 0) {
        Serial.printf("Recorder Error: %s\n", rec.lastError.c_str());
    }
    Serial.printf("WiFi AP: '%s' IP=%s Clients=%d | STA: %s (%s)\n",
                  cfg.apSsid, wifiGetApIp().c_str(), wifiApClientCount(),
                  wifiIsStaConnected() ? "CONNECTED" : "DISCONNECTED",
                  wifiIsStaConnected() ? wifiGetStaIp().c_str() : "-");
    Serial.printf("Settings: %s Q=%u FPS=%u Clip=%us AutoRec=%d Loop=%d Flash=%s\n",
                  cameraFrameSizeName(cfg.frameSize),
                  (unsigned)cfg.jpegQuality, (unsigned)cfg.targetFps,
                  (unsigned)cfg.clipDurationSec,
                  cfg.autoRecord ? 1 : 0, cfg.loopRecord ? 1 : 0,
                  cfg.flashLed ? "ON" : "OFF");
    Serial.printf("Mem: HeapFree=%lu KB | PSRAMFree=%lu KB\n",
                  (unsigned long)(ESP.getFreeHeap() / 1024U),
                  (unsigned long)(psramFound() ? ESP.getFreePsram() / 1024U : 0U));
}

static void printFilesList() {
    if (!sdIsMounted()) {
        Serial.println("[FILES] SD card not mounted");
        return;
    }
    std::vector<SdFileInfo> files;
    sdListFiles(files, true);
    String active = recorderGetActiveFilename();
    Serial.printf("=== /dashcam FILES (%u) ===\n", (unsigned)files.size());
    for (const auto& f : files) {
        bool isActive = (active.length() > 0 && f.name.equals(active));
        Serial.printf("  %-30s  %8u B  %s%s\n",
                      f.name.c_str(),
                      (unsigned)f.size,
                      f.locked ? "[LOCK]" : "[REC] ",
                      isActive ? " (ACTIVE)" : "");
    }
}

static void printDiagnostics() {
    Serial.println("=== HARDWARE DIAGNOSTICS ===");
    Serial.printf("Chip: %s rev%u | Cores: %u | CPU: %u MHz | Flash: %lu MB\n",
                  ESP.getChipModel(), (unsigned)ESP.getChipRevision(),
                  (unsigned)ESP.getChipCores(), (unsigned)ESP.getCpuFreqMHz(),
                  (unsigned long)(ESP.getFlashChipSize() / 1048576U));
    Serial.printf("MAC: %s | Reset: %s\n",
                  WiFi.macAddress().c_str(), resetReasonStr(esp_reset_reason()));
    Serial.printf("PSRAM: %s (%lu bytes, free %lu bytes)\n",
                  psramFound() ? "YES" : "NO",
                  (unsigned long)(psramFound() ? ESP.getPsramSize() : 0U),
                  (unsigned long)(psramFound() ? ESP.getFreePsram() : 0U));
    Serial.printf("Heap: total %lu, free %lu, minFree %lu\n",
                  (unsigned long)ESP.getHeapSize(),
                  (unsigned long)ESP.getFreeHeap(),
                  (unsigned long)ESP.getMinFreeHeap());
    Serial.printf("Camera: ready=%d err=0x%x sccb=[%s] msg=\"%s\"\n",
                  cameraIsReady() ? 1 : 0,
                  (unsigned)cameraGetLastErrCode(),
                  cameraGetSccbFound(),
                  cameraGetLastError());
    Serial.printf("SD_MMC (1-bit): mounted=%d type=%s err=\"%s\"\n",
                  sdIsMounted() ? 1 : 0,
                  sdCardTypeName(),
                  sdGetLastError());
}

static void printHelp() {
    Serial.println("Commands:");
    Serial.println("  help                - show this help");
    Serial.println("  status              - show full dashcam status");
    Serial.println("  files               - list /dashcam/*.avi files");
    Serial.println("  start               - start SD recording");
    Serial.println("  stop                - stop & finalize current AVI");
    Serial.println("  split               - close current clip & start next");
    Serial.println("  lock                - lock current clip against loop delete");
    Serial.println("  flash on|off        - control GPIO4 flash LED");
    Serial.println("  wifi <ssid> <pass>  - connect to Wi-Fi network (STA)");
    Serial.println("  wifi clear          - clear STA Wi-Fi credentials");
    Serial.println("  remount             - remount SD card");
    Serial.println("  diag                - print hardware & SCCB/SD diagnostics");
    Serial.println("  reboot              - finalize recording and reboot");
}

static void handleSerialCommand(String cmd) {
    cmd.trim();
    if (cmd.length() == 0) return;

    if (cmd == "help" || cmd == "?") {
        printHelp();
    } else if (cmd == "status") {
        printStatusReport();
    } else if (cmd == "files") {
        printFilesList();
    } else if (cmd == "start") {
        recorderRequestStart();
        Serial.println("[CMD] Recording start requested");
    } else if (cmd == "stop") {
        recorderRequestStop();
        Serial.println("[CMD] Recording stop requested");
    } else if (cmd == "split") {
        recorderRequestSplit();
        Serial.println("[CMD] Segment split requested");
    } else if (cmd == "lock") {
        recorderRequestLockCurrent();
        Serial.println("[CMD] Lock current clip requested");
    } else if (cmd == "flash on") {
        getSettings().flashLed = true;
        digitalWrite(FLASH_LED_PIN, HIGH);
        Serial.println("[CMD] Flash LED ON");
    } else if (cmd == "flash off") {
        getSettings().flashLed = false;
        digitalWrite(FLASH_LED_PIN, LOW);
        Serial.println("[CMD] Flash LED OFF");
    } else if (cmd == "wifi clear") {
        wifiConnectSta("", "");
        Serial.println("[CMD] STA Wi-Fi cleared");
    } else if (cmd.startsWith("wifi ")) {
        String rest = cmd.substring(5);
        rest.trim();
        int sp = rest.indexOf(' ');
        if (sp <= 0) {
            wifiConnectSta(rest.c_str(), "");
        } else {
            String ssid = rest.substring(0, sp);
            String pass = rest.substring(sp + 1);
            pass.trim();
            wifiConnectSta(ssid.c_str(), pass.c_str());
        }
    } else if (cmd == "remount") {
        bool ok = sdRemount();
        if (ok && getSettings().autoRecord && cameraIsReady()) {
            recorderRequestStart();
        }
        Serial.printf("[CMD] SD remount: %s\n", ok ? "OK" : sdGetLastError());
    } else if (cmd == "diag") {
        printDiagnostics();
    } else if (cmd == "reboot") {
        Serial.println("[CMD] Finalizing recording and rebooting...");
        recorderStopAndWait(3000);
        delay(200);
        ESP.restart();
    } else {
        Serial.printf("[CMD] Unknown command '%s'. Type 'help'.\n", cmd.c_str());
    }
}

void setup() {
    Serial.begin(115200);
    delay(300);

    // Keep flash LED off and status LED off immediately on boot
    pinMode(FLASH_LED_PIN, OUTPUT);
    digitalWrite(FLASH_LED_PIN, LOW);
    pinMode(STATUS_LED_PIN, OUTPUT);
    digitalWrite(STATUS_LED_PIN, HIGH);

    Serial.println();
    Serial.println("====================================================");
    Serial.printf("  ESP32-CAM Wi-Fi Dashcam v%s\n", FW_VERSION);
    Serial.println("====================================================");
    Serial.printf("Chip: %s rev%u | CPU: %u MHz | Flash: %lu MB\n",
                  ESP.getChipModel(), (unsigned)ESP.getChipRevision(),
                  (unsigned)ESP.getCpuFreqMHz(),
                  (unsigned long)(ESP.getFlashChipSize() / 1048576U));
    Serial.printf("Reset Reason: %s | Free Heap: %lu KB | PSRAM: %lu KB\n",
                  resetReasonStr(esp_reset_reason()),
                  (unsigned long)(ESP.getFreeHeap() / 1024U),
                  (unsigned long)(psramFound() ? ESP.getPsramSize() / 1024U : 0U));

    settingsLoad();

    if (sdInit()) {
        std::vector<SdFileInfo> files;
        sdListFiles(files, true);
        Serial.printf("[SD] Existing clips in %s: %u\n", RECORD_DIR, (unsigned)files.size());
    } else {
        Serial.println("[SD] No SD card detected (live Wi-Fi view still available)");
    }

    wifiInit();
    Serial.printf("MAC Address: %s\n", WiFi.macAddress().c_str());

    cameraInit();
    recorderStartTask();
    webServerStart();

    Serial.println("----------------------------------------------------");
    Serial.printf("Web UI : http://%s/ (or http://%s.local/)\n",
                  wifiGetApIp().c_str(), MDNS_HOST);
    Serial.printf("Stream : http://%s:%u/stream\n",
                  wifiGetApIp().c_str(), STREAM_PORT);
    if (wifiIsStaConnected()) {
        Serial.printf("STA UI : http://%s/\n", wifiGetStaIp().c_str());
    }
    Serial.println("Type 'help' for serial commands.");
    Serial.println("====================================================");
}

void loop() {
    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\r') continue;
        if (c == '\n') {
            handleSerialCommand(s_serialLine);
            s_serialLine = "";
        } else if (s_serialLine.length() < 160) {
            s_serialLine += c;
        }
    }

    uint32_t now = millis();
    if (now - s_lastTelemetryMs >= 10000) {
        s_lastTelemetryMs = now;
        RecorderStatus rec;
        recorderGetStatus(rec);
        Serial.printf("[TEL] state=%s file=%s frames=%lu fps=%.1f sdFree=%lluMB apClients=%d heap=%luKB psram=%luKB\n",
                      rec.recording ? "REC" : (cameraIsReady() ? "IDLE" : "NO_CAM"),
                      rec.activeFile.length() ? rec.activeFile.c_str() : "-",
                      (unsigned long)rec.segmentFrames,
                      rec.actualFps,
                      (unsigned long long)(sdFreeBytes() / 1048576ULL),
                      wifiApClientCount(),
                      (unsigned long)(ESP.getFreeHeap() / 1024U),
                      (unsigned long)(psramFound() ? ESP.getFreePsram() / 1024U : 0U));
    }

    delay(20);
}
