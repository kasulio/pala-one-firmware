<img width="1892" height="1053" alt="Pala One" src="https://github.com/user-attachments/assets/0fdef5ba-eabd-4b71-9a0c-4c1dc78a4bee" />

# pala-one-firmware (`-lf` fork)

A focused, offline-first firmware fork for the **Pala One** e-ink reader (based on [Paul Lagier's `pala-one-firmware`](https://github.com/PaulLagier/pala-one-firmware), branched after `v3.1.8`).

This fork trades secondary extras for a better day-to-day reading experience: styled Markdown books, true e-ink dark mode, 4-level grayscale screensavers, faster page turns, and a self-contained browser app that handles EPUB conversion, compression, reading, and backups without a companion app or internet connection.

> **Hardware & original project:** Pala One was created by Paul Lagier. STL/STEP files, assembly guides, and printable assets are available via [Ko-fi](https://ko-fi.com/s/e14ed892ea).

---

## Why this fork?

The Heltec Wireless Paper has a fixed **1.9 MB OTA app partition**. Adding real Markdown typography (with oblique and bold-oblique Helvetica font tables) pushed the image past that ceiling. Rather than squeezing everything in, this fork cuts features that pulled the device away from pure reading—Bluetooth companion, C-ELF apps, Todo list, OpenDyslexic, and 9 extra UI languages (~367 KB freed)—and reinvests that space into reading quality, hardware polish, and a zero-dependency web UI.

| Area | Upstream (`v3.1.8`) | This Fork (`-lf`) |
|---|---|---|
| **Book formats** | `.txt`, `.pbt` | `.txt`, styled `.md`, `.pbt`, `.md.pbt` + in-browser `.epub` conversion |
| **Reading & display** | Light mode, Helvetica + OpenDyslexic | Light & **Dark mode** (black VBD border, quad-click toggle), Markdown headings/bold/italic/lists/quotes, **Continue Reading** shortcut |
| **Screensavers** | 1-bit B&W, 8 slots | **4-level grayscale (V1.2)**, **20 slots**, shuffle without replacement, 10+ dithering modes, **live device preview** |
| **Web interface** | Multi-page server-rendered HTML | Offline **E-Ink Native SPA** + JSON API, full-text reader, bookmark highlighting, atomic repack, JSON backup/restore |
| **Connectivity** | 1 Wi-Fi network + BLE companion | **Up to 4 Wi-Fi networks** (signal-ranked failover + live progress & signal bars), **QR code** on Upload screen, no BLE |
| **Controls & menus** | Legacy vs. custom controls, optional card UI | **Unified gestures** across every screen, classic menu restored |
| **Languages & builds** | 11 languages, separate language builds | **English + German** in a single image per board (`v1_1`, `v1_2`) |
| **Dev tooling** | Host unit tests | Host tests + **SDL2/headless device simulator** + **`md_twin` renderer checker** |

**Intentionally removed:** Bluetooth companion (NimBLE), C-ELF app loader & Todo list, OpenDyslexic font, languages other than English & German, legacy controls mode, and the `PalaChrome` card menu. If you rely on any of those, stick with [upstream](https://github.com/PaulLagier/pala-one-firmware).

---

## Highlights

### Reading & On-Device UX
- **Styled Markdown (`.md` and `.md.pbt`)** — Renders headings, `*italic*`, `**bold**`, `***bold italic***`, nested bullet/numbered lists with hanging indents, `>` blockquotes, inline code, links, and image alt text using Helvetica regular/bold/oblique/bold-oblique tables. Markers resolve byte-for-byte in place, so raw file offsets, saved positions, bookmarks, and page caches keep working unchanged.
- **True E-Ink Dark Mode** — White text on a black panel across the reader and menus, driving the panel's **VBD border black** so there's no bright frame around the screen. Toggle it anytime with a **quadruple click** (or in Settings / Web UI). Screensaver borders and QR codes stay in normal polarity automatically.
- **Continue Reading** — Pins your last opened book right at the top of the library.
- **Unified Gestures** — One consistent gesture map works everywhere (library, reader, settings, bookmarks, updates, about).
- **Faster Panel Draws & Better Battery Detection** — Sends e-ink frames in bulk 4 MHz SPI transfers, drops redundant blank panel clears, saves reading progress *after* rendering the page, and replaces the old voltage threshold with a hysteresis + delta state machine so a freshly unplugged full battery stops showing the charging bolt.

### Offline Web App (No Companion App Needed)
Connect to the reader over your home Wi-Fi (`http://pala-one.local`) or its built-in hotspot (`192.168.4.1`) to open a single-page app served straight from flash:
- **Drop-in `.epub` conversion & auto-compression** — Converts `.epub` files to clean Markdown or plain text in your browser and packs them into `.pbt` / `.md.pbt` automatically before upload.
- **Atomic in-place repacking** — Compress existing `.txt` / `.md` books already on the device; the firmware verifies the decoded stream byte-for-byte against the original before swapping files so progress and bookmarks stay intact.
- **Full-text browser reader** — Scroll the entire book in your browser (including packed `.pbt` books), search with live match highlighting, jump via chapters or bookmarks, see every bookmark highlighted in place, and click anywhere to sync the device's reading position.
- **Library management & JSON backup** — Rename books and folders without losing metadata, toggle books between `.txt` and `.md`, and export/restore a JSON backup of settings, reading progress, and bookmarks (Wi-Fi passwords are never exported).

### Screensavers
- **4-level grayscale on V1.2** — Uses a tuned 153-byte SSD1680/1682 LUT (factory OTP voltages) to render 4 shades of gray, including the sleep padlock badge. Dual-plane `.bin` files degrade cleanly to 1-bit on V1.1 panels.
- **20 rotation slots & fair shuffle** — Shuffles through every populated slot before repeating a round, without repeating across round boundaries.
- **Browser screensaver studio** — Drag-and-drop images or `.bin` files, pick from 10+ dithering algorithms (Floyd-Steinberg, Atkinson, JJN, Stucki, Burkes, Sierra, Bayer, Halftone) with optional serpentine scan, and push a **live preview** straight to the e-ink screen before saving.

### Wi-Fi & Upload
- **Up to 4 saved Wi-Fi networks** — Scans on connect, tries matching networks in strongest-signal order, shows live connection progress and 4-bar RSSI on screen, and lets you tap once to jump straight to the SoftAP hotspot (`PALA-…`, password `palaread`).
- **Scannable QR code** — Upload screen displays a Wi-Fi join QR in hotspot mode or a direct URL QR on your home network.

---

## Install (No Toolchain Needed)

Flash straight from Chrome, Edge, or Opera using the **[Web Installer](https://kasulio.github.io/pala-one-firmware/)**:

- **[Stable](https://kasulio.github.io/pala-one-firmware/stable/)** — Latest tagged `-lf` release (recommended).
- **[Dev](https://kasulio.github.io/pala-one-firmware/dev/)** — Automated builds from `main`.

### Supported Boards
Check the revision printed on the back of your Heltec Wireless Paper PCB:
- **Heltec Wireless Paper V1.1**
- **Heltec Wireless Paper V1.2** *(supports 4-level grayscale screensavers)*

Every image includes both **English and German** and starts in English. After flashing, close the install dialog and use **Apply language over USB** (or change it later in the Web UI under Settings).

### Coming from Upstream Firmware?
- The flash partition layout is unchanged: leave **Erase device** unchecked to keep your books and settings. Still, back up anything you care about first.
- Once installed, on-device OTA updates pull from `kasulio.github.io/pala-one-firmware`. To return to upstream firmware later, flash from the upstream installer or [Pala online flasher](https://flasher.paullagier.com/).

---

## Using the Reader

### Default Controls
Every action can be remapped to any gesture in **Web UI → Settings → Controls**. The **About / Device** screen always shows your active bindings.

| Action | Main Menu | Submenus | Reading | Locked | Default Gesture |
|---|---|---|---|---|---|
| **Next** | Next item | Next item | Next page | — | Short click |
| **Prev** | Previous item | Previous item | Previous page | — | Double click |
| **Home** | First item | Back / Home | Main menu | — | Triple click |
| **Dark Mode** | Toggle dark mode | Toggle dark mode | Toggle dark mode | — | Quadruple click |
| **OK / Menu** | Select / Open | Interact / Toggle | Book menu | — | Long press |
| **Lock** | Lock & sleep | Lock & sleep | Lock & sleep | Unlock | Very long press (≥ 1.5 s) |
| **Bookmark** | — | — | Bookmark page | — | Click + Hold |
| **Rotate** | Flip 180° | Flip 180° | Flip 180° | — | Unassigned |

### Wi-Fi Setup
You can save up to **4 Wi-Fi networks** in two ways:
1. **Improv Serial over USB** — Plug the board in and use **Connect to Wi-Fi** on the [web installer](https://kasulio.github.io/pala-one-firmware/).
2. **Web UI** — Open **Upload** on the reader, scan the hotspot QR code (or connect to `PALA-…` / `palaread` and open `http://192.168.4.1`), then add networks under **Settings → Wi-Fi**.

### OTA Firmware Updates
1. Make sure at least one Wi-Fi network with internet access is saved.
2. Open **Firmware Update** from the main menu.
3. Choose **Stable** or **Dev**, select **Check for update**, then **Install update** using your configured Next / Prev / OK gestures.
4. Once the progress bar finishes, press OK to reboot into the new firmware.

> [!WARNING]
> Battery percentage and charging state are inferred from LiPo voltage readings without a dedicated fuel gauge or VBUS sense pin. While the voltage-delta state machine prevents false charging indicators on freshly unplugged batteries, treat the battery icon as a rough estimate.

<details>
<summary><strong>Storage recovery (blank flash or mount failure)</strong></summary>

If storage cannot be mounted, boot stops at a recovery screen instead of formatting automatically:
- **Try again** retries mounting without touching your files.
- **Erase storage** initializes a blank or unrecoverable filesystem (books and files are erased; NVS settings are kept). Confirming requires stepping past two default **Cancel** prompts and holding the button on the final confirmation.

USB language setup still works from the recovery screen. If the device is locked, unlock it with your configured Lock gesture first.

</details>

---

## Building, Simulating & Developing

### PlatformIO (Recommended)
```bash
pio run -e wireless-paper-v1_2 -t upload   # V1.2 panel
pio run -e wireless-paper-v1_1 -t upload   # V1.1 panel
pio device monitor
```

Build metadata (`FW_VERSION`, `BUILD_GIT_HASH`) is injected into a single file (`src/build_info.cpp`), and compiled objects are cached across checkouts in `~/.platformio/.build-cache` (override or disable with `PALA_OBJECT_CACHE`). See [AGENTS.md](AGENTS.md) for the fastest check per change.

### Device Simulator (`sim/`)
Run the unmodified firmware on your laptop—complete with real click timing, deep-sleep state persistence, and the live Web UI on `http://localhost:8080`—either in an SDL2 window or headless for scripted PNG captures:
```bash
sim/run.sh
# or headless:
cmake -S sim -B sim/build -DPALA_SIM_SDL=OFF && cmake --build sim/build -j8
sim/build/pala_sim --script sim/scripts/smoke.sim --frames /tmp/frames
```
See [sim/README.md](sim/README.md) for controls, scripting commands, and options.

### Markdown Renderer Twin (`tools/md_twin/`)
Renders `.md` and `.txt` books off-device using the firmware's exact paginator, font tables, and Markdown engine—outputting interactive 250×122 HTML flipbooks, ×3 PNGs, or running an automated style/random-seek consistency checker:
```bash
cmake -S tools/md_twin -B tools/md_twin/build && cmake --build tools/md_twin/build -j
tools/md_twin/build/md_twin book.md --check --sizes all
```
See [tools/md_twin/README.md](tools/md_twin/README.md).

### Host Unit Tests
```bash
cmake -S test -B test/build && cmake --build test/build -j8
ctest --test-dir test/build -j8
```
Covers pure C++ modules (`md_style`, `paginator`, `qr_code`, `charge_detect`, `grayscale_pack`, `screensaver_shuffle`, `wifi_creds`, `repack`, etc.) plus Node tests for the browser EPUB, PBT1, dithering, and SPA code. See [test/README.md](test/README.md).

### Codebase Layout
```text
Pala_One_2_1/
├── Pala_One_2_1.ino     # Sketch entry: board selection + setup()/loop()
├── partitions.csv       # ESP32 partition table (1.9 MB OTA slots)
└── src/
    ├── pure/            # Hardware-free C++ (host-testable)
    ├── storage/         # NVS KeyValueStore + library/cache/Wi-Fi persistence
    ├── hal/             # Display (bulk SPI + 4-gray LUT), battery, input, Wi-Fi, OTA
    ├── ui/              # Screens, fonts, sleep, gestures, widgets
    └── web/             # Offline SPA assets + ArduinoJson REST API
sim/                     # SDL2 + headless host device simulator
tools/md_twin/           # Off-device Markdown renderer & consistency checker
test/                    # Host CMake C++ & Node (.mjs) test suite
scripts/                 # Build speed/version helpers, asset/locale generators, release tools
install/                 # ESP Web Tools installer (deployed to gh-pages)
docs/                    # PBT1 format, runtime languages, release integration notes
```

The dependency layering is **pure → storage → hal → ui**. Headers are included from the sketch root (`#include "src/..."`) to preserve Arduino IDE compatibility. See [CONTRIBUTING.md](CONTRIBUTING.md) before opening a PR.

<details>
<summary><strong>Web installer channels, local preview &amp; Arduino IDE notes</strong></summary>

#### Web Installer CI Channels
- Pushing to `main` deploys `/dev/` (`DEBUG_BUILD=1`, git hash shown in library header).
- Tagging `vX.Y.Z-lf` deploys `/stable/` (`DEBUG_BUILD=0`).
- Local preview:
  ```bash
  pio run -e wireless-paper-v1_1 && pio run -e wireless-paper-v1_2
  python scripts/assemble_site.py --channel dev
  python -m http.server 8000 --directory site
  ```

#### Arduino IDE 2 (Legacy / Outdated)
PlatformIO is strongly recommended. If building in Arduino IDE 2: install `esp32` by Espressif, select **Heltec WiFi LoRa 32 V3**, install `heltec-eink-modules` (todd-herbert fork), `Adafruit GFX Library`, `U8g2_for_Adafruit_GFX`, and `ArduinoJson`, uncomment `BOARD_V1_1` or `BOARD_V1_2` in `Pala_One_2_1/Pala_One_2_1.ino`, and select **Tools → Partition Scheme → Custom**.

</details>

---

## License & Copyright

The firmware in this repository is provided for personal and educational use.

Please do not:
- reupload paid project files
- redistribute complete download packages
- resell the project files
- commercially redistribute modified versions of paid assets

The original hardware design, branding, documentation, and paid project assets remain copyright © Paul Lagier.
