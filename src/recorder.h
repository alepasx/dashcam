#pragma once

#include <Arduino.h>

struct RecorderStatus {
    bool     recording;
    bool     lockedCurrent;
    String   activeFile;
    uint32_t segmentFrames;
    uint32_t segmentBytes;
    uint32_t segmentElapsedSec;
    float    actualFps;
    uint32_t totalFramesRecorded;
    uint32_t segmentsCompleted;
    String   lastError;
};

bool recorderStartTask();
bool recorderCopyLatestFrame(uint8_t* dst, size_t dstCap, size_t& outLen,
                             uint32_t& inOutSeq, uint32_t timeoutMs);

void recorderRequestStart();
void recorderRequestStop();
void recorderRequestSplit();
void recorderRequestLockCurrent();
void recorderNotifySettingsChanged(bool resolutionChanged);
bool recorderStopAndWait(uint32_t timeoutMs);

void recorderGetStatus(RecorderStatus& out);
String recorderGetActiveFilename();
