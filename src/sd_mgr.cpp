#include "sd_mgr.h"
#include "config.h"
#include "settings.h"
#include <SD_MMC.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>

static SemaphoreHandle_t s_sdMutex = nullptr;
static bool s_mounted = false;
static char s_lastError[96] = "";

static void ensureMutex() {
    if (!s_sdMutex) {
        s_sdMutex = xSemaphoreCreateRecursiveMutex();
    }
}

void sdLock() {
    ensureMutex();
    if (s_sdMutex) {
        xSemaphoreTakeRecursive(s_sdMutex, portMAX_DELAY);
    }
}

void sdUnlock() {
    if (s_sdMutex) {
        xSemaphoreGiveRecursive(s_sdMutex);
    }
}

static void restoreFlashLedPin() {
    pinMode(FLASH_LED_PIN, OUTPUT);
    digitalWrite(FLASH_LED_PIN, getSettings().flashLed ? HIGH : LOW);
}

static bool parseSequenceNumber(const char* name, uint32_t& seq, bool& locked) {
    if (!name) return false;
    if (strncmp(name, "REC_", 4) == 0) {
        locked = false;
        name += 4;
    } else if (strncmp(name, "LOCK_", 5) == 0) {
        locked = true;
        name += 5;
    } else {
        return false;
    }
    if (!isdigit(static_cast<unsigned char>(*name))) return false;
    uint32_t val = 0;
    while (isdigit(static_cast<unsigned char>(*name))) {
        val = val * 10U + static_cast<uint32_t>(*name - '0');
        name++;
    }
    seq = val;
    return true;
}

bool sdInit() {
    ensureMutex();
    sdLock();

    s_mounted = false;
    s_lastError[0] = '\0';

    // AI-Thinker ESP32-CAM MUST use 1-bit mode so GPIO4 (flash LED) is not pulsed
    bool ok = SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_DEFAULT, 5);
    if (!ok) {
        SD_MMC.end();
        delay(50);
        ok = SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_PROBING, 5);
    }
    restoreFlashLedPin();

    if (!ok) {
        strlcpy(s_lastError, "SD card mount failed (no card or init error)", sizeof(s_lastError));
        Serial.printf("[SD] %s\n", s_lastError);
        sdUnlock();
        return false;
    }

    uint8_t cardType = SD_MMC.cardType();
    if (cardType == CARD_NONE) {
        strlcpy(s_lastError, "No SD card detected", sizeof(s_lastError));
        Serial.printf("[SD] %s\n", s_lastError);
        SD_MMC.end();
        restoreFlashLedPin();
        sdUnlock();
        return false;
    }

    if (!SD_MMC.exists(RECORD_DIR)) {
        if (!SD_MMC.mkdir(RECORD_DIR)) {
            strlcpy(s_lastError, "Failed to create /dashcam directory", sizeof(s_lastError));
            Serial.printf("[SD] ERROR: %s\n", s_lastError);
            SD_MMC.end();
            restoreFlashLedPin();
            sdUnlock();
            return false;
        }
    }

    s_mounted = true;
    Serial.printf("[SD] Mounted (%s, 1-bit): total=%llu MB, used=%llu MB, free=%llu MB\n",
                  sdCardTypeName(),
                  (unsigned long long)(sdTotalBytes() / (1024ULL * 1024ULL)),
                  (unsigned long long)(sdUsedBytes() / (1024ULL * 1024ULL)),
                  (unsigned long long)(sdFreeBytes() / (1024ULL * 1024ULL)));

    sdUnlock();
    return true;
}

bool sdRemount() {
    sdLock();
    if (s_mounted) {
        SD_MMC.end();
        s_mounted = false;
        delay(50);
    }
    bool ok = sdInit();
    sdUnlock();
    return ok;
}

void sdUnmount() {
    sdLock();
    if (s_mounted) {
        SD_MMC.end();
        s_mounted = false;
    }
    restoreFlashLedPin();
    sdUnlock();
}

bool sdIsMounted() {
    return s_mounted;
}

const char* sdCardTypeName() {
    if (!s_mounted) return "NONE";
    switch (SD_MMC.cardType()) {
        case CARD_MMC:  return "MMC";
        case CARD_SD:   return "SDSC";
        case CARD_SDHC: return "SDHC/SDXC";
        default:        return "NONE";
    }
}

const char* sdGetLastError() {
    return s_lastError;
}

uint64_t sdTotalBytes() {
    if (!s_mounted) return 0;
    sdLock();
    uint64_t v = SD_MMC.totalBytes();
    sdUnlock();
    return v;
}

uint64_t sdUsedBytes() {
    if (!s_mounted) return 0;
    sdLock();
    uint64_t v = SD_MMC.usedBytes();
    sdUnlock();
    return v;
}

uint64_t sdFreeBytes() {
    if (!s_mounted) return 0;
    sdLock();
    uint64_t total = SD_MMC.totalBytes();
    uint64_t used  = SD_MMC.usedBytes();
    sdUnlock();
    return total > used ? (total - used) : 0;
}

bool sdValidateFilename(const char* name) {
    if (!name) return false;
    size_t len = strlen(name);
    if (len < 5 || len > 64) return false;
    if (strcmp(name + len - 4, ".avi") != 0) return false;
    if (strstr(name, "..") != nullptr) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = static_cast<unsigned char>(name[i]);
        if (c == '/' || c == '\\') return false;
        if (!(isalnum(c) || c == '_' || c == '-' || c == '.')) return false;
    }
    return true;
}

