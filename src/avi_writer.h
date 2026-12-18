#pragma once

#include <Arduino.h>
#include <FS.h>

struct AviIndexEntry {
    uint32_t offset;
    uint32_t size;
};

class AviWriter {
public:
    AviWriter();
    ~AviWriter();

    bool init();
    bool open(const char* path, uint16_t width, uint16_t height, uint8_t targetFps);
    bool writeFrame(const uint8_t* jpeg, size_t len);
    bool checkpoint();
    bool close();
    void abort();

    bool isOpen() const { return _isOpen; }
    bool isFull() const { return _frameCount >= _maxIndexFrames; }
    uint32_t frameCount() const { return _frameCount; }
    uint32_t bytesWritten() const { return 224U + _moviDataBytes; }
    uint32_t elapsedMs() const;
    float currentFps() const;

private:
    bool writeHeader(bool withIndex, uint32_t idxBytes);

    File           _file;
    AviIndexEntry* _index;
    uint32_t       _maxIndexFrames;
    bool           _isOpen;
    uint16_t       _width;
    uint16_t       _height;
    uint8_t        _targetFps;
    uint32_t       _frameCount;
    uint32_t       _moviDataBytes;
    uint32_t       _maxFrameSize;
    uint32_t       _startMs;
    uint32_t       _lastCheckpointMs;
};
