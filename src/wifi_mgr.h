#pragma once

#include <Arduino.h>

void wifiInit();
bool wifiConnectSta(const char* ssid, const char* pass);

String wifiGetApIp();
String wifiGetStaIp();
bool wifiIsStaConnected();
int wifiApClientCount();
int wifiStaRssi();
