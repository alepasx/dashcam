#include "web_server.h"
#include "web_ui.h"
#include "config.h"
#include "settings.h"
#include "camera_mgr.h"
#include "sd_mgr.h"
#include "recorder.h"
#include "wifi_mgr.h"

#include <SD_MMC.h>
#include <esp_http_server.h>
#include <sys/time.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static httpd_handle_t s_ctrlServer   = nullptr;
static httpd_handle_t s_streamServer = nullptr;

static String jsonEscape(const char* s) {
    if (!s) return "";
    String out;
    out.reserve(strlen(s) + 8);
    for (const char* p = s; *p; p++) {
        char c = *p;
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (static_cast<unsigned char>(c) >= 0x20) {
            out += c;
        }
    }
    return out;
}

static String urlDecode(const char* src, size_t len) {
    String out;
    out.reserve(len);
    for (size_t i = 0; i < len; i++) {
        char c = src[i];
        if (c == '+') {
            out += ' ';
        } else if (c == '%' && i + 2 < len &&
                   isxdigit(static_cast<unsigned char>(src[i + 1])) &&
                   isxdigit(static_cast<unsigned char>(src[i + 2]))) {
            char hex[3] = { src[i + 1], src[i + 2], '\0' };
            out += static_cast<char>(strtol(hex, nullptr, 16));
            i += 2;
        } else {
            out += c;
        }
    }
    return out;
}

static bool getQueryParam(httpd_req_t* req, const char* key, String& val) {
    size_t qlen = httpd_req_get_url_query_len(req);
    if (qlen == 0 || qlen > 512) return false;
    char qbuf[514];
    if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) != ESP_OK) return false;
    char vbuf[256];
    if (httpd_query_key_value(qbuf, key, vbuf, sizeof(vbuf)) != ESP_OK) return false;
    val = urlDecode(vbuf, strlen(vbuf));
    return true;
}

static esp_err_t sendJson(httpd_req_t* req, const char* status, const String& json) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json.c_str(), json.length());
}

static esp_err_t sendJsonOk(httpd_req_t* req, const char* extra = nullptr) {
    String j = "{\"ok\":true";
    if (extra && strlen(extra) > 0) {
        j += ",";
        j += extra;
    }
    j += "}";
    return sendJson(req, "200 OK", j);
}

static esp_err_t sendJsonErr(httpd_req_t* req, const char* status, const char* msg) {
    String j = "{\"ok\":false,\"error\":\"";
    j += jsonEscape(msg);
    j += "\"}";
    return sendJson(req, status, j);
}

static esp_err_t handleRoot(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, INDEX_HTML, strlen_P(INDEX_HTML));
}

