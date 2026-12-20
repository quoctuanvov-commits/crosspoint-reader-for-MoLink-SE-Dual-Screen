# CrossPoint Reader for Molink SE Dual Screen

An open-source [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) firmware fork tailored for the **Molink SE Dual Screen** (`ESP32-S3-N16R8`, `4.26"` `800×480` SSD1677 E-ink + `256×64` `SSD1362` secondary OLED), using the forked [Free-Ink SDK](https://github.com/quoctuanvov-commits/freeink-sdk) (`molink-se-custom` branch).

> **Unofficial community project — not affiliated with or endorsed by MoLink (MoLing) Project.**

## Highlights for Molink SE Dual Screen

- **Upgraded Text Anti-Aliasing (`v0.3`)**: Enables the 4-table balanced one-pass `SSD1677` text AA pipeline (`Normal` / `First` / `Periodic` / `Clean` via `TextPagePolicy`, 19 frames) plus tuned TTF/OTF quantization (`76 / 122 / 168`) for sharper strokes, deeper black ink, and cleaner page backgrounds.
- **First-Boot Welcome & Setup Wizard (`v0.2`)**: Greets new users on startup and walks through Language, Timezone & Date/Time (offline manual editor + Wi-Fi NTP sync), Home Theme, Weather City, Auto-Sleep, Auto-Flip 180°, and OLED mode.
- **Secondary `SSD1362` OLED Support**:
  - Fixed `SSD1362` initialization and `0xA6` display-off register conflict, tuned to clean dual-plane mono rendering (`HalOled::presentMonoPlanes`).
  - **Home / Menu / Overlay HUD**: Shows focused Home tile name, Settings sub-menu previews with smooth marquee for long values, and modal Power menu feedback.
  - **Reader HUD**: Displays live clock, reading session timer, battery percentage + charging bolt, page/progress/pace, and active chapter title scrolling horizontally for 15 seconds on book entry or chapter change (auto-sleeps afterward without waking on routine page turns).
  - **Solar + Vietnamese Lunar Calendar** in the status bar (`LunarCalendar`), plus live **Wi-Fi**, **Bluetooth remote**, **USB charging**, and battery indicators.
- **Home Dashboard (`DashboardRenderer`)**:
  - Current book cover, reading percentage, speed (`tr/p`), remaining time estimate, pages read today & daily average.
  - Solar/Vietnamese lunar date box + upcoming event countdowns.
  - Weather summary (Open-Meteo via Wi-Fi), daily reading goal streak bar, and rotating quotes.
- **Built-in Open-License Typography**: Bundles SIL OFL `Noto Sans` (reader) and UFL `Ubuntu` (UI) with Vietnamese glyph support; add any custom `.ttf`/`.otf`/`.ttc`/`.cpfont` font to `/fonts/` or `/.fonts/` on your SD card.
- **Ergonomic Controls & Auto-Flip**:
  - Accelerometer-based 180° opposite-hand flip (stays portrait, never switches to landscape).
  - Double-press Power returns directly to Home (`molinkPwrHomeV2`).
  - Long-press Power opens Restart / Power Off / Sleep menu (`PowerMenu`).
- **Sequential Sleep Wallpapers**: Cycles sequentially through custom BMP images in `/sleep/` or `/.sleep/` (`/.crosspoint/sleep_seq.txt`).

## SD Card Customization

Optional files on your microSD card root:

- `/fonts/<Name>/*.ttf` (or `.otf`, `.ttc`, `.cpfont`) — Custom reader fonts selectable in **Settings → Reader → Font Family** (also supports `/.fonts/`).
- `/sleep/*.bmp` or `/.sleep/*.bmp` — Custom sleep images (`480×800` recommended), cycled sequentially.
- `/dashboard/oled.txt` — Plain UTF-8 text scrolled on the OLED when idle outside the reader.
- `/dashboard/config.json` — City coordinates and reading goal (`city`, `lat`, `lon`, `dailyGoalMinutes`, `mixClippings`).
- `/dashboard/events.json` — Countdown event list (`name`, `type`: `"solar"` | `"lunar"`, `month`, `day`).
- `/dashboard/quotes.txt` — Extra quotes (`Quote — Author` per line).

## Hardware Compatibility

- **Compatible ONLY with**: **MoLink SE Dual Screen** (`ESP32-S3-N16R8`, 16 MB Quad Flash, 8 MB OPI PSRAM, `4.26"` `800×480` `SSD1677` main panel, `256×64` `SSD1362` OLED, 3 side keys + Power key, 4-bit SDMMC, `BQ25890`, `PCF8563`, `LIS2DH12`).
- **Do NOT flash onto**: **MoLink Standard** (single-screen without OLED) or any other e-reader model/board revision.

## Flash Prebuilt Releases (Recommended)

1. **Back up stock 16 MB flash first** (no public stock download exists):
   ```bash
   esptool --chip esp32s3 --baud 921600 read-flash 0x0 0x1000000 molink_se_stock_16mb_backup.bin
   ```
2. **First install from stock firmware**: download **`crosspoint-molink-se-v*.factory.bin`** from [GitHub Releases](https://github.com/quoctuanvov-commits/crosspoint-reader-for-MoLink-SE-Dual-Screen/releases) and flash at **`0x0`**:
   ```bash
   esptool --chip esp32s3 --baud 921600 write-flash 0x0 crosspoint-molink-se-v0.3.factory.bin
   ```
   *(If the serial port does not connect, hold the **Middle / Confirm (`GPIO0`)** button while plugging in USB-C or tapping Power/Reset to force ESP32-S3 Download Mode.)*
3. **Upgrading an existing CrossPoint install**: use **Settings → System → Check for updates** (Wi-Fi OTA), **SD Firmware Update** with `crosspoint-molink-se-v*.bin`, or flash the `.bin` at `0x10000`.

## Build & Flash from Source (`molink_se`)

Make sure submodules are initialized so `freeink-sdk` (`molink-se-custom`) is checked out:

```bash
git clone --recursive -b molink-se-custom https://github.com/quoctuanvov-commits/crosspoint-reader-for-MoLink-SE-Dual-Screen.git
cd crosspoint-reader-for-MoLink-SE-Dual-Screen
pio run -e molink_se
```

Flash directly over USB:

```bash
pio run -e molink_se -t upload
```

Or flash the combined factory binary from `0x0`:

```bash
esptool --chip esp32s3 --baud 921600 write-flash 0x0 .pio/build/molink_se/firmware.factory.bin
```

> **Note**: Flashing replaces the vendor firmware. Always keep your `molink_se_stock_16mb_backup.bin` dump before flashing custom firmware.

## Tips & Troubleshooting

- **Same cover gallery on Auto-Sleep as Power button**: enabled by default in `molink_se`; if you previously tested Quick Resume, ensure **Settings → Display → Quick Resume on Auto-Sleep** (`Khôi phục nhanh khi hết giờ`) is **Off**.
- **Wi-Fi weak-signal routers**: the MoLink SE uses a compact internal ceramic RF chip antenna (`RF1`) with lower link budget than laptops/phones; if an edge-of-range AP times out, move closer to the router or test with a phone hotspot first.

## Credits & License

- Built on [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) and [Free-Ink SDK](https://github.com/Free-Ink/freeink-sdk).
- Licensed under the repository's existing open-source license ([LICENSE](./LICENSE)).
- Unofficial community project — not affiliated with or endorsed by MoLink (MoLing) Project.
