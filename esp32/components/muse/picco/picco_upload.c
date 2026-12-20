/*
 * BOOX Picco — Wi-Fi upload page.
 *
 * A tiny HTTP server the phone browser talks to: pick a folder name and
 * files (a chapter's pages, a .cbz, an EPUB) and they land on the SD card
 * under /sdcard/manga/<folder>/ or /sdcard/books/. Files are POSTed raw,
 * one at a time, and written to a .part file renamed on completion, so a
 * dropped connection never leaves a half page in the library.
 */

#include "picco_upload.h"
#include "picco_hw.h"
#include "picco_sync.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "picco.upload";
static httpd_handle_t s_server;
/* count/last/activity are written by the httpd task and read by the
 * UI task: snapshot them under a spinlock so the Sync page never
 * renders a half-written name. */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int s_count;
static char s_last[96];
static int64_t s_last_activity_us;
/* A file is mid-transfer (httpd task). Sleep and the idle-stop must
 * not tear it down: deep sleep mid-write orphans the .part and the
 * phone sees a dropped connection with no explanation. */
static _Atomic bool s_busy;
/* Stop handshake: the handler sets s_busy BEFORE checking s_stopping,
 * stop sets s_stopping BEFORE checking s_busy. With seq_cst atomics
 * one side always sees the other, so httpd_stop can never tear down
 * a transfer that slipped in between the busy check and the handler. */
static _Atomic bool s_stopping;

static void note_activity(void)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    s_last_activity_us = now;
    portEXIT_CRITICAL(&s_lock);
}

static const char PAGE[] =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Picco upload</title><style>"
    "body{font-family:sans-serif;margin:24px;background:#111;color:#eee}"
    "input,button{font-size:18px;margin:8px 0;padding:10px;width:100%;box-sizing:border-box}"
    "button{background:#eee;color:#111;border:0;border-radius:8px}"
    "#log{white-space:pre-wrap;font-size:14px;color:#9c9}</style></head><body>"
    "<h2>Send to Picco</h2>"
    "<label>Folder (chapter name)</label><input id=folder placeholder='Vol.01 Ch.0002'>"
    "<label>Files (pages, .cbz, .epub)</label><input id=files type=file multiple>"
    "<button id=go>Upload</button><div id=log></div><script>"
    "const log=m=>document.getElementById('log').textContent+=m+'\\n';"
    "document.getElementById('go').onclick=async()=>{"
    "const folder=document.getElementById('folder').value.trim();"
    "const files=document.getElementById('files').files;"
    "if(!files.length){log('Pick files first');return;}"
    "for(const f of files){"
    "const name=(folder?folder+'/':'')+f.name;"
    "log('Sending '+f.name+'...');"
    "try{const r=await fetch('/put?name='+encodeURIComponent(name),{method:'POST',body:f});"
    "log(r.ok?'  done':'  FAILED '+r.status);}catch(e){log('  FAILED '+e);}}"
    "log('All done. Open Manga on the Picco.');};"
    "</script></body></html>";

static esp_err_t get_root(httpd_req_t *req)
{
    note_activity();   /* page open on the phone: not idle yet */
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* False on an embedded NUL (%00): it would silently truncate the
 * name, and the file would land under a different name than the
 * phone sent (possibly overwriting another book). */
static bool url_decode(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if (*r == '%' && hexval(r[1]) >= 0 && hexval(r[2]) >= 0) {
            char c = (char)(hexval(r[1]) * 16 + hexval(r[2]));
            if (c == '\0') return false;
            *w++ = c;
            r += 3;
        } else if (*r == '+') {
            *w++ = ' ';
            r++;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
    return true;
}

/* A safe relative path under manga/ or books/: no "..", no leading slash,
 * no control characters. Books (epub/pdf/txt/cbz) go to books/, the rest
 * (page images) to manga/. */
static bool safe_dest(const char *name, char *out, size_t cap)
{
    if (!name[0] || name[0] == '/' || strstr(name, "..")) return false;
    for (const char *p = name; *p; ++p)
        if ((unsigned char)*p < 0x20 || *p == '\\' || *p == ':') return false;
    /* Names FAT can't store verbatim (* ? " < > |, trailing dot or
     * space, CON/AUX/...) used to fail deep in fopen as a bare 500;
     * hidden components (.foo/...) uploaded fine but never showed
     * in the library. Reject both up front. */
    if (!picco_fat_rel_path_ok(name)) return false;
    if (name[0] == '.' || strstr(name, "/.")) return false;
    /* The .part/.bak swap below would destroy a user file literally
     * named "<dest>.part"/"<dest>.bak" on the next upload of <dest>;
     * the library hides those suffixes anyway, so refuse them. */
    {
        size_t nl = strlen(name);
        if ((nl > 5 && !strcasecmp(name + nl - 5, ".part")) ||
            (nl > 4 && !strcasecmp(name + nl - 4, ".bak")))
            return false;
    }
    const char *dot = strrchr(name, '.');
    bool book = dot && (!strcasecmp(dot, ".epub") || !strcasecmp(dot, ".pdf") || !strcasecmp(dot, ".txt") ||
                        !strcasecmp(dot, ".cbz") || !strcasecmp(dot, ".zip"));
    int n = snprintf(out, cap, "/sdcard/%s/%s", book ? "books" : "manga", name);
    return n > 0 && (size_t)n < cap;
}

/* False when a parent component exists as a file (a stray "Vol.01"
 * file where the chapter folder must go): mkdir then fails and the
 * old code still marched on to a bare 500 at fopen. */
static bool ensure_parents(const char *full, char *first_created,
                           size_t cap)
{
    if (cap) first_created[0] = '\0';
    char tmp[256];
    strlcpy(tmp, full, sizeof(tmp));
    for (char *p = tmp + 8; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0) {
                struct stat st;
                if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) return false;
            } else if (cap && !first_created[0]) {
                strlcpy(first_created, tmp, cap);
            }
            *p = '/';
        }
    }
    return true;
}