static esp_err_t handleStatus(httpd_req_t* req) {
    const DashcamSettings& cfg = getSettings();
    RecorderStatus rec;
    recorderGetStatus(rec);

    uint64_t sdTot  = sdTotalBytes();
    uint64_t sdUsed = sdUsedBytes();
    uint64_t sdFree = sdFreeBytes();
    float psramMB = psramFound() ? (static_cast<float>(ESP.getPsramSize()) / 1048576.0f) : 0.0f;

    String j;
    j.reserve(1024);
    j += "{";
    j += "\"version\":\"" + String(FW_VERSION) + "\",";
    j += "\"chip\":\"" + jsonEscape(ESP.getChipModel()) + "\",";
    j += "\"psramMB\":" + String(psramMB, 2) + ",";
    j += "\"heapKB\":" + String(ESP.getFreeHeap() / 1024U) + ",";
    j += "\"uptimeSec\":" + String(millis() / 1000UL) + ",";

    j += "\"camera\":{";
    j += "\"ready\":" + String(cameraIsReady() ? "true" : "false") + ",";
    j += "\"model\":\"" + jsonEscape(cameraGetModelName()) + "\",";
    j += "\"error\":\"" + jsonEscape(cameraGetLastError()) + "\"";
    j += "},";

    j += "\"sd\":{";
    j += "\"mounted\":" + String(sdIsMounted() ? "true" : "false") + ",";
    j += "\"type\":\"" + jsonEscape(sdCardTypeName()) + "\",";
    j += "\"totalMB\":" + String(static_cast<unsigned long>(sdTot / 1048576ULL)) + ",";
    j += "\"usedMB\":" + String(static_cast<unsigned long>(sdUsed / 1048576ULL)) + ",";
    j += "\"freeMB\":" + String(static_cast<unsigned long>(sdFree / 1048576ULL)) + ",";
    j += "\"error\":\"" + jsonEscape(sdGetLastError()) + "\"";
    j += "},";

    j += "\"recorder\":{";
    j += "\"recording\":" + String(rec.recording ? "true" : "false") + ",";
    j += "\"lockedCurrent\":" + String(rec.lockedCurrent ? "true" : "false") + ",";
    j += "\"activeFile\":\"" + jsonEscape(rec.activeFile.c_str()) + "\",";
    j += "\"segmentFrames\":" + String(rec.segmentFrames) + ",";
    j += "\"segmentMB\":" + String(static_cast<float>(rec.segmentBytes) / 1048576.0f, 2) + ",";
    j += "\"segmentElapsedSec\":" + String(rec.segmentElapsedSec) + ",";
    j += "\"fps\":" + String(rec.actualFps, 1) + ",";
    j += "\"totalFrames\":" + String(rec.totalFramesRecorded) + ",";
    j += "\"segmentsCompleted\":" + String(rec.segmentsCompleted) + ",";
    j += "\"lastError\":\"" + jsonEscape(rec.lastError.c_str()) + "\"";
    j += "},";

    j += "\"wifi\":{";
    j += "\"apSsid\":\"" + jsonEscape(cfg.apSsid) + "\",";
    j += "\"apIp\":\"" + jsonEscape(wifiGetApIp().c_str()) + "\",";
    j += "\"apClients\":" + String(wifiApClientCount()) + ",";
    j += "\"staSsid\":\"" + jsonEscape(cfg.staSsid) + "\",";
    j += "\"staConnected\":" + String(wifiIsStaConnected() ? "true" : "false") + ",";
    j += "\"staIp\":\"" + jsonEscape(wifiGetStaIp().c_str()) + "\",";
    j += "\"staRssi\":" + String(wifiStaRssi());
    j += "},";

    j += "\"flashLed\":" + String(cfg.flashLed ? "true" : "false") + ",";

    j += "\"settings\":{";
    j += "\"frameSize\":" + String(cfg.frameSize) + ",";
    j += "\"frameSizeName\":\"" + jsonEscape(cameraFrameSizeName(cfg.frameSize)) + "\",";
    j += "\"jpegQuality\":" + String(cfg.jpegQuality) + ",";
    j += "\"targetFps\":" + String(cfg.targetFps) + ",";
    j += "\"clipDurationSec\":" + String(cfg.clipDurationSec) + ",";
    j += "\"vflip\":" + String(cfg.vflip ? "true" : "false") + ",";
    j += "\"hmirror\":" + String(cfg.hmirror ? "true" : "false") + ",";
    j += "\"autoRecord\":" + String(cfg.autoRecord ? "true" : "false") + ",";
    j += "\"loopRecord\":" + String(cfg.loopRecord ? "true" : "false") + ",";
    j += "\"apSsid\":\"" + jsonEscape(cfg.apSsid) + "\",";
    j += "\"staSsid\":\"" + jsonEscape(cfg.staSsid) + "\"";
    j += "}";
    j += "}";

    return sendJson(req, "200 OK", j);
}

