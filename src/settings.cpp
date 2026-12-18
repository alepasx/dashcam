#include "settings.h"
#include <Preferences.h>
#include <cstring>

static DashcamSettings g_settings;
static constexpr const char* NVS_NAMESPACE = "dashcam";

static void setDefaults(DashcamSettings& s) {
    memset(&s, 0, sizeof(s));
    s.frameSize       = FRAMESIZE_SVGA;
    s.jpegQuality     = 12;
    s.targetFps       = 12;
    s.clipDurationSec = 60;
    s.vflip           = false;
    s.hmirror         = false;
    s.autoRecord      = true;
    s.loopRecord      = true;
    s.flashLed        = false;
    strlcpy(s.apSsid, DEFAULT_AP_SSID, sizeof(s.apSsid));
    strlcpy(s.apPass, DEFAULT_AP_PASS, sizeof(s.apPass));
    s.staSsid[0] = '\0';
    s.staPass[0] = '\0';
}

static bool isAllowedFrameSize(uint8_t fs) {
    return fs == FRAMESIZE_QVGA ||
           fs == FRAMESIZE_VGA  ||
           fs == FRAMESIZE_SVGA ||
           fs == FRAMESIZE_XGA  ||
           fs == FRAMESIZE_HD;
}

void settingsValidate(DashcamSettings& s) {
    if (!isAllowedFrameSize(s.frameSize)) {
        s.frameSize = FRAMESIZE_SVGA;
    }
    if (s.jpegQuality < 10) s.jpegQuality = 10;
    if (s.jpegQuality > 40) s.jpegQuality = 40;

    if (s.targetFps < 1)  s.targetFps = 1;
    if (s.targetFps > 25) s.targetFps = 25;

    if (s.clipDurationSec < 15)  s.clipDurationSec = 15;
    if (s.clipDurationSec > 600) s.clipDurationSec = 600;

    s.apSsid[sizeof(s.apSsid) - 1]   = '\0';
    s.apPass[sizeof(s.apPass) - 1]   = '\0';
    s.staSsid[sizeof(s.staSsid) - 1] = '\0';
    s.staPass[sizeof(s.staPass) - 1] = '\0';

    if (strlen(s.apSsid) == 0) {
        strlcpy(s.apSsid, DEFAULT_AP_SSID, sizeof(s.apSsid));
    }
    size_t passLen = strlen(s.apPass);
    if (passLen != 0 && passLen < 8) {
        strlcpy(s.apPass, DEFAULT_AP_PASS, sizeof(s.apPass));
    }
}

void settingsLoad() {
    setDefaults(g_settings);

    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        Serial.println("[SETTINGS] NVS not initialized yet, using defaults");
        return;
    }

    g_settings.frameSize       = prefs.getUChar("frameSize", g_settings.frameSize);
    g_settings.jpegQuality     = prefs.getUChar("jpegQual", g_settings.jpegQuality);
    g_settings.targetFps       = prefs.getUChar("targetFps", g_settings.targetFps);
    g_settings.clipDurationSec = prefs.getUShort("clipSec", g_settings.clipDurationSec);
    g_settings.vflip           = prefs.getBool("vflip", g_settings.vflip);
    g_settings.hmirror         = prefs.getBool("hmirror", g_settings.hmirror);
    g_settings.autoRecord      = prefs.getBool("autoRec", g_settings.autoRecord);
    g_settings.loopRecord      = prefs.getBool("loopRec", g_settings.loopRecord);
    // Keep flashLed defaulting to false on boot unless user explicitly saved or kept it off
    g_settings.flashLed        = prefs.getBool("flashLed", false);

    String apSsid  = prefs.getString("apSsid", DEFAULT_AP_SSID);
    String apPass  = prefs.getString("apPass", DEFAULT_AP_PASS);
    String staSsid = prefs.getString("staSsid", "");
    String staPass = prefs.getString("staPass", "");

    strlcpy(g_settings.apSsid, apSsid.c_str(), sizeof(g_settings.apSsid));
    strlcpy(g_settings.apPass, apPass.c_str(), sizeof(g_settings.apPass));
    strlcpy(g_settings.staSsid, staSsid.c_str(), sizeof(g_settings.staSsid));
    strlcpy(g_settings.staPass, staPass.c_str(), sizeof(g_settings.staPass));

    prefs.end();
    settingsValidate(g_settings);
}

void settingsSave() {
    settingsValidate(g_settings);

    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        Serial.println("[SETTINGS] ERROR: failed to open NVS for writing");
        return;
    }

    prefs.putUChar("frameSize", g_settings.frameSize);
    prefs.putUChar("jpegQual", g_settings.jpegQuality);
    prefs.putUChar("targetFps", g_settings.targetFps);
    prefs.putUShort("clipSec", g_settings.clipDurationSec);
    prefs.putBool("vflip", g_settings.vflip);
    prefs.putBool("hmirror", g_settings.hmirror);
    prefs.putBool("autoRec", g_settings.autoRecord);
    prefs.putBool("loopRec", g_settings.loopRecord);
    prefs.putBool("flashLed", g_settings.flashLed);
    prefs.putString("apSsid", g_settings.apSsid);
    prefs.putString("apPass", g_settings.apPass);
    prefs.putString("staSsid", g_settings.staSsid);
    prefs.putString("staPass", g_settings.staPass);

    prefs.end();
}

void settingsReset() {
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
    setDefaults(g_settings);
    settingsSave();
}

DashcamSettings& getSettings() {
    return g_settings;
}
