# BOOX Picco firmware: hand-off notes

State as of build `0.0.0-dev.1390993` (branch `main-fjunjr`). This is personal firmware for a
BOOX Picco e-ink reader (ESP32-S3, 8 MB PSRAM, 16 MB flash), built on the Muse gadget SDK.

## Ground rules (read first)

- **Branch:** all work is on `main-fjunjr`. Never push to `main`.
- **Flash only the app slot at `0xE0000`.** Never run `idf.py flash` or `idf.py app-flash`:
  they write `0x20000` (the Boox safeboot) and the bootloader, which bricks the boot chain.
  The owner keeps a full flash backup on their PC.
- **No secrets in git.** The repo is public. The sync key, Wi-Fi password and Muse token live in
  `esp32/devices/sdkconfig.picco-local` (git-ignored) and in the device's NVS. Cloud (CI) builds
  must never contain them.
- **Partition table:** nvs `0x9000`, otadata `0x15000`, safeboot (factory) `0x20000`, app slot
  `0xE0000` (ota_0), spiffs `0xF50000`, coredump `0xFD0000`. A two-slot OTA table (ota_1 at
  `0x810000`) exists; `picco_enable_ota.ps1` installs it (backs up the old table first).

## Build and flash

| What | How |
| --- | --- |
| Newest cloud build, no compiling | `irm https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/esp32/tools/picco_flash_latest.ps1 \| iex` |
| Build on the PC with private settings (restores sync key, Muse token) | `irm https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/esp32/tools/picco_all.ps1 \| iex` |
| CI | `.github/workflows/picco-release.yml`: every push to `main-fjunjr` under `esp32/**` builds and publishes the rolling `picco-latest` release (`picco-firmware.bin`, `.sha256`, `latest.json`, partition table) |
| Device log | `python -m esp_idf_monitor -p COM3` (Ctrl+] to quit) |

ESP-IDF v6.0.3. Board overlay: `esp32/devices/sdkconfig.boox-picco`. The firmware's own code is
in `esp32/components/muse/picco/` (Hub UI, reader, sync, apps, AI) and
`esp32/components/muse/boards/board_boox_picco*.c*` (hardware: touch, frontlight, e-ink, sleep).

## Architecture in one page

- **Hub UI** (`picco_ui.cpp`): Home tiles (Continue, Today, Books, Manga, Ask, Catalog, Apps,
  Muse face), readers, Settings, Connect, Sync, Frontlight, Apps. Drawn with FreeInk on the
  `muse_eink` task (16 KB internal stack). Long work must not use big stack buffers there.
- **Reader** (`picco_reader.c`, `picco_formats.c`, `picco_archive.c`): TXT/MD; EPUB to a text
  cache on the card (chapters start with `\f`, pictures are `\x01IMG <path>` lines pointing to
  `.pim` 1-bit bitmaps); PDF text extraction; CBZ/ZIP and manga folders (JPEG and PNG pages,
  PNG decoded row by row with the ROM's tinfl). Inflate keeps its 11 KB decompressor on the heap.
- **Manga pages** are dithered into a 480x800 1-bit bitmap the Hub draws as its screen (not
  pushed straight to the panel). Zoom renders 960x1600 and shows a quarter.
- **Sync** (`picco_sync.c`): Google Apps Script web app (`google-apps-script/Code.gs`) lists
  Drive files; books and manga download first, then news. `synced.txt` on the card records what
  sync put there, so files deleted in Drive are deleted on the Picco (with safety limits). The
  sync key is backed up to `/sdcard/.picco_state/sync_key.json` and restored if NVS loses it.
- **News**: the script reads RSS feeds (Canadian sources first), fetches full article text
  (JSON-LD `articleBody`, else paragraphs) in parallel batches, and writes a Gemini briefing
  every 6 hours from the saved stories. On the Picco, news reads like a feed (swipe up/down),
  read articles are deleted a minute after you leave them, and there's a trash can.
- **Ask** (`picco_ai.c`): Gemini through the script (`action=ai`, key stays in the script).
  Tasks: ask, follow, news, next, app, explain, recap, define, note, suggest. Models:
  `gemini-3.5-flash-lite`, fallback `gemini-3.1-flash-lite`. Web-search grounding is off
  (the free tier has none for Gemini 3+); set `GEMINI_SEARCH_MODEL` to enable it on a paid plan.
- **Apps**: JSON apps in `/sdcard/apps` (checklist, flashcards, quotes, timer, stopwatch,
  countdown, dashboard, weather). Built-ins are written once (NVS `apps_v`). Weather comes
  from the script (`action=weather`, Open-Meteo, no key).
- **Muse**: the SDK's Link core pairs over BLE with the Muse app, then talks to Muse's VM over
  Wi-Fi (Noise over WebSocket). The Picco is text-only (no mic or speaker).

## Memory (the recurring problem)

Internal RAM is the constraint: about 145 KB at boot, much less after Wi-Fi and BLE. TLS,
Wi-Fi RX, SDMMC DMA and Muse all compete for it. Measures in place:

- Code and read-only data run from PSRAM (`SPIRAM_XIP_FROM_PSRAM`), so flash writes leave the
  cache on: setup tasks (`HOMEHUB_SETUP_TASKS_IN_PSRAM`) and Picco jobs (`picco_task.h`) use
  PSRAM stacks first. This fixed Muse provisioning (it needed an 8 KB stack).
- Wi-Fi/LWIP buffers prefer PSRAM; `SPIRAM_MALLOC_ALWAYSINTERNAL=2048`; RX BA window 6;
  BLE max activities 2; firmware DMA reserve 64 KB (`HOMEHUB_DMA_RESERVE_KB`, don't also set
  `SPIRAM_MALLOC_RESERVE_INTERNAL`: config validation rejects it); TCP window 16 KB (required).
- A paired Picco no longer starts the idle BLE stack at boot unless Bluetooth is on in Settings
  (`main/app.c`, same rule as the WG1200). Frees about 37 KB.

## Crash safety

- An RTC guard word (`s_open_guard` in `picco_ui.cpp`) is set while a document opens, a manga
  page renders, or a cover decodes. Found set at start-up: that document isn't reopened (or
  covers are off for that boot). This prevents crash loops.