static esp_err_t handleSnapshot(httpd_req_t* req) {
    if (!cameraIsReady()) {
        return sendJsonErr(req, "503 Service Unavailable", "Camera not ready");
    }

    size_t cap = psramFound() ? MAX_FRAME_BUF_SIZE : (64 * 1024);
    uint8_t* buf = static_cast<uint8_t*>(psramFound() ? ps_malloc(cap) : malloc(cap));
    if (!buf) {
        return sendJsonErr(req, "500 Internal Server Error", "Out of memory");
    }

    size_t len = 0;
    uint32_t seq = 0;
    bool ok = recorderCopyLatestFrame(buf, cap, len, seq, 1500);
    if (!ok || len == 0) {
        free(buf);
        return sendJsonErr(req, "503 Service Unavailable", "No frame available");
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=\"snapshot.jpg\"");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, reinterpret_cast<const char*>(buf), len);
    free(buf);
    return res;
}

static esp_err_t handleFiles(httpd_req_t* req) {
    String active = recorderGetActiveFilename();
    String j;
    j.reserve(1024);
    j += "{\"mounted\":" + String(sdIsMounted() ? "true" : "false");
    j += ",\"activeFile\":\"" + jsonEscape(active.c_str()) + "\",\"files\":[";

    if (sdIsMounted()) {
        std::vector<SdFileInfo> files;
        sdListFiles(files, true);
        for (size_t i = 0; i < files.size(); i++) {
            if (i > 0) j += ",";
            bool isActive = (active.length() > 0 && files[i].name.equals(active));
            j += "{\"name\":\"" + jsonEscape(files[i].name.c_str()) + "\"";
            j += ",\"size\":" + String(static_cast<unsigned long>(files[i].size));
            j += ",\"locked\":" + String(files[i].locked ? "true" : "false");
            j += ",\"active\":" + String(isActive ? "true" : "false");
            j += "}";
        }
    }
    j += "]}";
    return sendJson(req, "200 OK", j);
}

static esp_err_t handleDownload(httpd_req_t* req) {
    if (!sdIsMounted()) {
        return sendJsonErr(req, "503 Service Unavailable", "SD card not mounted");
    }

    String file;
    if (!getQueryParam(req, "file", file) || !sdValidateFilename(file.c_str())) {
        return sendJsonErr(req, "400 Bad Request", "Invalid filename");
    }

    String path = sdFullPath(file.c_str());
    sdLock();
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        sdUnlock();
        return sendJsonErr(req, "404 Not Found", "File not found");
    }
    size_t totalSize = f.size();
    sdUnlock();

    static constexpr size_t CHUNK_SIZE = 16384;
    uint8_t* chunk = static_cast<uint8_t*>(malloc(CHUNK_SIZE));
    if (!chunk) {
        sdLock();
        f.close();
        sdUnlock();
        return sendJsonErr(req, "500 Internal Server Error", "Out of memory");
    }

    String disp = "attachment; filename=\"" + file + "\"";
    String lenHdr = String(static_cast<unsigned long>(totalSize));
    httpd_resp_set_type(req, "video/x-msvideo");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Content-Disposition", disp.c_str());
    httpd_resp_set_hdr(req, "Content-Length", lenHdr.c_str());

    esp_err_t res = ESP_OK;
    while (true) {
        sdLock();
        size_t n = f.read(chunk, CHUNK_SIZE);
        sdUnlock();
        if (n == 0) break;
        res = httpd_resp_send_chunk(req, reinterpret_cast<const char*>(chunk), n);
        if (res != ESP_OK) break;
    }

    sdLock();
    f.close();
    sdUnlock();
    free(chunk);

    if (res == ESP_OK) {
        httpd_resp_send_chunk(req, nullptr, 0);
    }
    return res;
}

static esp_err_t handleDelete(httpd_req_t* req) {
    if (!sdIsMounted()) {
        return sendJsonErr(req, "503 Service Unavailable", "SD card not mounted");
    }
    String file;
    if (!getQueryParam(req, "file", file) || !sdValidateFilename(file.c_str())) {
        return sendJsonErr(req, "400 Bad Request", "Invalid filename");
    }
    String active = recorderGetActiveFilename();
    if (active.length() > 0 && file.equals(active)) {
        return sendJsonErr(req, "409 Conflict", "Cannot delete active recording");
    }
    if (!sdDeleteFile(file.c_str(), active.c_str())) {
        return sendJsonErr(req, "404 Not Found", "Delete failed");
    }
    return sendJsonOk(req);
}