String sdFullPath(const char* filename) {
    String p(RECORD_DIR);
    p += '/';
    p += filename;
    return p;
}

uint32_t sdNextSequenceNumber() {
    if (!s_mounted) return 1;
    std::vector<SdFileInfo> files;
    sdListFiles(files, false);
    uint32_t maxSeq = 0;
    for (const auto& f : files) {
        if (f.seq > maxSeq) maxSeq = f.seq;
    }
    return maxSeq + 1;
}

String sdMakeFilename(uint32_t seq, bool locked) {
    char buf[48];
    time_t now = time(nullptr);
    const char* prefix = locked ? "LOCK" : "REC";
    if (now > 1700000000) {
        struct tm tmInfo;
        localtime_r(&now, &tmInfo);
        snprintf(buf, sizeof(buf), "%s_%06lu_%04d%02d%02d_%02d%02d%02d.avi",
                 prefix, (unsigned long)seq,
                 tmInfo.tm_year + 1900, tmInfo.tm_mon + 1, tmInfo.tm_mday,
                 tmInfo.tm_hour, tmInfo.tm_min, tmInfo.tm_sec);
    } else {
        snprintf(buf, sizeof(buf), "%s_%06lu.avi", prefix, (unsigned long)seq);
    }
    return String(buf);
}

bool sdListFiles(std::vector<SdFileInfo>& out, bool newestFirst) {
    out.clear();
    if (!s_mounted) return false;

    sdLock();
    File dir = SD_MMC.open(RECORD_DIR);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        sdUnlock();
        return false;
    }

    File entry = dir.openNextFile();
    while (entry) {
        if (!entry.isDirectory()) {
            const char* rawName = entry.name();
            const char* slash = strrchr(rawName, '/');
            const char* base = slash ? (slash + 1) : rawName;
            if (sdValidateFilename(base)) {
                SdFileInfo info;
                info.name = base;
                info.size = entry.size();
                info.locked = false;
                info.seq = 0;
                parseSequenceNumber(base, info.seq, info.locked);
                if (strncmp(base, "LOCK_", 5) == 0) info.locked = true;
                out.push_back(info);
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
    sdUnlock();

    std::sort(out.begin(), out.end(), [newestFirst](const SdFileInfo& a, const SdFileInfo& b) {
        if (a.seq != b.seq) {
            return newestFirst ? (a.seq > b.seq) : (a.seq < b.seq);
        }
        return newestFirst ? (a.name > b.name) : (a.name < b.name);
    });

    return true;
}

bool sdDeleteFile(const char* name, const char* activeFileName) {
    if (!s_mounted || !sdValidateFilename(name)) return false;
    if (activeFileName && strcmp(name, activeFileName) == 0) {
        return false;
    }
    String path = sdFullPath(name);
    sdLock();
    bool ok = SD_MMC.exists(path) && SD_MMC.remove(path);
    sdUnlock();
    return ok;
}

bool sdSetFileLocked(const char* name, bool lock, const char* activeFileName, String& newName) {
    if (!s_mounted || !sdValidateFilename(name)) return false;
    if (activeFileName && strcmp(name, activeFileName) == 0) {
        return false;
    }

    String target;
    if (lock) {
        if (strncmp(name, "LOCK_", 5) == 0) {
            newName = name;
            return true;
        }
        if (strncmp(name, "REC_", 4) == 0) {
            target = String("LOCK_") + (name + 4);
        } else {
            target = String("LOCK_") + name;
        }
    } else {
        if (strncmp(name, "REC_", 4) == 0) {
            newName = name;
            return true;
        }
        if (strncmp(name, "LOCK_", 5) == 0) {
            target = String("REC_") + (name + 5);
        } else {
            target = String("REC_") + name;
        }
    }

    if (!sdValidateFilename(target.c_str())) return false;

    String oldPath = sdFullPath(name);
    String newPath = sdFullPath(target.c_str());

    sdLock();
    bool ok = false;
    if (SD_MMC.exists(oldPath) && !SD_MMC.exists(newPath)) {
        ok = SD_MMC.rename(oldPath, newPath);
    }
    sdUnlock();

    if (ok) {
        newName = target;
    }
    return ok;
}

bool sdEnsureFreeSpace(uint64_t minFreeBytes, const char* activeFileName) {
    if (!s_mounted) return false;

    if (minFreeBytes == 0) {
        uint64_t total = sdTotalBytes();
        uint64_t tenPct = total / 10ULL;
        uint64_t floor150M = 150ULL * 1024ULL * 1024ULL;
        minFreeBytes = (tenPct > floor150M) ? tenPct : floor150M;
        uint64_t quarter = total / 4ULL;
        if (quarter > 0 && minFreeBytes > quarter) {
            minFreeBytes = quarter;
        }
    }

    sdLock();
    uint64_t freeNow = sdFreeBytes();
    if (freeNow >= minFreeBytes) {
        sdUnlock();
        return true;
    }

    std::vector<SdFileInfo> files;
    sdListFiles(files, false); // oldest first

    for (const auto& f : files) {
        if (f.locked) continue;
        if (activeFileName && f.name.equals(activeFileName)) continue;

        String path = sdFullPath(f.name.c_str());
        if (SD_MMC.remove(path)) {
            Serial.printf("[SD] Loop cleanup deleted %s (%u bytes)\n",
                          f.name.c_str(), (unsigned)f.size);
        }
        freeNow = sdFreeBytes();
        if (freeNow >= minFreeBytes) {
            sdUnlock();
            return true;
        }
    }

    bool enough = sdFreeBytes() >= minFreeBytes;
    sdUnlock();
    return enough;
}
