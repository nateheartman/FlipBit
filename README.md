<p align="center">
  <img src="assets/logo.jpg" alt="FlipBit Logo" width="160" />
</p>

<h1 align="center">FlipBit</h1>

<p align="center">
  A minimalist, flip-to-start productivity desk timer for the <strong>M5Stack Core2</strong> with a pure-black LED dot-matrix display, cohesive 16-bit pixel-art menus, and 6 subtle phone-style WAV chimes embedded in internal flash.
</p>

<p align="center">
  <img src="assets/ui_home_modes.png" alt="FlipBit Home Modes: Minutes, Hourglass, and Paused" width="100%" />
</p>

## Features

- **Flip-to-Start Presets:** Rotate the Core2 onto any of its 4 edges to start a focus block (`5`, `10`, `25`, `60` min by default). Lay it flat (face up) to pause on the minimalist 3×3 pause grid.
- **Zero-Clutter Home Display:** Switch between chunky **Minutes-Only** dot-matrix digits (no stressful ticking seconds) and a draining **7×6 Hourglass** pixel grid.
- **6 Subtle Flash-Embedded WAV Chimes (No SD Card Needed):** Soft Marimba, Glass Bell, Warm Chord, Double Drop, Zen Bowl, and Breeze Chime (22.05 kHz, 16-bit PCM mono) compiled directly into `embedded_alerts.h` and played over the Core2's built-in 1W I2S speaker.
- **16-Bit Color-Coded Alert Indicator:** A subtle top-right pixel-art icon on the Home screen shows your active alert mode at a glance:
  - **Sky Blue** — Chime + Vibrate
  - **Amber** — Chime Only
  - **Violet** — Vibrate Only
  - **Soft Gray** — Silent Flash
- **Power-Saving Mode (~7.5–9 hrs continuous):** Runs the ESP32 at **80 MHz**, auto-dims running timers to **15%** after 15 s of inactivity, and turns the display off when resting flat/idle.
- **Persistent Settings & PC/Mac Customization:** Saves all settings to internal ESP32 NVS flash (`Preferences`), with live customization over USB-C Serial (`115200` baud) or an optional microSD card.

## 16-Bit Auxiliary Menus & Swipe Carousel

<p align="center">
  <img src="assets/ui_16bit_menus.png" alt="FlipBit 16-Bit Auxiliary Menus: Volume, Screen, Alert Chime, Alert Settings" width="85%" />
</p>

Swipe directly on the capacitive touchscreen (or use the 3 front touch dots):

| Gesture | Behavior |
| :--- | :--- |
| **Swipe Left from Home** | Opens **Volume** (`Home → Volume → Display → Screen → Chime → Alert Settings → Home`) |
| **Swipe Right from Home** | Opens **Alert Settings** (loops in reverse) |
| **Swipe Up / Down** | Adjusts the active option (`±1 min` on Home, Volume %, Minutes/Hourglass, Brightness %, Cycle Chime, Cycle Alert Mode) |
| **Tap** | Quick action (toggle Minutes/Hourglass on Home, test chime on Volume/Chime, cycle Screen Timeout `10s / 15s / 30s / 60s / OFF` on Screen) |
| **Bottom Touch Dots (`A / B / C`)** | `A` = Previous Screen · `B` = Step Option · `C` = Next Screen |

## Quick Start

### Arduino IDE
1. Install [Arduino IDE](https://www.arduino.cc/en/software) and add the M5Stack Board Manager URL under **Preferences → Additional Boards Manager URLs**:
   `https://static-cdn.m5stack.com/resource/arduino/package_m5stack_index.json`
2. In **Boards Manager**, install **M5Stack by M5Stack Official**.
3. In **Library Manager**, install **M5Unified**, **M5GFX**, and **ArduinoJson** (v7.x).
4. Open `flipbit.ino` inside the `flipbit/` folder (keep `embedded_alerts.h` alongside it).
5. Select **Tools → Board → M5Stack → M5Core2** and **Tools → Partition Scheme → Huge APP (3MB No OTA)**.
6. Select your USB-C port and click **Upload**.

### PlatformIO (VS Code)
Open the `flipbit/` folder in VS Code with PlatformIO installed and run:
```bash
pio run -t upload
```

## Customizing from Mac or PC

### Live USB-C Serial JSON (`115200` baud)
Send newline-terminated JSON commands over the Core2's USB-C serial port:
```json
{"cmd":"get"}
{"cmd":"set","presets_min":[5,15,25,50],"volume":150,"brightness":180,"screen_timeout_sec":15}
{"cmd":"play","alert":2}
```

### Optional microSD Card (`/alerts/*.wav`)
If you insert a FAT32 microSD card (≤16 GB), any 16-bit PCM mono `.wav` files (under 250 KB) placed in `/alerts/` are automatically appended after the 6 built-in chimes, and `/config.json` stays synced with your settings.

## Repository Structure

```text
flipbit/
├── flipbit.ino              # Main M5Unified Arduino sketch
├── embedded_alerts.h        # 6 subtle WAV chimes compiled into flash
├── platformio.ini           # PlatformIO build configuration
├── assets/                  # Logo & pixel-accurate UI screenshots
│   ├── logo.jpg
│   ├── ui_home_modes.png
│   └── ui_16bit_menus.png
├── sd_card/                 # Optional microSD starter files & raw WAVs
│   ├── config.json
│   └── alerts/*.wav
├── LICENSE                  # MIT License
└── .gitignore
```

## License

Released under the [MIT License](LICENSE).
