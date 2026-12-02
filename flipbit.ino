/*
 * FlipBit — Minimalist Dot-Matrix & 16-Bit Desk Timer for M5Stack Core2
 * Compatible with M5Stack Core2 v1.0, v1.1, and v1.3 (via M5Unified)
 *
 * Zero-SD Standalone Operation:
 *   - All 6 subtle 22.05 kHz 16-bit PCM WAV chimes are embedded in internal flash (embedded_alerts.h)
 *   - All settings (presets, chime, mode, display, volume, brightness) save to internal NVS flash
 *   - Optional microSD card: if inserted, any extra .wav files in /alerts/ are appended automatically
 *
 * Screen Carousel (Swipe Left / Right, or Btn C / Btn A):
 *   [0] HOME (Timer)  <-- Swipe Left goes to VOLUME (1), Swipe Right goes to ALERT SETTINGS (4)
 *   [1] VOLUME        (Up/Down: Volume +/- 10%, Tap: Test Chime)
 *   [2] DISPLAY       (Up/Down: Minutes <-> Hourglass, Tap: Brightness Low/Med/High)
 *   [3] ALERT CHIME   (Up/Down: Cycle subtle WAV chimes, Tap: Preview)
 *   [4] ALERT MODE    (Up/Down or Tap: Cycle Chime+Vibe / Chime / Vibrate / Silent Flash)
 *
 * Arduino IDE Setup:
 *   - Libraries: M5Unified (>=0.2.0), M5GFX (>=0.2.0), ArduinoJson (>=7.0.0)
 *   - Board: M5Core2  |  Partition Scheme: Huge APP (3MB No OTA) or 16M Flash
 */

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <M5Unified.h>
#include <ArduinoJson.h>
#include <vector>
#include <algorithm>
#include "embedded_alerts.h"

enum AlertMode : uint8_t {
  ALERT_CHIME_VIBE   = 0,
  ALERT_CHIME_ONLY   = 1,
  ALERT_VIBE_ONLY    = 2,
  ALERT_SILENT_FLASH = 3
};

enum DisplayMode : uint8_t {
  DISP_MINUTES   = 0,
  DISP_HOURGLASS = 1
};

enum ScreenId : uint8_t {
  SCR_HOME       = 0,
  SCR_VOLUME     = 1,
  SCR_DISPLAY    = 2,
  SCR_SCREEN     = 3,
  SCR_CHIME      = 4,
  SCR_ALERT_MODE = 5
};
static const int NUM_SCREENS = 6;

// Screen timeout presets in seconds (0 = Never dim/sleep)
static const int TIMEOUT_OPTIONS[] = {10, 15, 30, 60, 0};
static const int NUM_TIMEOUT_OPTS = 5;
static const int DIM_PERCENT = 15; // Dim to 15% while timer is running

// Keep digits upright relative to gravity on all 4 edges (set to false to lock landscape)
#define AUTO_ROTATE_SCREEN true
// Per-side display rotation for {5m, 10m, 25m, 60m} (M5GFX 0.3+: 0=0deg, 1=90deg CCW, 2=180deg, 3=90deg CW)
// Tip: if 25m appears upside down on your desk, change its value (index 2) from 0 to 2.
static const uint8_t SIDE_ROTATIONS[4] = {0, 1, 2, 3};

static const uint32_t MODE_COLORS[4] = {
  0x38BDF8, // Sky Blue  -> Chime + Vibrate
  0xFBBF24, // Amber     -> Chime Only
  0xA78BFA, // Violet    -> Vibrate Only
  0x94A3B8  // Soft Gray -> Silent Flash
};

static const char* MODE_NAMES[4] = {
  "CHIME + VIBE",
  "CHIME ONLY",
  "VIBRATE ONLY",
  "SILENT FLASH"
};

// 3x5 ZONE LED dot-matrix digits
static const uint8_t DIGIT_3X5[10][5] = {
  {0b111, 0b101, 0b101, 0b101, 0b111},
  {0b010, 0b110, 0b010, 0b010, 0b111},
  {0b111, 0b001, 0b111, 0b100, 0b111},
  {0b111, 0b001, 0b111, 0b001, 0b111},
  {0b101, 0b101, 0b111, 0b001, 0b001},
  {0b111, 0b100, 0b111, 0b001, 0b111},
  {0b111, 0b100, 0b111, 0b101, 0b111},
  {0b111, 0b001, 0b001, 0b001, 0b001},
  {0b111, 0b101, 0b111, 0b101, 0b111},
  {0b111, 0b101, 0b111, 0b001, 0b111}
};