static esp_err_t handleLockFile(httpd_req_t* req) {
    if (!sdIsMounted()) {
        return sendJsonErr(req, "503 Service Unavailable", "SD card not mounted");
    }
    String file, lockedStr;
    if (!getQueryParam(req, "file", file) || !sdValidateFilename(file.c_str())) {
        return sendJsonErr(req, "400 Bad Request", "Invalid filename");
    }
    getQueryParam(req, "locked", lockedStr);
    bool lock = (lockedStr == "1" || lockedStr == "true");

    String active = recorderGetActiveFilename();
    if (active.length() > 0 && file.equals(active)) {
        if (lock) {
            recorderRequestLockCurrent();
            return sendJsonOk(req);
        }
        return sendJsonErr(req, "409 Conflict", "Wait until clip finishes to unlock");
    }

    String newName;
    if (!sdSetFileLocked(file.c_str(), lock, active.c_str(), newName)) {
        return sendJsonErr(req, "400 Bad Request", "Rename failed");
    }
    String extra = "\"name\":\"" + jsonEscape(newName.c_str()) + "\"";
    return sendJsonOk(req, extra.c_str());
}

static esp_err_t handleRecordStart(httpd_req_t* req) {
    if (!cameraIsReady()) return sendJsonErr(req, "503 Service Unavailable", "Camera not ready");
    if (!sdIsMounted())   return sendJsonErr(req, "503 Service Unavailable", "SD card not mounted");
    recorderRequestStart();
    return sendJsonOk(req);
}

static esp_err_t handleRecordStop(httpd_req_t* req) {
    recorderRequestStop();
    return sendJsonOk(req);
}

static esp_err_t handleRecordSplit(httpd_req_t* req) {
    recorderRequestSplit();
    return sendJsonOk(req);
}

static esp_err_t handleRecordLock(httpd_req_t* req) {
    recorderRequestLockCurrent();
    return sendJsonOk(req);
}

static esp_err_t handleFlash(httpd_req_t* req) {
    String onStr;
    if (!getQueryParam(req, "on", onStr)) {
        return sendJsonErr(req, "400 Bad Request", "Missing 'on' parameter");
    }
    bool on = (onStr == "1" || onStr == "true");
    getSettings().flashLed = on;
    pinMode(FLASH_LED_PIN, OUTPUT);
    digitalWrite(FLASH_LED_PIN, on ? HIGH : LOW);
    return sendJsonOk(req, on ? "\"flashLed\":true" : "\"flashLed\":false");
}

static uint8_t parseFrameSizeVal(const String& v, uint8_t fallback) {
    if (v == "QVGA" || v == "5")  return FRAMESIZE_QVGA;
    if (v == "VGA"  || v == "8")  return FRAMESIZE_VGA;
    if (v == "SVGA" || v == "9")  return FRAMESIZE_SVGA;
    if (v == "XGA"  || v == "10") return FRAMESIZE_XGA;
    if (v == "HD"   || v == "11") return FRAMESIZE_HD;
    return fallback;
}

