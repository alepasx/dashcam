<img src="assets/icon.svg" width="64" height="64" alt="">

# ESP32-CAM Wi-Fi Dashcam

Firmware for the **AI-Thinker ESP32-CAM** (`ESP32-D0WD-V3` / `ESP32-S` module) that turns the board into a Wi-Fi dashcam with continuous segmented MJPEG `.avi` recording onto a microSD card, live browser viewing, recorded clip playback/download, and serial diagnostics.

## Features

- **SD Card Loop Recording**: Writes standards-compliant RIFF MJPEG `.avi` segments (`REC_000001.avi`, or timestamped once browser syncs clock) with periodic 10-second header checkpoints and `idx1` seek index on close.
- **Clip Protection & Loop Cleanup**: Lock important clips (`LOCK_000001.avi`) so loop recording automatically deletes only the oldest unlocked `REC_*.avi` files when SD free space drops below threshold.
- **Dual HTTP Server & Offline Web UI**:
  - Control UI & REST API on **port 80** (`http://192.168.4.1/` or `http://dashcam.local/`)
  - Low-latency MJPEG live stream (`:81/stream`) and recorded clip playback (`:81/play?file=...`) on **port 81**
- **Resilient Boot**: Continues serving Wi-Fi, Web UI, and Serial diagnostics even if the camera sensor or microSD card is absent, with SCCB I2C probing on camera error.
- **1-Bit SD_MMC**: Uses 1-bit SD mode so GPIO4 (flash LED) stays off during SD writes.

## AI-Thinker ESP32-CAM Pinout

| Signal | GPIO | Notes |
| --- | --- | --- |
| PWDN | 32 | Active HIGH power down |
| RESET | -1 | Not connected |
| XCLK | 0 | 20 MHz (10 MHz fallback) |
| SIOD / SIOC | 26 / 27 | SCCB I2C |
| Y9..Y2 | 35, 34, 39, 36, 21, 19, 18, 5 | Camera data bus |
| VSYNC / HREF / PCLK | 25 / 23 / 22 | Camera sync |
| Flash LED | 4 | Active HIGH (kept LOW by default) |
| Status LED | 33 | Active LOW (500ms blink = REC, 150ms = HW error) |
| MicroSD | 1-bit SD_MMC | CLK=14, CMD=15, D0=2 |

## Default Wi-Fi & URLs

- **AP SSID**: `ESP32-Dashcam`
- **AP Password**: `dashcam1234`
- **Web UI**: `http://192.168.4.1/` (or `http://dashcam.local/`)
- **Live MJPEG Stream**: `http://192.168.4.1:81/stream`
- **Optional STA mode**: Configure your router SSID/password in the Web UI Settings or via Serial CLI (`wifi <ssid> <pass>`).

## Build & Upload (PlatformIO)

```bash
# Build firmware
pio run

# Flash over serial (/dev/ttyUSB0)
pio run -t upload --upload-port /dev/ttyUSB0

# Open serial monitor (115200 baud)
pio device monitor --port /dev/ttyUSB0 --baud 115200
```

## Serial CLI Commands (`115200` baud)

- `help` — list commands
- `status` — show camera, SD, recorder, Wi-Fi, and memory status
- `files` — list `.avi` recordings in `/dashcam`
- `start` / `stop` / `split` / `lock` — control recording
- `flash on` / `flash off` — toggle GPIO4 flash LED
- `wifi <ssid> <pass>` / `wifi clear` — configure or clear STA Wi-Fi
- `remount` — remount microSD card
- `diag` — print chip, PSRAM, camera/SCCB, and SD diagnostics
- `reboot` — cleanly finalize active `.avi` and restart
