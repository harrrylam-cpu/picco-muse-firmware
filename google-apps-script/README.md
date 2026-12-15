# BOOX Picco — Google Drive & RSS Sync Bridge

This Google Apps Script Web App acts as a lightweight HTTPS sync server between your Google Drive, RSS news feeds, and your ESP32-S3 BOOX Picco.

## Setup (3 Minutes)

1. Go to [script.google.com](https://script.google.com) and click **New project**.
2. Replace the contents of `Code.gs` with [`Code.gs`](Code.gs).
3. Customize `RSS_FEEDS` at the top of `Code.gs` with your preferred news feeds.
4. Open **Project Settings** (gear icon) → **Script Properties** → **Add script property**:
   - Property: `PICCO_SYNC_TOKEN`
   - Value: a strong random secret (e.g., 32 hex chars).
5. Run `syncRssFeeds` once manually from the editor to authorize Google Drive & UrlFetch permissions and create `/Picco/{News,Books,Manga,.state}` in your Drive.
6. Click **Deploy** → **New deployment** → **Web app**:
   - Execute as: **Me**
   - Who has access: **Anyone** (requests are still gated by `PICCO_SYNC_TOKEN`).
7. Copy the deployed Web App URL (`https://script.google.com/macros/s/.../exec`).
8. Optional: In the left sidebar → **Triggers** → **Add Trigger** → run `syncRssFeeds` on a **Time-driven** schedule (e.g. every 2 hours).

## Configuring Your BOOX Picco

Drop a `picco_config.json` file in the root of your microSD card (via USB-C Drive mode or card reader), or enter the values directly using the on-device keyboard in **Sync → Configure**:

```json
{
  "gas_url": "https://script.google.com/macros/s/YOUR_DEPLOYMENT_ID/exec",
  "gas_token": "YOUR_PICCO_SYNC_TOKEN",
  "opds_servers": [
    { "name": "Standard Ebooks", "url": "https://standardebooks.org/feeds/opds" },
    { "name": "Project Gutenberg", "url": "https://m.gutenberg.org/ebooks.opds/" },
    { "name": "My Calibre-Web", "url": "http://192.168.1.50:8083/opds" }
  ],
  "ntp_tz": "PST8PDT,M3.2.0,M11.1.0"
}
```
