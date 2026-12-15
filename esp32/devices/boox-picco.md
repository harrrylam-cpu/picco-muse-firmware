# BOOX Picco (Onyx BOOX Tiles) — Muse Gadget Custom Firmware

Custom ESP-IDF v6.0.3 firmware for the **BOOX Picco** (ESP32-S3, 16 MB flash, 8 MB octal PSRAM, 3.97" 480×800 SSD1677/SSD2677 monochrome E-Ink, TMA525C touch, warm/cool I2C frontlight, 4-bit SDMMC microSD, SGM41562 charger, PCF8563 RTC).

## Features Included

- **Muse Agent (Text-First):** Pairs with the Muse app via BLE/Wi-Fi using your SDK token (`gadgets.muse.ai`), exposes an **Ask Muse** screen with quick prompts (*Morning Briefing*, *Summarize Book*), an on-screen touch keyboard, and automatic reply archiving to `/sdcard/muse/`.
- **News, Books, and Manga Readers:** Dedicated Home Hub tiles for `/sdcard/news`, `/sdcard/books`, and `/sdcard/manga` (4-level dithered grayscale renderer for 480×800 manga pages), with persistent reading positions in `/sdcard/.picco_state/` and physical page-turn buttons.
- **File formats (new, uncompiled):** `.txt`/`.md`, **`.epub`** (spine converted once to a UTF-8 text cache in `/sdcard/.picco_cache/`), **`.pdf`** (best-effort text extraction; scanned or CID-font PDFs report "not supported" — convert them to EPUB first), and **`.cbz`** manga/comics (JPEG pages, natural-sorted, scaled to 480x800 grayscale, landscape spreads rotated). PNG/WebP pages inside a CBZ are not decoded yet — convert them to JPEG when preparing the archive. Code: `picco_archive.c` (ZIP), `picco_formats.c` (EPUB/PDF/CBZ).
- **Google Drive & RSS Sync Bridge:** HTTPS delta sync via [`google-apps-script/Code.gs`](../../google-apps-script/Code.gs) — syncs News (auto-fetched from RSS feeds), Books, and Manga from `/Picco/` in your Google Drive.
- **OPDS 1.2 Catalog Search & Direct Download:** On-device search (via touch keyboard) and direct `.epub`/`.cbz` download from Standard Ebooks, Project Gutenberg, or your own Calibre-Web / Komga / Kavita server.
- **Wi-Fi, Bluetooth, Frontlight, RTC/NTP, USB Drive & Deep Sleep:**
  - Full Wi-Fi scan/connect & BLE pairing in Settings (swipe left or tap **Settings**).
  - Dual-channel warm/cool frontlight sliders (persisted in NVS).
  - PCF8563 hardware RTC synced automatically over NTP when Wi-Fi connects.
  - USB-C Drive mode toggle (unmounts `/sdcard` cleanly for host access).
  - Deep sleep keeps the last E-Ink frame on screen and wakes on the Power button (`GPIO2`).
  - Physical slide switch (`GPIO6`) toggles between the **Picco Hub/Reader** and the **Muse Face**.

## 1. Set Your Muse SDK Token

Get an SDK token from [gadgets.muse.ai/settings/sdk-tokens](https://gadgets.muse.ai/settings/sdk-tokens), then set it in menuconfig:

```sh
. ~/esp/esp-idf-v6/export.sh
cd esp32
idf.py -B build-boox-picco -DIDF_TARGET=esp32s3 \
  -DSDKCONFIG=build-boox-picco/sdkconfig \
  -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;devices/sdkconfig.muse;devices/sdkconfig.boox-picco" \
  menuconfig
# Navigate to: ESP32 Device SDK -> Muse Gadgets SDK token
```

## 2. Build

```sh
idf.py -B build-boox-picco -DIDF_TARGET=esp32s3 \
  -DSDKCONFIG=build-boox-picco/sdkconfig \
  -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;devices/sdkconfig.muse;devices/sdkconfig.boox-picco" \
  build
```

## 3. Test in Emulator First (`eink-qemu`)

Before flashing your physical Picco, you can load `build-boox-picco/muse-gadget.bin` directly in [serialx/eink-qemu](https://serialx.github.io/eink-qemu/?device=picco) in Chrome.

## 4. Safe App-Only Flash (Preserves Stock Bootloader & `safeboot`)

**Important:** Flash **only** the `app` (`ota_0`) partition at `0xE0000` so the vendor bootloader, NVS, and `safeboot` factory recovery partition remain intact:

```sh
esptool.py --chip esp32s3 --baud 921600 write_flash 0xE0000 build-boox-picco/muse-gadget.bin
```

## 5. Pair with Muse App

1. Open the **Muse** app on iOS/Android → **Settings → Developer mode → Allow community devices**.
2. Go to **Settings → Devices → Add Device** and select the device prefixed with `MuseGadget-Picco`.
3. Drop `/sdcard/picco_config.json` onto your microSD card (see [`google-apps-script/README.md`](../../google-apps-script/README.md)) to enable Google Drive & RSS sync and custom OPDS servers.
