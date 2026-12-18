#pragma once

#include <Arduino.h>
#include <vector>

struct SdFileInfo {
    String   name;
    size_t   size;
    bool     locked;
    uint32_t seq;
};

bool sdInit();
bool sdRemount();
void sdUnmount();
bool sdIsMounted();

void sdLock();
void sdUnlock();

const char* sdCardTypeName();
const char* sdGetLastError();
uint64_t sdTotalBytes();
uint64_t sdUsedBytes();
uint64_t sdFreeBytes();

bool sdValidateFilename(const char* name);
uint32_t sdNextSequenceNumber();
String sdMakeFilename(uint32_t seq, bool locked);
String sdFullPath(const char* filename);

bool sdListFiles(std::vector<SdFileInfo>& out, bool newestFirst = true);
bool sdDeleteFile(const char* name, const char* activeFileName);
bool sdSetFileLocked(const char* name, bool lock, const char* activeFileName, String& newName);
bool sdEnsureFreeSpace(uint64_t minFreeBytes, const char* activeFileName);
