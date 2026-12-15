/**
 * BOOX Picco — Google Drive & RSS Sync Bridge (Google Apps Script)
 *
 * Exposes a lightweight HTTPS JSON + file-download API for the ESP32-S3 BOOX Picco
 * so the device never needs interactive Google OAuth2 on-device.
 *
 * Folder layout in Google Drive (auto-created on first run):
 *   /Picco/News   — RSS articles fetched & stripped to clean .txt/.md by syncRssFeeds()
 *   /Picco/Books  — Your .epub, .pdf, .txt, .md books
 *   /Picco/Manga  — Your .cbz (JPEG pages) or pre-dithered 480x800 image folders
 *   /Picco/.state — Synced reading progress (progress.json)
 *
 * Setup:
 *   1. Open https://script.google.com -> New Project -> paste this file as Code.gs.
 *   2. In Project Settings -> Script Properties, add:
 *        PICCO_SYNC_TOKEN = <a strong random secret string>
 *   3. Deploy -> New deployment -> Web app -> Execute as: Me, Who has access: Anyone.
 *   4. Copy the Web App URL and your token into /sdcard/picco_config.json on the Picco
 *      (or enter them in Settings -> Sync on the device).
 *   5. Optional: Add a time-driven trigger for syncRssFeeds() (e.g., every 2 hours).
 */

const ROOT_FOLDER_NAME = 'Picco';
const SUBFOLDERS = ['News', 'Books', 'Manga', '.state'];
const MAX_NEWS_AGE_DAYS = 7;
const MAX_ARTICLES_PER_FEED = 8;

// Configure your RSS / Atom news feeds here:
const RSS_FEEDS = [
  { name: 'HackerNews', url: 'https://hnrss.org/frontpage?count=10' },
  { name: 'NPR', url: 'https://feeds.npr.org/1001/rss.xml' },
  { name: 'BBC_Tech', url: 'https://feeds.bbci.co.uk/news/technology/rss.xml' },
  { name: 'ArsTechnica', url: 'https://feeds.arstechnica.com/arstechnica/index' },
];

function getConfiguredToken_() {
  const props = PropertiesService.getScriptProperties();
  return props.getProperty('PICCO_SYNC_TOKEN') || '';
}

function isAuthorized_(e) {
  const expected = getConfiguredToken_();
  if (!expected) return false;
  const provided = (e && e.parameter && e.parameter.token) ? String(e.parameter.token) : '';
  return provided.length > 0 && provided === expected;
}

function jsonResponse_(obj) {
  return ContentService
    .createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}

function getOrCreateRoot_() {
  const it = DriveApp.getFoldersByName(ROOT_FOLDER_NAME);
  const root = it.hasNext() ? it.next() : DriveApp.createFolder(ROOT_FOLDER_NAME);
  const folders = {};
  SUBFOLDERS.forEach(function (name) {
    const sub = root.getFoldersByName(name);
    folders[name] = sub.hasNext() ? sub.next() : root.createFolder(name);
  });
  return { root: root, folders: folders };
}

function collectFiles_(folder, prefix, out) {
  const files = folder.getFiles();
  while (files.hasNext()) {
    const f = files.next();
    if (f.isTrashed()) continue;
    out.push({
      id: f.getId(),
      path: prefix + '/' + f.getName(),
      name: f.getName(),
      size: f.getSize(),
      updated: Math.floor(f.getLastUpdated().getTime() / 1000),
    });
  }
  const subdirs = folder.getFolders();
  while (subdirs.hasNext()) {
    const d = subdirs.next();
    if (d.isTrashed()) continue;
    collectFiles_(d, prefix + '/' + d.getName(), out);
  }
}

/**
 * GET endpoint:
 *   ?action=manifest&token=...            -> JSON list of all files under /Picco/{News,Books,Manga}
 *   ?action=download&id=<fileId>&token=... -> Base64 or raw text content of file (chunkable via offset/limit)
 *   ?action=sync_news&token=...           -> Triggers an immediate RSS fetch, then returns updated manifest
 */
function doGet(e) {
  if (!isAuthorized_(e)) {
    return jsonResponse_({ ok: false, error: 'unauthorized' });
  }

  const action = (e.parameter && e.parameter.action) ? String(e.parameter.action) : 'manifest';
  const tree = getOrCreateRoot_();

  if (action === 'sync_news') {
    syncRssFeeds();
    // fall through to return fresh manifest
  }

  if (action === 'manifest' || action === 'sync_news') {
    const items = [];
    collectFiles_(tree.folders.News, 'news', items);
    collectFiles_(tree.folders.Books, 'books', items);
    collectFiles_(tree.folders.Manga, 'manga', items);
    items.sort(function (a, b) { return b.updated - a.updated; });
    return jsonResponse_({
      ok: true,
      server_time: Math.floor(Date.now() / 1000),
      count: items.length,
      items: items,
    });
  }

  if (action === 'download') {
    const fileId = e.parameter.id;
    if (!fileId) return jsonResponse_({ ok: false, error: 'missing_id' });
    try {
      const file = DriveApp.getFileById(fileId);
      const blob = file.getBlob();
      const bytes = blob.getBytes();
      const offset = parseInt(e.parameter.offset || '0', 10);
      const limit = parseInt(e.parameter.limit || '65536', 10);
      const end = Math.min(bytes.length, offset + limit);
      const slice = bytes.slice(offset, end);
      const b64 = Utilities.base64Encode(slice);
      return jsonResponse_({
        ok: true,
        id: fileId,
        name: file.getName(),
        total: bytes.length,
        offset: offset,
        length: slice.length,
        eof: end >= bytes.length,
        data_b64: b64,
      });
    } catch (err) {
      return jsonResponse_({ ok: false, error: String(err) });
    }
  }

  return jsonResponse_({ ok: false, error: 'unknown_action' });
}