// 8x8 16-bit pixel-art bitmaps
static const uint8_t ICON_BELL_VIBE[8] = {
  0b00011000, 0b10111101, 0b00111100, 0b10111101,
  0b00111100, 0b01111110, 0b00011000, 0b00000000
};
static const uint8_t ICON_BELL[8] = {
  0b00011000, 0b00111100, 0b00111100, 0b00111100,
  0b01111110, 0b01111110, 0b00011000, 0b00000000
};
static const uint8_t ICON_VIBE[8] = {
  0b00100100, 0b01001000, 0b00100100, 0b01001000,
  0b00100100, 0b01001000, 0b00100100, 0b00000000
};
static const uint8_t ICON_FLASH[8] = {
  0b00010000, 0b00010000, 0b01010100, 0b00111000,
  0b11111110, 0b00111000, 0b01010100, 0b00010000
};
static const uint8_t ICON_SPEAKER[8] = {
  0b00010010, 0b00110001, 0b11110101, 0b11110101,
  0b11110101, 0b00110001, 0b00010010, 0b00000000
};
static const uint8_t ICON_NOTE[8] = {
  0b00111110, 0b00100010, 0b00100010, 0b00100010,
  0b01100110, 0b11101110, 0b01000100, 0b00000000
};
static const uint8_t ICON_HOURGLASS[8] = {
  0b11111110, 0b01111100, 0b00111000, 0b00010000,
  0b00101000, 0b01010100, 0b11111110, 0b00000000
};
static const uint8_t ICON_LOW_BATT[8] = {
  0b00000000, 0b01111110, 0b01000011, 0b01100011,
  0b01100011, 0b01000011, 0b01111110, 0b00000000
};
static const uint8_t ICON_SUN[8] = {
  0b00010000, 0b10010010, 0b01000100, 0b00111000,
  0b11111110, 0b00111000, 0b01000100, 0b10010010
};

struct TimerConfig {
  int presetsMin[4] = {5, 10, 25, 60};
  int selectedAlert = 0;
  uint8_t alertMode = ALERT_CHIME_VIBE;
  uint8_t displayMode = DISP_MINUTES;
  uint8_t volume = 150;
  uint8_t brightness = 180;
  int screenTimeoutSec = 15; // 15s default: sleep when idle, dim to 30% when running
  int lowBatteryPct = 20;
  int chimeRepeat = 2;
};

TimerConfig cfg;
Preferences prefs;
bool sdReady = false;
std::vector<String> sdAlertFiles; // Optional extra WAVs from microSD

ScreenId currentScreen = SCR_HOME;
uint32_t lastInteractionMs = 0;
uint32_t lastActivityMs = 0;
bool screenDimmed = false;
bool screenOff = false;
static const uint32_t AUTO_RETURN_HOME_MS = 12000;

// Timer state
int activeSide = -1;
bool timerRunning = false;
bool timerFinished = false;
uint32_t totalDurationMs = 10UL * 60UL * 1000UL;
uint32_t remainingMs = 10UL * 60UL * 1000UL;
uint32_t lastTickMs = 0;
uint32_t lastBattCheckMs = 0;
int lastDrawnMinutes = -1;
int lastDrawnLitCells = -1;
bool lastDrawnLowBatt = false;

// Orientation debounce
int candidateSide = -1;
uint32_t candidateSinceMs = 0;
static const uint32_t ORIENT_DEBOUNCE_MS = 450;

// Touch swipe state
bool touchActive = false;
int touchStartX = 0;
int touchStartY = 0;
static const int SWIPE_THRESHOLD_PX = 38;

// Alert repeat state
int chimesPlayed = 0;
uint32_t nextChimeMs = 0;
bool flashInvert = false;
String serialLine;

// ---------------- Vibration & Audio ----------------

void setVibration(bool on) {
  M5.Power.setVibration(on ? 180 : 0);
}

void pulseVibration(uint16_t ms = 160) {
  setVibration(true);
  delay(ms);
  setVibration(false);
}

int getTotalAlertCount() {
  return NUM_EMBEDDED_ALERTS + (int)sdAlertFiles.size();
}

void scanOptionalSdAlerts() {
  sdAlertFiles.clear();
  if (!sdReady) return;
  File dir = SD.open("/alerts");
  if (!dir || !dir.isDirectory()) return;
  File entry = dir.openNextFile();
  while (entry) {
    if (!entry.isDirectory()) {
      String name = String(entry.name());
      String lower = name;
      lower.toLowerCase();
      if (lower.endsWith(".wav") && !name.startsWith(".")) {
        if (!name.startsWith("/")) name = "/alerts/" + name;
        sdAlertFiles.push_back(name);
      }
    }
    entry.close();
    entry = dir.openNextFile();
  }
  dir.close();
  std::sort(sdAlertFiles.begin(), sdAlertFiles.end());
}

String getAlertDisplayName(int idx) {
  int total = getTotalAlertCount();
  idx = ((idx % total) + total) % total;
  if (idx < NUM_EMBEDDED_ALERTS) {
    return String(EMBEDDED_ALERTS[idx].name);
  }
  String s = sdAlertFiles[idx - NUM_EMBEDDED_ALERTS];
  int slash = s.lastIndexOf('/');
  if (slash >= 0) s = s.substring(slash + 1);
  int dot = s.lastIndexOf('.');
  if (dot >= 0) s = s.substring(0, dot);
  if (s.length() > 3 && isDigit(s[0]) && isDigit(s[1]) && s[2] == '_') s = s.substring(3);
  s.replace('_', ' ');
  s.toUpperCase();
  return s;
}

void playSdWavFile(const String& path) {
  File f = SD.open(path.c_str(), FILE_READ);
  if (!f) {
    M5.Speaker.setVolume(cfg.volume);
    M5.Speaker.playWav(EMBEDDED_ALERTS[0].data, EMBEDDED_ALERTS[0].len);
    while (M5.Speaker.isPlaying()) delay(10);
    return;
  }
  size_t len = f.size();
  if (len == 0 || len > 262144) { f.close(); return; }
  uint8_t* wavBuf = (uint8_t*)ps_malloc(len);
  if (!wavBuf) wavBuf = (uint8_t*)malloc(len);
  if (!wavBuf) { f.close(); return; }
  f.read(wavBuf, len);
  f.close();
  M5.Speaker.setVolume(cfg.volume);
  M5.Speaker.playWav(wavBuf, len);
  while (M5.Speaker.isPlaying()) delay(10);
  free(wavBuf);
}

