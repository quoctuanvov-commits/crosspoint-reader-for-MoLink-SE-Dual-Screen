# CrossPoint Reader — MoLink SE Dual Screen

> Open-source firmware fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) tailored specifically for the **MoLink SE Dual Screen** (`墨龄 SE 双屏版`), using the [quoctuanvov-commits/freeink-sdk](https://github.com/quoctuanvov-commits/freeink-sdk) hardware SDK (`molink-se-custom` branch).
>
> **Unofficial community project — not affiliated with or endorsed by MoLink (MoLing) Project or any device manufacturer.**

Community-built, customizable e-reader firmware — bringing CrossPoint's EPUB/XTC/TXT reading engine, custom Home Dashboard, Vietnamese typography, dual-screen OLED HUD, and wireless workflows to the **MoLink SE Dual Screen**.

## Hardware Compatibility (READ FIRST)

> [!CAUTION]
> **Flash this firmware ONLY on the exact MoLink SE Dual Screen hardware listed below.**
> Flashing onto incompatible devices (such as **MoLink Standard** single-screen without OLED, other unknown board revisions, or Xteink devices) will fail to boot or leave the screen blank and buttons unresponsive.

| Component | Supported Hardware Specification (`molink_se`) |
| :--- | :--- |
| **Model** | **MoLink SE Dual Screen** (`ESP32-S3-N16R8`, 16 MB Quad Flash + 8 MB OPI PSRAM) |
| **Main E-Ink Display** | `4.26"` `800×480` `SSD1677` on SPI (`SCLK=11, MOSI=12, CS=10, DC=9, RST=8, BUSY=7`) |
| **Secondary OLED** | `256×64` `SSD1362` mono/dual-plane OLED on SPI (`SCLK=14, MOSI=13, CS=17, DC=15, RST=16`) |
| **Buttons** | 3 side buttons (`UP=GPIO2, MID/CONFIRM=GPIO0, DOWN=GPIO1`) + `POWER=GPIO4` |
| **Storage** | 4-bit SDMMC microSD (`CLK=41, CMD=40, D0=48, D1=47, D2=38, D3=39, TF_PWR=42 active-LOW`) |
| **Sensors / Power** | I2C (`SDA=5, SCL=6`): `BQ25890` PMIC/charger, `PCF8563`/`HT8563` RTC, `LIS2DH12` IMU, `FUSB302B` |
| **Touch / Frontlight / Audio** | None (`NO_TOUCH`, `NO_FRONTLIGHT`, `NO_AUDIO`) |

## MoLink SE Dual Screen Highlights

- **Upgraded Text Anti-Aliasing (`v0.3`)**: 4-table balanced one-pass `SSD1677` text AA (`Normal` / `First` / `Periodic` / `Clean` via `TextPagePolicy`, 19 frames) plus tuned TTF/OTF quantization (`76 / 122 / 168`) for faster turns, deeper ink, cleaner whites, and crisper Vietnamese diacritics.
- **First-Boot Welcome & Setup Wizard (`v0.2`)**: greets new users on first startup and walks through Display Language (Tiếng Việt / English / 35 languages), Timezone & Date/Time (offline manual clock editor + Wi-Fi NTP sync), Home Theme, Weather City, Auto-Sleep, 180° Auto-Flip, and OLED mode.
- **Secondary `SSD1362` OLED HUD**: live clock, Vietnamese Lunar Calendar (`LunarCalendar`), Wi-Fi & Bluetooth page-turner status icons, charging bolt + battery %, focused Home icon preview, Settings sub-menu marquee, and 15-second Reader chapter marquee on book open or chapter change.
- **Custom Home Dashboard**: reading cover, progress %, speed (`tr/p`), remaining time estimate, Solar + Vietnamese Lunar calendar countdowns, Open-Meteo weather, daily reading goal streak, and quotes.
- **Built-in Open-License Typography**: ships with SIL OFL `Noto Sans` (reader) and UFL `Ubuntu` (UI), with full Vietnamese and Latin support out of the box. Add any preferred `.ttf`, `.otf`, `.ttc`, or `.cpfont` font to your SD card or bake your own into the ROM.
- **Controls & Auto-Flip**: `LIS2DH12` 180° opposite-hand portrait auto-flip (never switches to landscape), double-press `POWER` to return Home, long-press `POWER` menu (Restart / Power Off / Sleep), double-press `MID/CONFIRM` Back, and sequential `/sleep/*.bmp` sleep wallpapers.

---

## Core CrossPoint Features

- **Reader engine**: EPUB 2/3 rendering with embedded-style option, image handling, hyphenation, kerning, adaptive table layouts, native CJK ruby annotations, chapter navigation, footnotes, bookmarks, dictionary lookups ([StarDict](docs/dictionary.md)), go-to-percent, auto page turn, orientation control, focus reading, KOReader progress sync and more.

- **Various formats**: native handling for `.epub`, `.xtc/.xtch`, `.txt`, and `.bmp`.

- **Highlights and clippings**: save excerpts as clippings via the reader menu. Enable Sync Clippings to sync saved excerpts through a compatible CrossPoint Sync server. See [Clippings and Highlights](USER_GUIDE.md#53-clippings-and-highlights).

- **Screenshots.**

- **Custom fonts**: install your favorite fonts on the SD card.

- **Bluetooth page turners**: pair a remote under Settings → Connectivity → Bluetooth Page Turner. Map short and long presses to page turns, chapter navigation, the reader menu, or clipping selection.

- **USB Drive mode**: access the microSD card directly as a USB mass-storage drive over USB-C.

- **Library workflow**: indexed title/author search, recently-added and alphabetical views, multilingual grouping, folder browser, recent books, and SD-cache management.

- **Wireless workflows**:
  
  - File transfer web UI
  - EPUB Optimizer
  - Web settings UI/API (edit many device settings from browser)
  - WebSocket fast uploads
  - WebDAV handler
  - AP mode (hotspot) and STA mode (join existing Wi-Fi), both with QR helpers
  - Calibre wireless connect flow
  - OPDS browser with saved servers (up to 8), search, pagination, and direct download; hold Back for one second and release in a catalog to return to the main menu
  - OTA update checks and installs from GitHub releases

- **Customization**: night mode, multiple themes (Classic, Lyra, Lyra Extended, RoundedRaff), sleep screen modes including transparent overlays, front/side button remapping, status bar controls, power-button behavior, refresh cadence, and more.

- **Localization**: 34 UI languages and counting, including CJK font fallback and RTL support.

- **SD card plugins**: install plugins for book catalogs, downloads, and tools in the device's web interface. Enable Plugins under Settings → Connectivity to show them on Home. On-device plugins use existing firmware screens and operations. JavaScript runs in a browser on your phone or computer, and its page must stay open while it works. Plugins follow [CrossPoint's reading-focused scope](SCOPE.md#out-of-scope). See the [plugin guide](docs/sd-plugins.md).

### Coming soon:

- More themes.

- Much more! stay tuned.

---

## Install Firmware

> [!IMPORTANT]
> **Stock MoLink SE firmware is proprietary and has no official public download link.** Back up the full 16 MB SPI flash before flashing anything so you can always restore stock firmware later.

### 1. Prerequisites

Install [`esptool`](https://github.com/espressif/esptool):

```bash
pip install esptool
```

Connect the MoLink SE Dual Screen to your computer over **USB-C** (power the device on) and find its serial port:
- **macOS**: `/dev/cu.usbmodem*` (`ls /dev/cu.usb*`)
- **Linux**: `/dev/ttyACM0` (or check `dmesg`)
- **Windows**: `COMx` in Device Manager

> **Bootloader tip**: If the port doesn't respond or fails to connect, hold the **Middle / Confirm (`GPIO0`)** button while plugging in USB-C (or tapping Power/Reset), then release to stay in ESP32-S3 Download Mode.

### 2. Back Up Stock 16 MB Flash (Strongly Recommended)

```bash
esptool --chip esp32s3 --port /dev/cu.usbmodem101 --baud 921600 read-flash 0x0 0x1000000 molink_se_stock_16mb_backup.bin
```

### 3. First-Time Flash (Replacing Stock Firmware)

Download **`crosspoint-molink-se-v*.factory.bin`** from [GitHub Releases](https://github.com/quoctuanvov-commits/crosspoint-reader-for-MoLink-SE-Dual-Screen/releases) and flash at offset **`0x0`**:

```bash
esptool --chip esp32s3 --port /dev/cu.usbmodem101 --baud 921600 write-flash 0x0 crosspoint-molink-se-v0.3.factory.bin
```

> [!WARNING]
> **Why `.factory.bin` at `0x0` is required for first-time installs:**
> - Flashing the app-only `.bin` at `0x0` will **fail to boot** (it has no bootloader or partition table).
> - Flashing the app-only `.bin` at `0x10000` over stock can still **boot back into the old stock OS** if stock `otadata` (`0xe000`) pointed to `app1` (`0x650000`). `.factory.bin` flashes bootloader, partition table, `otadata` (`app0`), and firmware together cleanly.

### 4. Upgrading an Existing CrossPoint Install

Once CrossPoint for MoLink SE is already running, update via:
- **Wi-Fi OTA**: **Settings → System → Check for updates**
- **SD Card**: copy `crosspoint-molink-se-v*.bin` to your microSD card and select it in **Settings → System → SD Firmware Update**
- **USB app-only** (writes `0x10000` without wiping NVS):
  ```bash
  esptool --chip esp32s3 --port /dev/cu.usbmodem101 --baud 921600 write-flash 0x10000 crosspoint-molink-se-v0.3.bin
  ```

See [MOLINK_SE.md](./MOLINK_SE.md) for SD card customization (`/sleep/`, `/dashboard/*`) and troubleshooting.

---

## Adding Custom Fonts (SD Card or Baked into Firmware)

The firmware uses SIL OFL `Noto Sans` and UFL `Ubuntu` by default (full Vietnamese + Latin coverage). You can add any font you like (such as Literata, Lora, Bookerly, etc.) using either method below:

### Option A: Add Fonts on the SD Card (Recommended, No Reflash Needed)

1. **Copy directly to microSD (`/.fonts/` or `/fonts/`)**:
   Because the MoLink SE Dual Screen has 8 MB PSRAM, copy `.ttf`, `.otf`, or `.ttc` files (or `.cpfont` packs for faster rendering) into `/fonts/<FontName>/` or `/.fonts/<FontName>/` on your microSD card.
   *(Or start **File Transfer** via Wi-Fi and upload `.ttf`/`.otf`/`.cpfont` in the web UI **Fonts** tab, or browse online fonts in **Settings → Reader → Manage Fonts**.)*
2. **Activate on the reader**:
   Open **Settings → Reader → Font Family** and pick your added font. See [./docs/sd-card-fonts.md](./docs/sd-card-fonts.md) for style/weight file naming, or convert fonts to `.cpfont` locally with `lib/EpdFont/scripts/fontconvert_sdcard.py`.

### Option B: Embed Your Own Default Font into the ROM (From Source)

1. Place your `.ttf`/`.otf` font files in a subfolder under `lib/EpdFont/builtinFonts/source/` (verify the font's license allows redistribution if publishing your build).
2. Update `lib/EpdFont/scripts/convert-builtin-fonts.sh` to point the `notosans_*` (reader) and/or `ubuntu_*` (UI) rules at your font files and run:
   ```bash
   ./lib/EpdFont/scripts/convert-builtin-fonts.sh
   ```
3. Update `STR_NOTO_SANS` in `lib/I18n/translations/*.yaml` if desired, then rebuild and flash with `pio run -e molink_se -t upload`.

---

## Documentation

- [MoLink SE Dual Screen Guide](./MOLINK_SE.md)
- [User Guide](./USER_GUIDE.md)
- [Web server usage](./docs/webserver.md)
- [Web server endpoints](./docs/webserver-endpoints.md)
- [Project scope](./SCOPE.md)

---

## Build from Source

### Prerequisites

- [pioarduino PlatformIO Core](https://github.com/pioarduino/platformio-core) or [VS Code + pioarduino IDE](https://github.com/pioarduino/pioarduino-vscode-ide)
- Python 3.8+
- USB-C data cable

### Setup

```bash
git clone --recursive -b molink-se-custom https://github.com/quoctuanvov-commits/crosspoint-reader-for-MoLink-SE-Dual-Screen.git
cd crosspoint-reader-for-MoLink-SE-Dual-Screen

# if cloned without --recursive:
git submodule update --init --recursive
```

### Build & flash (`molink_se`)

```bash
pio run -e molink_se
pio run -e molink_se -t upload
```

Build outputs are generated at `.pio/build/molink_se/firmware.factory.bin` (`0x0`) and `.pio/build/molink_se/firmware.bin` (`0x10000`).

### Debugging

After flashing the new features, it’s recommended to capture detailed logs from the serial port.

First, make sure all required Python packages are installed:

```python
python3 -m pip install pyserial colorama matplotlib
```

After that run the script:

```sh
# For Linux
# This was tested on Debian and should work on most Linux systems.
python3 scripts/debugging_monitor.py

# For macOS
python3 scripts/debugging_monitor.py /dev/cu.usbmodem2101
```

Minor adjustments may be required for Windows.

---

## Internals

CrossPoint Reader is pretty aggressive about caching data down to the SD card to minimise RAM usage. The ESP32-C3 only has ~380KB of usable RAM, so we have to be careful. A lot of the decisions made in the design of the firmware were based on this constraint.

### Data caching

The first time chapters of a book are loaded, they are cached to the SD card. Subsequent loads are served from the
cache. This cache directory exists at `.crosspoint` on the SD card. The structure is as follows:

```text
.crosspoint/
├── epub_<hash>_<size>_<mtime>/ # one directory per book path and source identity
│   ├── progress.bin     # reading position (chapter, page, etc.)
│   ├── cover.bmp        # generated cover image
│   ├── book.bin         # metadata: title, author, spine, TOC
│   ├── css_rules.cache  # parsed CSS rule cache
│   ├── img_*            # rendered image cache files
│   └── sections/        # per-chapter layout cache
│       ├── 0.bin
│       ├── 1.bin
│       └── ...
├── settings.json        # device settings
├── state.json           # resume/runtime state
└── recent.json          # recent books list
```

CrossPoint 2.0.0 stores bookmarks and clippings outside the book cache, so they stay available after an upgrade. The first time CrossPoint uses a book after upgrading, it moves its older `epub_<hash>` cache to the new size-and-date key and keeps the reading position. Chapter layout is rebuilt once. Replacing a book outside CrossPoint selects a new cache when the file size or modification time changes.

To remove old caches, use **Clear Reading Cache** in reader settings. This clears all saved reading positions, but keeps bookmarks and clippings. Do not delete `/.crosspoint` to clear the cache. That folder also holds bookmarks, clippings, and device settings.

For more details on the internal file structures, see the [file formats document](./docs/file-formats.md).

---

## Contributing

Contributions are welcome. If you're new to the codebase, start with the [contributing docs](./docs/contributing/README.md). For things to work on, check the [ideas discussion board](https://github.com/crosspoint-reader/crosspoint-reader/discussions/categories/ideas) — leave a comment before starting so we don't duplicate effort.

Everyone here is a volunteer, so please be respectful and patient. For governance and community expectations, see [GOVERNANCE.md](./GOVERNANCE.md).

---

## Community forks

One of the best things about open source is that anyone can take the code in a different direction. If you need something outside CrossPoint's [scope](./SCOPE.md), check out the community forks:

- [CrossInk](https://github.com/uxjulia/CrossInk) — UX focused with minimal reading stats and broader customizations for the reading experience.

- [papyrix-reader](https://github.com/bigbag/papyrix-reader) — Adds FB2 and MD format support. Actively maintained with Arabic script support. Custom themes.

- [inx](https://github.com/obijuankenobiii/inx) — Completely reimagines the user interface with tabbed navigation.

- [Witch(hunt) Reader](https://github.com/jpirnay/witchhunt-reader) — More faithful CSS styling and background work for slightly snappier interaction. Weather information panel. Markdown support.

**Note:** Many of these features will make their way into CrossPoint over time. Each project chooses its own priorities and tradeoffs.

Want to build your own device? Be sure to check out the [Silkscreen](https://silkscreenreader.com) project or [OnePage Reader](https://github.com/MoveCall/onepage-reader).

---

CrossPoint Reader is an **unofficial community project and is not affiliated with MoLink (MoLing) Project, Xteink, or any device manufacturer**.