static void applyKvSetting(DashcamSettings& cfg, const String& k, const String& v,
                           bool& resChanged, bool& apChanged, bool& staChanged) {
    if (k == "frameSize") {
        uint8_t fs = parseFrameSizeVal(v, cfg.frameSize);
        if (fs != cfg.frameSize) {
            cfg.frameSize = fs;
            resChanged = true;
        }
    } else if (k == "jpegQuality") {
        cfg.jpegQuality = static_cast<uint8_t>(constrain(v.toInt(), 10, 40));
    } else if (k == "targetFps") {
        cfg.targetFps = static_cast<uint8_t>(constrain(v.toInt(), 1, 25));
    } else if (k == "clipDurationSec") {
        cfg.clipDurationSec = static_cast<uint16_t>(constrain(v.toInt(), 15, 600));
    } else if (k == "vflip") {
        cfg.vflip = (v == "1" || v == "true");
    } else if (k == "hmirror") {
        cfg.hmirror = (v == "1" || v == "true");
    } else if (k == "autoRecord") {
        cfg.autoRecord = (v == "1" || v == "true");
    } else if (k == "loopRecord") {
        cfg.loopRecord = (v == "1" || v == "true");
    } else if (k == "apSsid") {
        if (v.length() > 0 && strcmp(cfg.apSsid, v.c_str()) != 0) {
            strlcpy(cfg.apSsid, v.c_str(), sizeof(cfg.apSsid));
            apChanged = true;
        }
    } else if (k == "apPass") {
        if (v.length() >= 8 && strcmp(cfg.apPass, v.c_str()) != 0) {
            strlcpy(cfg.apPass, v.c_str(), sizeof(cfg.apPass));
            apChanged = true;
        }
    } else if (k == "staSsid") {
        if (strcmp(cfg.staSsid, v.c_str()) != 0) {
            strlcpy(cfg.staSsid, v.c_str(), sizeof(cfg.staSsid));
            if (v.length() == 0) cfg.staPass[0] = '\0';
            staChanged = true;
        }
    } else if (k == "staPass") {
        if (v.length() > 0 && strcmp(cfg.staPass, v.c_str()) != 0) {
            strlcpy(cfg.staPass, v.c_str(), sizeof(cfg.staPass));
            staChanged = true;
        }
    }
}

static esp_err_t handleGetSettings(httpd_req_t* req) {
    const DashcamSettings& cfg = getSettings();
    String j = "{";
    j += "\"frameSize\":" + String(cfg.frameSize) + ",";
    j += "\"jpegQuality\":" + String(cfg.jpegQuality) + ",";
    j += "\"targetFps\":" + String(cfg.targetFps) + ",";
    j += "\"clipDurationSec\":" + String(cfg.clipDurationSec) + ",";
    j += "\"vflip\":" + String(cfg.vflip ? "true" : "false") + ",";
    j += "\"hmirror\":" + String(cfg.hmirror ? "true" : "false") + ",";
    j += "\"autoRecord\":" + String(cfg.autoRecord ? "true" : "false") + ",";
    j += "\"loopRecord\":" + String(cfg.loopRecord ? "true" : "false") + ",";
    j += "\"apSsid\":\"" + jsonEscape(cfg.apSsid) + "\",";
    j += "\"staSsid\":\"" + jsonEscape(cfg.staSsid) + "\"";
    j += "}";
    return sendJson(req, "200 OK", j);
}

static esp_err_t handlePostSettings(httpd_req_t* req) {
    String body;
    if (req->content_len > 0 && req->content_len <= 1024) {
        char buf[1025];
        int total = 0;
        while (total < req->content_len) {
            int r = httpd_req_recv(req, buf + total, req->content_len - total);
            if (r <= 0) {
                if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
                break;
            }
            total += r;
        }
        buf[total] = '\0';
        body = String(buf);
    } else if (req->content_len == 0) {
        size_t qlen = httpd_req_get_url_query_len(req);
        if (qlen > 0 && qlen <= 512) {
            char qbuf[514];
            if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) == ESP_OK) {
                body = String(qbuf);
            }
        }
    } else {
        return sendJsonErr(req, "413 Payload Too Large", "Payload too large");
    }

    DashcamSettings& cfg = getSettings();
    bool resChanged = false;
    bool apChanged  = false;
    bool staChanged = false;

    int start = 0;
    while (start < static_cast<int>(body.length())) {
        int amp = body.indexOf('&', start);
        if (amp < 0) amp = body.length();
        String pair = body.substring(start, amp);
        int eq = pair.indexOf('=');
        if (eq > 0) {
            String k = urlDecode(pair.c_str(), eq);
            String v = urlDecode(pair.c_str() + eq + 1, pair.length() - eq - 1);
            applyKvSetting(cfg, k, v, resChanged, apChanged, staChanged);
        }
        start = amp + 1;
    }

    settingsSave();
    recorderNotifySettingsChanged(resChanged);

    if (staChanged) {
        wifiConnectSta(cfg.staSsid, cfg.staPass);
    }

    return sendJsonOk(req, apChanged ? "\"rebootRequired\":true" : "\"rebootRequired\":false");
}