void playSelectedChime() {
  if (cfg.volume == 0) return;
  int total = getTotalAlertCount();
  int idx = ((cfg.selectedAlert % total) + total) % total;
  M5.Speaker.setVolume(cfg.volume);
  if (idx < NUM_EMBEDDED_ALERTS) {
    M5.Speaker.playWav(EMBEDDED_ALERTS[idx].data, EMBEDDED_ALERTS[idx].len);
    while (M5.Speaker.isPlaying()) delay(10);
  } else {
    playSdWavFile(sdAlertFiles[idx - NUM_EMBEDDED_ALERTS]);
  }
}

void triggerAlertOnce(bool previewOnly = false) {
  if (!previewOnly && cfg.alertMode == ALERT_SILENT_FLASH) { flashInvert = !flashInvert; return; }
  if (!previewOnly && cfg.alertMode == ALERT_VIBE_ONLY) { pulseVibration(220); return; }
  if (cfg.alertMode == ALERT_CHIME_VIBE && !previewOnly) setVibration(true);
  playSelectedChime();
  setVibration(false);
}

// ---------------- Screen Wake, Dim & Idle Sleep ----------------

void wakeScreen() {
  lastActivityMs = millis();
  if (screenOff) {
    M5.Display.wakeup();
    screenOff = false;
    screenDimmed = false;
    M5.Display.setBrightness(cfg.brightness);
  } else if (screenDimmed) {
    screenDimmed = false;
    M5.Display.setBrightness(cfg.brightness);
  }
}

void updateScreenPower(uint32_t nowMs) {
  if (cfg.screenTimeoutSec <= 0) return; // Timeout disabled ("OFF")
  if (timerFinished) return;             // Keep awake while alarm is sounding
  uint32_t elapsed = nowMs - lastActivityMs;
  uint32_t timeoutMs = (uint32_t)cfg.screenTimeoutSec * 1000UL;
  if (elapsed < timeoutMs) return;

  bool isIdleFlat = (!timerRunning && !timerFinished && activeSide == -1 && currentScreen == SCR_HOME);
  if (isIdleFlat) {
    if (!screenOff) {
      M5.Display.setBrightness(0);
      M5.Display.sleep();
      screenOff = true;
      screenDimmed = false;
    }
  } else if (timerRunning && currentScreen == SCR_HOME) {
    if (!screenDimmed && !screenOff) {
      int dimBri = max(8, ((int)cfg.brightness * DIM_PERCENT) / 100);
      M5.Display.setBrightness((uint8_t)dimBri);
      screenDimmed = true;
    }
  }
}

// ---------------- Internal NVS Flash Persistence (+ Optional SD) ----------------

void saveConfig() {
  // Always persist to internal ESP32 NVS flash (works without SD card)
  prefs.begin("zonetimer", false);
  prefs.putInt("p0", cfg.presetsMin[0]);
  prefs.putInt("p1", cfg.presetsMin[1]);
  prefs.putInt("p2", cfg.presetsMin[2]);
  prefs.putInt("p3", cfg.presetsMin[3]);
  prefs.putInt("alert", cfg.selectedAlert);
  prefs.putUChar("amode", cfg.alertMode);
  prefs.putUChar("dmode", cfg.displayMode);
  prefs.putUChar("vol", cfg.volume);
  prefs.putUChar("bri", cfg.brightness);
  prefs.putInt("tout", cfg.screenTimeoutSec);
  prefs.putInt("lowb", cfg.lowBatteryPct);
  prefs.putInt("rep", cfg.chimeRepeat);
  prefs.end();

  // Also mirror to /config.json if a microSD card is inserted
  if (!sdReady) return;
  JsonDocument doc;
  JsonArray arr = doc["presets_min"].to<JsonArray>();
  for (int i = 0; i < 4; i++) arr.add(cfg.presetsMin[i]);
  doc["selected_alert"] = cfg.selectedAlert;
  doc["alert_mode"] = cfg.alertMode == ALERT_CHIME_VIBE ? "chime_vibe" :
                      cfg.alertMode == ALERT_CHIME_ONLY ? "chime_only" :
                      cfg.alertMode == ALERT_VIBE_ONLY  ? "vibe_only"  : "silent_flash";
  doc["display_mode"] = (cfg.displayMode == DISP_HOURGLASS) ? "hourglass" : "minutes";
  doc["volume"] = cfg.volume;
  doc["brightness"] = cfg.brightness;
  doc["screen_timeout_sec"] = cfg.screenTimeoutSec;
  doc["low_battery_pct"] = cfg.lowBatteryPct;
  doc["chime_repeat"] = cfg.chimeRepeat;
  File f = SD.open("/config.json", FILE_WRITE);
  if (f) { serializeJsonPretty(doc, f); f.close(); }
}

