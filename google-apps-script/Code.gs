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
 *   5. Run setupOwner() once: it records you as the owner and fetches news every 30 minutes.
 *   6. Pick news feeds on the Picco: Sync & Sources. You can add any RSS/Atom or OPDS link there.
 *   7. Optional: Script Property INBOX_FOLDER_ID = a Drive folder (ID or link) to drop
 *      books and manga into; the Picco sorts them by type. Deploy a new version after editing.
 */

const ROOT_FOLDER_NAME = 'Picco';
const SUBFOLDERS = ['News', 'Books', 'Manga', 'Maps', 'Comics', '.state'];
const MAX_NEWS_AGE_DAYS = 7;
const MAX_ARTICLES_PER_FEED = 8;

// Suggested sources, shown on the Picco under Sync & Sources. `on` = on until you change it.
// Turn them on or off on the device; add your own RSS, Atom or OPDS links there too.
const SOURCE_SUGGESTIONS = [
  // Canada and Vancouver
  { id: 'cbc_canada', kind: 'news', on: true,  name: 'CBC News: Canada',    note: 'National news from CBC',            url: 'https://www.cbc.ca/webfeed/rss/rss-canada' },
  { id: 'cbc_bc',     kind: 'news', on: true,  name: 'CBC British Columbia', note: 'B.C. and Vancouver from CBC',      url: 'https://www.cbc.ca/webfeed/rss/rss-canada-britishcolumbia' },
  { id: 'ctv',        kind: 'news', on: true,  name: 'CTV News',            note: 'Top stories from CTV',              url: 'https://www.ctvnews.ca/arc/outboundfeeds/rss/category/canada/?outputType=xml' },
  { id: 'ctv_van',    kind: 'news', on: true,  name: 'CTV News Vancouver',  note: 'Vancouver and the Lower Mainland',  url: 'https://www.ctvnews.ca/arc/outboundfeeds/rss/category/vancouver/?outputType=xml' },
  { id: 'global',     kind: 'news', on: true,  name: 'Global News',         note: 'Top stories from Global',           url: 'https://globalnews.ca/feed/' },
  { id: 'global_bc',  kind: 'news', on: true,  name: 'Global News B.C.',    note: 'B.C. news from Global',             url: 'https://globalnews.ca/bc/feed/' },
  { id: 'van_sun',    kind: 'news', on: true, name: 'Vancouver Sun',       note: 'Local news and opinion',            url: 'https://vancouversun.com/feed' },
  { id: 'dailyhive',  kind: 'news', on: true, name: 'Daily Hive Vancouver', note: 'City news, food and events',      url: 'https://dailyhive.com/feed/vancouver' },
  { id: 'hn',        kind: 'news', on: true,  name: 'Hacker News',        note: 'Tech and startups, the front page', url: 'https://hnrss.org/frontpage?count=10' },
  { id: 'npr',       kind: 'news', on: true,  name: 'NPR News',           note: 'US and world headlines',            url: 'https://feeds.npr.org/1001/rss.xml' },
  { id: 'bbc_tech',  kind: 'news', on: true,  name: 'BBC Technology',     note: 'Tech news from the BBC',            url: 'https://feeds.bbci.co.uk/news/technology/rss.xml' },
  { id: 'ars',       kind: 'news', on: true,  name: 'Ars Technica',       note: 'Science, tech and policy',          url: 'https://feeds.arstechnica.com/arstechnica/index' },
  { id: 'bbc_world', kind: 'news', on: true, name: 'BBC World',          note: 'World news from the BBC',           url: 'https://feeds.bbci.co.uk/news/world/rss.xml' },
  { id: 'guardian',  kind: 'news', on: true, name: 'The Guardian World', note: 'International reporting',           url: 'https://www.theguardian.com/world/rss' },
  { id: 'verge',     kind: 'news', on: true, name: 'The Verge',          note: 'Gadgets, apps and culture',         url: 'https://www.theverge.com/rss/index.xml' },
  { id: 'quanta',    kind: 'news', on: true, name: 'Quanta Magazine',    note: 'Long reads on math and science',    url: 'https://www.quantamagazine.org/feed/' },
  { id: 'aeon',      kind: 'news', on: true, name: 'Aeon',               note: 'Essays on ideas and culture',       url: 'https://aeon.co/feed.rss' },
  { id: 'longreads', kind: 'news', on: true, name: 'Longreads',          note: 'The best long-form stories',        url: 'https://longreads.com/feed/' },
  { id: 'atlas',     kind: 'news', on: true, name: 'Atlas Obscura',      note: 'Curious places and history',        url: 'https://www.atlasobscura.com/feeds/latest' },
  { id: 'wiki_fa',   kind: 'news', on: true, name: 'Wikipedia: Featured', note: "Today's featured article",         url: 'https://en.wikipedia.org/w/api.php?action=featuredfeed&feed=featured&feedformat=atom' },
  { id: 'wiki_otd',  kind: 'news', on: true, name: 'Wikipedia: On this day', note: 'What happened on this date',    url: 'https://en.wikipedia.org/w/api.php?action=featuredfeed&feed=onthisday&feedformat=atom' },
  { id: 'apod',      kind: 'news', on: true, name: 'NASA Picture of the Day', note: "The day's astronomy explainer", url: 'https://apod.nasa.gov/apod.rss' },
  // Local: Vancouver / Richmond BC (verified live 2026-12-17)
  { id: 'richmond',  kind: 'news', on: true,  name: 'Richmond News',       note: 'Richmond, B.C. local news',         url: 'https://www.richmond-news.com/rss' },
  { id: 'province',  kind: 'news', on: true, name: 'The Province',        note: 'Vancouver and B.C. news',           url: 'https://theprovince.com/feed' },
  // World wideners (verified live)
  { id: 'aljazeera', kind: 'news', on: true,  name: 'Al Jazeera',          note: 'World news, Middle East focus',     url: 'https://www.aljazeera.com/xml/rss/all.xml' },
  { id: 'dw',        kind: 'news', on: true, name: 'DW News',             note: 'World news from Germany',           url: 'https://rss.dw.com/xml/rss-en-all' },
  // Comics and digests, text-first (verified live)
  { id: 'xkcd',      kind: 'news', on: true,  name: 'xkcd',                note: 'Daily comic, alt text included',    url: 'https://xkcd.com/atom.xml' },
  { id: 'smbc',      kind: 'news', on: true, name: 'SMBC',                note: 'Saturday Morning Breakfast Cereal', url: 'https://www.smbc-comics.com/comic/rss' },
  { id: 'ask_hn',    kind: 'news', on: true, name: 'Ask Hacker News',     note: 'Questions and discussion, text',    url: 'https://hnrss.org/ask?count=10' },
  { id: 'se_new',    kind: 'news', on: true, name: 'Standard Ebooks: New', note: 'New classic ebooks, free',         url: 'https://standardebooks.org/feeds/atom/new-releases' },
  // Add your own Substack (https://NAME.substack.com/feed) or Royal Road fiction
  // feed via "+ Add a feed or catalog" on the Picco; both are plain RSS.
];
const MAX_CUSTOM_SOURCES = 12;

function readJsonProp_(key, fallback) {
  try {
    const v = PropertiesService.getScriptProperties().getProperty(key);
    return v ? JSON.parse(v) : fallback;
  } catch (err) { return fallback; }
}

function customSources_() { return readJsonProp_('CUSTOM_SOURCES', []); }

/* The ids that are on: your choice once you've made one, the suggestions' defaults before. */
/* Sources added to the defaults after you'd already chosen yours: switched on once. */
const NEW_DEFAULT_SOURCES = SOURCE_SUGGESTIONS.map(function (s) { return s.id; });

function sourcesOn_() {
  const saved = readJsonProp_('SOURCES_ON', null);
  if (saved) {
    const props = PropertiesService.getScriptProperties();
    const seen = readJsonProp_('SOURCES_SEEN', []);
    const fresh = NEW_DEFAULT_SOURCES.filter(function (id) { return seen.indexOf(id) < 0; });
    if (fresh.length) {
      fresh.forEach(function (id) { if (saved.indexOf(id) < 0) saved.push(id); });
      props.setProperty('SOURCES_ON', JSON.stringify(saved));
      props.setProperty('SOURCES_SEEN', JSON.stringify(seen.concat(fresh)));
      Logger.log('Switched on new sources: ' + fresh.join(', '));
    }
    return saved;
  }
  return SOURCE_SUGGESTIONS.filter(function (s) { return s.on; }).map(function (s) { return s.id; });
}

function sourcesFav_() { return readJsonProp_('SOURCES_FAV', []); }

function allSources_() {
  const on = {}, fav = {};
  sourcesOn_().forEach(function (id) { on[id] = true; });
  sourcesFav_().forEach(function (id) { fav[id] = true; });
  const list = SOURCE_SUGGESTIONS.map(function (s) {
    return { id: s.id, kind: s.kind, name: s.name, note: s.note, url: s.url, search: s.search || '', on: !!on[s.id], fav: !!fav[s.id], custom: false };
  });
  customSources_().forEach(function (s) {
    list.push({ id: s.id, kind: s.kind, name: s.name, note: s.note || '', url: s.url, search: s.search || '', on: !!on[s.id], fav: !!fav[s.id], custom: true });
  });
  /* Favorites first (stable within each group): they lead the list on the
   * Picco and get first reach of the news-fetch time budget. */
  return list.filter(function (s) { return s.fav; }).concat(list.filter(function (s) { return !s.fav; }));
}

function sourcesResponse_(msg) {
  return { ok: true, sources: allSources_(), msg: msg || '' };
}

function setSource_(p) {
  const id = String(p.id || '');
  if (!allSources_().some(function (s) { return s.id === id; })) return { ok: false, error: 'No such source' };
  if (p.fav !== undefined) {
    const favs = sourcesFav_().filter(function (x) { return x !== id; });
    if (String(p.fav) === '1') favs.push(id);
    PropertiesService.getScriptProperties().setProperty('SOURCES_FAV', JSON.stringify(favs));
    return sourcesResponse_(String(p.fav) === '1' ? 'Favorite: shown first' : 'Favorite removed');
  }
  const ids = sourcesOn_().filter(function (x) { return x !== id; });
  if (String(p.on) === '1') ids.push(id);
  PropertiesService.getScriptProperties().setProperty('SOURCES_ON', JSON.stringify(ids));
  if (String(p.remove) === '1') {
    const rest = customSources_().filter(function (s) { return s.id !== id; });
    PropertiesService.getScriptProperties().setProperty('CUSTOM_SOURCES', JSON.stringify(rest));
  }
  return sourcesResponse_(String(p.on) === '1' ? 'On: Sync now fetches it' : 'Off');
}