/* A failed upload must not leave the empty chapter folders it just
 * created behind (they show as an empty series on the shelf).
 * rmdir only succeeds on empty dirs, so anything that gained a file
 * meanwhile is kept. */
static void remove_created_parents(const char *dest,
                                   const char *first_created)
{
    if (!first_created[0]) return;
    char tmp[256];
    strlcpy(tmp, dest, sizeof(tmp));
    char *slash = strrchr(tmp, '/');
    while (slash && slash > tmp) {
        *slash = '\0';
        if (rmdir(tmp) != 0) break;
        if (strcmp(tmp, first_created) == 0) break;
        slash = strrchr(tmp, '/');
    }
}

static esp_err_t post_put_inner(httpd_req_t *req)
{
    note_activity();
    char query[256] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "name?");
        return ESP_FAIL;
    }
    char name[192] = {0};
    if (httpd_query_key_value(query, "name", name, sizeof(name)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "name?");
        return ESP_FAIL;
    }
    /* Chunked/length-less or empty uploads would rename an empty .part
     * over the destination; an unbounded one can fill the card. */
    if (req->content_len <= 0 || req->content_len > 512 * 1024 * 1024) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad length");
        return ESP_FAIL;
    }
    char dest[256];
    if (!url_decode(name) || !picco_sd_mounted() ||
        !safe_dest(name, dest, sizeof(dest))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad name or no SD");
        return ESP_FAIL;
    }
    char first_created[256];
    if (!ensure_parents(dest, first_created, sizeof(first_created))) {
        remove_created_parents(dest, first_created);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "folder name taken by a file");
        return ESP_FAIL;
    }
    {
        /* Destination is an existing folder (a chapter folder named
         * like the upload): the .bak swap below would move the whole
         * folder aside and strand it as "<name>.bak". Refuse. */
        struct stat dst;
        if (stat(dest, &dst) == 0 && S_ISDIR(dst.st_mode)) {
            remove_created_parents(dest, first_created);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "name is a folder on the card");
            return ESP_FAIL;
        }
    }
    char part[264];
    snprintf(part, sizeof(part), "%s.part", dest);
    FILE *f = fopen(part, "wb");
    if (!f) {
        remove_created_parents(dest, first_created);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "SD write");
        return ESP_FAIL;
    }
    char *buf = heap_caps_malloc(8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        fclose(f);
        remove(part);
        remove_created_parents(dest, first_created);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom");
        return ESP_FAIL;
    }
    note_activity();
    int left = req->content_len;
    bool ok = true;
    int timeouts = 0;
    while (left > 0) {
        int got = httpd_req_recv(req, buf, left < 8192 ? left : 8192);
        if (got == HTTPD_SOCK_ERR_TIMEOUT) {
            /* Slow phone / Wi-Fi hiccup: the 5 s socket timeout is
             * not a dropped connection. Retry a bounded while
             * (~60 s of silence) instead of killing the upload. */
            if (++timeouts > 12) { ok = false; break; }
            continue;
        }
        if (got <= 0) {
            ok = false;
            break;
        }
        timeouts = 0;
        note_activity();   /* a long upload is not idle */
        if (fwrite(buf, 1, (size_t)got, f) != (size_t)got) {
            ok = false;
            break;
        }
        left -= got;
    }
    free(buf);
    if (fclose(f) != 0) ok = false;   /* SD-full flush error at close */
    if (!ok) {
        remove(part);
        remove_created_parents(dest, first_created);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "incomplete");
        return ESP_FAIL;
    }
    /* FAT rename won't overwrite: park the old copy as .bak first,
     * so a failed second rename restores it instead of the old
     * remove-then-rename losing the original outright. */
    char bak[264];
    snprintf(bak, sizeof(bak), "%s.bak", dest);
    struct stat dst;
    bool had_dest = stat(dest, &dst) == 0;
    if (had_dest) {
        remove(bak);
        if (rename(dest, bak) != 0) had_dest = false;   /* try plain rename below */
    }
    if (rename(part, dest) != 0) {
        if (had_dest) rename(bak, dest);   /* put the original back */
        remove(part);
        if (!had_dest) remove_created_parents(dest, first_created);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "rename");
        return ESP_FAIL;
    }
    if (had_dest) remove(bak);
    portENTER_CRITICAL(&s_lock);
    s_count++;
    strlcpy(s_last, name, sizeof(s_last));
    s_last_activity_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "received %s (%d bytes)", dest, req->content_len);
    httpd_resp_sendstr(req, "ok");
    return ESP_OK;
}