void loadConfig() {
  // 1. Load from internal NVS flash first
  prefs.begin("zonetimer", true);
  cfg.presetsMin[0] = constrain((int)prefs.getInt("p0", 5), 1, 180);
  cfg.presetsMin[1] = constrain((int)prefs.getInt("p1", 10), 1, 180);
  cfg.presetsMin[2] = constrain((int)prefs.getInt("p2", 25), 1, 180);
  cfg.presetsMin[3] = constrain((int)prefs.getInt("p3", 60), 1, 180);
  cfg.selectedAlert = max(0, (int)prefs.getInt("alert", 0));
  cfg.alertMode     = constrain((int)prefs.getUChar("amode", ALERT_CHIME_VIBE), 0, 3);
  cfg.displayMode   = constrain((int)prefs.getUChar("dmode", DISP_MINUTES), 0, 1);
  cfg.volume        = prefs.getUChar("vol", 150);
  cfg.brightness       = constrain((int)prefs.getUChar("bri", 180), 25, 255);
  cfg.screenTimeoutSec = constrain((int)prefs.getInt("tout", 15), 0, 300);
  cfg.lowBatteryPct    = constrain((int)prefs.getInt("lowb", 20), 5, 50);
  cfg.chimeRepeat   = constrain((int)prefs.getInt("rep", 2), 1, 5);
  prefs.end();

  // 2. If an optional SD card with /config.json is present, let it override
  if (sdReady && SD.exists("/config.json")) {
    File f = SD.open("/config.json", FILE_READ);
    if (f) {
      JsonDocument doc;
      if (!deserializeJson(doc, f)) {
        if (doc["presets_min"].is<JsonArray>()) {
          JsonArray arr = doc["presets_min"].as<JsonArray>();
          for (int i = 0; i < 4 && i < (int)arr.size(); i++) cfg.presetsMin[i] = constrain((int)arr[i], 1, 180);
        }
        if (doc["selected_alert"].is<int>()) cfg.selectedAlert = max(0, (int)doc["selected_alert"]);
        if (doc["volume"].is<int>()) cfg.volume = constrain((int)doc["volume"], 0, 255);
        if (doc["brightness"].is<int>()) cfg.brightness = constrain((int)doc["brightness"], 25, 255);
        if (doc["screen_timeout_sec"].is<int>()) cfg.screenTimeoutSec = constrain((int)doc["screen_timeout_sec"], 0, 300);
        if (doc["alert_mode"].is<const char*>()) {
          String m = doc["alert_mode"].as<const char*>();
          if (m == "chime_only") cfg.alertMode = ALERT_CHIME_ONLY;
          else if (m == "vibe_only") cfg.alertMode = ALERT_VIBE_ONLY;
          else if (m == "silent_flash") cfg.alertMode = ALERT_SILENT_FLASH;
          else cfg.alertMode = ALERT_CHIME_VIBE;
        }
        if (doc["display_mode"].is<const char*>()) {
          cfg.displayMode = (String(doc["display_mode"].as<const char*>()) == "hourglass") ? DISP_HOURGLASS : DISP_MINUTES;
        }
      }
      f.close();
    }
  }

  if (cfg.selectedAlert >= getTotalAlertCount()) cfg.selectedAlert = 0;
}

// ---------------- 16-Bit Pixel-Art & Dot-Matrix Drawing ----------------

void drawPixelBitmap(const uint8_t bmp[8], int x0, int y0, int pxSize, uint32_t col) {
  for (int r = 0; r < 8; r++) {
    for (int c = 0; c < 8; c++) {
      if ((bmp[r] >> (7 - c)) & 1) {
        M5.Display.fillRect(x0 + c * pxSize, y0 + r * pxSize, pxSize, pxSize, col);
      }
    }
  }
}

const uint8_t* getAlertModeBitmap(uint8_t mode) {
  switch (mode) {
    case ALERT_CHIME_VIBE: return ICON_BELL_VIBE;
    case ALERT_CHIME_ONLY: return ICON_BELL;
    case ALERT_VIBE_ONLY:  return ICON_VIBE;
    default:               return ICON_FLASH;
  }
}

void drawRetroFrame(const char* title, uint32_t accent) {
  int W = M5.Display.width();
  int H = M5.Display.height();
  M5.Display.fillScreen(0x000000);
  M5.Display.drawRect(8, 8, W - 16, H - 16, 0x262932);
  M5.Display.drawRect(12, 12, W - 24, H - 24, 0x171920);
  M5.Display.fillRect(8, 8, 4, 4, accent);
  M5.Display.fillRect(W - 12, 8, 4, 4, accent);
  M5.Display.fillRect(8, H - 12, 4, 4, accent);
  M5.Display.fillRect(W - 12, H - 12, 4, 4, accent);
  M5.Display.setTextDatum(top_center);
  M5.Display.setTextSize(1);
  M5.Display.setTextColor(accent, 0x000000);
  M5.Display.drawString(title, W / 2, 20);
}

void drawSegmentedBar(int x, int y, int segs, int filled, int sw, int sh, int gap, uint32_t onCol) {
  for (int i = 0; i < segs; i++) {
    M5.Display.fillRect(x + i * (sw + gap), y, sw, sh, (i < filled) ? onCol : 0x1E2129);
  }
}

void drawCarouselDots(int active) {
  int W = M5.Display.width();
  int H = M5.Display.height();
  const int spacing = 14;
  int startX = W / 2 - ((NUM_SCREENS - 1) * spacing) / 2;
  int y = H - 26;
  for (int i = 0; i < NUM_SCREENS; i++) {
    uint32_t col = (i == active) ? 0xFFFFFF : 0x333844;
    int s = (i == active) ? 6 : 4;
    M5.Display.fillRect(startX + i * spacing - s / 2, y - s / 2, s, s, col);
  }
}