static esp_err_t handleTime(httpd_req_t* req) {
    String epochStr;
    if (!getQueryParam(req, "epoch", epochStr)) {
        return sendJsonErr(req, "400 Bad Request", "Missing epoch");
    }
    long long epoch = atoll(epochStr.c_str());
    if (epoch < 1700000000LL) {
        return sendJsonErr(req, "400 Bad Request", "Invalid epoch");
    }
    struct timeval tv;
    tv.tv_sec  = static_cast<time_t>(epoch);
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
    return sendJsonOk(req);
}

static esp_err_t handleSdRemount(httpd_req_t* req) {
    bool ok = sdRemount();
    if (ok && getSettings().autoRecord && cameraIsReady()) {
        recorderRequestStart();
    }
    if (!ok) {
        return sendJsonErr(req, "503 Service Unavailable", sdGetLastError());
    }
    return sendJsonOk(req);
}

static esp_err_t handleReboot(httpd_req_t* req) {
    recorderStopAndWait(3000);
    esp_err_t res = sendJsonOk(req);
    delay(300);
    ESP.restart();
    return res;
}

// ---------- Port 81 Stream & Playback Server ----------

static esp_err_t sendMjpegFrame(httpd_req_t* req, const uint8_t* data, size_t len) {
    char partHdr[96];
    int hlen = snprintf(partHdr, sizeof(partHdr),
                        "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                        static_cast<unsigned>(len));
    if (httpd_resp_send_chunk(req, partHdr, hlen) != ESP_OK) return ESP_FAIL;
    if (httpd_resp_send_chunk(req, reinterpret_cast<const char*>(data), len) != ESP_OK) return ESP_FAIL;
    if (httpd_resp_send_chunk(req, "\r\n", 2) != ESP_OK) return ESP_FAIL;
    return ESP_OK;
}

static esp_err_t handleStream(httpd_req_t* req) {
    if (!cameraIsReady()) {
        return sendJsonErr(req, "503 Service Unavailable", "Camera not ready");
    }

    size_t cap = psramFound() ? MAX_FRAME_BUF_SIZE : (64 * 1024);
    uint8_t* frameBuf = static_cast<uint8_t*>(psramFound() ? ps_malloc(cap) : malloc(cap));
    if (!frameBuf) {
        return sendJsonErr(req, "500 Internal Server Error", "Out of memory");
    }

    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    uint32_t seq = 0;
    esp_err_t res = ESP_OK;
    while (true) {
        size_t len = 0;
        if (recorderCopyLatestFrame(frameBuf, cap, len, seq, 2000)) {
            res = sendMjpegFrame(req, frameBuf, len);
            if (res != ESP_OK) break;
        } else if (!cameraIsReady()) {
            break;
        }
    }

    free(frameBuf);
    if (res == ESP_OK) {
        httpd_resp_send_chunk(req, nullptr, 0);
    }
    return res;
}

static uint32_t getLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static esp_err_t handlePlay(httpd_req_t* req) {
    if (!sdIsMounted()) {
        return sendJsonErr(req, "503 Service Unavailable", "SD card not mounted");
    }

    String file;
    if (!getQueryParam(req, "file", file) || !sdValidateFilename(file.c_str())) {
        return sendJsonErr(req, "400 Bad Request", "Invalid filename");
    }

    String active = recorderGetActiveFilename();
    if (active.length() > 0 && file.equals(active)) {
        return sendJsonErr(req, "409 Conflict", "Cannot play active recording");
    }

    String path = sdFullPath(file.c_str());
    sdLock();
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        sdUnlock();
        return sendJsonErr(req, "404 Not Found", "File not found");
    }

    uint8_t hdr[224];
    size_t hdrRead = f.read(hdr, sizeof(hdr));
    if (hdrRead < sizeof(hdr) ||
        memcmp(hdr, "RIFF", 4) != 0 ||
        memcmp(hdr + 8, "AVI ", 4) != 0) {
        f.close();
        sdUnlock();
        return sendJsonErr(req, "415 Unsupported Media Type", "Invalid AVI file");
    }

    uint32_t usecPerFrame = getLe32(hdr + 32);
    uint32_t delayMs = (usecPerFrame > 0) ? (usecPerFrame / 1000U) : 83U;
    if (delayMs < 33U)  delayMs = 33U;
    if (delayMs > 500U) delayMs = 500U;

    // Locate movi list if not directly at offset 220
    if (memcmp(hdr + 212, "LIST", 4) != 0 || memcmp(hdr + 220, "movi", 4) != 0) {
        f.seek(12);
        bool foundMovi = false;
        uint8_t ch[12];
        while (f.read(ch, 8) == 8) {
            uint32_t sz = getLe32(ch + 4);
            if (memcmp(ch, "LIST", 4) == 0) {
                if (f.read(ch + 8, 4) != 4) break;
                if (memcmp(ch + 8, "movi", 4) == 0) {
                    foundMovi = true;
                    break;
                }
                if (sz > 4) f.seek(f.position() + sz - 4 + (sz & 1U));
            } else {
                f.seek(f.position() + sz + (sz & 1U));
            }
        }
        if (!foundMovi) {
            f.close();
            sdUnlock();
            return sendJsonErr(req, "415 Unsupported Media Type", "No movi stream found");
        }
    }
    sdUnlock();

    size_t cap = psramFound() ? MAX_FRAME_BUF_SIZE : (128 * 1024);
    uint8_t* frameBuf = static_cast<uint8_t*>(psramFound() ? ps_malloc(cap) : malloc(cap));
    if (!frameBuf) {
        sdLock();
        f.close();
        sdUnlock();
        return sendJsonErr(req, "500 Internal Server Error", "Out of memory");
    }

    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    esp_err_t res = ESP_OK;
    while (true) {
        uint8_t ch[8];
        sdLock();
        size_t hr = f.read(ch, 8);
        if (hr != 8) {
            sdUnlock();
            break;
        }
        if (memcmp(ch, "idx1", 4) == 0) {
            sdUnlock();
            break;
        }
        uint32_t chunkLen = getLe32(ch + 4);
        bool isVideo = (memcmp(ch, "00dc", 4) == 0 || memcmp(ch, "00db", 4) == 0);

        if (isVideo && chunkLen > 0 && chunkLen <= cap) {
            size_t got = f.read(frameBuf, chunkLen);
            if (chunkLen & 1U) {
                uint8_t dummy;
                f.read(&dummy, 1);
            }
            sdUnlock();

            if (got != chunkLen) break;
            res = sendMjpegFrame(req, frameBuf, chunkLen);
            if (res != ESP_OK) break;
            vTaskDelay(pdMS_TO_TICKS(delayMs));
        } else {
            f.seek(f.position() + chunkLen + (chunkLen & 1U));
            sdUnlock();
        }
    }

    sdLock();
    f.close();
    sdUnlock();
    free(frameBuf);
    if (res == ESP_OK) {
        httpd_resp_send_chunk(req, nullptr, 0);
    }
    return res;
}

