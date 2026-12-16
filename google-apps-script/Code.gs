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
  const p = (e && e.parameter) || {};
  // Pairing needs no secret: the code is short-lived and only you can approve it.
  if (p.page === 'approve') return approvePage_(p);
  if (p.action === 'pair_start') return jsonResponse_(pairStart_(p));
  if (p.action === 'pair_poll') return jsonResponse_(pairPoll_(p));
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

  if (action === 'ai') {
    return jsonResponse_(aiAnswer_(e.parameter));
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


/* ─── AI for the Picco (Gemini by default, Claude optional) ────────────────
 * Script Properties:
 *   AI_PROVIDER      = gemini (default) | claude
 *   GEMINI_API_KEY   = your key from Google AI Studio
 *   GEMINI_MODEL     = optional, defaults to gemini-2.5-flash
 *   CLAUDE_API_KEY   = optional, for AI_PROVIDER=claude
 *   CLAUDE_MODEL     = optional, defaults to claude-haiku-5-5
 * The keys never leave this script: the Picco only ever sees the answer text.
 */
const AI_TASKS = {
  ask:     'Answer the question. Plain text, no markdown, under 180 words.',
  explain: 'Explain this page of a book simply: what happens and anything hard to follow. Plain text, under 150 words.',
  recap:   'Recap the story so far from this page and the title, without spoilers beyond it. Plain text, under 150 words.',
  define:  'Pick the two or three hardest words on this page and define each in one line. Plain text.',
  next:    'Suggest three things to read next, one line each with a reason. Plain text.',
  note:    'Write one short, warm line (under 12 words) from Inko, a small ink-drop pet on an e-reader, for its sleep screen.',
  app:     'Write a Picco Store app as JSON only, no prose. Use one of: ' +
           '{"type":"checklist","name":...,"items":[...]}, {"type":"flashcards","name":...,"cards":[[front,back],...]}, ' +
           '{"type":"quotes","name":...,"lines":[...]}, {"type":"timer","name":...,"minutes":[...]}, ' +
           '{"type":"countdown","name":...,"date":"YYYY-MM-DD","label":...}. Keep strings short.',
};

function aiAnswer_(p) {
  const task = AI_TASKS[p.task] ? p.task : 'ask';
  const question = String(p.q || '').slice(0, 600);
  const context = String(p.ctx || '').slice(0, 2400);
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
  const key = props.getProperty('GEMINI_API_KEY');
  if (!key) throw new Error('Set GEMINI_API_KEY in Script Properties');
  const model = props.getProperty('GEMINI_MODEL') || 'gemini-2.5-flash';
  const res = UrlFetchApp.fetch('https://generativelanguage.googleapis.com/v1beta/models/' +
      encodeURIComponent(model) + ':generateContent', {
    method: 'post',
    contentType: 'application/json',
    headers: { 'x-goog-api-key': key },
    muteHttpExceptions: true,
    payload: JSON.stringify({
      systemInstruction: { parts: [{ text: system }] },
      contents: [{ role: 'user', parts: [{ text: user }] }],
      generationConfig: { maxOutputTokens: 800, temperature: 0.7 },
    }),
  });
  const body = JSON.parse(res.getContentText());
  if (res.getResponseCode() !== 200) throw new Error((body.error && body.error.message) || 'Gemini error');
  const parts = (((body.candidates || [])[0] || {}).content || {}).parts || [];
  return parts.map(function (x) { return x.text || ''; }).join('');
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