void drawLedCell(int x, int y, int w, int h, bool lit, uint32_t onCol, uint32_t offCol) {
  M5.Display.fillRect(x, y, w, h, lit ? onCol : offCol);
}

void drawDigitMatrix(int digit, int x0, int y0, int cw, int ch, int gap, uint32_t onCol, uint32_t offCol) {
  digit = constrain(digit, 0, 9);
  for (int r = 0; r < 5; r++)
    for (int c = 0; c < 3; c++)
      drawLedCell(x0 + c * (cw + gap), y0 + r * (ch + gap), cw, ch, (DIGIT_3X5[digit][r] >> (2 - c)) & 1, onCol, offCol);
}

void drawHomeScreen() {
  int W = M5.Display.width();
  int H = M5.Display.height();
  uint32_t bg = (timerFinished && flashInvert) ? 0xFFFFFF : 0x000000;
  uint32_t onCol = (timerFinished && flashInvert) ? 0x000000 : 0xF8FAFC;
  uint32_t offCol = (timerFinished && flashInvert) ? 0xE2E8F0 : 0x101216;
  M5.Display.fillScreen(bg);

  drawPixelBitmap(getAlertModeBitmap(cfg.alertMode), W - 28, 12, 2, MODE_COLORS[cfg.alertMode]);

  int batt = M5.Power.getBatteryLevel();
  lastDrawnLowBatt = (batt >= 0 && batt <= cfg.lowBatteryPct);
  if (lastDrawnLowBatt) {
    drawPixelBitmap(ICON_LOW_BATT, 12, 12, 2, 0xEF4444);
  }

  if (!timerRunning && !timerFinished && activeSide == -1) {
    const int cw = 24, ch = 20, gap = 8;
    int x0 = (W - (3 * cw + 2 * gap)) / 2;
    int y0 = (H - (3 * ch + 2 * gap)) / 2;
    for (int r = 0; r < 3; r++)
      for (int c = 0; c < 3; c++)
        drawLedCell(x0 + c * (cw + gap), y0 + r * (ch + gap), cw, ch, true, onCol, offCol);
    return;
  }

  float prog = (totalDurationMs > 0) ? constrain((float)remainingMs / (float)totalDurationMs, 0.0f, 1.0f) : 0.0f;

  if (cfg.displayMode == DISP_HOURGLASS) {
    const int cols = 7, rows = 6;
    const int cw = (W < 260) ? 22 : 26;
    const int ch = 20, gap = 6;
    int x0 = (W - (cols * cw + (cols - 1) * gap)) / 2;
    int y0 = (H - (rows * ch + (rows - 1) * gap)) / 2;
    int totalCells = cols * rows;
    int litCells = (int)ceilf(prog * totalCells);
    lastDrawnLitCells = litCells;
    int idx = 0;
    for (int r = 0; r < rows; r++) {
      for (int c = 0; c < cols; c++) {
        drawLedCell(x0 + c * (cw + gap), y0 + r * (ch + gap), cw, ch, (totalCells - 1 - idx) < litCells, onCol, offCol);
        idx++;
      }
    }
  } else {
    int minsLeft = (remainingMs == 0) ? 0 : (int)((remainingMs + 59999UL) / 60000UL);
    lastDrawnMinutes = minsLeft;
    const int cw = (W < 260) ? 20 : 24;
    const int ch = (W < 260) ? 20 : 22;
    const int gap = 5;
    int dw = 3 * cw + 2 * gap, dh = 5 * ch + 4 * gap;
    int y0 = (H - dh) / 2;
    if (minsLeft < 10) {
      drawDigitMatrix(minsLeft, (W - dw) / 2, y0, cw, ch, gap, onCol, offCol);
    } else if (minsLeft < 100) {
      int pairGap = (W < 260) ? 16 : 22;
      int x0 = (W - (2 * dw + pairGap)) / 2;
      drawDigitMatrix(minsLeft / 10, x0, y0, cw, ch, gap, onCol, offCol);
      drawDigitMatrix(minsLeft % 10, x0 + dw + pairGap, y0, cw, ch, gap, onCol, offCol);
    } else {
      int scw = (W < 260) ? 14 : 18;
      int sch = 20, sgap = 4, tgap = 10;
      int sdw = 3 * scw + 2 * sgap;
      int x0 = (W - (3 * sdw + 2 * tgap)) / 2;
      drawDigitMatrix((minsLeft / 100) % 10, x0, y0 + 5, scw, sch, sgap, onCol, offCol);
      drawDigitMatrix((minsLeft / 10) % 10, x0 + sdw + tgap, y0 + 5, scw, sch, sgap, onCol, offCol);
      drawDigitMatrix(minsLeft % 10, x0 + 2 * (sdw + tgap), y0 + 5, scw, sch, sgap, onCol, offCol);
    }
  }
}