/* Read a link once to see what it is: an OPDS catalog, or an RSS / Atom feed. */
function addSource_(p) {
  let url = String(p.url || '').trim();
  if (url && !/^https?:\/\//i.test(url)) url = 'https://' + url;
  if (!/^https?:\/\/[^\s]+\.[^\s]+/i.test(url)) return { ok: false, error: 'That does not look like a link' };
  const custom = customSources_();
  if (custom.length >= MAX_CUSTOM_SOURCES) return { ok: false, error: 'Remove one first (12 at most)' };
  if (allSources_().some(function (s) { return s.url === url; })) return sourcesResponse_('Already in your list');

  let text = '';
  try {
    const resp = UrlFetchApp.fetch(url, { muteHttpExceptions: true, followRedirects: true });
    if (resp.getResponseCode() !== 200) return { ok: false, error: 'The link answered ' + resp.getResponseCode() };
    text = resp.getContentText().slice(0, 200000);
  } catch (err) {
    return { ok: false, error: 'Could not open that link' };
  }
  let kind = '';
  if (/opds-spec\.org|profile=opds-catalog/i.test(text)) kind = 'catalog';
  else if (/<rss[\s>]|<feed[\s>]|<rdf:RDF/i.test(text)) kind = 'news';
  if (!kind) return { ok: false, error: 'Not a feed or an OPDS catalog' };

  const m = text.match(/<title[^>]*>([\s\S]*?)<\/title>/i);
  const host = url.replace(/^https?:\/\//i, '').split('/')[0];
  const name = (m ? stripHtml_(m[1].replace(/<!\[CDATA\[|\]\]>/g, '')) : '').slice(0, 36) || host;
  let search = '';
  const sm = text.match(/<link[^>]+rel=["']search["'][^>]*href=["']([^"']+)["']/i) ||
             text.match(/<link[^>]+href=["']([^"']+)["'][^>]*rel=["']search["']/i);
  if (kind === 'catalog' && sm && sm[1].indexOf('{searchTerms}') >= 0) {
    search = sm[1].replace('{searchTerms}', '{q}');
    if (search.charAt(0) === '/') search = url.match(/^https?:\/\/[^\/]+/i)[0] + search;
  }
  const id = 'c' + Utilities.base64EncodeWebSafe(Utilities.computeDigest(Utilities.DigestAlgorithm.MD5, url)).slice(0, 10);
  custom.push({ id: id, kind: kind, name: name, note: kind === 'catalog' ? 'Your catalog: ' + host : 'Your feed: ' + host, url: url, search: search });
  const props = PropertiesService.getScriptProperties();
  props.setProperty('CUSTOM_SOURCES', JSON.stringify(custom));
  const on = sourcesOn_();
  on.push(id);
  props.setProperty('SOURCES_ON', JSON.stringify(on));
  return sourcesResponse_('Added ' + name);
}

/* The news feeds that are on, for syncRssFeeds(). */
function enabledFeeds_() {
  return allSources_().filter(function (s) { return s.on && s.kind === 'news'; });
}

/* Fetch news every 30 minutes, so the Picco's sync only has to download it.
 * Each run is hard-budgeted well under Apps Script's 6-minute limit and picks
 * up where the last run left off (see syncRssFeeds), so 30 minutes is plenty
 * fresh without burning the daily UrlFetch quota the way a 10-minute timer
 * does (~140 runs a day, most finding nothing new). The Gemini briefing gets
 * its own 6-hour timer so a slow briefing can never eat a news run. */
function installNewsTrigger() {
  ScriptApp.getProjectTriggers().forEach(function (t) {
    const fn = t.getHandlerFunction();
    if (fn === 'syncRssFeeds' || fn === 'briefTrigger') ScriptApp.deleteTrigger(t);
  });
  // Google sometimes answers "a server error occurred" here, often right after you
  // allow access. It's on their side: wait and try again.
  let newsMade = false, briefMade = false;
  for (let attempt = 1; attempt <= 3; attempt++) {
    try {
      if (!newsMade) { ScriptApp.newTrigger('syncRssFeeds').timeBased().everyHours(1).create(); newsMade = true; }
      if (!briefMade) { ScriptApp.newTrigger('briefTrigger').timeBased().everyHours(6).create(); briefMade = true; }
      Logger.log('News will be fetched every 30 minutes; briefing every 6 hours.');
      return true;
    } catch (err) {
      Logger.log('Trigger attempt ' + attempt + ' failed: ' + err);
      if (attempt < 3) Utilities.sleep(5000 * attempt);
    }
  }
  Logger.log('Could not add the news timer now. Run installNewsTrigger again in a few minutes, ' +
             'or add it by hand: Triggers (clock icon) > Add Trigger > syncRssFeeds > Time-driven > Every 30 minutes.');
  return false;
}

function getConfiguredToken_() {
  const props = PropertiesService.getScriptProperties();
  return props.getProperty('PICCO_SYNC_TOKEN') || '';
}

function isAuthorized_(e) {
  const provided = (e && e.parameter && e.parameter.token) ? String(e.parameter.token) : '';
  if (!provided) return false;
  const expected = getConfiguredToken_();
  if (expected && provided === expected) return true;
  return !!deviceTokens_()[provided];   // a key issued when you approved a Picco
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

/**
 * Inbox: one Drive folder you drop anything into. Set Script Property
 * INBOX_FOLDER_ID to its ID (or paste the whole folder link). The Picco files
 * each item by type: EPUB/PDF/TXT/MD -> Books, CBZ/ZIP/images -> Manga.
 * Subfolders are kept, so a series stays together (Manga/One Piece/Vol 01.cbz).
 */
const BOOK_EXT = ['epub', 'pdf', 'txt', 'md'];
const MANGA_EXT = ['cbz', 'zip', 'jpg', 'jpeg', 'png', 'webp', 'gif', 'bmp'];
// Page formats the Picco cannot decode: the script converts them to PNG
// on download and lists them under a .png name (size 0 = converted, see below).
const CONVERT_EXT = ['webp', 'gif', 'bmp'];
function convertExt_(name) {
  const dot = name.lastIndexOf('.');
  const ext = dot >= 0 ? name.slice(dot + 1).toLowerCase() : '';
  return CONVERT_EXT.indexOf(ext) >= 0 ? ext : null;
}
/* A page the Picco can decode. Blob.getAs converts BMP and GIF but not WebP, so
 * WebP (or a failed conversion) goes through Drive's own rendering of the image:
 * its thumbnail link at full page size, a JPEG. The Picco's decoders go by the
 * bytes, not the .png name, so a JPEG under that name reads fine. */
function convertedPage_(file, blob) {
  if (convertExt_(file.getName()) && convertExt_(file.getName()) !== 'webp') {
    try { return blob.getAs(MimeType.PNG); } catch (err) { /* below */ }
  }
  try {
    const auth = { headers: { Authorization: 'Bearer ' + ScriptApp.getOAuthToken() }, muteHttpExceptions: true };
    const meta = UrlFetchApp.fetch('https://www.googleapis.com/drive/v3/files/' + file.getId() + '?fields=thumbnailLink', auth);
    const link = meta.getResponseCode() === 200 ? JSON.parse(meta.getContentText()).thumbnailLink : '';
    if (link) {
      const img = UrlFetchApp.fetch(link.replace(/=s\d+$/, '') + '=s1600', auth);
      if (img.getResponseCode() === 200) return img.getBlob();
    }
  } catch (err) {
    Logger.log('page conversion failed (' + file.getName() + '): ' + err);
  }
  return blob;   // as it is: the Picco skips what it can't decode
}

function piccoName_(name) {
  return convertExt_(name) ? name.slice(0, name.lastIndexOf('.')) + '.png' : name;
}

/* JPEGs the Picco's baseline-only decoder (tjpgd) can't open:
 * progressive (SOF2) and friends, 12-bit, and 4-component CMYK/YCCK
 * colour covers -- exactly the chapter-opening pages Harry hit as
 * "couldn't show this page / 01.jpg" while later pages worked.
 * Probe the first 64 KB of new/changed JPGs (verdict cached 6 h)
 * and route those through the same conversion as WebP. The walk
 * must skip segment payloads: the old byte scan found the baseline
 * SOF0 of an embedded EXIF thumbnail inside APP1 and called a
 * progressive cover decodable, so it was never converted. */
function isProgressiveJpeg_(file) {
  const name = file.getName().toLowerCase();
  if (!/\.jpe?g$/.test(name)) return false;
  const cache = CacheService.getScriptCache();
  const key = 'prog2_' + file.getId() + '_' + Math.floor(file.getLastUpdated().getTime() / 1000);
  const hit = cache.get(key);
  if (hit !== null) return hit === '1';
  let prog = false;
  try {
    const resp = UrlFetchApp.fetch(
      'https://www.googleapis.com/drive/v3/files/' + file.getId() + '?alt=media',
      { headers: { Authorization: 'Bearer ' + ScriptApp.getOAuthToken(), Range: 'bytes=0-65535' },
        muteHttpExceptions: true });
    const code = resp.getResponseCode();
    if (code === 200 || code === 206) {
      const b = resp.getBlob().getBytes();
      const u8 = function (i) { return b[i] & 0xff; };
      if (b.length >= 4 && u8(0) === 0xff && u8(1) === 0xd8) {
        let i = 2;
        while (i + 3 < b.length) {
          if (u8(i) !== 0xff) break;          /* segments are marker-led */
          let j = i + 1;
          while (j < b.length && u8(j) === 0xff) j++;   /* fill bytes */
          if (j >= b.length) break;
          const m = u8(j);
          if (m === 0xda || m === 0xd9) break;  /* scan/end before any frame */
          if (m === 0x01 || (m >= 0xd0 && m <= 0xd8)) { i = j + 1; continue; }
          if (j + 2 >= b.length) break;
          const seg = (u8(j + 1) << 8) | u8(j + 2);
          if (seg < 2) break;
          if (m >= 0xc0 && m <= 0xcf && m !== 0xc4 && m !== 0xc8 && m !== 0xcc) {
            /* SOF payload: precision, height, width, components. */
            prog = !(m === 0xc0 && seg >= 8 && j + 8 < b.length &&
                     u8(j + 3) === 8 && (u8(j + 8) === 1 || u8(j + 8) === 3));
            break;
          }
          i = j + 1 + seg;
        }
      }
    }
  } catch (err) {
    Logger.log('progressive probe failed (' + file.getName() + '): ' + err);
  }
  cache.put(key, prog ? '1' : '0', 21600);
  return prog;
}
function needsConvert_(file) {
  return !!convertExt_(file.getName()) || isProgressiveJpeg_(file);
}
function piccoFileName_(file) {
  const name = file.getName();
  return needsConvert_(file) ? name.slice(0, name.lastIndexOf('.')) + '.png' : name;
}

function inboxFolder_() {
  let id = PropertiesService.getScriptProperties().getProperty('INBOX_FOLDER_ID') || '';
  const m = id.match(/folders\/([\w-]+)/);
  if (m) id = m[1];
  id = id.trim();
  if (!id) return null;
  try { return DriveApp.getFolderById(id); } catch (err) { return null; }
}

function classify_(name) {
  const dot = name.lastIndexOf('.');
  const ext = dot >= 0 ? name.slice(dot + 1).toLowerCase() : '';
  if (BOOK_EXT.indexOf(ext) >= 0) return 'books';
  if (MANGA_EXT.indexOf(ext) >= 0) return 'manga';
  return null;   // Google Docs, videos and the like: not something the Picco opens
}

function safeName_(n) { return String(n).replace(/[\\\/:*?"<>|]/g, '_'); }

function collectInbox_(folder, rel, out) {
  const files = folder.getFiles();
  while (files.hasNext()) {
    const f = files.next();
    if (f.isTrashed()) continue;
    const cat = classify_(f.getName());
    if (!cat) continue;
    out.push({
      id: f.getId(),
      path: cat + '/' + (rel ? rel + '/' : '') + safeName_(piccoFileName_(f)),
      size: needsConvert_(f) ? 0 : f.getSize(),
      updated: Math.floor(f.getLastUpdated().getTime() / 1000),
      added: Math.floor(f.getDateCreated().getTime() / 1000),
    });
  }
  const subdirs = folder.getFolders();
  while (subdirs.hasNext()) {
    const d = subdirs.next();
    if (d.isTrashed()) continue;
    collectInbox_(d, (rel ? rel + '/' : '') + safeName_(d.getName()), out);
  }
}

function collectFiles_(folder, prefix, out) {
  const files = folder.getFiles();
  while (files.hasNext()) {
    const f = files.next();
    if (f.isTrashed()) continue;
    out.push({
      id: f.getId(),
      path: prefix + '/' + safeName_(piccoFileName_(f)),
      name: f.getName(),
      size: needsConvert_(f) ? 0 : f.getSize(),
      updated: Math.floor(f.getLastUpdated().getTime() / 1000),
      added: Math.floor(f.getDateCreated().getTime() / 1000),
    });
  }
  const subdirs = folder.getFolders();
  while (subdirs.hasNext()) {
    const d = subdirs.next();
    if (d.isTrashed()) continue;
    collectFiles_(d, prefix + '/' + safeName_(d.getName()), out);
  }
}


/* The manifest index: walking every Drive folder takes ~a minute with a
 * big manga library, and the Picco sat on "Checking Drive..." for all of
 * it. Cache the built index in Drive (.manifest-index.json in /Picco);
 * manifest serves it instantly while fresh (<10 min), rebuilds when
 * stale, and sync_news always rebuilds. */
function manifestOrder_(a, b) {
  function rank(p) {
    return p.indexOf('manga/') === 0 ? 0 : p.indexOf('news/') === 0 ? 2 : 1;
  }
  var ra = rank(a.path), rb = rank(b.path);
  if (ra !== rb) return ra - rb;
  if (ra === 2) return b.updated - a.updated;   // news newest first
  if (ra === 1) return a.path < b.path ? -1 : a.path > b.path ? 1 : 0;
  function key(f) {
    var parts = f.path.split('/');
    // Nested subfolders (manga/Cat/Series/Ch/page): series is every
    // folder above the chapter component, minus a volume folder.
    var seriesParts = parts.slice(1, Math.max(1, parts.length - 2));
    if (seriesParts.length > 1 && /^vol/i.test(seriesParts[seriesParts.length - 1]))
      seriesParts.pop();
    var series = seriesParts.join('/') || parts[parts.length - 1];
    var comp = parts.length > 2 ? parts[parts.length - 2] : parts[parts.length - 1];
    var vol = matchNum_(comp, /(?:vol\.?|volume)\s*(\d+(?:\.\d+)?)/i);
    var ch = matchNum_(comp, /(?:chapter|ch\.?)\s*(\d+(?:\.\d+)?)/i);
    var special = /extra|omake|special|bonus/i.test(comp) ? 1 : 0;
    return { series: series.toLowerCase(), vol: vol === null ? 1e9 : vol,
             ch: ch === null ? 1e9 : ch, special: special };
  }
  var ka = key(a), kb = key(b);
  if (ka.series !== kb.series) return ka.series < kb.series ? -1 : 1;
  if (ka.special !== kb.special) return ka.special - kb.special;
  if (ka.vol !== kb.vol) return ka.vol - kb.vol;
  if (ka.ch !== kb.ch) return ka.ch - kb.ch;
  return a.path < b.path ? -1 : a.path > b.path ? 1 : 0;
}

function manifestIndex_(tree, force) {
  const CACHE = '.manifest-index.json';
  let cacheFile = null;
  const found = tree.root.getFilesByName(CACHE);
  if (found.hasNext()) cacheFile = found.next();
  if (!force && cacheFile) {
    const age = Date.now() - cacheFile.getLastUpdated().getTime();
    /* Serve stale up to 15 min (was 6h: Harry reorganized Drive
     * manga into subfolders and the cache hid the move). Manual
     * Sync sends &fresh=1 and always rebuilds; sync_news too. */
    if (age < 15 * 60 * 1000) {
      try {
        const cached = JSON.parse(cacheFile.getBlob().getDataAsString());
        if (cached && cached.ok && cached.items) return cached;
      } catch (err) { /* rebuild below */ }
    }
  }
  const items = [];
  collectFiles_(tree.folders.News, 'news', items);
  collectFiles_(tree.folders.Books, 'books', items);
  collectFiles_(tree.folders.Manga, 'manga', items);
  // Maps packs (send-from-app): Picco/Maps/<name>.png + <name>.txt
  // (static map image + directions steps). Companion app / share
  // sheet route: save the pair into Drive Picco/Maps (or POST via
  // the upload action), sync pulls them to /sdcard/maps/.
  if (tree.folders.Maps) collectFiles_(tree.folders.Maps, 'maps', items);
  // Comics packs: Picco/Comics/smbc/<yyyymmdd>-<slug>.png + .txt
  // (SMBC route B; sync lands them in /sdcard/comics/smbc/).
  if (tree.folders.Comics) collectFiles_(tree.folders.Comics, 'comics', items);
  const inbox = inboxFolder_();
  if (inbox) {
    const seen = {};
    items.forEach(function (it) { seen[it.id] = true; });
    const more = [];
    collectInbox_(inbox, '', more);
    more.forEach(function (it) { if (!seen[it.id]) items.push(it); });
  }
  // Read-order manifest (Harry: Ch.1 lands before Ch.100): manga by
  // series -> vol -> chapter earliest first, then books, then news
  // newest. Firmware re-sorts its queue the same way, so an old
  // cached manifest still syncs in order.
  items.sort(manifestOrder_);
  const out = {
    ok: true,
    server_time: Math.floor(Date.now() / 1000),
    count: items.length,
    items: items,
  };
  try {
    const body = JSON.stringify(out);
    if (cacheFile) cacheFile.setContent(body);
    else tree.root.createFile(CACHE, body, 'application/json');
  } catch (err) { /* cache is best-effort */ }
  return out;
}

/**
 * GET endpoint:
 *   ?action=manifest&token=...            -> JSON list of all files under /Picco/{News,Books,Manga}
 *   ?action=download&id=<fileId>&token=... -> Base64 or raw text content of file (chunkable via offset/limit)
 *   ?action=sync_news&token=...           -> Triggers an immediate RSS fetch, then returns updated manifest
 */
function doGet(e) {
  const p = (e && e.parameter) || {};
  // Pairing needs no secret: the code is short-lived and only you can approve it.
  if (p.page === 'approve') return approvePage_(p);
  if (p.action === 'pair_start') return jsonResponse_(pairStart_(p));
  if (p.action === 'pair_poll') return jsonResponse_(pairPoll_(p));
  if (!isAuthorized_(e)) {
    return jsonResponse_({ ok: false, error: 'unauthorized' });
  }

  const action = (e.parameter && e.parameter.action) ? String(e.parameter.action) : 'manifest';
  if (action === 'reddit_ask') return jsonResponse_(redditAsk_(e.parameter));
  if (action === 'reddit_pics') return jsonResponse_(redditSub_('pics', e.parameter));
  if (action === 'reddit_sub') return jsonResponse_(redditSub_(e.parameter.sub, e.parameter));
  if (action === 'reddit_sub_search') return jsonResponse_(redditSubSearch_(e.parameter.q));
  if (action === 'mangadex_follows') return jsonResponse_(mangadexFollows_());
  if (action === 'reddit_comments') return jsonResponse_(redditComments_(e.parameter));
  const tree = getOrCreateRoot_();

  if (action === 'sync_news') {
    syncRssFeeds(35 * 1000);   // the Picco waits 90 s for the answer
    // fall through to return fresh manifest
  }

  if (action === 'manifest' || action === 'sync_news') {
    return jsonResponse_(manifestIndex_(tree,
      action === 'sync_news' || e.parameter.fresh === '1'));
  }

  if (action === 'ai') {
    return jsonResponse_(aiAnswer_(e.parameter));
  }

  if (action === 'sorted') {   // manga reading order (see sortedLibrary_)
    return jsonResponse_(sortedLibrary_(tree, e.parameter));
  }
  if (action === 'stocks') {   // live quotes for the Stocks game
    return ContentService.createTextOutput(stocksText_()).setMimeType(ContentService.MimeType.TEXT);
  }

  if (action === 'weather') {   // plain text for the Picco's Weather app
    return ContentService.createTextOutput(weatherText_(e.parameter)).setMimeType(ContentService.MimeType.TEXT);
  }

  if (action === 'sources') return jsonResponse_(sourcesResponse_(''));
  if (action === 'source_set') return jsonResponse_(setSource_(e.parameter));
  if (action === 'source_add') return jsonResponse_(addSource_(e.parameter));

  if (action === 'download') {
    const fileId = e.parameter.id;
    if (!fileId) return jsonResponse_({ ok: false, error: 'missing_id' });
    try {
      const file = DriveApp.getFileById(fileId);
      let blob = file.getBlob();
      if (needsConvert_(file)) blob = convertedPage_(file, blob);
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
 * Reddit (AskReddit) via Harry's existing installed app.
 *
 * Setup (one time, Harry):
 *   1. reddit.com/prefs/apps -> your existing "installed app"
 *      (new apps are capped; reuse the old one). Copy the client
 *      ID shown under the app name. Installed apps have no secret.
 *   2. Apps Script -> Project Settings -> Script Properties, add:
 *        REDDIT_CLIENT_ID = that client ID
 *        REDDIT_USERNAME  = your Reddit username (for the UA string)
 *      Never paste the client ID into chat or into this file.
 *   3. Run setupReddit() once from the editor; check the log says OK.
 *   4. Redeploy both deployments (device API + pairing) as usual.
 * Without REDDIT_CLIENT_ID the Picco falls back to Lemmy AskLemmy.
 */
function setupReddit() {
  const props = PropertiesService.getScriptProperties();
  const clientId = props.getProperty('REDDIT_CLIENT_ID');
  if (!clientId) {
    Logger.log('Reddit not configured: add Script Property ' +
      'REDDIT_CLIENT_ID (from reddit.com/prefs/apps, your existing ' +
      'installed app) and REDDIT_USERNAME, then run setupReddit() again. ' +
      'Until then the Picco uses Lemmy AskLemmy.');
    return { ok: false, error: 'reddit_not_configured' };
  }
  if (!props.getProperty('REDDIT_DEVICE_ID')) {
    props.setProperty('REDDIT_DEVICE_ID', Utilities.getUuid());
  }
  const token = redditToken_(true);
  Logger.log(token ? 'Reddit OK: installed-app token works. ' +
                     'Redeploy both deployments.'
                   : 'Reddit token failed: check REDDIT_CLIENT_ID ' +
                     'is the installed-app ID (no secret).');
  return { ok: !!token };
}

function redditToken_(force) {
  const cache = CacheService.getScriptCache();
  if (!force) {
    const hit = cache.get('REDDIT_TOKEN');
    if (hit) return hit;
  }
  const props = PropertiesService.getScriptProperties();
  const clientId = props.getProperty('REDDIT_CLIENT_ID');
  if (!clientId) return '';
  let deviceId = props.getProperty('REDDIT_DEVICE_ID');
  if (!deviceId) {
    deviceId = Utilities.getUuid();
    props.setProperty('REDDIT_DEVICE_ID', deviceId);
  }
  try {
    const resp = UrlFetchApp.fetch(
      'https://www.reddit.com/api/v1/access_token', {
        method: 'post',
        headers: {
          Authorization: 'Basic ' +
            Utilities.base64Encode(clientId + ':'),
          'User-Agent': redditUa_(),
        },
        payload: {
          grant_type: 'https://oauth.reddit.com/grants/installed_client',
          device_id: deviceId,
        },
        muteHttpExceptions: true,
      });
    if (resp.getResponseCode() !== 200) {
      Logger.log('Reddit token HTTP ' + resp.getResponseCode());
      return '';
    }
    const data = JSON.parse(resp.getContentText());
    if (!data.access_token) return '';
    cache.put('REDDIT_TOKEN', data.access_token, 3000);
    return data.access_token;
  } catch (err) {
    Logger.log('Reddit token error: ' + err);
    return '';
  }
}

function redditUa_() {
  const user = PropertiesService.getScriptProperties()
    .getProperty('REDDIT_USERNAME');
  return 'web:picco-muse:1.0' + (user ? ' (by /u/' + user + ')' : '');
}

function redditGet_(path) {
  let token = redditToken_(false);
  if (!token) return null;
  for (let attempt = 0; attempt < 2; attempt++) {
    try {
      const resp = UrlFetchApp.fetch('https://oauth.reddit.com' + path, {
        headers: {
          Authorization: 'Bearer ' + token,
          'User-Agent': redditUa_(),
        },
        muteHttpExceptions: true,
      });
      const code = resp.getResponseCode();
      if (code === 200) return JSON.parse(resp.getContentText());
      if (code === 401 && attempt === 0) {
        CacheService.getScriptCache().remove('REDDIT_TOKEN');
        token = redditToken_(true);
        if (!token) return null;
        continue;
      }
      Logger.log('Reddit GET ' + path + ' HTTP ' + code);
      return null;
    } catch (err) {
      Logger.log('Reddit GET error: ' + err);
      return null;
    }
  }
  return null;
}

/* ?action=reddit_ask -> AskReddit top-of-day posts with votes. */
function redditSortPath_(params) {
  const sort = params && params.sort;
  let path = sort === 'new' ? '/new?limit=25'
           : sort === 'hot' ? '/hot?limit=25'
           : '/top?t=day&limit=25';
  const after = params && String(params.after || '');
  if (/^t3_[a-z0-9]+$/i.test(after)) path += '&after=' + after;
  return path + '&raw_json=1';
}
function redditAsk_(params) {
  if (!PropertiesService.getScriptProperties()
        .getProperty('REDDIT_CLIENT_ID')) {
    return { ok: false, error: 'reddit_not_configured',
             setup: 'Run setupReddit() after adding REDDIT_CLIENT_ID ' +
                    'to Script Properties.' };
  }
  const data = redditGet_('/r/AskReddit' + redditSortPath_(params));
  const children = data && data.data && data.data.children;
  if (!children) return { ok: false, error: 'reddit_fetch_failed' };
  const posts = [];
  children.forEach(function (child) {
    const d = child && child.data;
    if (!d || d.stickied || d.over_18 || posts.length >= 20) return;
    posts.push({
      id: String(d.id || ''),
      title: String(d.title || ''),
      body: String(d.selftext || '').slice(0, 300),
      score: d.score | 0,
      upvotes: d.ups | 0,
      downvotes: d.downs | 0,
      comments: d.num_comments | 0,
    });
  });
  return { ok: posts.length > 0, source: 'reddit', posts: posts, after: String((data.data && data.data.after) || '') };
}

/* ?action=reddit_pics / reddit_sub&sub=<name> -> top-of-day posts with
 * votes + image URL. Any subreddit (Harry): name strictly validated
 * [A-Za-z0-9_]{2,21} (optional r/ prefix), NSFW/stickied filtered. */
function redditSub_(sub, params) {
  sub = String(sub || '').replace(/^r\//i, '');
  if (!/^[A-Za-z0-9_]{2,21}$/.test(sub)) {
    return { ok: false, error: 'sub_not_allowed' };
  }
  if (!PropertiesService.getScriptProperties()
        .getProperty('REDDIT_CLIENT_ID')) {
    return { ok: false, error: 'reddit_not_configured' };
  }
  const data = redditGet_('/r/' + sub + redditSortPath_(params));
  const children = data && data.data && data.data.children;
  if (!children) return { ok: false, error: 'reddit_fetch_failed' };
  const posts = [];
  children.forEach(function (child) {
    const d = child && child.data;
    if (!d || d.stickied || (d.over_18 && !(params && params.nsfw === '1')) || posts.length >= 20) return;
    /* Images (Harry 2026-12-21): detail view fetches ~800px
     * grayscale via wsrv, so send a big enough source; gallery
     * posts send every pic (cap 10) in "images", "image" stays
     * the first for older firmware. Videos/external links skip. */
    const pickRes = function (res, source) {
      let best = null;
      (res || []).forEach(function (r) {
        if (r && r.url && r.width >= 800 &&
            (!best || r.width < best.width)) best = r;
      });
      if (!best && res && res.length) best = res[res.length - 1];
      let u = String((best && best.url) || source || '')
                .replace(/&amp;/g, '&');
      return /^https:\/\/[^\s]+\.(jpg|jpeg|png)(\?[^\s]*)?$/i
               .test(u) ? u : '';
    };
    let images = [];
    if (!d.is_video &&
        String(d.post_hint || '') !== 'hosted:video') {
      if (d.is_gallery && d.gallery_data &&
          Array.isArray(d.gallery_data.items) && d.media_metadata) {
        d.gallery_data.items.forEach(function (it) {
          if (images.length >= 10) return;
          const m = it && d.media_metadata[it.media_id];
          if (!m || m.status !== 'valid') return;
          if (m.e && m.e !== 'Image') return;  /* gif/video items */
          const u = pickRes(m.p, m.s && m.s.u);
          if (u && images.indexOf(u) < 0) images.push(u);
        });
      }
      if (!images.length) {
        const prev = d.preview && d.preview.images &&
                     d.preview.images[0];
        const u = pickRes(prev && prev.resolutions,
                          (prev && prev.source && prev.source.url) ||
                          d.url_overridden_by_dest || d.url || '');
        if (u) images = [u];
      }
    }
    posts.push({
      id: String(d.id || ''),
      title: String(d.title || ''),
      body: String(d.selftext || '').slice(0, 300),
      image: images[0] || '',
      images: images,
      score: d.score | 0,
      upvotes: d.ups | 0,
      downvotes: d.downs | 0,
      comments: d.num_comments | 0,
    });
  });
  return { ok: posts.length > 0, source: 'reddit', sub: sub,
           posts: posts,
           after: String((data.data && data.data.after) || '') };
}

/* ?action=reddit_sub_search&q=<query> -> subreddit search. */
function redditSubSearch_(q) {
  q = String(q || '').trim().slice(0, 50);
  if (q.length < 2) return { ok: false, error: 'query_too_short' };
  if (!PropertiesService.getScriptProperties()
        .getProperty('REDDIT_CLIENT_ID')) {
    return { ok: false, error: 'reddit_not_configured' };
  }
  const data = redditGet_('/subreddits/search.json?q=' +
    encodeURIComponent(q) + '&limit=25&raw_json=1');
  const children = data && data.data && data.data.children;
  if (!children) return { ok: false, error: 'reddit_fetch_failed' };
  const subs = [];
  children.forEach(function (child) {
    const d = child && child.data;
    if (!d || subs.length >= 12) return; // adult subs included (Harry)
    const name = String(d.display_name || '');
    if (!/^[A-Za-z0-9_]{2,21}$/.test(name)) return;
    subs.push({
      name: name,
      subscribers: d.subscribers | 0,
      desc: String(d.public_description || d.title || '')
        .replace(/\s+/g, ' ').slice(0, 90),
    });
  });
  return { ok: subs.length > 0, source: 'reddit', subs: subs };
}

/* ?action=reddit_comments&id=<post id> -> exact top comments. */
function redditComments_(params) {
  const id = String((params && params.id) || '').replace(/[^a-z0-9]/gi, '');
  if (!id) return { ok: false, error: 'missing_id' };
  if (!PropertiesService.getScriptProperties()
        .getProperty('REDDIT_CLIENT_ID')) {
    return { ok: false, error: 'reddit_not_configured' };
  }
  const offset = Math.max(0, Math.min(200,
    parseInt((params && params.offset) || '0', 10) || 0));
  const data = redditGet_('/comments/' + id +
    '?sort=top&limit=100&depth=1&raw_json=1');
  const listing = Array.isArray(data) && data[1] && data[1].data &&
                  data[1].data.children;
  if (!listing) return { ok: false, error: 'reddit_fetch_failed' };
  const comments = [];
  listing.forEach(function (child) {
    const d = child && child.data;
    if (!d || child.kind !== 't1' || d.stickied ||
        comments.length >= offset + 33) return;
    const body = String(d.body || '');
    if (!body || body === '[deleted]' || body === '[removed]') return;
    comments.push({
      text: body.slice(0, 2000),   /* exact wording */
      author: String(d.author || ''),
      score: d.score | 0,
      upvotes: d.ups | 0,
      downvotes: d.downs | 0,
    });
  });
  const batch = comments.slice(offset, offset + 32);
  return { ok: batch.length > 0, source: 'reddit', offset: offset,
           more: comments.length > offset + 32, comments: batch };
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
  if (action === 'highlights') {
    // Picco highlights export: whole file replaces Drive Picco/highlights.txt
    const root = getOrCreateRoot_().root;
    const body = (e.postData && e.postData.contents) ? e.postData.contents : '';
    const existing = root.getFilesByName('highlights.txt');
    if (existing.hasNext()) existing.next().setContent(body);
    else root.createFile('highlights.txt', body, MimeType.PLAIN_TEXT);
    return jsonResponse_({ ok: true });
  }
  if (action === 'log') return jsonResponse_(saveLog_(e));
  if (action === 'log_session') return jsonResponse_(logSession_(e));
  if (action === 'log_append') return jsonResponse_(logAppend_(e));
  return jsonResponse_({ ok: false, error: 'unknown_action' });
}

/**
 * Session logging to the "Logs" tab of this spreadsheet (rewrites itself
 * each session, so the tab always shows just the current boot):
 *   POST ?action=log_session&token=...  Body JSON {device, firmware, boot_reason}
 *        -> clears the Logs tab, writes the session banner + column headers.
 *   POST ?action=log_append&token=...   Body JSON {lines: [{t, level, line}, ...]}
 *        -> batch-appends rows (one setValues call), trims to LOG_SHEET_MAX rows.
 * Same token check as every other device action (isAuthorized_ in doPost).
 */
const LOG_SHEET_NAME = 'Logs';
const LOG_SHEET_MAX = 2000;   // data rows kept; oldest trimmed first
const LOG_SHEET_HEAD = 2;     // banner row + header row above the data

function logSheet_() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  if (!ss) return null;   // script not bound to a sheet: nothing to write to
  return ss.getSheetByName(LOG_SHEET_NAME) || ss.insertSheet(LOG_SHEET_NAME);
}

function logBodyJson_(e) {
  try {
    return JSON.parse((e.postData && e.postData.contents) || '{}');
  } catch (err) {
    return {};
  }
}

function logSession_(e) {
  const sheet = logSheet_();
  if (!sheet) return { ok: false, error: 'no_spreadsheet' };
  const p = logBodyJson_(e);
  const lock = LockService.getScriptLock();
  lock.waitLock(10000);
  try {
    sheet.clearContents();
    const stamp = Utilities.formatDate(new Date(), Session.getScriptTimeZone(), 'yyyy-MM-dd HH:mm:ss');
    sheet.getRange(1, 1, 2, 4).setValues([
      ['Picco session', stamp, String(p.device || 'Picco').slice(0, 64),
       ('firmware ' + String(p.firmware || '?') + ' · boot: ' + String(p.boot_reason || '?')).slice(0, 128)],
      ['time', 'level', 'line', ''],
    ]);
    sheet.setFrozenRows(LOG_SHEET_HEAD);
    sheet.setColumnWidth(1, 90);
    sheet.setColumnWidth(2, 55);
    sheet.setColumnWidth(3, 900);
    return { ok: true, session: stamp };
  } finally {
    lock.releaseLock();
  }
}

function logAppend_(e) {
  const sheet = logSheet_();
  if (!sheet) return { ok: false, error: 'no_spreadsheet' };
  const lines = logBodyJson_(e).lines;
  if (!Array.isArray(lines) || !lines.length) return { ok: false, error: 'no_lines' };
  const rows = lines.slice(0, 500).map(function (l) {
    if (typeof l === 'string') l = { line: l };
    return [String(l.t || '').slice(0, 32),
            String(l.level || '').slice(0, 8),
            String(l.line || '').slice(0, 1000), ''];
  });
  const lock = LockService.getScriptLock();
  lock.waitLock(10000);
  try {
    const start = Math.max(sheet.getLastRow(), LOG_SHEET_HEAD) + 1;
    sheet.getRange(start, 1, rows.length, 4).setValues(rows);
    const excess = sheet.getLastRow() - LOG_SHEET_HEAD - LOG_SHEET_MAX;
    if (excess > 0) sheet.deleteRows(LOG_SHEET_HEAD + 1, excess);
    return { ok: true, appended: rows.length, rows: sheet.getLastRow() - LOG_SHEET_HEAD };
  } finally {
    lock.releaseLock();
  }
}

/** The Picco's log uploads: Picco/logs/<date time>.txt, newest 60 kept. */
const LOG_KEEP = 60;
function saveLog_(e) {
  const root = getOrCreateRoot_().root;
  const it = root.getFoldersByName('logs');
  const logs = it.hasNext() ? it.next() : root.createFolder('logs');
  const body = (e.postData && e.postData.contents) ? e.postData.contents : '';
  const stamp = Utilities.formatDate(new Date(), Session.getScriptTimeZone(), 'yyyy-MM-dd HH-mm-ss');
  const crash = body.indexOf('before the crash') >= 0 ? ' CRASH' : '';
  logs.createFile(stamp + crash + '.txt', body.slice(0, 200000), MimeType.PLAIN_TEXT);
  const files = [];
  const all = logs.getFiles();
  while (all.hasNext()) files.push(all.next());
  files.sort(function (a, b) { return b.getDateCreated() - a.getDateCreated(); });
  files.slice(LOG_KEEP).forEach(function (f) { f.setTrashed(true); });
  return { ok: true };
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
/**
 * Gemini news briefing: a written round-up of today's news, researched live
 * with Google Search, saved to Picco/News (the Picco's Today list) every
 * BRIEF_HOURS. Needs GEMINI_API_KEY. Script Property BRIEF_FOCUS changes the
 * focus (default below). Run runBriefingNow() in the editor to try it.
 */
const BRIEF_HOURS = 6;
const BRIEF_FOCUS_DEFAULT = 'a reader in Vancouver, British Columbia, Canada: ' +
    'Vancouver and B.C. first, then Canada, then the world, then technology';

const GEMINI_MODEL_DEFAULT = 'gemini-3.5-flash-lite';

function runBriefingNow() {
  const name = geminiBrief_(true);
  Logger.log(name ? 'Saved ' + name : 'No briefing saved (see the lines above)');
}

/* Gemini, with a second model to fall back on. 3.5 and 3.1 Flash Lite each have their own
 * 500-a-day free quota, and "high demand" refusals are usually gone a few seconds later. */
const GEMINI_FALLBACK_DEFAULT = 'gemini-3.1-flash-lite';

function geminiModels_(props) {
  const list = [props.getProperty('GEMINI_MODEL') || GEMINI_MODEL_DEFAULT];
  (props.getProperty('GEMINI_FALLBACK') || GEMINI_FALLBACK_DEFAULT).split(',').forEach(function (m) {
    m = m.trim();
    if (m && list.indexOf(m) < 0) list.push(m);
  });
  return list;
}

/** One request to one model; returns { text } or { error, code }. */
function geminiOnce_(key, model, req) {
  const res = UrlFetchApp.fetch('https://generativelanguage.googleapis.com/v1beta/models/' +
      encodeURIComponent(model) + ':generateContent', {
    method: 'post',
    contentType: 'application/json',
    headers: { 'x-goog-api-key': key },
    muteHttpExceptions: true,
    payload: JSON.stringify(req),
  });
  let body;
  try { body = JSON.parse(res.getContentText()); } catch (e) { body = {}; }
  const code = res.getResponseCode();
  if (code !== 200) return { code: code, error: (body.error && body.error.message) || ('HTTP ' + code) };
  const parts = (((body.candidates || [])[0] || {}).content || {}).parts || [];
  return { text: parts.map(function (x) { return x.text || ''; }).join('') };
}

/** Tries each model in turn; a busy model gets two more tries a few seconds apart. */
function geminiRequest_(props, req, modelsToTry) {
  const key = props.getProperty('GEMINI_API_KEY');
  if (!key) return { error: 'Set GEMINI_API_KEY in Script Properties' };
  const models = modelsToTry || geminiModels_(props);
  let last = { error: 'no model tried' };
  for (let i = 0; i < models.length; i++) {
    for (let attempt = 0; attempt < 3; attempt++) {
      last = geminiOnce_(key, models[i], req);
      if (!last.error) return last;
      Logger.log(models[i] + ': ' + last.error);
      const busy = last.code === 503 || last.code === 500 || /high demand|overloaded|unavailable/i.test(last.error);
      if (!busy) break;                       // quota, unknown model, bad request: next model
      if (attempt < 2) Utilities.sleep(attempt === 0 ? 4000 : 10000);
    }
  }
  return last;
}

/** A briefing request: with Google Search (primary model only) or without (any model). */
function geminiCall_(props, prompt, withSearch) {
  const req = {
    contents: [{ role: 'user', parts: [{ text: prompt }] }],
    generationConfig: { maxOutputTokens: 4000, temperature: 0.4 },
  };
  if (!withSearch) return geminiRequest_(props, req);
  req.tools = [{ google_search: {} }];   // grounded in live Google Search results
  // The free tier gives Gemini 3 and newer no Google Search, and 2.x is closed to new
  // users: search only when GEMINI_SEARCH_MODEL names a model your plan can search with.
  const searchModel = props.getProperty('GEMINI_SEARCH_MODEL');
  if (!searchModel) return { error: 'no search model set' };
  return geminiRequest_(props, req, [searchModel]);
}

/** The newest RSS stories already in the News folder, as notes for Gemini.
 * Bounded to the last 2 days / 300 files: listing the whole folder (a week of
 * stories) on every briefing was part of the 6-minute timeouts. */
function recentHeadlines_(max) {
  const news = getOrCreateRoot_().folders.News;
  const files = [];
  const since = new Date(Date.now() - 2 * 86400 * 1000);
  const it = news.searchFiles('modifiedDate > "' + since.toISOString() + '" and trashed = false');
  while (it.hasNext() && files.length < 300) {
    const f = it.next();
    if (f.getName().indexOf('_Briefing_') >= 0) continue;
    files.push(f);
  }
  files.sort(function (a, b) { return b.getDateCreated() - a.getDateCreated(); });
  return files.slice(0, max).map(function (f) {
    return f.getBlob().getDataAsString().slice(0, 700);
  }).join('\n\n=====\n\n');
}

/* The briefing's own 6-hour timer (see installNewsTrigger). Skips if a news
 * run is in progress; syncRssFeeds can still write one when it finishes fast. */
function briefTrigger() {
  const lock = LockService.getScriptLock();
  if (!lock.tryLock(0)) { Logger.log('Briefing skipped: another run is in progress'); return; }
  try { geminiBrief_(false); } catch (err) { Logger.log('Briefing failed: ' + err); }
  finally { lock.releaseLock(); }
}

function geminiBrief_(force) {
  const props = PropertiesService.getScriptProperties();
  const key = props.getProperty('GEMINI_API_KEY');
  if (!key) return null;
  const last = Number(props.getProperty('BRIEF_LAST') || 0);
  if (!force && Date.now() - last < BRIEF_HOURS * 3600 * 1000) return null;
  /* Stamp the attempt BEFORE the slow work. BRIEF_LAST is only set on success,
   * so a briefing that timed out used to be retried by every following news
   * run, timing each of those out too. One attempt an hour at most. */
  const lastTry = Number(props.getProperty('BRIEF_LAST_TRY') || 0);
  if (!force && Date.now() - lastTry < 3600 * 1000) return null;
  props.setProperty('BRIEF_LAST_TRY', String(Date.now()));

  const focus = props.getProperty('BRIEF_FOCUS') || BRIEF_FOCUS_DEFAULT;
  const tz = Session.getScriptTimeZone();
  const when = Utilities.formatDate(new Date(), tz, "EEEE d MMMM yyyy, h:mm a");
  const prompt =
      'It is ' + when + '. Search the web for the most important news of the last 24 hours and write a news briefing for ' +
      focus + '. Give 8 to 12 stories under short section headings. For each: a plain headline line, then 3 to 5 ' +
      'sentences of facts (who, what, where, why it matters), then the outlet name in brackets. Plain text only: no ' +
      'Markdown symbols, no links. It will be read on a small e-ink screen.';
  let r = geminiCall_(props, prompt, true);
  if (r.error) {
    // Search grounding has its own (often zero) free quota: write it from the feeds we already have.
    if (r.error !== 'no search model set') {
      Logger.log('Briefing with Google Search failed: ' + r.error + ' -- using the saved RSS stories instead');
    }
    const notes = recentHeadlines_(40);
    if (!notes) { Logger.log('No RSS stories saved yet: run syncRssFeeds first'); return null; }
    r = geminiCall_(props,
        'It is ' + when + '. Below are today\'s news stories from RSS feeds. Write a news briefing for ' + focus +
        ' using only these stories. Pick the 8 to 12 most important, group them under short section headings. ' +
        'For each: a plain headline line, then 3 to 5 sentences of facts (who, what, where, why it matters), ' +
        'then the outlet name in brackets. Plain text only: no Markdown symbols, no links. It will be read on a ' +
        'small e-ink screen.\n\nSTORIES:\n\n' + notes, false);
    if (r.error) { Logger.log('Briefing failed: ' + r.error); return null; }
  }
  const text = r.text.replace(/[*#]+/g, '').trim();
  if (text.length < 200) { Logger.log('Briefing too short: ' + text); return null; }

  const day = Utilities.formatDate(new Date(), tz, 'yyyy-MM-dd');
  const hour = Utilities.formatDate(new Date(), tz, 'HH');
  const name = day + '_Briefing_' + hour + 'h_Gemini.txt';
  const news = getOrCreateRoot_().folders.News;
  const old = news.getFilesByName(name);
  while (old.hasNext()) old.next().setTrashed(true);
  news.createFile(name, 'Your news briefing\n' + when + '\n\n' + text + '\n', MimeType.PLAIN_TEXT);
  props.setProperty('BRIEF_LAST', String(Date.now()));
  return name;
}

/** Full article text from a fetched page: its JSON-LD articleBody, or its paragraphs
 * (inside <article> when there is one). '' when the page gives nothing. */
const FULL_TEXT_BUDGET_MS = 2 * 60 * 1000;   // article-page fetching only; the run's hard deadline is in syncRssFeedsRun_
function articleText_(resp, link) {
  try {
    if (!resp) { Logger.log('  no answer from ' + (link || 'article page')); return ''; }
    if (resp.getResponseCode() !== 200) {
      Logger.log('  article page answered ' + resp.getResponseCode() + ': ' + (link || ''));
      return '';
    }
    let html = resp.getContentText();
    const pageBytes = html.length;
    const ld = ldArticleBody_(html);   // most news sites put the whole story in their JSON-LD
    // First <article> to the LAST </article>: a non-greedy match stops at a nested
    // related-stories <article> and can cut the story short.
    const artStart = html.search(/<article[\s>]/i);
    const artEnd = html.toLowerCase().lastIndexOf('</article>');
    if (artStart >= 0 && artEnd > artStart + 2000) html = html.slice(artStart, artEnd);
    const paras = [], seen = {};
    const re = /<(p|h2)[^>]*>([\s\S]*?)<\/\1>/gi;
    let m;
    while ((m = re.exec(html)) !== null) {
      const t = stripHtml_(m[2]).replace(/\s+/g, ' ').trim();
      const min = m[1].toLowerCase() === 'h2' ? 3 : 25;   // BBC paragraphs can be short
      if (t.length < min || seen[t]) continue;
      if (/^(advertisement|sign up|subscribe|follow us|read more|share this|more on this story|related topics)/i.test(t)) continue;
      seen[t] = true;
      paras.push(t);
    }
    const fromParas = paras.join('\n\n');
    const best = (ld.length > fromParas.length ? ld : fromParas).slice(0, 15000);
    // A short result is worth one log line: it says whether the page never arrived,
    // arrived without the story, or arrived and extraction missed it.
    if (best.length < 600) Logger.log('  short article (' + best.length + ' chars from a ' +
        pageBytes + '-byte page, ' + paras.length + ' paragraphs, JSON-LD ' + ld.length + '): ' + (link || ''));
    return best;
  } catch (err) {
    Logger.log('  article extraction failed for ' + (link || '') + ': ' + err);
    return '';
  }
}

/* Fetch order: round-robin across feeds, new stories before fill-ins within a feed.
 * Feed-by-feed order starved the later feeds (BBC is tenth of eleven): the time
 * budget ran out on the early feeds, so BBC stories were saved as feed snippets
 * and their fill-ins queued behind every new story, run after run. */
function orderJobs_(jobs) {
  const byFeed = {}, feedOrder = [];
  jobs.forEach(function (j) {
    const name = j.feed.name;
    if (!byFeed[name]) { byFeed[name] = { fresh: [], fill: [] }; feedOrder.push(name); }
    byFeed[name][j.have ? 'fill' : 'fresh'].push(j);
  });
  const queues = feedOrder.map(function (name) { return byFeed[name].fresh.concat(byFeed[name].fill); });
  const ordered = [];
  for (let round = 0; ordered.length < jobs.length; round++) {
    queues.forEach(function (q) { if (round < q.length) ordered.push(q[round]); });
  }
  return ordered;
}

/** The longest "articleBody" in the page's JSON-LD blocks, as paragraphs ('' if none). */
function ldArticleBody_(html) {
  let best = '';
  const re = /<script[^>]+application\/ld\+json[^>]*>([\s\S]*?)<\/script>/gi;
  let m;
  while ((m = re.exec(html)) !== null) {
    let data;
    try { data = JSON.parse(m[1].trim()); } catch (e) { continue; }
    const stack = [data];
    while (stack.length) {
      const o = stack.pop();
      if (!o || typeof o !== 'object') continue;
      if (typeof o.articleBody === 'string' && o.articleBody.length > best.length) best = o.articleBody;
      Object.keys(o).forEach(function (k) { if (o[k] && typeof o[k] === 'object') stack.push(o[k]); });
    }
  }
  best = stripHtml_(best).replace(/\r/g, '');
  // Some sites run it together: break into paragraphs at sentence ends every few sentences.
  let n = 0;
  if (best.indexOf('\n') < 0) best = best.replace(/([.!?]["”’]?)\s+(?=[A-Z“"])/g, function (all, end) {
    return end + (++n % 3 === 0 ? '\n\n' : ' ');
  });
  return best.replace(/\n{3,}/g, '\n\n').trim();
}

/* budgetMs: how long to spend fetching whole articles. The timer gives none
 * (FULL_TEXT_BUDGET_MS); the Picco's "sync_news" gives a short one, since it
 * waits at most 90 seconds.
 *
 * Time discipline (137 "Exceeded maximum execution time" failures, Dec 2026):
 * Apps Script kills a run at 6 minutes, and a killed run saves nothing after
 * the kill point and stamps nothing, so the next run redoes the same work and
 * dies the same way. So: one run at a time (script lock; overlapping timer +
 * Picco runs used to double the Drive work), a hard deadline 2 minutes short
 * of the limit after which no new work starts, feeds fetched in chunks from a
 * persisted round-robin cursor, a cap on stories per run, and everything
 * unfinished is simply rediscovered next run (unsaved stories are still new,
 * unfilled ones still small). A run should end by choice, in ~1-4 minutes. */

/* SMBC route B: the strip image lives in the RSS description HTML.
 * Extract it before stripHtml_ throws it away, save the image (WebP
 * kept as-is: the download action converts it to PNG for the Picco,
 * same as manga pages) plus a title/hovertext sidecar into
 * Picco/Comics/smbc/, and normal sync lands both on the card.
 * Drive keeps the newest 60 strips, matching the device prune. */
const SMBC_KEEP = 60;
function smbcFolder_(tree) {
  const comics = tree.folders.Comics;
  if (!comics) return null;
  const sub = comics.getFoldersByName('smbc');
  return sub.hasNext() ? sub.next() : comics.createFolder('smbc');
}
/* deadlineMs: absolute time after which no new strip work starts. */
function syncSmbc_(tree, entries, ns, deadlineMs) {
  const folder = smbcFolder_(tree);
  if (!folder) return 0;
  const have = {};
  const existing = [];
  const it = folder.getFiles();
  while (it.hasNext()) {
    const f = it.next();
    if (f.isTrashed()) continue;
    have[f.getName().replace(/\.[^.]+$/, '')] = true;
    existing.push(f);
  }
  const jobs = [];
  entries.forEach(function (entry) {
    const linkEl = entry.getChild('link') || entry.getChild('link', ns);
    const link = linkEl ? (linkEl.getText() || '') : '';
    const slugM = link.match(/\/comic\/([a-z0-9-]+)/i);
    const descEl = entry.getChild('description') || entry.getChild('summary', ns);
    const desc = descEl ? descEl.getText() : '';
    const imgM = desc.match(/<img[^>]+src=["']([^"']+)["']/i);
    if (!slugM || !imgM) return;
    const img = imgM[1];
    const dateM = img.match(/-(\d{8})\.(webp|png|jpe?g)/i);
    const pubEl = entry.getChild('pubDate');
    let ymd = dateM ? dateM[1] : '';
    if (!ymd && pubEl) {
      const d = new Date(pubEl.getText());
      if (!isNaN(d)) ymd = Utilities.formatDate(d, 'America/Vancouver', 'yyyyMMdd');
    }
    if (!ymd) return;
    const ext = dateM ? dateM[2].toLowerCase() : 'webp';
    const stem = ymd + '-' + slugM[1].toLowerCase();
    if (have[stem]) return;
    have[stem] = true;
    const titleEl = entry.getChild('title') || entry.getChild('title', ns);
    let title = titleEl ? stripHtml_(titleEl.getText()) : slugM[1];
    title = title.replace(/^Saturday Morning Breakfast Cereal\s*-\s*/i, '');
    const hoverM = desc.match(/Hovertext:\s*([^<]+)/i);
    jobs.push({ stem: stem, ext: ext, img: img, title: title,
                hover: hoverM ? stripHtml_(hoverM[1]).trim() : '' });
  });
  if (!jobs.length) return 0;
  /* At most a dozen strips a run (the rest are rediscovered next run), and
   * none if the run is nearly out of time: one fetchAll of every missing
   * strip used to be an unbounded tail on the whole sync. */
  if (jobs.length > 12) jobs.length = 12;
  if (Date.now() > deadlineMs - 20 * 1000) {
    Logger.log('SMBC: deferred to the next run (news run nearly out of time)');
    return 0;
  }
  let saved = 0;
  const resps = fetchAllSafe_(jobs.map(function (j) { return j.img; }), false);
  jobs.forEach(function (j, i) {
    if (Date.now() > deadlineMs) return;
    const resp = resps[i];
    if (!resp || resp.getResponseCode() !== 200) return;
    const blob = resp.getBlob();
    if (blob.getBytes().length < 1000) return;   // error page, not a strip
    blob.setName(j.stem + '.' + j.ext);
    folder.createFile(blob);
    folder.createFile(j.stem + '.txt',
        j.title + '\n' + j.hover + '\n', MimeType.PLAIN_TEXT);
    saved++;
  });
  // Retention: newest SMBC_KEEP stems stay (names are date-prefixed).
  // Only when something was saved and there's time: it re-lists the folder.
  if (!saved || Date.now() > deadlineMs) return saved;
  const stems = {};
  const all = folder.getFiles();
  const files = [];
  while (all.hasNext()) {
    const f = all.next();
    if (f.isTrashed()) continue;
    files.push(f);
    stems[f.getName().replace(/\.[^.]+$/, '')] = true;
  }
  const sorted = Object.keys(stems).sort().reverse();
  if (sorted.length > SMBC_KEEP) {
    const drop = {};
    sorted.slice(SMBC_KEEP).forEach(function (stem) { drop[stem] = true; });
    files.forEach(function (f) {
      if (drop[f.getName().replace(/\.[^.]+$/, '')]) f.setTrashed(true);
    });
  }
  if (saved) Logger.log('SMBC: ' + saved + ' new strips');
  return saved;
}

function syncRssFeeds(budgetMs) {
  const lock = LockService.getScriptLock();
  if (!lock.tryLock(5000)) {
    Logger.log('News sync skipped: another run is already in progress');
    return;
  }
  try { syncRssFeedsRun_(budgetMs); }
  finally { lock.releaseLock(); }
}

function syncRssFeedsRun_(budgetMs) {
  const fromPicco = typeof budgetMs === 'number';
  const budget = fromPicco ? budgetMs : FULL_TEXT_BUDGET_MS;
  const started = Date.now();
  /* Hard deadline: no new work starts after this. Timer runs get 4 minutes
   * (2 clear of the 6-minute kill); a Picco-triggered run 70 s (it waits 90). */
  const deadline = started + (fromPicco ? 70 * 1000 : 4 * 60 * 1000);
  const reserve = fromPicco ? 25 * 1000 : 60 * 1000;   // room for one slow fetchAll batch
  const secs = function () { return Math.round((Date.now() - started) / 1000) + ' s'; };
  const props = PropertiesService.getScriptProperties();
  Logger.log('News sync: starting');
  const tree = getOrCreateRoot_();
  const newsFolder = tree.folders.News;

  // Old news goes (15 s / 100 files at most per run: the rest next time).
  const cutoff = new Date(Date.now() - MAX_NEWS_AGE_DAYS * 86400 * 1000);
  let trashed = 0;
  const old = newsFolder.searchFiles('modifiedDate < "' + cutoff.toISOString() + '" and trashed = false');
  while (old.hasNext() && trashed < 100 && Date.now() - started < 15 * 1000) {
    old.next().setTrashed(true);
    trashed++;
  }
  if (trashed) Logger.log('Trashed ' + trashed + ' old stories (' + secs() + ')' + (old.hasNext() ? '; more next run' : ''));

  /* What's there already (the same story on a later day is no new file).
   * Only the retained window: anything older is being trashed anyway, and
   * listing a trash backlog on top of a week of stories was unbounded. */
  const existing = {};
  let listed = 0;
  const it = newsFolder.searchFiles('modifiedDate > "' + cutoff.toISOString() + '" and trashed = false');
  while (it.hasNext()) {
    const f = it.next();
    existing[f.getName().replace(/^\d{4}-\d{2}-\d{2}_/, '')] = f;
    if (++listed % 500 === 0) Logger.log('  listed ' + listed + ' stories (' + secs() + ')');
  }
  Logger.log('News folder: ' + listed + ' stories (' + secs() + ')');
  const cache = CacheService.getScriptCache();
  const today = Utilities.formatDate(new Date(), Session.getScriptTimeZone(), 'yyyy-MM-dd');

  /* 1. Feeds in parallel chunks of 6, starting from a persisted round-robin
   * cursor. One fetchAll of all ~30 feeds let a single slow feed hold the
   * whole run; now a slow chunk only delays its chunk, the deadline stops
   * new chunks, and the cursor resumes at the first unfetched feed next run.
   * A feed that keeps failing is skipped for 6 hours after 3 strikes. */
  const failState = readJsonProp_('RSS_FEED_FAIL', {});
  let failDirty = false;
  const noteFeedResult = function (feed, ok) {
    const s = failState[feed.id];
    if (ok) {
      if (s) { delete failState[feed.id]; failDirty = true; }
      return;
    }
    const n = (s && s.n ? s.n : 0) + 1;
    if (n >= 3) {
      failState[feed.id] = { n: 0, until: Date.now() + 6 * 3600 * 1000 };
      Logger.log(feed.name + ': failed 3 runs in a row; skipping it for 6 hours');
    } else {
      failState[feed.id] = { n: n, until: 0 };
    }
    failDirty = true;
  };
  let feeds = enabledFeeds_();
  const skippedFeeds = [];
  feeds = feeds.filter(function (f) {
    const s = failState[f.id];
    if (s && s.until > Date.now()) { skippedFeeds.push(f.name); return false; }
    return true;
  });
  if (skippedFeeds.length) Logger.log('Skipping backed-off feeds: ' + skippedFeeds.join(', '));
  let cursor = Number(props.getProperty('RSS_CURSOR') || 0);
  if (!(cursor >= 0 && cursor < feeds.length)) cursor = 0;
  const rotated = feeds.slice(cursor).concat(feeds.slice(0, cursor));
  const feedResps = [];
  let fetchedFeeds = 0;
  Logger.log('Fetching ' + feeds.length + ' feeds (from #' + (cursor + 1) + ')...');
  for (let i = 0; i < rotated.length; i += 6) {
    if (i > 0 && Date.now() > deadline - reserve) {
      Logger.log('Out of time: ' + (rotated.length - i) + ' feeds left for the next run');
      break;
    }
    const chunk = rotated.slice(i, i + 6);
    const resps = fetchAllSafe_(chunk.map(function (f) { return f.url; }), false);
    chunk.forEach(function (f, k) { feedResps.push(resps[k]); });
    fetchedFeeds += chunk.length;
  }
  if (feeds.length) {
    props.setProperty('RSS_CURSOR', String((cursor + fetchedFeeds) % feeds.length));
  }
  const activeFeeds = rotated.slice(0, fetchedFeeds);
  Logger.log('Feeds fetched: ' + fetchedFeeds + ' of ' + feeds.length + ' (' + secs() + ')');
  let jobs = [], stats = {}, fillQueued = 0;
  activeFeeds.forEach(function (feed, i) {
    stats[feed.name] = { added: 0, whole: 0, filled: 0 };
    const resp = feedResps[i];
    if (!resp) { Logger.log(feed.name + ': no answer'); noteFeedResult(feed, false); return; }
    if (resp.getResponseCode() !== 200) {
      Logger.log(feed.name + ': the feed answered ' + resp.getResponseCode() + ' (wrong address?)');
      noteFeedResult(feed, false);
      return;
    }
    try {
      const root = XmlService.parse(resp.getContentText()).getRootElement();
      const ns = root.getNamespace();
      const channel = root.getChild('channel');
      const entries = channel ? channel.getChildren('item') : root.getChildren('entry', ns);
      noteFeedResult(feed, true);   // answered AND parsed as a feed
      if (feed.id === 'smbc') {
        // Comic feed: strip images to Comics/smbc, not news text.
        if (Date.now() > deadline - reserve) {
          Logger.log('SMBC: deferred to the next run (news run nearly out of time)');
          return;
        }
        try { syncSmbc_(tree, entries, ns, deadline - 30 * 1000); }
        catch (err) { Logger.log('SMBC: ' + err); }
        return;
      }
      entries.slice(0, MAX_ARTICLES_PER_FEED).forEach(function (entry) {
        const titleEl = entry.getChild('title') || entry.getChild('title', ns);
        const descEl = entry.getChild('description') || entry.getChild('summary', ns) || entry.getChild('content', ns);
        const linkEl = entry.getChild('link') || entry.getChild('link', ns);
        const title = titleEl ? stripHtml_(titleEl.getText()) : 'Untitled';
        const body = descEl ? stripHtml_(descEl.getText()) : '';
        const link = linkEl ? (linkEl.getText() || (linkEl.getAttribute('href') ? linkEl.getAttribute('href').getValue() : '')) : '';
        const key = sanitizeFilename_(feed.name).slice(0, 20) + '_' + sanitizeFilename_(title) + '.txt';
        const have = existing[key];
        if (have) {
          // Saved earlier with only the feed's summary: fill in the whole article, once.
          // Fill-ins are capped per run; the rest stay small and requeue next run.
          if (!link || fillQueued >= 20 || have.getSize() > 1500) return;
          const tried = 'ft_' + Utilities.base64EncodeWebSafe(
              Utilities.computeDigest(Utilities.DigestAlgorithm.MD5, link));
          if (cache.get(tried)) return;
          fillQueued++;
          jobs.push({ feed: feed, title: title, body: body, link: link, have: have, tried: tried });
          return;
        }
        existing[key] = true;   // the same story twice in one feed
        jobs.push({ feed: feed, title: title, body: body, link: link, fname: today + '_' + key });
      });
    } catch (err) {
      Logger.log(feed.name + ': ' + err);
      noteFeedResult(feed, false);
    }
  });
  if (failDirty) props.setProperty('RSS_FEED_FAIL', JSON.stringify(failState));
  // Round-robin across feeds, so the time budget reaches every feed (see orderJobs_).
  jobs = orderJobs_(jobs);
  /* Cap the run's work: ~30 feeds x 8 stories is up to 240 jobs, far more
   * than one run can fetch and save. The rest are rediscovered next run
   * (unsaved = still new, unfilled = still small), round-robin so every
   * feed's newest stories make the cut. */
  const maxJobs = fromPicco ? 24 : 48;
  if (jobs.length > maxJobs) {
    Logger.log('Capping this run at ' + maxJobs + ' stories; ' +
        (jobs.length - maxJobs) + ' left for the next run');
    jobs = jobs.slice(0, maxJobs);
  }
  Logger.log(jobs.filter(function (j) { return !j.have; }).length + ' new stories, ' +
      jobs.filter(function (j) { return j.have; }).length + ' to fill in (' + secs() + ')');

  /* 2. Article pages, 5 at a time, while there's time. A batch only starts
   * if it can plausibly finish and still leave room to save: fetchAll waits
   * for its slowest page, so starting one near the deadline was how runs
   * crossed 6 minutes. Links to files (PDFs, videos: Hacker News has them)
   * aren't fetched: they can be huge and hold up the batch. */
  const BATCH = 5;
  const pageDeadline = Math.min(started + budget, deadline - reserve);
  let fetched = 0;
  const isPage = function (u) { return /^https?:/i.test(u) && !/\.(pdf|zip|gz|mp3|mp4|mov|webm|png|jpe?g|gif|epub|exe|dmg|iso)(\?|#|$)/i.test(u); };
  for (let i = 0; i < jobs.length && Date.now() < pageDeadline; i += BATCH) {
    const batch = jobs.slice(i, i + BATCH).filter(function (j) { return j.link && isPage(j.link); });
    if (!batch.length) { fetched = i + BATCH; continue; }
    Logger.log('  fetching ' + batch.map(function (j) { return j.link.replace(/^https?:\/\/(www\.)?/, '').slice(0, 40); }).join(', '));
    const t0 = Date.now();
    const pages = fetchAllSafe_(batch.map(function (j) { return j.link; }), true);
    batch.forEach(function (j, k) {
      j.full = articleText_(pages[k], j.link);
      // A page that gave nothing isn't asked again for an hour; a success needs no
      // marker, the filled file is too big to queue as a fill-in again.
      if (j.tried && !(j.full && j.full.length > j.body.length + 200)) cache.put(j.tried, '1', 3600);
    });
    fetched = i + BATCH;
    Logger.log('  article pages ' + Math.min(fetched, jobs.length) + ' of ' + jobs.length + ' (' + secs() + ')');
    if (Date.now() - t0 > 30 * 1000) {   // a site that barely answers: no more pages this run
      Logger.log('  that batch took ' + Math.round((Date.now() - t0) / 1000) + ' s: stopping page fetches for this run');
      break;
    }
  }

  /* 3. Save, stopping at the hard deadline (4 minutes on the timer, 2 clear
   * of the 6-minute kill). Unsaved stories are rediscovered next run. */
  Logger.log('Saving (' + secs() + ')');
  let unsaved = 0;
  jobs.forEach(function (j) {
    if (Date.now() > deadline) { unsaved++; return; }
    const full = j.full || '';
    const st = stats[j.feed.name];
    if (j.have) {
      if (full.length > j.body.length + 200) {
        const head = j.have.getBlob().getDataAsString().split('----------------------------------------')[0];
        j.have.setContent(head + '----------------------------------------\n\n' + full);
        st.filled++;
      }
      return;
    }
    let text = j.body;
    if (full.length > j.body.length + 200) { text = full; st.whole++; }
    newsFolder.createFile(j.fname, j.title + '\n' + j.feed.name + ' | ' + today + '\n' +
        (j.link ? j.link + '\n' : '') + '----------------------------------------\n\n' +
        (text || '(No summary available in feed)'), MimeType.PLAIN_TEXT);
    st.added++;
  });
  Object.keys(stats).forEach(function (name) {
    const st = stats[name];
    if (st.added || st.filled) Logger.log(name + ': ' + st.added + ' new (' + st.whole + ' whole articles), ' + st.filled + ' filled in');
  });
  if (unsaved) Logger.log('Out of time: ' + unsaved + ' stories left for the next run');
  if (fetched < jobs.length) Logger.log('Out of time for whole articles: ' + (jobs.length - Math.min(fetched, jobs.length)) + ' left for the next run');
  Logger.log('News sync took ' + Math.round((Date.now() - started) / 1000) + ' s');

  /* The briefing last, and only on a fast run: it's written from the stories
   * just saved, but a Gemini call (with retries) is unbounded, and starting
   * one at 4 minutes was a direct route past the 6-minute kill. Its own
   * 6-hour timer (briefTrigger) is the normal path; this is a bonus when
   * the news run finished quickly. geminiBrief_ stamps its attempt first,
   * so a failure here can't poison the next runs. */
  if (!fromPicco && Date.now() - started < 75 * 1000) {
    try { geminiBrief_(false); } catch (err) { Logger.log('Briefing skipped: ' + err); }
  }
}

/** UrlFetchApp.fetchAll that never throws: a URL that fails comes back as null. */
function fetchAllSafe_(urls, asBrowser) {
  const reqs = urls.map(function (u) {
    const r = { url: u, muteHttpExceptions: true, followRedirects: true };
    if (asBrowser) r.headers = {
      'User-Agent': 'Mozilla/5.0 (compatible; PiccoReader/1.0)',
      'Accept': 'text/html,application/xhtml+xml',
      'Accept-Language': 'en-CA,en;q=0.9'
    };
    return r;
  });
  if (!reqs.length) return [];
  try {
    return UrlFetchApp.fetchAll(reqs);
  } catch (err) {
    // One bad address fails the whole batch: ask one by one instead.
    return reqs.map(function (r) {
      try { return UrlFetchApp.fetch(r.url, r); } catch (e) { return null; }
    });
  }
}


/* ─── Weather (Open-Meteo: free, no key) ─────────────────────────────────── */
const WMO_ = {0: 'Clear', 1: 'Mostly clear', 2: 'Partly cloudy', 3: 'Cloudy', 45: 'Fog', 48: 'Freezing fog',
  51: 'Light drizzle', 53: 'Drizzle', 55: 'Heavy drizzle', 56: 'Freezing drizzle', 57: 'Freezing drizzle',
  61: 'Light rain', 63: 'Rain', 65: 'Heavy rain', 66: 'Freezing rain', 67: 'Freezing rain',
  71: 'Light snow', 73: 'Snow', 75: 'Heavy snow', 77: 'Snow grains', 80: 'Showers', 81: 'Showers',
  82: 'Heavy showers', 85: 'Snow showers', 86: 'Snow showers', 95: 'Thunderstorm', 96: 'Thunderstorm, hail',
  97: 'Heavy thunderstorm', 99: 'Thunderstorm, hail'};  /* 97: no-hail models (GEM over Vancouver) */

function weatherText_(p) {
  const lat = Number(p.lat || 49.28), lon = Number(p.lon || -123.12);
  const city = String(p.city || 'Vancouver').slice(0, 40);
  const url = 'https://api.open-meteo.com/v1/forecast?latitude=' + lat + '&longitude=' + lon +
      '&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,relative_humidity_2m' +
      '&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset,uv_index_max' +
      '&hourly=temperature_2m,precipitation_probability' +
      '&timezone=auto&forecast_days=14';
  try {
    const r = UrlFetchApp.fetch(url, { muteHttpExceptions: true });
    if (r.getResponseCode() !== 200) return city + '\n\nThe weather service didn\'t answer (' + r.getResponseCode() + ').';
    const w = JSON.parse(r.getContentText());
    const c = w.current, d = w.daily;
    const t = function (x) { return Math.round(x) + 'C'; };   // the Picco's fonts may lack the degree sign
    /* Open-Meteo fields can be null (rain probability and humidity
     * especially): printing them raw put "rain null%" on the
     * Weather page, and Math.round(null) invents a 0. Omit a null
     * segment instead; a missing current temperature or daily row
     * throws into the unavailable reply below, which the device
     * refuses, keeping Harry's saved copy. */
    if (c.temperature_2m == null || !d.time.length ||
        d.temperature_2m_max[0] == null || d.temperature_2m_min[0] == null)
      throw new Error('incomplete forecast');
    const now = WMO_[c.weather_code];
    const lines = [city, '',
      'Now: ' + t(c.temperature_2m) + (now ? ', ' + now : '') +
        (c.apparent_temperature == null ? '' : ' (feels ' + t(c.apparent_temperature) + ')')];
    if (c.wind_speed_10m != null)
      lines.push('Wind ' + Math.round(c.wind_speed_10m) + ' km/h' +
        (c.relative_humidity_2m == null ? '' : ', humidity ' + c.relative_humidity_2m + '%'));
    if (d.sunrise && d.sunrise[0] && d.sunset && d.sunset[0])
      lines.push('Sunrise ' + String(d.sunrise[0]).slice(11) + ', sunset ' + String(d.sunset[0]).slice(11));
    lines.push('');
    for (let i = 0; i < Math.min(7, d.time.length); i++) {
      if (d.temperature_2m_max[i] == null || d.temperature_2m_min[i] == null) continue;
      const day = i === 0 ? 'Today' : i === 1 ? 'Tomorrow' :
          Utilities.formatDate(new Date(d.time[i] + 'T12:00:00'), Session.getScriptTimeZone(), 'EEEE');
      const cond = WMO_[d.weather_code[i]];
      const rain = d.precipitation_probability_max[i];
      lines.push(day + ': ' + t(d.temperature_2m_max[i]) + ' / ' + t(d.temperature_2m_min[i]) +
          (cond ? ', ' + cond : '') + (rain == null ? '' : ', rain ' + rain + '%'));
    }
    /* "Updated" in the forecast location's clock, like DATE,
     * hourly and sunrise: formatting in the script timezone
     * showed another zone's time when the script is not set to
     * Vancouver (same trap as the hourly index below). c.time
     * is location-local ISO; fall back to script time only
     * when it is missing/malformed. */
    let upd = '';
    const ct = String(c.time || '');
    const chh = parseInt(ct.slice(11, 13), 10);
    const cmm = parseInt(ct.slice(14, 16), 10);
    if (ct[10] === 'T' && ct[13] === ':' &&
        chh >= 0 && chh < 24 && cmm >= 0 && cmm < 60)
      upd = (chh % 12 || 12) + ':' + (cmm < 10 ? '0' : '') + cmm +
          (chh < 12 ? ' AM' : ' PM');
    else
      upd = Utilities.formatDate(new Date(), Session.getScriptTimeZone(), 'h:mm a');
    lines.push('', 'Updated ' + upd,
        'DATE ' + d.time[0]);  /* anchor: saved copy relabels Today/Tomorrow by age */
    /* Machine lines for the Picco graphs (hidden from text):
     * next 24h temps + precip probability, 14-day hi/lo, UV. */
    try {
      /* hourly[0] is 00:00 at the forecast location (timezone=auto),
       * so index from w.current.time (location-local), not the
       * script timezone's hour: a script set to another zone shifted
       * the whole 24h graph by the zone difference. */
      let nowH = parseInt(String(c.time || '').slice(11, 13), 10);
      if (!(nowH >= 0 && nowH < 24)) nowH = new Date().getHours();
      const ht = [], hp = [];
      for (let i = nowH; i < Math.min(nowH + 24, w.hourly.temperature_2m.length); i++) {
        /* Math.round(null) invents a 0C graph point. Truncate at
         * the first null instead of skipping it: index = hours
         * from now / day offset on the device, so a skipped entry
         * would shift every later point. */
        if (w.hourly.temperature_2m[i] == null) break;
        ht.push(Math.round(w.hourly.temperature_2m[i]));
        const pp = w.hourly.precipitation_probability[i];
        hp.push(pp == null ? 0 : Math.round(pp));
      }
      lines.push('HOURLY ' + ht.join(','));
      lines.push('PRECIP ' + hp.join(','));
      const hi = [], lo = [];
      for (let i = 0; i < d.time.length; i++) {
        if (d.temperature_2m_max[i] == null ||
            d.temperature_2m_min[i] == null) break;
        hi.push(Math.round(d.temperature_2m_max[i]));
        lo.push(Math.round(d.temperature_2m_min[i]));
      }
      lines.push('DAILYHI ' + hi.join(','));
      lines.push('DAILYLO ' + lo.join(','));
      if (d.uv_index_max && d.uv_index_max[0] != null)
        lines.push('UV ' + Math.round(d.uv_index_max[0]));
    } catch (e) { /* graphs optional; text above still valid */ }
    return lines.join('\n');
  } catch (err) {
    return city + '\n\nWeather unavailable: ' + err;
  }
}


/* ─── AI for the Picco (Gemini by default, Claude optional) ────────────────
 * Script Properties:
 *   AI_PROVIDER      = gemini (default) | claude
 *   GEMINI_API_KEY   = your key from Google AI Studio
 *   GEMINI_MODEL     = optional, defaults to gemini-3.5-flash-lite
 *   GEMINI_FALLBACK  = optional, comma-separated, defaults to gemini-3.1-flash-lite
 *   GEMINI_SEARCH_MODEL = optional, a model your plan lets search Google (off when unset)
 *   CLAUDE_API_KEY   = optional, for AI_PROVIDER=claude
 *   CLAUDE_MODEL     = optional, defaults to claude-haiku-5-5
 * The keys never leave this script: the Picco only ever sees the answer text.
 */
const AI_TASKS = {
  ask:     'Answer the question. Plain text, no markdown, under 180 words.',
  follow:  'Continue the conversation: answer the follow-up using the earlier question and answer in the context. Plain text, no markdown, under 180 words.',
  suggest: 'Suggest 4 short questions (at most 7 words each) this reader would like to ask you right now, ' +
           'fitting the context: about the page if there is one, else about today\'s news, reading, or the time of day. ' +
           'One per line, no numbers, no quotes, no other text.',
  news:    'From these saved news stories, write today\'s news in 6 to 8 short lines, most important first, ' +
           'Vancouver and B.C. first when there are any. One line per story: what happened, then the outlet in brackets. Plain text.',
  explain: 'Explain this page of a book simply: what happens and anything hard to follow. Plain text, under 150 words.',
  recap:   'Recap the story so far from this page and the title, without spoilers beyond it. Plain text, under 150 words.',
  define:  'Pick the two or three hardest words on this page and define each in one line. Plain text.',
  next:    'Suggest three things to read next, one line each with a reason. Plain text.',
  note:    'Write one short, warm line (under 12 words) from dash, a small ink-drop pet on an e-reader, for its sleep screen.',
  app:     'Write a Picco Store app as JSON only, no prose. Use one of: ' +
           '{"type":"checklist","name":...,"items":[...]}, {"type":"flashcards","name":...,"cards":[[front,back],...]}, ' +
           '{"type":"quotes","name":...,"lines":[...]}, {"type":"timer","name":...,"minutes":[...]}, ' +
           '{"type":"countdown","name":...,"date":"YYYY-MM-DD","label":...}. Keep strings short.',
};

function aiAnswer_(p) {
  const task = AI_TASKS[p.task] ? p.task : 'ask';
  const question = String(p.q || '').slice(0, 600);
  let context = String(p.ctx || '').slice(0, 2400);
  if (task === 'suggest') {   // the time, and today's headlines when not in a book
    const when = Utilities.formatDate(new Date(), Session.getScriptTimeZone(), "EEEE h:mm a");
    let heads = '';
    if (context.indexOf('Page:') < 0) {
      try {
        heads = recentHeadlines_(12).split('\n\n=====\n\n').map(function (s) { return '- ' + s.split('\n')[0]; }).join('\n');
      } catch (err) { heads = ''; }
    }
    context = 'It is ' + when + '.\n' + context + (heads ? '\nToday\'s headlines:\n' + heads : '');
  }
  if (task === 'news') {   // the stories in your Drive's News folder, read here, not on the Picco
    try { context = recentHeadlines_(30) || 'No news saved yet.'; } catch (err) { context = 'No news saved yet.'; }
  }
  const system = 'You are the assistant built into a BOOX Picco, a small e-ink reader. ' +
                 'Your answers are shown on a 480x800 black-and-white screen. ' + AI_TASKS[task];
  const user = (context ? 'Context:\n' + context + '\n\n' : '') + (question || '(no question)');
  const props = PropertiesService.getScriptProperties();
  const provider = (props.getProperty('AI_PROVIDER') || 'gemini').toLowerCase();
  try {
    const text = provider === 'claude' ? claude_(props, system, user) : gemini_(props, system, user);
    return { ok: true, task: task, text: String(text || '').slice(0, 3000) };
  } catch (err) {
    return { ok: false, error: String(err).slice(0, 200) };
  }
}

function gemini_(props, system, user) {
  const r = geminiRequest_(props, {
    systemInstruction: { parts: [{ text: system }] },
    contents: [{ role: 'user', parts: [{ text: user }] }],
    generationConfig: { maxOutputTokens: 800, temperature: 0.7 },
  });
  if (r.error) throw new Error(r.error);
  return r.text;
}

function claude_(props, system, user) {
  const key = props.getProperty('CLAUDE_API_KEY');
  if (!key) throw new Error('Set CLAUDE_API_KEY in Script Properties');
  const res = UrlFetchApp.fetch('https://api.anthropic.com/v1/messages', {
    method: 'post',
    contentType: 'application/json',
    headers: { 'x-api-key': key, 'anthropic-version': '2023-06-01' },
    muteHttpExceptions: true,
    payload: JSON.stringify({
      model: props.getProperty('CLAUDE_MODEL') || 'claude-haiku-5-5',
      max_tokens: 800,
      system: system,
      messages: [{ role: 'user', content: user }],
    }),
  });
  const body = JSON.parse(res.getContentText());
  if (res.getResponseCode() !== 200) throw new Error((body.error && body.error.message) || 'Claude error');
  return (body.content || []).map(function (x) { return x.text || ''; }).join('');
}


/* ─── Pairing a Picco: scan, sign in with Google, approve ───────────────────
 * One-time setup:
 *   1. Run setupOwner() once from the editor (records your Google account).
 *   2. Deploy a SECOND web app from this same project:
 *        Execute as: User accessing the web app,  Who has access: Anyone with a Google account.
 *      Put its URL in Script Properties as PAIR_PAGE_URL.
 *   The device API stays on the first deployment (Execute as: Me, Anyone).
 */
function setupOwner() {
  const email = Session.getActiveUser().getEmail();
  PropertiesService.getScriptProperties().setProperty('OWNER_EMAIL', email);
  Logger.log('Owner set to ' + email);
  installNewsTrigger();
}

function deviceTokens_() {
  try { return JSON.parse(PropertiesService.getScriptProperties().getProperty('DEVICE_TOKENS') || '{}'); }
  catch (err) { return {}; }
}

function randomCode_(n) {
  const abc = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789';   // no 0/O, 1/I/L
  let out = '';
  for (let i = 0; i < n; i++) out += abc.charAt(Math.floor(Math.random() * abc.length));
  return out;
}

function pairStart_(p) {
  const code = randomCode_(6);
  const device = String(p.device || 'Picco').replace(/[^\w\- ]/g, '').slice(0, 40);
  CacheService.getScriptCache().put('pair_' + code, JSON.stringify({ status: 'pending', device: device }), 600);
  const page = PropertiesService.getScriptProperties().getProperty('PAIR_PAGE_URL') || '';
  return { ok: true, code: code, url: page ? page + '?page=approve&code=' + code : '', expires: 600 };
}

function pairPoll_(p) {
  const key = 'pair_' + String(p.code || '').toUpperCase();
  const cache = CacheService.getScriptCache();
  const v = cache.get(key);
  if (!v) return { ok: false, error: 'expired' };
  const o = JSON.parse(v);
  if (o.status === 'approved') {
    cache.remove(key);   // the key is handed over once
    return { ok: true, status: 'approved', token: o.token };
  }
  return { ok: true, status: o.status };
}

function approvePage_(p) {
  const props = PropertiesService.getScriptProperties();
  const owner = props.getProperty('OWNER_EMAIL') || '';
  const me = Session.getActiveUser().getEmail();
  const code = String(p.code || '').toUpperCase().replace(/[^A-Z0-9]/g, '').slice(0, 6);
  const cache = CacheService.getScriptCache();
  const raw = cache.get('pair_' + code);
  let body;
  if (!owner) {
    body = '<h2>Almost there</h2><p>Run <b>setupOwner()</b> once in the script editor, then scan again.</p>';
  } else if (!me || me.toLowerCase() !== owner.toLowerCase()) {
    body = '<h2>Not your Picco</h2><p>Only the owner of this script can link devices.</p>';
  } else if (!raw) {
    body = '<h2>Code expired</h2><p>Open Connect on the Picco to get a new code.</p>';
  } else {
    const o = JSON.parse(raw);
    if (p.confirm === '1' && o.status === 'pending') {
      const token = Utilities.getUuid().replace(/-/g, '') + Utilities.getUuid().replace(/-/g, '');
      const tokens = deviceTokens_();
      tokens[token] = { device: o.device, added: new Date().toISOString() };
      props.setProperty('DEVICE_TOKENS', JSON.stringify(tokens));
      cache.put('pair_' + code, JSON.stringify({ status: 'approved', device: o.device, token: token }), 600);
      body = '<h2>Linked</h2><p>' + o.device + ' can now sync your Drive and use AI. You can close this page.</p>';
    } else if (o.status === 'approved') {
      body = '<h2>Already linked</h2>';
    } else {
      const url = (props.getProperty('PAIR_PAGE_URL') || '') + '?page=approve&code=' + code + '&confirm=1';
      body = '<h2>Link this Picco?</h2><p>Code <b>' + code + '</b> · ' + o.device + '</p>' +
             '<p>It will be able to read your /Picco folders in Drive and ask your AI provider.</p>' +
             '<p><a class="b" href="' + url + '" target="_top">Approve</a></p>';
    }
  }
  return HtmlService.createHtmlOutput(
      '<meta name="viewport" content="width=device-width,initial-scale=1">' +
      '<style>body{font-family:sans-serif;max-width:420px;margin:40px auto;padding:0 16px}' +
      '.b{display:inline-block;padding:14px 28px;background:#111;color:#fff;border-radius:10px;text-decoration:none}</style>' +
      body).setTitle('Picco sign-in');
}

/* Forget a linked Picco: run with its key, or clear DEVICE_TOKENS in Script Properties. */
function unlinkDevice(token) {
  const tokens = deviceTokens_();
  delete tokens[token];
  PropertiesService.getScriptProperties().setProperty('DEVICE_TOKENS', JSON.stringify(tokens));
}

/**
 * Live stock quotes for the Picco Stocks game: GOOGLEFINANCE in a
 * "Stocks" sheet (created on first call, formulas set once; Sheets
 * keeps them recalculated). Returns plain text, one
 * "SYMBOL,price,epoch" line per quote. Symbols match the game.
 */
const STOCK_QUOTES_ = [
  ['AAPL', 'NASDAQ:AAPL'], ['MSFT', 'NASDAQ:MSFT'],
  ['NVDA', 'NASDAQ:NVDA'], ['TSLA', 'NASDAQ:TSLA'],
  ['AMZN', 'NASDAQ:AMZN'], ['GOOGL', 'NASDAQ:GOOGL'],
  ['SHOP', 'NYSE:SHOP'], ['RY', 'NYSE:RY'],
  ['META', 'NASDAQ:META'], ['AVGO', 'NASDAQ:AVGO'],
  ['BRK.B', 'NYSE:BRK.B'], ['JPM', 'NYSE:JPM'],
  ['LLY', 'NYSE:LLY'], ['WMT', 'NASDAQ:WMT'],
  ['XOM', 'NYSE:XOM'], ['V', 'NYSE:V'],
  ['MA', 'NYSE:MA'], ['UNH', 'NYSE:UNH'],
  ['COST', 'NASDAQ:COST'], ['PG', 'NYSE:PG'],
  ['JNJ', 'NYSE:JNJ'], ['HD', 'NYSE:HD'],
  ['ABBV', 'NYSE:ABBV'], ['BAC', 'NYSE:BAC'],
  ['NFLX', 'NASDAQ:NFLX'], ['CRM', 'NYSE:CRM'],
  ['ORCL', 'NYSE:ORCL'], ['AMD', 'NASDAQ:AMD'],
  ['PEP', 'NASDAQ:PEP'], ['KO', 'NYSE:KO'],
  ['CVX', 'NYSE:CVX'], ['MRK', 'NYSE:MRK'],
  ['WFC', 'NYSE:WFC'], ['CSCO', 'NASDAQ:CSCO'],
  ['ACN', 'NYSE:ACN'], ['MCD', 'NYSE:MCD'],
  ['IBM', 'NYSE:IBM'], ['GE', 'NYSE:GE'],
  ['CAT', 'NYSE:CAT'], ['DIS', 'NYSE:DIS'],
  ['TXN', 'NASDAQ:TXN'], ['QCOM', 'NASDAQ:QCOM'],
  ['INTC', 'NASDAQ:INTC'], ['TD', 'NYSE:TD'],
  ['ENB', 'NYSE:ENB'], ['CNI', 'NYSE:CNI'],
  ['BAM', 'NYSE:BAM'], ['MFC', 'NYSE:MFC'],
  ['PLTR', 'NASDAQ:PLTR'], ['UBER', 'NYSE:UBER'],
];
/* Sorted library order (Harry asked for AI sort on the Sheet: this is
 * the deterministic version -- natural Vol/Ch parsing server-side, no
 * AI needed). Returns manga paths in reading order: series, then vol,
 * then chapter (decimals ok), specials/extras last. The Picco sorts
 * locally with the same rules; this endpoint lets the Sheet/other
 * clients agree, and ?apply=1 also writes a "Sorted" tab to eyeball. */
function sortedLibrary_(tree, p) {
  var rows = [];
  manifestIndex_(tree, false).items.forEach(function (f) {
    if (f.path.indexOf('manga/') !== 0) return;
    var parts = f.path.split('/');
    var name = parts[parts.length - 1];
    var series = parts.length > 2 ? parts[1] : name;
    var vol = matchNum_(name, /(?:vol\.?|v)\s*(\d+(?:\.\d+)?)/i);
    var ch = matchNum_(name, /(?:ch\.?|chapter|c)\s*(\d+(?:\.\d+)?)/i);
    if (ch === null) ch = matchNum_(name, /(\d+(?:\.\d+)?)\s*(?:\(|\[|$)/);
    var special = /extra|omake|special|bonus/i.test(name) ? 1 : 0;
    rows.push({ path: f.path, series: series, vol: vol || 0,
                chapter: special ? 9000 : (ch === null ? 8000 : ch) });
  });
  rows.sort(function (a, b) {
    return a.series.localeCompare(b.series) || a.vol - b.vol ||
           a.chapter - b.chapter || a.path.localeCompare(b.path);
  });
  if (p && p.apply === '1') {
    var ss = SpreadsheetApp.getActiveSpreadsheet();
    var sh = ss.getSheetByName('Sorted') || ss.insertSheet('Sorted');
    sh.clear();
    sh.getRange(1, 1, rows.length + 1, 4).setValues(
      [['Series', 'Vol', 'Chapter', 'Path']].concat(rows.map(function (r) {
        return [r.series, r.vol, r.chapter, r.path];
      })));
  }
  return { ok: true, count: rows.length,
           order: rows.map(function (r) { return r.path; }) };
}
function matchNum_(s, re) {
  var m = s.match(re);
  return m ? parseFloat(m[1]) : null;
}

function stocksText_() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  if (!ss) return '';
  let sh = ss.getSheetByName('Stocks');
  if (!sh) sh = ss.insertSheet('Stocks');
  /* Rewrite when the sheet predates the top-50 list (last row
   * symbol mismatch) or lacks the day-change column. */
  const n = STOCK_QUOTES_.length;
  if (sh.getRange(n, 1).getValue() !== STOCK_QUOTES_[n - 1][0] ||
      String(sh.getRange(1, 3).getFormula()).indexOf('changepct') < 0) {
    sh.getRange(1, 1, n, 3).setValues(STOCK_QUOTES_.map(function (q) {
      return [q[0],
        '=GOOGLEFINANCE("' + q[1] + '","price")',
        '=GOOGLEFINANCE("' + q[1] + '","changepct")'];
    }));
    SpreadsheetApp.flush();
    Utilities.sleep(3000);   // first calculation
  }
  const epoch = Math.floor(Date.now() / 1000);
  const vals = sh.getRange(1, 2, n, 2).getValues();
  const lines = [];
  STOCK_QUOTES_.forEach(function (q, i) {
    const v = vals[i][0];
    if (typeof v === 'number' && v > 0) {
      let line = q[0] + ',' + v.toFixed(2) + ',' + epoch;
      const chg = vals[i][1];
      if (typeof chg === 'number' && isFinite(chg)) {
        line += ',' + chg.toFixed(2);
      }
      lines.push(line);
    }
  });
  return lines.join('\n') + (lines.length ? '\n' : '');
}

/**
 * MangaDex personal client (Harry created "PiccoDash").
 * Setup (one time, values never in code/chat):
 *   Project Settings -> Script Properties, add:
 *     MANGADEX_CLIENT_ID, MANGADEX_CLIENT_SECRET,
 *     MANGADEX_USERNAME, MANGADEX_PASSWORD
 *   Then run setupMangaDex() once and check the log says OK.
 * Optional: ?action=mangadex_follows returns the account's
 * followed-manga latest chapters (needs the properties above);
 * the Picco falls back to guest MangaDex without it.
 */
function setupMangaDex() {
  const props = PropertiesService.getScriptProperties();
  const missing = ['MANGADEX_CLIENT_ID', 'MANGADEX_CLIENT_SECRET',
    'MANGADEX_USERNAME', 'MANGADEX_PASSWORD']
    .filter(function (k) { return !props.getProperty(k); });
  if (missing.length) {
    Logger.log('MangaDex NOT configured. Add Script Properties: ' +
               missing.join(', '));
    return;
  }
  const token = mangadexToken_(true);
  if (token) {
    Logger.log('MangaDex OK - token received, follows feed ready.');
  } else {
    Logger.log('MangaDex FAILED - see HTTP code/body above. ' +
      'invalid_client = client not APPROVED yet on mangadex.org ' +
      '(Settings -> API Clients; pending cannot auth) or wrong ' +
      'secret. invalid_grant = username (not email) or password ' +
      'wrong. unauthorized_client = client not allowed password ' +
      'grant. Re-copy secret whole, no spaces.');
  }
}

/* MangaDex auth from Apps Script.
 * Harry's setupMangaDex() got "<!doctype ..." HTML instead of the
 * Keycloak JSON token reply: auth.mangadex.org (Cloudflare) is
 * challenging UrlFetchApp's default Google user-agent / form post.
 * Fixes, in order, retrying only on HTML/redirect/5xx (never on a
 * real JSON auth error, which means credentials/client state):
 *  1. Descriptive app User-Agent (MangaDex API rules require one;
 *     generic/default agents get challenged) + Accept: json.
 *  2. Payload as a pre-encoded string, not an object, so Apps
 *     Script cannot re-encode or add a multipart boundary.
 *  3. followRedirects:false + log Location/Content-Type/cf-ray so
 *     a challenge/redirect is visible in the execution log instead
 *     of surfacing as a JSON parse error on HTML.
 *  4. Browser-like UA as a second attempt if the app UA is still
 *     challenged; trimmed property values (paste whitespace).
 */
var MANGADEX_TOKEN_URL_ =
  'https://auth.mangadex.org/realms/mangadex/protocol/' +
  'openid-connect/token';
var MANGADEX_UA_APP_ =
  'PiccoDash/1.0 (BOOX Picco personal reader; Apps Script)';
var MANGADEX_UA_BROWSER_ =
  'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 ' +
  '(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36';

function mangadexForm_(fields) {
  return Object.keys(fields).map(function (k) {
    return encodeURIComponent(k) + '=' +
           encodeURIComponent(fields[k]);
  }).join('&');
}

function mangadexHeader_(resp, name) {
  try {
    var h = resp.getAllHeaders() || {};
    return h[name] || h[name.toLowerCase()] || '';
  } catch (e) { return ''; }
}

/* One token attempt. Returns {token} on success,
 * {retry:true} on HTML/redirect/5xx, {retry:false} on a real
 * JSON auth error (bad client/credentials: retrying won't help). */
function mangadexTokenAttempt_(ua, fields) {
  var resp;
  try {
    resp = UrlFetchApp.fetch(MANGADEX_TOKEN_URL_, {
      method: 'post',
      contentType: 'application/x-www-form-urlencoded',
      payload: mangadexForm_(fields),
      headers: {
        'User-Agent': ua,
        'Accept': 'application/json',
        'Accept-Language': 'en-US,en;q=0.9',
        'Origin': 'https://mangadex.org',
        'Referer': 'https://mangadex.org/',
      },
      followRedirects: false,
      muteHttpExceptions: true,
      validateHttpsCertificates: true,
    });
  } catch (err) {
    Logger.log('MangaDex auth fetch exception: ' + err);
    return { retry: true };
  }
  var code = resp.getResponseCode();
  var text = resp.getContentText() || '';
  var ctype = mangadexHeader_(resp, 'Content-Type');
  var loc = mangadexHeader_(resp, 'Location');
  var ray = mangadexHeader_(resp, 'Cf-Ray');
  var isHtml = /^\s*</.test(text) ||
               ctype.indexOf('text/html') !== -1;
  if (code >= 300 && code < 400) {
    Logger.log('MangaDex token HTTP ' + code + ' redirect to ' +
               (loc || '(no Location)') + ' cf-ray=' + ray);
    return { retry: true };
  }
  if (isHtml) {
    Logger.log('MangaDex token HTTP ' + code + ' HTML challenge ' +
               '(ctype=' + ctype + ' cf-ray=' + ray + '): ' +
               text.replace(/\s+/g, ' ').slice(0, 200));
    return { retry: true };
  }
  var data = null;
  try { data = JSON.parse(text); } catch (e) { data = null; }
  if (code === 200 && data && data.access_token) {
    return { token: data.access_token,
             expiresIn: data.expires_in | 0 };
  }
  Logger.log('MangaDex token HTTP ' + code + ' ' +
             text.slice(0, 300));
  /* 429/5xx are transient; 400/401 JSON = credentials/client. */
  return { retry: code === 429 || code >= 500 };
}

function mangadexToken_(force) {
  const cache = CacheService.getScriptCache();
  if (!force) {
    const hit = cache.get('mangadex_token');
    if (hit) return hit;
  }
  const props = PropertiesService.getScriptProperties();
  const trim = function (v) { return v ? String(v).trim() : ''; };
  const cid = trim(props.getProperty('MANGADEX_CLIENT_ID'));
  const secret = trim(props.getProperty('MANGADEX_CLIENT_SECRET'));
  const user = trim(props.getProperty('MANGADEX_USERNAME'));
  const pass = props.getProperty('MANGADEX_PASSWORD') || ''; /* not trimmed: spaces may be real */
  if (!cid || !secret || !user || !pass) return null;
  const fields = {
    grant_type: 'password',
    username: user,
    password: pass,
    client_id: cid,
    client_secret: secret,
  };
  const uas = [MANGADEX_UA_APP_, MANGADEX_UA_BROWSER_];
  for (var i = 0; i < uas.length; i++) {
    var r = mangadexTokenAttempt_(uas[i], fields);
    if (r.token) {
      cache.put('mangadex_token', r.token,
                Math.min(1500, r.expiresIn - 60 || 900));
      if (i > 0) {
        Logger.log('MangaDex auth OK on attempt ' + (i + 1) +
                   ' (browser UA).');
      }
      return r.token;
    }
    if (!r.retry) return null;
    if (i + 1 < uas.length) Utilities.sleep(800);
  }
  Logger.log('MangaDex auth still HTML/challenged after both ' +
             'user-agents - Cloudflare is blocking Apps Script ' +
             'egress for auth.mangadex.org; see cf-ray above.');
  return null;
}

function mangadexFollows_() {
  const token = mangadexToken_(false);
  if (!token) {
    return { ok: false, error: 'mangadex_not_configured',
             setup: 'Add MANGADEX_* Script Properties, run ' +
                    'setupMangaDex().' };
  }
  try {
    const resp = UrlFetchApp.fetch(
      'https://api.mangadex.org/user/follows/manga/feed' +
      '?limit=50&translatedLanguage[]=en' +
      '&order[readableAt]=desc&includes[]=manga', {
        headers: { Authorization: 'Bearer ' + token,
                   'User-Agent': MANGADEX_UA_APP_,
                   'Accept': 'application/json' },
        followRedirects: false,
        muteHttpExceptions: true,
      });
    if (resp.getResponseCode() === 401) {
      CacheService.getScriptCache().remove('mangadex_token');
      return { ok: false, error: 'mangadex_auth_expired' };
    }
    if (resp.getResponseCode() !== 200) {
      return { ok: false, error: 'mangadex_fetch_failed' };
    }
    const data = JSON.parse(resp.getContentText());
    const items = [];
    (data.data || []).forEach(function (ch) {
      const a = ch.attributes || {};
      let manga = '', mangaId = '';
      (ch.relationships || []).forEach(function (r) {
        if (r.type === 'manga') {
          mangaId = r.id;
          const t = r.attributes && r.attributes.title;
          manga = (t && (t.en || Object.values(t)[0])) || '';
        }
      });
      items.push({
        id: ch.id, mangaId: mangaId, manga: String(manga),
        chapter: String(a.chapter || ''),
        title: String(a.title || ''),
        pages: a.pages | 0,
        readableAt: String(a.readableAt || ''),
      });
    });
    return { ok: items.length > 0, source: 'mangadex',
             items: items };
  } catch (err) {
    return { ok: false, error: 'mangadex_fetch_failed' };
  }
}