static esp_err_t post_put(httpd_req_t *req)
{
    atomic_store(&s_busy, true);
    if (atomic_load(&s_stopping)) {
        atomic_store(&s_busy, false);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "upload stopping, retry");
        return ESP_FAIL;
    }
    esp_err_t e = post_put_inner(req);
    atomic_store(&s_busy, false);
    note_activity();
    return e;
}

bool picco_upload_busy(void) { return atomic_load(&s_busy); }

bool picco_upload_start(void)
{
    if (s_server) return true;
    /* No card (or USB drive owns it): every upload would 400, and
     * the unauthenticated page would sit open for nothing. A sync
     * running writes the same tree through the same .part/.bak
     * names (start_sync refuses while this page is on, so the two
     * writers can never overlap). */
    if (!picco_sd_mounted()) return false;
    {
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        if (sy.running) return false;
    }
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {0};
    if (!n || esp_netif_get_ip_info(n, &ip) != ESP_OK || ip.ip.addr == 0) return false;
    /* Reset BEFORE the server goes live: a fast first upload used
     * to complete and then have its count/last wiped by this reset. */
    atomic_store(&s_stopping, false);
    portENTER_CRITICAL(&s_lock);
    s_count = 0;
    s_last[0] = '\0';
    s_last_activity_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_lock);
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.lru_purge_enable = true;
    if (httpd_start(&s_server, &cfg) != ESP_OK) {
        s_server = NULL;
        return false;
    }
    const httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = get_root};
    const httpd_uri_t put = {.uri = "/put", .method = HTTP_POST, .handler = post_put};
    if (httpd_register_uri_handler(s_server, &root) != ESP_OK ||
        httpd_register_uri_handler(s_server, &put) != ESP_OK) {
        httpd_stop(s_server);
        s_server = NULL;
        return false;
    }
    ESP_LOGI(TAG, "upload page up");
    return true;
}

void picco_upload_stop(void)
{
    atomic_store(&s_stopping, true);
    if (atomic_load(&s_busy)) {
        /* Mid-transfer: stopping the server under the handler drops
         * the file. The idle-stop retries next tick; a manual tap
         * gets the toast in the UI. Activity is fresh, so the idle
         * path will not spin on this. */
        ESP_LOGW(TAG, "stop refused: upload in progress");
        atomic_store(&s_stopping, false);   /* transfer continues */
        return;
    }
    if (s_server) httpd_stop(s_server);
    s_server = NULL;
    atomic_store(&s_stopping, false);
}

bool picco_upload_running(void) { return s_server != NULL; }

void picco_upload_url(char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {0};
    /* Wi-Fi dropped since start: no address, no bogus 0.0.0.0 URL. */
    if (!s_server || !n || esp_netif_get_ip_info(n, &ip) != ESP_OK ||
        ip.ip.addr == 0)
        return;
    snprintf(out, cap, "http://" IPSTR "/", IP2STR(&ip.ip));
}

int picco_upload_count(void)
{
    portENTER_CRITICAL(&s_lock);
    int n = s_count;
    portEXIT_CRITICAL(&s_lock);
    return n;
}

void picco_upload_last(char *out, size_t cap)
{
    if (!out || cap == 0) return;
    portENTER_CRITICAL(&s_lock);
    strlcpy(out, s_last, cap);
    portEXIT_CRITICAL(&s_lock);
}

int64_t picco_upload_last_activity_us(void)
{
    portENTER_CRITICAL(&s_lock);
    int64_t t = s_last_activity_us;
    portEXIT_CRITICAL(&s_lock);
    return t;
}