void drawAuxScreen() {
  int W = M5.Display.width();
  int H = M5.Display.height();
  int cx = W / 2;
  int cy = H / 2;
  uint32_t accent = MODE_COLORS[cfg.alertMode];

  if (currentScreen == SCR_VOLUME) {
    drawRetroFrame("[ VOLUME ]", 0x38BDF8);
    drawPixelBitmap(ICON_SPEAKER, cx - 20, cy - 68, 5, 0x38BDF8);
    int pct = (cfg.volume * 100) / 255;
    int filled = (cfg.volume * 10 + 127) / 255;
    int sw = (W < 260) ? 14 : 19, gap = 4;
    int barW = 10 * sw + 9 * gap;
    drawSegmentedBar(cx - barW / 2, cy - 6, 10, filled, sw, 22, gap, 0x38BDF8);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(2);
    M5.Display.setTextColor(0xFFFFFF, 0x000000);
    M5.Display.drawString(String(pct) + "%", cx, cy + 42);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(0x64748B, 0x000000);
    M5.Display.drawString("^ / v ADJUST  TAP: TEST", cx, H - 46);
  } else if (currentScreen == SCR_DISPLAY) {
    drawRetroFrame("[ DISPLAY ]", 0x34D399);
    drawPixelBitmap(ICON_HOURGLASS, cx - 20, cy - 68, 5, 0x34D399);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(2);
    M5.Display.setTextColor(0xFFFFFF, 0x000000);
    M5.Display.drawString(cfg.displayMode == DISP_HOURGLASS ? "> HOURGLASS <" : "> MINUTES <", cx, cy + 8);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(0x64748B, 0x000000);
    M5.Display.drawString("^ / v OR TAP: SWITCH", cx, H - 46);
  } else if (currentScreen == SCR_SCREEN) {
    drawRetroFrame("[ SCREEN ]", 0xFB923C);
    drawPixelBitmap(ICON_SUN, cx - 20, cy - 72, 5, 0xFB923C);
    int bPct = (cfg.brightness * 100) / 255;
    int bFilled = (cfg.brightness * 10 + 127) / 255;
    int sw = (W < 260) ? 14 : 19, gap = 4;
    int barW = 10 * sw + 9 * gap;
    drawSegmentedBar(cx - barW / 2, cy - 12, 10, bFilled, sw, 18, gap, 0xFB923C);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(2);
    M5.Display.setTextColor(0xFFFFFF, 0x000000);
    String toutStr = (cfg.screenTimeoutSec <= 0) ? "OFF" : (String(cfg.screenTimeoutSec) + "S");
    M5.Display.drawString(String(bPct) + "%  |  " + toutStr, cx, cy + 30);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(0x64748B, 0x000000);
    M5.Display.drawString("^ / v BRIGHT  TAP: TIMEOUT", cx, H - 46);
  } else if (currentScreen == SCR_CHIME) {
    drawRetroFrame("[ ALERT CHIME ]", 0xFBBF24);
    drawPixelBitmap(ICON_NOTE, cx - 20, cy - 70, 5, 0xFBBF24);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(2);
    M5.Display.setTextColor(0xFFFFFF, 0x000000);
    M5.Display.drawString(getAlertDisplayName(cfg.selectedAlert), cx, cy + 2);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(0xFBBF24, 0x000000);
    M5.Display.drawString("CHIME " + String(cfg.selectedAlert + 1) + " / " + String(getTotalAlertCount()), cx, cy + 34);
    M5.Display.setTextColor(0x64748B, 0x000000);
    M5.Display.drawString("^ / v CYCLE  TAP: PLAY", cx, H - 46);
  } else if (currentScreen == SCR_ALERT_MODE) {
    drawRetroFrame("[ ALERT SETTINGS ]", accent);
    drawPixelBitmap(getAlertModeBitmap(cfg.alertMode), cx - 24, cy - 72, 6, accent);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(2);
    M5.Display.setTextColor(0xFFFFFF, 0x000000);
    M5.Display.drawString(MODE_NAMES[cfg.alertMode], cx, cy + 6);
    int startP = cx - 42;
    for (int i = 0; i < 4; i++) {
      int px = startP + i * 24;
      M5.Display.fillRect(px, cy + 32, 12, 12, MODE_COLORS[i]);
      if (i == cfg.alertMode) M5.Display.drawRect(px - 3, cy + 29, 18, 18, 0xFFFFFF);
    }
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(0x64748B, 0x000000);
    M5.Display.drawString("^ / v CHANGE MODE", cx, H - 46);
  }

  drawCarouselDots((int)currentScreen);
}

void drawUI() {
  M5.Display.startWrite();
  if (currentScreen == SCR_HOME) drawHomeScreen();
  else drawAuxScreen();
  M5.Display.endWrite();
}

// ---------------- Navigation & Option Handlers ----------------

void navigateCarousel(int delta) {
  currentScreen = (ScreenId)(((int)currentScreen + delta + NUM_SCREENS) % NUM_SCREENS);
  lastInteractionMs = millis();
  drawUI();
}

void adjustOption(bool up) {
  lastInteractionMs = millis();
  if (currentScreen == SCR_HOME) {
    if (up) {
      timerFinished = false; flashInvert = false;
      remainingMs += 60000UL;
      if (remainingMs > totalDurationMs) totalDurationMs = remainingMs;
    } else if (remainingMs > 60000UL) {
      remainingMs -= 60000UL;
    }
    drawUI();
  } else if (currentScreen == SCR_VOLUME) {
    cfg.volume = constrain((int)cfg.volume + (up ? 26 : -26), 0, 255);
    M5.Speaker.setVolume(cfg.volume);
    saveConfig();
    drawUI();
  } else if (currentScreen == SCR_DISPLAY) {
    cfg.displayMode = (cfg.displayMode == DISP_MINUTES) ? DISP_HOURGLASS : DISP_MINUTES;
    saveConfig();
    drawUI();
  } else if (currentScreen == SCR_SCREEN) {
    cfg.brightness = (uint8_t)constrain((int)cfg.brightness + (up ? 26 : -26), 25, 255);
    M5.Display.setBrightness(cfg.brightness);
    saveConfig();
    drawUI();
  } else if (currentScreen == SCR_CHIME) {
    int total = getTotalAlertCount();
    cfg.selectedAlert = (cfg.selectedAlert + (up ? 1 : total - 1)) % total;
    saveConfig();
    drawUI();
    triggerAlertOnce(true);
  } else if (currentScreen == SCR_ALERT_MODE) {
    cfg.alertMode = (cfg.alertMode + (up ? 1 : 3)) % 4;
    saveConfig();
    drawUI();
    if (cfg.alertMode == ALERT_CHIME_VIBE || cfg.alertMode == ALERT_VIBE_ONLY) pulseVibration(70);
  }
}

