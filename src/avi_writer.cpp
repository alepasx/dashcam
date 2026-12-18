#include "avi_writer.h"
#include "config.h"
#include "sd_mgr.h"
#include <SD_MMC.h>
#include <cstring>

static constexpr uint32_t AVI_HEADER_SIZE   = 224;
static constexpr uint32_t AVIF_HASINDEX     = 0x00000010;
static constexpr uint32_t AVIIF_KEYFRAME    = 0x00000010;

static void putLe16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

static void putLe32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

static void putFourCC(uint8_t* p, const char* cc) {
    p[0] = static_cast<uint8_t>(cc[0]);
    p[1] = static_cast<uint8_t>(cc[1]);
    p[2] = static_cast<uint8_t>(cc[2]);
    p[3] = static_cast<uint8_t>(cc[3]);
}

AviWriter::AviWriter()
    : _index(nullptr),
      _maxIndexFrames(0),
      _isOpen(false),
      _width(0),
      _height(0),
      _targetFps(12),
      _frameCount(0),
      _moviDataBytes(0),
      _maxFrameSize(0),
      _startMs(0),
      _lastCheckpointMs(0) {}

AviWriter::~AviWriter() {
    abort();
    if (_index) {
        free(_index);
        _index = nullptr;
    }
}

bool AviWriter::init() {
    if (_index) return true;

    if (psramFound()) {
        _maxIndexFrames = AVI_MAX_INDEX_FRAMES;
        _index = static_cast<AviIndexEntry*>(
            ps_malloc(_maxIndexFrames * sizeof(AviIndexEntry)));
    }
    if (!_index) {
        _maxIndexFrames = 1500;
        _index = static_cast<AviIndexEntry*>(
            malloc(_maxIndexFrames * sizeof(AviIndexEntry)));
    }
    if (!_index) {
        _maxIndexFrames = 0;
        Serial.println("[AVI] ERROR: failed to allocate index buffer");
        return false;
    }
    return true;
}

bool AviWriter::writeHeader(bool withIndex, uint32_t idxBytes) {
    uint8_t hdr[AVI_HEADER_SIZE];
    memset(hdr, 0, sizeof(hdr));

    uint32_t durationMs = elapsedMs();
    if (durationMs == 0) durationMs = 1;

    uint32_t usecPerFrame;
    uint32_t rate;
    uint32_t maxBytesPerSec;

    if (_frameCount > 0) {
        usecPerFrame = static_cast<uint32_t>(
            (static_cast<uint64_t>(durationMs) * 1000ULL) / _frameCount);
        if (usecPerFrame == 0) usecPerFrame = 1000;
        rate = static_cast<uint32_t>(
            (static_cast<uint64_t>(_frameCount) * 1000000ULL) / durationMs);
        if (rate == 0) rate = static_cast<uint32_t>(_targetFps) * 1000U;
        maxBytesPerSec = static_cast<uint32_t>(
            (static_cast<uint64_t>(_moviDataBytes) * 1000ULL) / durationMs);
    } else {
        usecPerFrame = 1000000U / (_targetFps > 0 ? _targetFps : 12);
        rate = static_cast<uint32_t>(_targetFps > 0 ? _targetFps : 12) * 1000U;
        maxBytesPerSec = 500000U;
    }

    uint32_t suggestedBuf = _maxFrameSize > 0 ? _maxFrameSize : 65536U;
    uint32_t moviSize = 4U + _moviDataBytes;
    uint32_t riffSize = 216U + _moviDataBytes + (withIndex ? (8U + idxBytes) : 0U);

    // 0..11: RIFF header
    putFourCC(hdr + 0, "RIFF");
    putLe32(hdr + 4, riffSize);
    putFourCC(hdr + 8, "AVI ");

    // 12..23: LIST hdrl
    putFourCC(hdr + 12, "LIST");
    putLe32(hdr + 16, 192U);
    putFourCC(hdr + 20, "hdrl");

    // 24..87: avih (8 + 56 bytes)
    putFourCC(hdr + 24, "avih");
    putLe32(hdr + 28, 56U);
    putLe32(hdr + 32, usecPerFrame);
    putLe32(hdr + 36, maxBytesPerSec);
    putLe32(hdr + 40, 0U); // dwPaddingGranularity
    putLe32(hdr + 44, withIndex ? AVIF_HASINDEX : 0U);
    putLe32(hdr + 48, _frameCount);
    putLe32(hdr + 52, 0U); // dwInitialFrames
    putLe32(hdr + 56, 1U); // dwStreams
    putLe32(hdr + 60, suggestedBuf);
    putLe32(hdr + 64, _width);
    putLe32(hdr + 68, _height);
    // 72..87: dwReserved[4] already 0

    // 88..99: LIST strl
    putFourCC(hdr + 88, "LIST");
    putLe32(hdr + 92, 116U);
    putFourCC(hdr + 96, "strl");

    // 100..163: strh (8 + 56 bytes)
    putFourCC(hdr + 100, "strh");
    putLe32(hdr + 104, 56U);
    putFourCC(hdr + 108, "vids");
    putFourCC(hdr + 112, "MJPG");
    putLe32(hdr + 116, 0U);          // dwFlags
    putLe16(hdr + 120, 0U);          // wPriority
    putLe16(hdr + 122, 0U);          // wLanguage
    putLe32(hdr + 124, 0U);          // dwInitialFrames
    putLe32(hdr + 128, 1000U);       // dwScale
    putLe32(hdr + 132, rate);        // dwRate
    putLe32(hdr + 136, 0U);          // dwStart
    putLe32(hdr + 140, _frameCount); // dwLength
    putLe32(hdr + 144, suggestedBuf);
    putLe32(hdr + 148, 0xFFFFFFFFU); // dwQuality
    putLe32(hdr + 152, 0U);          // dwSampleSize
    putLe16(hdr + 156, 0U);          // rcFrame.left
    putLe16(hdr + 158, 0U);          // rcFrame.top
    putLe16(hdr + 160, _width);      // rcFrame.right
    putLe16(hdr + 162, _height);     // rcFrame.bottom

    // 164..211: strf (8 + 40 bytes BITMAPINFOHEADER)
    putFourCC(hdr + 164, "strf");
    putLe32(hdr + 168, 40U);
    putLe32(hdr + 172, 40U); // biSize
    putLe32(hdr + 176, _width);
    putLe32(hdr + 180, _height);
    putLe16(hdr + 184, 1U);  // biPlanes
    putLe16(hdr + 186, 24U); // biBitCount
    putFourCC(hdr + 188, "MJPG");
    putLe32(hdr + 192, static_cast<uint32_t>(_width) * static_cast<uint32_t>(_height) * 3U);
    // 196..211: biXPelsPerMeter, biYPelsPerMeter, biClrUsed, biClrImportant = 0

    // 212..223: LIST movi
    putFourCC(hdr + 212, "LIST");
    putLe32(hdr + 216, moviSize);
    putFourCC(hdr + 220, "movi");

    size_t written = _file.write(hdr, sizeof(hdr));
    return written == sizeof(hdr);
}