/**
 * POST endpoint:
 *   ?action=progress&token=...  Body: JSON reading progress map -> saved to /Picco/.state/progress.json
 */
function doPost(e) {
  if (!isAuthorized_(e)) {
    return jsonResponse_({ ok: false, error: 'unauthorized' });
  }
  const action = (e.parameter && e.parameter.action) ? String(e.parameter.action) : '';
  if (action === 'progress') {
    const tree = getOrCreateRoot_();
    const stateFolder = tree.folders['.state'];
    const body = (e.postData && e.postData.contents) ? e.postData.contents : '{}';
    const existing = stateFolder.getFilesByName('progress.json');
    if (existing.hasNext()) {
      existing.next().setContent(body);
    } else {
      stateFolder.createFile('progress.json', body, MimeType.PLAIN_TEXT);
    }
    return jsonResponse_({ ok: true });
  }
  return jsonResponse_({ ok: false, error: 'unknown_action' });
}

function stripHtml_(html) {
  if (!html) return '';
  return String(html)
    .replace(/<script[\s\S]*?<\/script>/gi, '')
    .replace(/<style[\s\S]*?<\/style>/gi, '')
    .replace(/<br\s*\/?>/gi, '\n')
    .replace(/<\/p>/gi, '\n\n')
    .replace(/<[^>]+>/g, '')
    .replace(/&amp;/g, '&')
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'")
    .replace(/&nbsp;/g, ' ')
    .replace(/\n{3,}/g, '\n\n')
    .trim();
}

function sanitizeFilename_(name) {
  return String(name || 'article')
    .replace(/[^a-zA-Z0-9_\- ]+/g, '')
    .replace(/\s+/g, '_')
    .slice(0, 48);
}

/**
 * Scheduled trigger function: fetches RSS_FEEDS, writes clean .txt articles
 * into /Picco/News/, and prunes articles older than MAX_NEWS_AGE_DAYS.
 */
function syncRssFeeds() {
  const tree = getOrCreateRoot_();
  const newsFolder = tree.folders.News;

  // Build set of existing filenames
  const existing = {};
  const cutoff = Date.now() - MAX_NEWS_AGE_DAYS * 86400 * 1000;
  const it = newsFolder.getFiles();
  while (it.hasNext()) {
    const f = it.next();
    if (f.getLastUpdated().getTime() < cutoff) {
      f.setTrashed(true);
    } else {
      existing[f.getName()] = true;
    }
  }

  const today = Utilities.formatDate(new Date(), Session.getScriptTimeZone(), 'yyyy-MM-dd');

  RSS_FEEDS.forEach(function (feed) {
    try {
      const resp = UrlFetchApp.fetch(feed.url, { muteHttpExceptions: true, followRedirects: true });
      if (resp.getResponseCode() !== 200) return;
      const doc = XmlService.parse(resp.getContentText());
      const root = doc.getRootElement();
      const ns = root.getNamespace();

      let entries = [];
      const channel = root.getChild('channel');
      if (channel) {
        entries = channel.getChildren('item');
      } else {
        entries = root.getChildren('entry', ns);
      }

      entries.slice(0, MAX_ARTICLES_PER_FEED).forEach(function (entry) {
        const titleEl = entry.getChild('title') || entry.getChild('title', ns);
        const descEl = entry.getChild('description') || entry.getChild('summary', ns) || entry.getChild('content', ns);
        const linkEl = entry.getChild('link') || entry.getChild('link', ns);
        const title = titleEl ? stripHtml_(titleEl.getText()) : 'Untitled';
        const body = descEl ? stripHtml_(descEl.getText()) : '';
        const link = linkEl ? (linkEl.getText() || (linkEl.getAttribute('href') ? linkEl.getAttribute('href').getValue() : '')) : '';

        const fname = today + '_' + feed.name + '_' + sanitizeFilename_(title) + '.txt';
        if (existing[fname]) return;

        const content = title + '\n' +
          feed.name + ' | ' + today + '\n' +
          (link ? link + '\n' : '') +
          '----------------------------------------\n\n' +
          (body || '(No summary available in feed)');

        newsFolder.createFile(fname, content, MimeType.PLAIN_TEXT);
        existing[fname] = true;
      });
    } catch (err) {
      Logger.log('Feed error (' + feed.name + '): ' + err);
    }
  });
}