void runTapAction() {
  lastInteractionMs = millis();
  if (currentScreen == SCR_HOME) {
    cfg.displayMode = (cfg.displayMode == DISP_MINUTES) ? DISP_HOURGLASS : DISP_MINUTES;
    saveConfig();
    drawUI();
  } else if (currentScreen == SCR_VOLUME || currentScreen == SCR_CHIME) {
    triggerAlertOnce(true);
  } else if (currentScreen == SCR_DISPLAY) {
    cfg.displayMode = (cfg.displayMode == DISP_MINUTES) ? DISP_HOURGLASS : DISP_MINUTES;
    saveConfig();
    drawUI();
  } else if (currentScreen == SCR_SCREEN) {
    int nextIdx = 0;
    for (int i = 0; i < NUM_TIMEOUT_OPTS; i++) {
      if (TIMEOUT_OPTIONS[i] == cfg.screenTimeoutSec) {
        nextIdx = (i + 1) % NUM_TIMEOUT_OPTS;
        break;
      }
    }
    cfg.screenTimeoutSec = TIMEOUT_OPTIONS[nextIdx];
    saveConfig();
    drawUI();
  } else if (currentScreen == SCR_ALERT_MODE) {
    adjustOption(true);
  }
}

// ---------------- IMU & USB-C Serial ----------------

int detectOrientationSide() {
  float ax, ay, az;
  if (!M5.Imu.getAccelData(&ax, &ay, &az)) return activeSide;
  if (fabsf(az) > 0.78f) return -1;
  if (fabsf(ay) >= fabsf(ax)) return (ay > 0.65f) ? 0 : (ay < -0.65f ? 2 : activeSide);
  return (ax > 0.65f) ? 1 : (ax < -0.65f ? 3 : activeSide);
}

void startSidePreset(int side) {
  wakeScreen();
  activeSide = side;
  currentScreen = SCR_HOME;
  totalDurationMs = (uint32_t)cfg.presetsMin[side] * 60UL * 1000UL;
  remainingMs = totalDurationMs;
  timerRunning = true;
  timerFinished = false;
  flashInvert = false;
  chimesPlayed = 0;
  if (AUTO_ROTATE_SCREEN) {
    M5.Display.setRotation(SIDE_ROTATIONS[side % 4]);
  }
  if (cfg.alertMode != ALERT_SILENT_FLASH) pulseVibration(45);
  drawUI();
  lastTickMs = millis();
}

void sendStatusJson() {
  JsonDocument doc;
  JsonArray p = doc["presets_min"].to<JsonArray>();
  for (int i = 0; i < 4; i++) p.add(cfg.presetsMin[i]);
  doc["selected_alert"] = cfg.selectedAlert;
  doc["alert_name"] = getAlertDisplayName(cfg.selectedAlert);
  doc["alert_mode"] = cfg.alertMode;
  doc["display_mode"] = cfg.displayMode;
  doc["volume"] = cfg.volume;
  doc["brightness"] = cfg.brightness;
  doc["screen_timeout_sec"] = cfg.screenTimeoutSec;
  doc["sd_ready"] = sdReady;
  serializeJson(doc, Serial);
  Serial.println();
}

void handleSerialCommand(const String& line) {
  JsonDocument doc;
  if (deserializeJson(doc, line)) return;
  String cmd = doc["cmd"] | "get";
  if (cmd == "get") sendStatusJson();
  else if (cmd == "set") {
    if (doc["presets_min"].is<JsonArray>()) {
      JsonArray arr = doc["presets_min"].as<JsonArray>();
      for (int i = 0; i < 4 && i < (int)arr.size(); i++) cfg.presetsMin[i] = constrain((int)arr[i], 1, 180);
    }
    if (doc["selected_alert"].is<int>()) {
      int total = getTotalAlertCount();
      cfg.selectedAlert = ((int)doc["selected_alert"] % total + total) % total;
    }
    if (doc["alert_mode"].is<int>()) cfg.alertMode = constrain((int)doc["alert_mode"], 0, 3);
    if (doc["display_mode"].is<int>()) cfg.displayMode = constrain((int)doc["display_mode"], 0, 1);
    if (doc["volume"].is<int>()) cfg.volume = constrain((int)doc["volume"], 0, 255);
    if (doc["brightness"].is<int>()) {
      cfg.brightness = (uint8_t)constrain((int)doc["brightness"], 25, 255);
      M5.Display.setBrightness(cfg.brightness);
    }
    if (doc["screen_timeout_sec"].is<int>()) {
      cfg.screenTimeoutSec = constrain((int)doc["screen_timeout_sec"], 0, 300);
    }
    saveConfig();
    drawUI();
    sendStatusJson();
  } else if (cmd == "play") {
    if (doc["alert"].is<int>()) {
      int total = getTotalAlertCount();
      cfg.selectedAlert = ((int)doc["alert"] % total + total) % total;
    }
    triggerAlertOnce(true);
    drawUI();
  }
}

