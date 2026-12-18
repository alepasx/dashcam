#pragma once

#include <Arduino.h>
#include "esp_err.h"
#include "config.h"

bool cameraInit();
bool cameraIsReady();
const char* cameraGetModelName();
const char* cameraGetLastError();
esp_err_t cameraGetLastErrCode();
const char* cameraGetSccbFound();

bool cameraApplySettings(const DashcamSettings& s);
const char* cameraFrameSizeName(uint8_t frameSize);
void cameraFrameSizeDimensions(uint8_t frameSize, uint16_t& w, uint16_t& h);