static void registerRoute(httpd_handle_t srv, const char* uri, httpd_method_t method,
                          esp_err_t (*handler)(httpd_req_t*)) {
    httpd_uri_t desc = {};
    desc.uri     = uri;
    desc.method  = method;
    desc.handler = handler;
    httpd_register_uri_handler(srv, &desc);
}

bool webServerStart() {
    if (s_ctrlServer) return true;

    httpd_config_t ctrlCfg = HTTPD_DEFAULT_CONFIG();
    ctrlCfg.server_port      = HTTP_PORT;
    ctrlCfg.ctrl_port        = 32768;
    ctrlCfg.max_uri_handlers = 24;
    ctrlCfg.stack_size       = 8192;
    ctrlCfg.lru_purge_enable = true;
    ctrlCfg.core_id          = 0;

    if (httpd_start(&s_ctrlServer, &ctrlCfg) != ESP_OK) {
        Serial.println("[HTTP] ERROR: failed to start control server on :80");
        return false;
    }

    registerRoute(s_ctrlServer, "/",                 HTTP_GET,  handleRoot);
    registerRoute(s_ctrlServer, "/api/status",       HTTP_GET,  handleStatus);
    registerRoute(s_ctrlServer, "/api/snapshot",     HTTP_GET,  handleSnapshot);
    registerRoute(s_ctrlServer, "/api/files",        HTTP_GET,  handleFiles);
    registerRoute(s_ctrlServer, "/api/download",     HTTP_GET,  handleDownload);
    registerRoute(s_ctrlServer, "/api/delete",       HTTP_POST, handleDelete);
    registerRoute(s_ctrlServer, "/api/lock",         HTTP_POST, handleLockFile);
    registerRoute(s_ctrlServer, "/api/record/start", HTTP_POST, handleRecordStart);
    registerRoute(s_ctrlServer, "/api/record/stop",  HTTP_POST, handleRecordStop);
    registerRoute(s_ctrlServer, "/api/record/split", HTTP_POST, handleRecordSplit);
    registerRoute(s_ctrlServer, "/api/record/lock",  HTTP_POST, handleRecordLock);
    registerRoute(s_ctrlServer, "/api/flash",        HTTP_POST, handleFlash);
    registerRoute(s_ctrlServer, "/api/settings",     HTTP_GET,  handleGetSettings);
    registerRoute(s_ctrlServer, "/api/settings",     HTTP_POST, handlePostSettings);
    registerRoute(s_ctrlServer, "/api/time",         HTTP_POST, handleTime);
    registerRoute(s_ctrlServer, "/api/sd/remount",   HTTP_POST, handleSdRemount);
    registerRoute(s_ctrlServer, "/api/reboot",       HTTP_POST, handleReboot);

    httpd_config_t streamCfg = HTTPD_DEFAULT_CONFIG();
    streamCfg.server_port       = STREAM_PORT;
    streamCfg.ctrl_port         = 32769;
    streamCfg.max_uri_handlers  = 4;
    streamCfg.max_open_sockets  = 4;
    streamCfg.stack_size        = 6144;
    streamCfg.lru_purge_enable  = true;
    streamCfg.core_id           = 0;
    streamCfg.send_wait_timeout = 5;

    if (httpd_start(&s_streamServer, &streamCfg) != ESP_OK) {
        Serial.println("[HTTP] ERROR: failed to start stream server on :81");
        httpd_stop(s_ctrlServer);
        s_ctrlServer = nullptr;
        return false;
    }

    registerRoute(s_streamServer, "/stream", HTTP_GET, handleStream);
    registerRoute(s_streamServer, "/play",   HTTP_GET, handlePlay);

    Serial.printf("[HTTP] Control server listening on :%u, Stream server on :%u\n",
                  HTTP_PORT, STREAM_PORT);
    return true;
}

void webServerStop() {
    if (s_streamServer) {
        httpd_stop(s_streamServer);
        s_streamServer = nullptr;
    }
    if (s_ctrlServer) {
        httpd_stop(s_ctrlServer);
        s_ctrlServer = nullptr;
    }
}