void setup() {
  auto m5cfg = M5.config();
  m5cfg.internal_imu = true;
  m5cfg.internal_spk = true;
  setCpuFrequencyMhz(80); // 80 MHz saves ~25-30 mA while keeping touch, IMU & WAV audio smooth
  M5.begin(m5cfg);
  Serial.begin(115200);

  // Optional SD check — everything works standalone without an SD card
  sdReady = SD.begin(GPIO_NUM_4, SPI, 25000000);
  if (sdReady) scanOptionalSdAlerts();
  loadConfig();

  M5.Display.setBrightness(cfg.brightness);
  M5.Speaker.setVolume(cfg.volume);
  totalDurationMs = (uint32_t)cfg.presetsMin[1] * 60UL * 1000UL;
  remainingMs = totalDurationMs;
  lastTickMs = millis();
  lastActivityMs = lastTickMs;
  drawUI();
}

void loop() {
  M5.update();
  uint32_t now = millis();

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      serialLine.trim();
      if (serialLine.length() > 0) handleSerialCommand(serialLine);
      serialLine = "";
    } else if (c != '\r') serialLine += c;
  }

  auto td = M5.Touch.getDetail();
  if (td.wasPressed() && td.y < M5.Display.height()) {
    if (screenOff) {
      wakeScreen();
      drawUI();
      touchActive = false; // Swallow blind wake tap
    } else {
      wakeScreen();
      touchActive = true; touchStartX = td.x; touchStartY = td.y;
    }
  } else if (touchActive && td.wasReleased()) {
    touchActive = false;
    wakeScreen();
    int dx = td.x - touchStartX;
    int dy = td.y - touchStartY;
    if (abs(dx) >= SWIPE_THRESHOLD_PX && abs(dx) > abs(dy)) {
      navigateCarousel(dx < 0 ? +1 : -1);
    } else if (abs(dy) >= SWIPE_THRESHOLD_PX && abs(dy) > abs(dx)) {
      adjustOption(dy < 0);
    } else if (abs(dx) < 18 && abs(dy) < 18) {
      runTapAction();
    }
  }

  if (M5.BtnA.wasClicked() || M5.BtnB.wasClicked() || M5.BtnC.wasClicked()) {
    bool wasOff = screenOff;
    wakeScreen();
    if (wasOff) {
      drawUI();
    } else {
      if (M5.BtnA.wasClicked()) navigateCarousel(-1);
      if (M5.BtnB.wasClicked()) adjustOption(true);
      if (M5.BtnC.wasClicked()) navigateCarousel(+1);
    }
  }

  if (currentScreen != SCR_HOME && (now - lastInteractionMs) > AUTO_RETURN_HOME_MS) {
    currentScreen = SCR_HOME;
    drawUI();
  }

  int detected = detectOrientationSide();
  if (detected != candidateSide) {
    candidateSide = detected;
    candidateSinceMs = now;
  } else if (candidateSide != activeSide && (now - candidateSinceMs) >= ORIENT_DEBOUNCE_MS) {
    if (candidateSide == -1) {
      wakeScreen();
      activeSide = -1; timerRunning = false; timerFinished = false; flashInvert = false;
      currentScreen = SCR_HOME;
      drawUI();
    } else {
      startSidePreset(candidateSide);
    }
  }

  uint32_t tickNow = millis();
  if (timerRunning && !timerFinished) {
    if (tickNow > lastTickMs) {
      uint32_t dt = tickNow - lastTickMs;
      lastTickMs = tickNow;
      if (dt >= remainingMs) {
        wakeScreen();
        remainingMs = 0; timerRunning = false; timerFinished = true;
        currentScreen = SCR_HOME; chimesPlayed = 0; nextChimeMs = tickNow;
        drawUI();
      } else {
        remainingMs -= dt;
        if (currentScreen == SCR_HOME) {
          bool needRedraw = false;
          if (cfg.displayMode == DISP_HOURGLASS) {
            float p = (totalDurationMs > 0) ? constrain((float)remainingMs / (float)totalDurationMs, 0.0f, 1.0f) : 0.0f;
            int litNow = (int)ceilf(p * 42.0f);
            if (litNow != lastDrawnLitCells) needRedraw = true;
          } else {
            int minsNow = (remainingMs == 0) ? 0 : (int)((remainingMs + 59999UL) / 60000UL);
            if (minsNow != lastDrawnMinutes) needRedraw = true;
          }
          if ((tickNow - lastBattCheckMs) >= 15000) {
            lastBattCheckMs = tickNow;
            int b = M5.Power.getBatteryLevel();
            if ((b >= 0 && b <= cfg.lowBatteryPct) != lastDrawnLowBatt) needRedraw = true;
          }
          if (needRedraw) drawUI();
        }
      }
    }
  } else {
    lastTickMs = tickNow;
  }

  if (timerFinished && chimesPlayed < cfg.chimeRepeat && now >= nextChimeMs) {
    triggerAlertOnce(false);
    chimesPlayed++;
    nextChimeMs = now + 2200;
    drawUI();
  }

  updateScreenPower(tickNow);
  delay((screenOff || screenDimmed) ? 50 : 15);
}
