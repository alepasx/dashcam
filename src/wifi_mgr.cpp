#include "wifi_mgr.h"
#include "config.h"
#include "settings.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <cstring>

static bool startStaConnect(const char* ssid, const char* pass, uint32_t timeoutMs) {
    if (!ssid || strlen(ssid) == 0) return false;
    Serial.printf("[WIFI] Connecting STA to '%s'...\n", ssid);
    WiFi.begin(ssid, (pass && strlen(pass) > 0) ? pass : nullptr);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
        delay(250);
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[WIFI] STA connected! IP=%s RSSI=%d dBm\n",
                      WiFi.localIP().toString().c_str(), WiFi.RSSI());
        return true;
    }

    Serial.println("[WIFI] STA connection timed out (AP remains active)");
    return false;
}

void wifiInit() {
    const DashcamSettings& cfg = getSettings();

    WiFi.persistent(false);
    WiFi.setSleep(false);

    bool hasSta = (strlen(cfg.staSsid) > 0);
    WiFi.mode(hasSta ? WIFI_AP_STA : WIFI_AP);

    const char* apPass = (strlen(cfg.apPass) >= 8) ? cfg.apPass : nullptr;
    bool apOk = WiFi.softAP(cfg.apSsid, apPass, 6, 0, 4);
    WiFi.setTxPower(WIFI_POWER_17dBm);

    Serial.printf("[WIFI] SoftAP '%s' %s | IP=%s | Pass=%s\n",
                  cfg.apSsid,
                  apOk ? "started" : "FAILED",
                  WiFi.softAPIP().toString().c_str(),
                  apPass ? cfg.apPass : "<open>");

    if (hasSta) {
        startStaConnect(cfg.staSsid, cfg.staPass, 8000);
    }

    if (MDNS.begin(MDNS_HOST)) {
        MDNS.addService("http", "tcp", HTTP_PORT);
        Serial.printf("[WIFI] mDNS started: http://%s.local/\n", MDNS_HOST);
    } else {
        Serial.println("[WIFI] mDNS start failed");
    }
}

bool wifiConnectSta(const char* ssid, const char* pass) {
    DashcamSettings& cfg = getSettings();
    strlcpy(cfg.staSsid, ssid ? ssid : "", sizeof(cfg.staSsid));
    strlcpy(cfg.staPass, pass ? pass : "", sizeof(cfg.staPass));
    settingsSave();

    if (!ssid || strlen(ssid) == 0) {
        WiFi.disconnect(false, false);
        WiFi.mode(WIFI_AP);
        Serial.println("[WIFI] STA cleared, AP-only mode");
        return false;
    }

    if (WiFi.getMode() != WIFI_AP_STA) {
        WiFi.mode(WIFI_AP_STA);
    }
    return startStaConnect(cfg.staSsid, cfg.staPass, 8000);
}

String wifiGetApIp() {
    return WiFi.softAPIP().toString();
}

String wifiGetStaIp() {
    if (WiFi.status() == WL_CONNECTED) {
        return WiFi.localIP().toString();
    }
    return "";
}

bool wifiIsStaConnected() {
    return WiFi.status() == WL_CONNECTED;
}

int wifiApClientCount() {
    return WiFi.softAPgetStationNum();
}

int wifiStaRssi() {
    if (WiFi.status() == WL_CONNECTED) {
        return WiFi.RSSI();
    }
    return 0;
}