bool AviWriter::open(const char* path, uint16_t width, uint16_t height, uint8_t targetFps) {
    if (!init()) return false;
    if (_isOpen) close();
    if (!sdIsMounted() || !path) return false;

    sdLock();
    _file = SD_MMC.open(path, FILE_WRITE);
    if (!_file) {
        sdUnlock();
        return false;
    }

    _width            = width;
    _height           = height;
    _targetFps        = targetFps;
    _frameCount       = 0;
    _moviDataBytes    = 0;
    _maxFrameSize     = 0;
    _startMs          = millis();
    _lastCheckpointMs = _startMs;

    if (!writeHeader(false, 0)) {
        _file.close();
        sdUnlock();
        return false;
    }

    _file.flush();
    _isOpen = true;
    sdUnlock();
    return true;
}

bool AviWriter::writeFrame(const uint8_t* jpeg, size_t len) {
    if (!_isOpen || !jpeg || len == 0) return false;
    if (_frameCount >= _maxIndexFrames) return false;

    uint8_t chunkHdr[8];
    putFourCC(chunkHdr, "00dc");
    putLe32(chunkHdr + 4, static_cast<uint32_t>(len));

    uint32_t pad = static_cast<uint32_t>(len & 1U);
    static const uint8_t zeroPad = 0;

    sdLock();
    bool ok = true;
    if (_file.write(chunkHdr, 8) != 8) ok = false;
    if (ok && _file.write(jpeg, len) != len) ok = false;
    if (ok && pad && _file.write(&zeroPad, 1) != 1) ok = false;

    if (!ok) {
        sdUnlock();
        return false;
    }

    _index[_frameCount].offset = 4U + _moviDataBytes;
    _index[_frameCount].size   = static_cast<uint32_t>(len);
    _moviDataBytes += 8U + static_cast<uint32_t>(len) + pad;
    _frameCount++;
    if (len > _maxFrameSize) {
        _maxFrameSize = static_cast<uint32_t>(len);
    }

    uint32_t now = millis();
    if (now - _lastCheckpointMs >= AVI_CHECKPOINT_INTERVAL_MS) {
        _lastCheckpointMs = now;
        checkpoint();
    }

    sdUnlock();
    return true;
}

bool AviWriter::checkpoint() {
    if (!_isOpen) return false;

    sdLock();
    size_t pos = _file.position();
    bool ok = _file.seek(0) && writeHeader(false, 0);
    _file.seek(pos);
    _file.flush();
    sdUnlock();
    return ok;
}

bool AviWriter::close() {
    if (!_isOpen) return true;

    sdLock();
    uint32_t idxBytes = _frameCount * 16U;

    uint8_t idxHdr[8];
    putFourCC(idxHdr, "idx1");
    putLe32(idxHdr + 4, idxBytes);

    bool ok = (_file.write(idxHdr, 8) == 8);
    if (ok && _frameCount > 0) {
        // Batch 64 index entries (1024 bytes) per write for speed
        uint8_t batch[64 * 16];
        uint32_t i = 0;
        while (i < _frameCount && ok) {
            uint32_t chunk = _frameCount - i;
            if (chunk > 64U) chunk = 64U;
            for (uint32_t j = 0; j < chunk; j++) {
                uint8_t* p = batch + (j * 16U);
                putFourCC(p + 0, "00dc");
                putLe32(p + 4, AVIIF_KEYFRAME);
                putLe32(p + 8, _index[i + j].offset);
                putLe32(p + 12, _index[i + j].size);
            }
            size_t need = chunk * 16U;
            if (_file.write(batch, need) != need) {
                ok = false;
            }
            i += chunk;
        }
    }

    if (ok) {
        ok = _file.seek(0) && writeHeader(true, idxBytes);
    }

    _file.flush();
    _file.close();
    _isOpen = false;
    sdUnlock();
    return ok;
}

void AviWriter::abort() {
    if (!_isOpen) return;
    sdLock();
    _file.close();
    _isOpen = false;
    sdUnlock();
}

uint32_t AviWriter::elapsedMs() const {
    if (_startMs == 0) return 0;
    return millis() - _startMs;
}

float AviWriter::currentFps() const {
    uint32_t ms = elapsedMs();
    if (ms < 250 || _frameCount == 0) return 0.0f;
    return (static_cast<float>(_frameCount) * 1000.0f) / static_cast<float>(ms);
}