- Deep sleep clears the light-sleep timer and sets only the timer it needs; more than three
  timer wakes in two minutes boot normally (a sleep-loop backstop).

## Not yet verified on the device (build 1390993)

1. In-book menu (swipe down from the top), text size A-/A+, spacing, margins, chapters, dark.
2. Manga zoom (quarters in manga order) and the page-turn hint on the first three opens.
3. Warmth slider and swipe (the hardware writes match FreeInk's Picco driver; the effect may
   be subtle at low brightness).
4. Ask suggestions (needs the new `Code.gs`).
5. Timer (slider, full-screen sideways digits), stopwatch, weather (needs the new `Code.gs`).
6. Muse registration: was blocked by `link.register held ... DMA-capable RAM is short
   (12755 bytes free; sending needs 16384)`. The BLE change above is meant to fix it.
7. Drive deletion mirror (the first sync only records; deletions start with the second).
8. Sync key restore from the card after a Muse reset.

## Known issues and open items

- **Open question from the owner:** "all of these should be in the Muse face app". Unclear
  whether the Muse face tile should open the tools (timer, stopwatch, weather) instead of the
  face, or the face screen should show them as widgets. Ask before building.
- The Muse setup reset (from the Muse app) wipes Wi-Fi and NVS keys. After one, run
  `picco_all.ps1` once to restore the sync key; the card backup then covers future resets.
- "Ask Muse" typed chat (`HUB_MUSE_CHAT`) has no entry point since Ask became Gemini-only.
  Re-add it inside Ask (only while Muse is connected) if wanted.
- Manga folders with WebP or GIF pages show fewer pages (only JPEG, PNG, BMP, raw decode).
  One synced chapter folder showed 1 page: check its file types.
- Titles in non-Latin scripts show `?`: the fonts are Latin only.
- The full-screen timer and stopwatch refresh every second (partial refreshes): battery cost.
- Canadian RSS feed URLs in `Code.gs` were never verified from here: check the script log for
  `the feed answered 404`.
- The Apps Script must be redeployed (new version) after each `Code.gs` change; run
  `syncRssFeeds` with Run, not the debugger (its own time limit).

## Apps Script settings (Script Properties)

`PICCO_SYNC_TOKEN`, `INBOX_FOLDER_ID`, `GEMINI_API_KEY`, optional `GEMINI_MODEL`,
`GEMINI_FALLBACK`, `GEMINI_SEARCH_MODEL`, `BRIEF_FOCUS`, `AI_PROVIDER` (`gemini` or `claude`),
`CLAUDE_API_KEY`, `CLAUDE_MODEL`. Deployment: Execute as Me, Who has access Anyone.
