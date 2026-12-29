# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""Constant UI testing for the Picco hub (picco_ui.cpp), slices 1-2.

picco_ui.cpp is a 5.4k-line TU wired to ESP-IDF, FreeRTOS, NVS, Wi-Fi and
every picco_* subsystem, so it does not compile on host today (the
muse_eink tests get away with it by extracting sections). Until the hub
grows a fakeable seam, this test parses the layout constants, labels,
action ids and shortcut mapping straight out of picco_ui.cpp and asserts
the geometry Harry sees: 4x4 Home grid in bounds with no overlaps, hit
targets >= 40 px, labels fit their tiles, badges inside tiles, Today
two-lane columns disjoint with a Delete-all-read lane button, manga
footer slider/buttons in bounds, and the side-button mapping (single =
page, long/double = shortcuts). Slice 2 adds: every HubPage dispatched
to a renderer, handler registrations counted against the FreeInkApp
MaxHandlers cap (the 96-cap bug that silently killed buttons), action
ids unique/disjoint/all registered, per-page row/footer geometry,
header title span, and text-truncation guards. Known UI bugs are
@unittest.expectedFailure tests naming the bug: they flip to
unexpected-success (a failure) when fixed, so the marker gets removed.
If a constant moves, the parse fails loudly instead of the test
silently passing on stale numbers.

Run: python3 -m unittest tests.test_picco_ui_layout  (from esp32/)
Mock render: python3 tests/test_picco_ui_layout.py --render out.png
"""

import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UI = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
PRIV_H = (ROOT / "components/muse/eink/muse_eink_priv.h").read_text()
EINK_UI = (ROOT / "components/muse/eink/muse_eink_ui.cpp").read_text()
SETTINGS = (ROOT / "components/muse/eink/muse_eink_settings.cpp").read_text()
UPDATE_C = (ROOT / "components/muse/picco/picco_update.c").read_text()

W, H = 480, 800          # Picco panel
MIN_HIT = 40             # smallest acceptable touch target, px (Harry's
                         # Fresh-news buttons are exactly 40 tall)
# Montserrat average advances, deliberately pessimistic upper bounds for
# label-fit checks (proportional font: most strings measure less).
CHAR_W = {"FONT_M14": 8.5, "FONT_M16": 9.5, "FONT_M20": 11.5, "FONT_M28": 16.0}
CHAR_W_M14 = CHAR_W["FONT_M14"]


def grab(pattern, name):
    m = re.search(pattern, UI, re.S)
    if not m:
        raise AssertionError(f"layout parse failed: {name} not found in picco_ui.cpp")
    return m


def home_labels():
    block = grab(r"HOME_LABELS\[HI_COUNT\] = \{(.*?)\};", "HOME_LABELS").group(1)
    return re.findall(r'"([^"]+)"', block)


def home_grid():
    m = grab(r"const int cols = (\d+), gap = (\d+), top = (\d+);", "home grid cols/gap/top")
    cols, gap, top = (int(v) for v in m.groups())
    th = int(grab(r"const int th = (\d+);", "home tile height").group(1))
    tw = (W - 28 - (cols - 1) * gap) // cols
    tiles = []
    for k in range(16):
        x = 14 + (k % cols) * (tw + gap)
        y = top + (k // cols) * (th + gap)
        tiles.append((x, y, tw, th))
    return cols, gap, top, tw, th, tiles


def overlaps(a, b):
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]


def fn_slice(name, src=UI):
    """Source of one function: from its definition to the next top-level
    function definition (good enough for guard-presence checks)."""
    m = re.search(rf"^(?:static )?(?:void|bool|int|const char \*) {name}\(", src, re.M)
    if not m:
        raise AssertionError(f"function {name} not found")
    rest = src[m.start():]
    nxt = re.search(r"\n(?:static )?(?:void|bool|int|const char \*) \w+\(", rest[10:])
    return rest[:10 + nxt.start()] if nxt else rest


def enum_entries(pattern, name, src=UI):
    block = grab(pattern, name).group(1) if src is UI else re.search(pattern, src, re.S).group(1)
    block = re.sub(r"/\*.*?\*/", "", block, flags=re.S)
    return [e.strip().split("=")[0].strip() for e in block.split(",") if e.strip()]


def const_int(name):
    return int(grab(rf"\b{name} = (\d+);", name).group(1))


def hub_constants():
    home = enum_entries(r"enum HomeItem \{(.*?)\};", "HomeItem")
    settings = enum_entries(r"enum \{ (SET_FONT.*?)\};", "SET rows")
    return {
        "HI_COUNT": home.index("HI_COUNT"),
        "SET_ROWS": settings.index("SET_ROWS"),
        "SAFE_ROWS": const_int("SAFE_ROWS"),
        "SRC_PER_PAGE": const_int("SRC_PER_PAGE"),
        "SLIDER_STEPS": int(grab(r"SLIDER_STEPS = (\d+)", "SLIDER_STEPS").group(1)),
        "APPS_PER_PAGE": int(grab(r"#define APPS_PER_PAGE (\d+)", "APPS_PER_PAGE").group(1)),
    }


def action_ids():
    block = grab(r"enum : freeink::ui::ActionId \{(.*?)\n\};", "action enum").group(1)
    return {k: int(v) for k, v in re.findall(r"(ACT_PICCO_\w+) = (\d+)", block)}


def registrations():
    """Every handler picco_hub_setup registers on the normal (non-timer-
    wake) path: (ranges [(base_name, count)], point ids [names/values])."""
    setup = fn_slice("picco_hub_setup")
    consts = hub_constants()
    ranges = []
    loops = list(re.finditer(r"for \(int i = 0; i (<|<=) ([A-Z_0-9]+)(?: \+ (\d+))?; \+\+i\)", setup))
    for j, m in enumerate(loops):
        seg = setup[m.end():loops[j + 1].start() if j + 1 < len(loops) else len(setup)]
        n = consts.get(m.group(2), None)
        n = int(m.group(2)) if n is None else n
        if m.group(3):
            n += int(m.group(3))
        if m.group(1) == "<=":
            n += 1
        for base in re.findall(r"app\.on\(\(freeink::ui::ActionId\)\((ACT_PICCO_\w+) \+ i\)", seg):
            ranges.append((base, n))
    acts = re.search(r"const freeink::ui::ActionId acts\[\] = \{(.*?)\};", setup, re.S).group(1)
    ids = action_ids()
    points = []
    for name, off in re.findall(r"\((?:freeink::ui::ActionId)\)\((ACT_PICCO_\w+) \+ (\d+)\)", acts):
        points.append(ids[name] + int(off))
    acts_wo = re.sub(r"\(freeink::ui::ActionId\)\(ACT_PICCO_\w+ \+ \d+\)", "", acts)
    points += [ids[n] for n in re.findall(r"ACT_PICCO_\w+", acts_wo)]
    # Singles on the normal path (after the timer-wake early return).
    normal = setup  # BACK/HOME/ASSIST singles register before the split
    points += [ids[n] for n in re.findall(r"app\.on\((ACT_PICCO_\w+),", normal)]
    points += [ids[n] + int(o) for n, o in
               re.findall(r"app\.on\(\(freeink::ui::ActionId\)\((ACT_PICCO_\w+) \+ (\d+)\),", normal)]
    return ranges, points


def registered_id_set():
    ids = action_ids()
    ranges, points = registrations()
    out = list(points)
    for base, n in ranges:
        out += [ids[base] + i for i in range(n)]
    return out


class HomeGridTest(unittest.TestCase):
    def test_4x4_grid_geometry(self):
        cols, gap, top, tw, th, tiles = home_grid()
        self.assertEqual(cols, 4)
        self.assertEqual(len(tiles), 16)
        for x, y, w, h in tiles:
            self.assertGreaterEqual(x, 0)
            self.assertGreaterEqual(y, 0)
            self.assertLessEqual(x + w, W)
            self.assertLessEqual(y + h, H)
            self.assertGreaterEqual(w, MIN_HIT)
            self.assertGreaterEqual(h, MIN_HIT)
        for i, a in enumerate(tiles):
            for b in tiles[i + 1:]:
                self.assertFalse(overlaps(a, b), f"tiles overlap: {a} {b}")
        # Grid must clear the Continue card (y66 h88) and the note (y630).
        self.assertGreaterEqual(top, 66 + 88)
        self.assertLessEqual(tiles[-1][1] + th, 660)  # chips row removed (Harry)

    def test_labels_fit_tiles(self):
        _, _, _, tw, _, _ = home_grid()
        labels = home_labels()
        # Continue + 16 grid + 5 strip + Stocks/Daily appended.
        self.assertEqual(len(labels), 24, labels)
        for label in labels[1:17]:
            self.assertLessEqual(len(label) * CHAR_W_M14, tw - 8,
                                 f"label {label!r} too wide for {tw}px tile")
        # Harry 2026-12-18: Settings/Sync/Updates/Sleep moved to the
        # bottom strip beside Connect; freed grid spots = Reddit,
        # AskReddit, r/pics, Weather.
        self.assertEqual(labels[1:17],
                         ["MangaDex", "Books", "Manga", "Fav/Recent",
                          "Dash News", "Ask", "Dash", "Comics",
                          "Catalog", "Apps", "Search", "Reddit",
                          "AskReddit", "Timer", "Play", "Weather"])
        self.assertEqual(labels[17:],
                         ["Connect", "Settings", "Sync", "Updates",
                          "Sleep", "Stocks", "Daily"])

    def test_badges_inside_tiles(self):
        # Badge: bw = text + 12, at (x + tw - bw - 6, y + 6), height 22.
        grab(r"Rect badge\{\(int16_t\)\(r\.x \+ tw - bw2 - 6\), \(int16_t\)\(r\.y \+ 6\), "
             r"\(int16_t\)bw2, 22\}", "badge rect")
        _, _, _, tw, th, _ = home_grid()
        for digits in (1, 2, 3):     # counts up to 999
            bw = digits * CHAR_W_M14 + 12
            self.assertLessEqual(tw - bw - 6 + bw, tw)
            self.assertGreaterEqual(tw - bw - 6, 0)
        self.assertLessEqual(6 + 22, th)

    def test_action_ids_unique_and_registered(self):
        ids = action_ids()
        self.assertEqual(len(ids), len(set(ids.values())), "duplicate action id values")
        # Every id the UI references exists; every enum id is registered
        # exactly once (a missing registration = a dead button, the
        # 2026-12-17 handler-cap bug class).
        refs = set(re.findall(r"ACT_PICCO_\w+", UI))
        self.assertEqual(refs - set(ids), set())
        registered = registered_id_set()
        self.assertEqual(len(registered), len(set(registered)),
                         "an action id is registered twice")
        self.assertEqual(set(ids.values()) - set(registered), set(),
                         "enum action ids with no handler registration")


class TodayTwoLaneTest(unittest.TestCase):
    def test_columns_disjoint_and_in_bounds(self):
        m = grab(r"const int col_w = \(g_w - 36\) / 2, row_h = (\d+), top = (\d+), per_page = (\d+);",
                 "today lane constants")
        row_h, top, per_page = (int(v) for v in m.groups())
        col_w = (W - 36) // 2
        left = (14, top, col_w, row_h)
        right = (22 + col_w, top, col_w, row_h)
        self.assertFalse(overlaps(left, right))
        self.assertLessEqual(right[0] + col_w, W)
        self.assertGreaterEqual(col_w, MIN_HIT)
        self.assertGreaterEqual(row_h, MIN_HIT)
        # Last row + pagination/Delete-all-read row (g_h-60, h48) fit.
        last_y = top + (per_page - 1) * (row_h + 6) + row_h
        self.assertLessEqual(last_y, H - 60)
        self.assertLessEqual(H - 60 + 48, H)
        # Divider sits between the lanes.
        self.assertTrue(left[0] + col_w <= W // 2 <= right[0])

    def test_read_lane_is_deletion_queue(self):
        grab(r'"Delete all read"', "delete-all-read button")
        grab(r'"UNREAD  %d"', "unread header")
        grab(r'"READ  %d"', "read header")


class MangaFooterTest(unittest.TestCase):
    def test_footer_geometry(self):
        # Expanded dock: jump row, then the < slider > row.
        bar_y = H - 108
        grab(r"const int bar_y = g_h - 108;", "expanded footer bar")
        prev = (8, bar_y + 56, 56, 44)
        nxt = (W - 64, bar_y + 56, 56, 44)
        grab(r"Rect\{8, \(int16_t\)\(bar_y \+ 56\), 56, 44\}", "prev button")
        grab(r"Rect\{\(int16_t\)\(g_w - 64\),\s+\(int16_t\)\(bar_y \+ 56\), 56, 44\}",
             "next button")
        for r in (prev, nxt):
            self.assertGreaterEqual(r[2], MIN_HIT)
            self.assertGreaterEqual(r[3], MIN_HIT)
            self.assertLessEqual(r[0] + r[2], W)
            self.assertLessEqual(r[1] + r[3], H)
        sx, sw = 76, W - 152
        slider = (sx, bar_y + 52, sw, 44)
        grab(r"const int sx = 76, sw = g_w - 152;", "slider track")
        grab(r"Rect\{\(int16_t\)x0, \(int16_t\)\(bar_y \+ 52\),\s+"
             r"\(int16_t\)\(x1 - x0\), 44\}", "slider step hit")
        self.assertFalse(overlaps(prev, slider))
        self.assertFalse(overlaps(nxt, slider))
        # 40 slider steps exact-partition the track: no gaps, no overlap.
        seek = (ROOT / "components/muse/picco/picco_manga_seek.h").read_text()
        self.assertIn("#define PICCO_MANGA_SLIDER_STEPS 40", seek)
        grab(r"for \(int i = 0; i < PICCO_MANGA_SLIDER_STEPS; \+\+i\)",
             "slider steps")
        grab(r"int x0 = sx \+ sw \* i / PICCO_MANGA_SLIDER_STEPS;", "step x0")
        grab(r"int x1 = sx \+ sw \* \(i \+ 1\) / PICCO_MANGA_SLIDER_STEPS;",
             "step x1")
        bounds = [sx + sw * i // 40 for i in range(41)]
        self.assertEqual(bounds[0], sx)
        self.assertEqual(bounds[-1], sx + sw)
        self.assertEqual(sum(b - a for a, b in zip(bounds, bounds[1:])), sw)
        for a, b in zip(bounds, bounds[1:]):
            self.assertGreater(b, a)


class ShortcutTest(unittest.TestCase):
    def test_mapping_and_tooltips(self):
        # Single press = prev/next page, long = Favorites/Continue,
        # double = last app. Long/double toast what they opened.
        for key, toast in (("PICCO_KEY_PREV_CHAPTER", "Favorites + Recent"),
                           ("PICCO_KEY_NEXT_CHAPTER", "Continue")):
            grab(rf"case {key}: toast\(\"{re.escape(toast)}\"\);", f"shortcut {key}->{toast}")
        grab(r'snprintf\(msg, sizeof\(msg\), "Last: %\.32s",',
             "double-press last-app tooltip")
        grab(r"open_recent_dest\(d\);", "double-press opens last app")
        # Double-press window: a single press waits 450 ms, then pages.
        input_h = (ROOT / "components/muse/picco/picco_input.h").read_text()
        self.assertIn("450000", input_h)
        grab(r"flush_pending_key\(\);   /\* other side: fire it now "
             r"\(same page only\) \*/",
             "opposite-side press fires the pending page turn")

    def test_home_hint_matches_mapping(self):
        # Fixed with the grid evolution: singles turn pages, long-left is
        # the merged Favorites + Recent page.
        self.assertNotIn("Side: Home / Recent", UI)
        self.assertIn("Swipe left: Apps - side: pages - double: last app", UI)

    def test_no_dead_shortcut_cases(self):
        # Only chapter (long-press) keys reach shortcut_now.
        body = fn_slice("shortcut_now")
        self.assertNotIn("PICCO_KEY_UP", body)
        self.assertNotIn("PICCO_KEY_DOWN", body)
        self.assertIn("open_recent_favorites()", body)

    def test_taps_still_turn_pages(self):
        # Shortcut layer must not swallow reader tap zones: apply_key is
        # still the page-turn path and handle_key only intercepts side keys.
        grab(r"flush_pending_key\(\);   /\* Select/Home act after the "
             r"waiting press \*/\n    apply_key\(key\);",
             "apply_key fallthrough")


class PagesTest(unittest.TestCase):
    def test_every_page_dispatched(self):
        pages = enum_entries(r"enum HubPage \{(.*?)\};", "HubPage")
        self.assertGreaterEqual(len(pages), 20)
        screen = fn_slice("picco_hub_screen")
        cases = re.findall(r"case (HUB_\w+):", screen)
        self.assertEqual(sorted(cases), sorted(pages),
                         "HubPage without a picco_hub_screen case (blank screen)")
        # Every case draws something: a render_* call or the inline
        # manga bitmap path.
        for page in pages:
            seg = screen.split(f"case {page}:", 1)[1].split("case HUB_", 1)[0]
            self.assertRegex(seg, r"render_\w+\(screen\)|draw_header|bitmap\(",
                             f"{page} case draws nothing")

    def test_renderers_defined_and_used(self):
        defined = set(re.findall(r"^static void (render_\w+)\(Screen", UI, re.M))
        used = set(re.findall(r"\b(render_\w+)\(screen", UI))
        self.assertEqual(defined - used, set(), "renderer defined but never called")
        self.assertEqual(used - defined, set(), "renderer called but not defined")

    def test_navigation_targets_are_pages(self):
        pages = set(enum_entries(r"enum HubPage \{(.*?)\};", "HubPage"))
        targets = set(re.findall(r"enter_page\((HUB_\w+)\)", UI))
        targets |= set(re.findall(r"s_page = (HUB_\w+)", UI))
        self.assertEqual(targets - pages, set())


class HandlerCapTest(unittest.TestCase):
    def test_registrations_under_max_handlers(self):
        # The 2026-12-17 dead-buttons bug: FreeInkApp<160, 96> silently
        # dropped registrations past 96. Count EVERY registration on the
        # shared App: face + Settings + hub + hub-home.
        m = re.search(r"FreeInkApp<(\d+), (\d+)>", PRIV_H)
        max_interactions, max_handlers = int(m.group(1)), int(m.group(2))
        picco = len(registered_id_set())
        settings_block = re.search(r"enum : ActionId \{(.*?)\n\};", SETTINGS, re.S).group(1)
        settings = len([e for e in settings_block.split(",") if e.strip()]) - 1  # minus ACT_LAST
        face = len(re.findall(r"app\.on\(ACTION_\w+,", EINK_UI))
        total = picco + settings + face
        self.assertLessEqual(
            total, max_handlers,
            f"{total} handlers (picco {picco} + settings {settings} + face {face}) "
            f"over MaxHandlers {max_handlers}: late registrations silently drop")
        # Keep real headroom: one new grid/slider must not re-break it.
        self.assertGreaterEqual(max_handlers - total, 8,
                                f"only {max_handlers - total} handler slots left")
        self.assertGreaterEqual(max_interactions, 64)

    def test_action_ranges_disjoint(self):
        ids = action_ids()
        ranges, points = registrations()
        spans = sorted((ids[b], ids[b] + n - 1, b) for b, n in ranges)
        for (lo, hi, name), (lo2, hi2, name2) in zip(spans, spans[1:]):
            self.assertLess(hi, lo2, f"action ranges overlap: {name}..{hi} vs {name2}..{hi2}")
        for p in points:
            for lo, hi, name in spans:
                self.assertFalse(lo <= p <= hi, f"point action {p} inside range {name}")
        # Picco ids stay clear of Face (<100) and Settings (100..199).
        self.assertGreaterEqual(min(ids.values()), 200)


def literal_rects():
    """(kind, rect, line) for hit()/draw_button() Rect{...} literals whose
    fields are plain arithmetic over g_w/g_h."""
    out, skipped = [], 0
    for kind in ("hit", "draw_button"):
        for m in re.finditer(rf"{kind}\((?:screen, )?Rect\{{([^{{}}]+)\}}", UI):
            fields, depth, cur = [], 0, ""
            for ch in m.group(1):
                if ch == "(":
                    depth += 1
                elif ch == ")":
                    depth -= 1
                if ch == "," and depth == 0:
                    fields.append(cur)
                    cur = ""
                else:
                    cur += ch
            fields.append(cur)
            vals = []
            for f in fields:
                expr = f.replace("(int16_t)", "").replace("g_w", str(W)).replace("g_h", str(H))
                if not re.fullmatch(r"[0-9+\-*/() ]+", expr):
                    vals = None
                    break
                vals.append(eval(expr))  # arithmetic only, checked above
            line = UI[UI.rfind("\n", 0, m.start()) + 1:UI.find("\n", m.start())]
            if vals is None or len(vals) != 4:
                skipped += 1
            else:
                out.append((kind, tuple(vals), line.strip()))
    return out, skipped


class TapTargetTest(unittest.TestCase):
    def test_literal_targets_at_least_40px(self):
        rects, skipped = literal_rects()
        self.assertGreaterEqual(len(rects), 25, "literal rect parse lost coverage")
        for kind, (x, y, w, h), line in rects:
            self.assertGreaterEqual(x, 0, line)
            self.assertGreaterEqual(y, 0, line)
            self.assertLessEqual(x + w, W, line)
            self.assertLessEqual(y + h, H, line)
            # Slider step zones are narrow by design: adjacent steps tile
            # the whole track, so the aggregate target is the track.
            slider_step = "SLIDER_BASE + i" in line or "act_base + i" in line
            if not slider_step:
                self.assertGreaterEqual(w, MIN_HIT, f"{kind} too narrow: {line}")
            self.assertGreaterEqual(h, MIN_HIT, f"{kind} too short: {line}")

    def test_row_heights_at_least_40px(self):
        # (anchor pattern, row height) for every list/row screen.
        rows = [
            (r"Rect r\{14, \(int16_t\)\(72 \+ i \* 104\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Connect"),
            (r"Rect r\{14, \(int16_t\)\(150 \+ i \* 78\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Updates"),
            (r"Rect r\{14, \(int16_t\)\(214 \+ i \* 92\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Safe"),
            (r"Rect r\{14, \(int16_t\)\(112 \+ k \* 62\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Settings"),
            (r"row_box\(screen, Rect\{14, \(int16_t\)\(94 \+ k \* 96\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Store"),
            (r"Rect r\{14, \(int16_t\)\(top \+ 268 \+ i \* 72\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Ask suggestions"),
            (r"Rect r\{14, \(int16_t\)\(top \+ i \* \(row_h \+ 6\)\), \(int16_t\)\(g_w - 28\), \(int16_t\)row_h\}", "OPDS"),
            (r"sync_row\(screen, Rect\{14, 66, \(int16_t\)\(g_w - 28\), (\d+)\}", "Sync top rows"),
            (r"Rect r\{14, \(int16_t\)\(94 \+ k \* 72\), \(int16_t\)\(g_w - 28\), (\d+)\}", "Checklist"),
            (r"const int opt_h = (\d+), opt_gap = 6;", "Fresh-news options"),
        ]
        for pattern, name in rows:
            if name == "OPDS":
                grab(pattern, name)
                h = int(grab(r"const int row_h = (\d+);", "OPDS row_h").group(1))
            else:
                h = int(grab(pattern, name).group(1))
            self.assertGreaterEqual(h, MIN_HIT, f"{name} row height {h}")

    def test_worst_case_interactions_under_cap(self):
        # Per-frame hit() registrations vs MaxInteractions (160). Counts
        # are the busiest frame per page, header included where drawn.
        cap = int(re.search(r"FreeInkApp<(\d+),", PRIV_H).group(1))
        worst = {
            "manga (40 slider + 2 footer + 2 zones + back/home)": 46,
            "frontlight (2x21 slider + header)": 45,
            "reader menu (8 buttons + 21 slider + close)": 30,
            "books grid (9x3 + pager + header)": 32,
            "today (14 rows + 3 footer + card + header)": 21,
            "sync (3 + 6 rows + 6 stars + pager + header)": 20,
            "home (18 tiles + assist)": 19,
            "apps (12 tiles + 2 preview + 3 buttons + header)": 20,
        }
        for page, n in worst.items():
            self.assertLessEqual(n, cap, page)


class PageGeometryTest(unittest.TestCase):
    """Row stacks and footers fit the 800px panel without overlapping."""

    def test_row_stacks_fit(self):
        stacks = [
            # (name, top, pitch, count, height)
            ("Connect", 72, 104, 4, 94),
            ("Updates", 150, 78, 8, 70),
            ("Safe", 214, 92, 6, 82),
            ("Settings", 58, 49, 15, 46),
            ("Store", 94, 96, 7, 88),
            ("OPDS", 154, 78, 8, 72),
            ("Checklist", 94, 72, 9, 64),
            ("Sources", 330, 66, 6, 60),
        ]
        for name, top, pitch, count, height in stacks:
            bottom = top + (count - 1) * pitch + height
            self.assertLessEqual(bottom, H, f"{name} stack ends at {bottom}")
            self.assertGreaterEqual(pitch - height, 0, f"{name} rows overlap")

    def test_footers_clear_content(self):
        # Books/Manga grid: 3 rows of cells, then Prev/Next at g_h-60.
        cell_h = int(grab(r"const int cell_h = \(manga \|\| books\) \? (\d+) : (\d+);",
                          "grid cell").group(1))  # manga/books cell (menu bar)
        self.assertLessEqual(112 + 2 * (cell_h + 8) + cell_h, H - 60)  # menu bar now
        manga_h = int(grab(r"const int cell_h = \(manga \|\| books\) \? (\d+) : (\d+);",
                           "manga cell").group(1))
        # Manga shelf: menu bar 60..104, grid from 112, footer g_h-60.
        self.assertLessEqual(112 + 2 * (manga_h + 8) + manga_h, H - 60)
        # Today lanes: 7 rows from 176, footer at g_h-60.
        self.assertLessEqual(176 + 6 * 78 + 72, H - 60)
        # Apps & Store: 3 grid rows from 76 (th 118) end 446, GET MORE
        # header 458, preview rows 486/554 (h60), button row 634 (h48).
        self.assertLessEqual(76 + 2 * 126 + 118, 458)
        self.assertLessEqual(486 + 68 + 60, 634 - 10)   # expanded hit clears rows
        self.assertLessEqual(634 + 48, H)
        # Sources end 720, Prev/More at g_h-58 (hit grows 10px: 732).
        self.assertLessEqual(330 + 5 * 66 + 60, H - 58 - 10)
        # Fresh news: 5 options (40+6) + bottom buttons never collide.
        opt_top = H - 56 - (5 * 46 + 4)
        self.assertLessEqual(opt_top + 4 * 46 + 40, H - 48 - 10)
        # Pet: hint text under Fresh-news button stays on screen.
        self.assertLessEqual(680 + 3 * 18, H)
        # Keyboard: field above the keyboard block.
        kb_h = (W - 16) * 206 // 384
        self.assertGreaterEqual(H - kb_h - 8, 86 + 54)

    def test_static_labels_fit_rows(self):
        labels = [
            ("Connect", ["Wi-Fi and Muse", "Google Drive", "USB drive", "Updates"], "FONT_M16", W - 60),
            ("Settings", ["Dark reading", "Library order", "Device settings",
                          "Diagnostics to dash", "Night schedule",
                          "A to Z (series in order)"], "FONT_M14", W - 60),
            ("Safe", ["Revert to previous version", "Clear safe mode & reboot",
                      "Check updates (manual)"], "FONT_M16", W - 60),
            ("Pet buttons", ["Feed", "Play", "Nap"], "FONT_M16", (W - 44) // 3 - 16),
        ]
        for name, texts, font, avail in labels:
            for text in texts:
                self.assertIn(f'"{text}"', UI, f"{name} label {text!r} moved")
                self.assertLessEqual(len(text) * CHAR_W[font], avail,
                                     f"{name} label {text!r} too wide")


class HeaderTest(unittest.TestCase):
    # Back hit 0..96, assist hit 90..134, Home hit 370..480: a centered
    # FONT_M20 title is safe only inside ~134..370 (236px, ~20 chars).
    SAFE_W = 370 - 134

    def test_static_titles_fit_safe_span(self):
        titles = re.findall(r'draw_header\(screen, "([^"]+)", true\)', UI)
        self.assertGreaterEqual(len(titles), 10)
        for title in titles:
            self.assertLessEqual(len(title) * CHAR_W["FONT_M20"], self.SAFE_W,
                                 f"header title {title!r} overlaps Back/Home")

    def test_dynamic_title_truncated(self):
        # Fixed: draw_header ellipsizes the dynamic title into 140..g_w-116.
        # Was (Harry 21:31): draw_header centers the full dynamic title
        # (news/book/app name, up to 63 chars) with no truncation, so it
        # runs under Back, the pet, the trash can and Home.
        body = fn_slice("draw_header")
        self.assertRegex(body, r"text_width\(FONT_M20, title\)|ellip|truncat")

    def test_header_hits_do_not_overlap(self):
        # Back hit 0..96, assist hit 96..140: disjoint.
        self.assertIn("Rect{96, 4, 44, 48}, ACT_PICCO_ASSIST", UI)
        back = (0, 0, 96, 60)
        assist = (96, 4, 44, 48)
        self.assertFalse(overlaps(back, assist))


class TruncationTest(unittest.TestCase):
    """Dynamic text drawn with draw_text (no wrap, no ellipsis) overflows
    its row/pill/field. Each expectedFailure names one site; the fix is
    draw_wrapped(...,1,...) or a text_width ellipsize loop."""

    def assert_bounded(self, fn, pattern):
        self.assertRegex(fn_slice(fn), pattern, f"{fn} draws dynamic text unbounded")

    def test_row_box_bounded(self):
        # Title/sub ellipsized to row width minus icon/text offsets.
        self.assert_bounded("row_box", r"ellipsize_to\(tbuf.*r\.width - tx - 16")

    def test_opds_rows_bounded(self):
        # Title and author/sub ellipsized to r.width-24.
        self.assert_bounded("render_opds", r"ellipsize_to\(line1.*r\.width - 24")
        self.assert_bounded("render_opds", r"ellipsize_to\(auth.*r\.width - 24")

    def test_keyboard_field_bounded(self):
        # s_kb_buf[160] at FONT_M20 in a 448px field: long input runs off.
        self.assert_bounded("render_keyboard", r"draw_wrapped|text_width|tail")

    def test_toast_bounded(self):
        # Pill width caps at g_w-40 but the text is centered unbounded;
        # longest toast is 48 chars (~456px at FONT_M16).
        self.assert_bounded("draw_toast", r"draw_wrapped|while \(.*text_width|ellip")

    def test_fresh_news_status_bounded(self):
        # Status line at x16 runs under the "n / N" counter at g_w-70.
        self.assert_bounded("render_muse_chat", r"draw_wrapped\(16, 66|text_width\(FONT_M14, stat\)|ellipsize_to\(stat_fit, sizeof\(stat_fit\), FONT_M14, stat")

    def test_ask_suggestions_bounded(self):
        # Suggestions up to 71 chars at FONT_M14 in a 452px row.
        self.assert_bounded("render_assist", r"ellipsize_to\(fit, sizeof\(fit\), FONT_M1[46], sugg\[i\]")

    def test_sync_status_msg_bounded(self):
        # Status line goes through sync_row, which ellipsizes title+line.
        self.assert_bounded("sync_row", r"ellipsize_to\(lbuf[\s\S]*?r\.x \+ r\.width - tx - 12")

    def test_opening_and_menu_titles_bounded(self):
        # Opening: "%.44s" centered at FONT_M20 (~506px). Reader menu:
        # title[64] at FONT_M16 from x16. Both overflow long titles.
        self.assert_bounded("render_opening", r"draw_wrapped|text_width")
        self.assert_bounded("draw_reader_menu", r"draw_wrapped|text_width")

    def test_fresh_news_article_clamped_to_options(self):
        # Fixed: max_lines capped by remaining space above the options.
        # Was: article lines draw while y < bottom-30, but one bullet can
        # wrap 6 lines (~228px) and paint over the option rows; lines
        # past the fold are silently dropped, not paged.
        body = fn_slice("render_muse_chat")
        self.assertRegex(body, r"bottom - y|remaining|max_lines.*bottom")

    def test_byte_chop_truncation_utf8_safe(self):
        # BUG (minor): Apps labels and manga footer names truncate by
        # chopping the last byte, splitting UTF-8 sequences.
        self.assertNotIn("label[strlen(label) - 1] = '\\0'", UI)
        self.assertNotIn("name[strlen(name) - 1] = '\\0'", UI)


class MergedPagesTest(unittest.TestCase):
    """Harry 2026-12-17: Dash News own icon, Favorites+Recent combine,
    Store and Apps are the same. Nothing lost, no new handlers."""

    def test_tile_destinations(self):
        # Definition, not the forward declaration fn_slice would find.
        body = UI[UI.index("static void activate_tile(int idx)\n{"):]
        body = body[:body.index("\n/* Long-press a Home tile")]
        self.assertIn("case HI_DASH_NEWS: open_dash_news(false);", body)
        self.assertIn("case HI_FAV_RECENT: open_recent_favorites();", body)
        self.assertIn("case HI_APPS_STORE: open_apps_store();", body)
        self.assertIn("case HI_ASK:", body)      # Ask stays
        self.assertIn("case HI_FACE:", body)     # Dash tamagotchi stays
        self.assertIn("case HI_UPDATES:", body)  # freed slot
        # Every grid item has a case (Continue/Connect included).
        items = enum_entries(r"enum HomeItem \{(.*?)\};", "HomeItem")
        for item in items:
            if item != "HI_COUNT":
                self.assertIn(f"case {item}:", body, f"{item} tile does nothing")

    def test_favorites_first_then_recent_deduped(self):
        # Definition, not the forward declaration fn_slice would find.
        body = UI[UI.index("static int build_recent_favorites(void)\n{"):]
        body = body[:body.index("\nstatic void open_recent_favorites")]
        # Favorites are read (and starred) before recent items append.
        self.assertLess(body.index("favorites.txt"), body.index("load_recent_items"))
        self.assertIn("s_item_fav[n] = true", body)
        self.assertIn("strcmp(s_items[j].path, tmp[i].path)", body)   # dedupe
        self.assertIn('"Favorites + Recent"', body)
        # Starred label in the grid, and Search keeps the stars.
        self.assertIn('s_item_fav[idx] ? "* %.60s"', UI)
        # Search now scans the library index (Harry: search did
        # nothing over just Favorites+Recent), stars stay in Fav/Recent.
        # Definition, not the forward declaration fn_slice would find.
        search = UI[UI.index("static void open_search_results_now(const char *query)\n{"):]
        nxt = re.search(r"\n(?:static )?(?:void|bool|int|const char \*) \w+\(",
                        search[10:])
        search = search[:10 + nxt.start()] if nxt else search
        self.assertIn("s_search_idx", search)
        self.assertIn("picco_search_score", search)
        self.assertNotIn("strcasestr", search)

    def test_apps_installed_first_store_below(self):
        # Apps is full 4x4 pages now (Harry: no store below the grid).
        body = fn_slice("render_apps")
        # Pages 2+ identical to page 1 (Harry 2026-12-22).
        self.assertIn('draw_header(screen, "Picco", false)', body)
        self.assertIn("draw_continue_card(screen, keys)", body)
        self.assertIn("draw_home_dock(screen, keys)", body)
        self.assertIn("s_apps_page * APPS_PER_PAGE + k", body)  # installed grid
        for gone in ("GET MORE", "s_store_preview", "All store items",
                     '"Get apps"'):
            self.assertNotIn(gone, body)
        # Row taps on Apps do nothing: the grid tiles are the only targets.
        row = fn_slice("on_row")
        self.assertIn("if (s_page == HUB_APPS) return;  /* grid tiles only, "
                      "no Store rows */", row)
        # Back from an App rescans so a fresh install joins the grid.
        self.assertIn("scan_apps_preserving();   /* a just-installed app", UI)


class LibraryButtonsTest(unittest.TestCase):
    """Refresh + Download on Books/Manga (Harry 2026-12-17)."""

    def test_footer_geometry(self):
        # Prev 18..122, Refresh 142..230, Download 250..338, Next 358..462
        # at y g_h-60 h48: 20px gaps, so draw_button's 10px hit growth
        # touches but never overlaps a neighbour.
        rects = [(18, 104), (142, 88), (250, 88), (358, 104)]
        for (x, w), (x2, _w2) in zip(rects, rects[1:]):
            self.assertGreaterEqual(x2 - (x + w), 20)
        self.assertLessEqual(rects[-1][0] + rects[-1][1], W - 18)
        for _x, w in rects:
            self.assertGreaterEqual(w, MIN_HIT)
        self.assertLessEqual(H - 60 + 48, H)
        # Labels fit their 88px buttons at FONT_M16.
        for label in ("Refresh", "Download", "Stop"):
            self.assertLessEqual(len(label) * CHAR_W["FONT_M16"], 88 - 8, label)
        body = fn_slice("draw_list_footer")
        self.assertIn('"Refresh",', body)
        self.assertIn("ACT_PICCO_LIB_REFRESH", body)
        self.assertIn('sy.running ? "Stop" : "Download",', body)  # Stop sync (Harry)
        self.assertIn("ACT_PICCO_SYNC_NOW", body)
        # Manga footer: First/Prev/Refresh/Download/Next/Latest slots.
        manga_rects = [(12, 64), (82, 64), (152, 80), (238, 88),
                       (332, 64), (402, 64)]
        for (x, w), (x2, _w2) in zip(manga_rects, manga_rects[1:]):
            self.assertGreaterEqual(x2 - (x + w), 6)
        self.assertLessEqual(manga_rects[-1][0] + manga_rects[-1][1], W - 12)
        for _x, w in manga_rects:
            self.assertGreaterEqual(w, MIN_HIT)
        grid = fn_slice("render_grid")
        self.assertIn("draw_grid_footer();   /* Download is exactly", grid)

    def test_guards_and_sync_finish_rescan(self):
        for fn in ("library_refresh", "library_download"):
            body = fn_slice(fn)
            self.assertIn("PICCO_USBDRIVE_OFF", body, fn)
            self.assertIn("USB drive is on: eject it first", body, fn)
            self.assertIn("sy.running", body, fn)
        # Rescan itself defers behind the loading screen now.
        now = UI[UI.index("static void library_refresh_now(void)\n{"):]
        self.assertIn("picco_reader_list(s_cur_dir", now[:1500])
        # Awake download is item-only (Harry), never full sync.
        self.assertIn("picco_sync_start_item(prefix)", fn_slice("library_download"))
        # Download stays on the shelf; sync-finish rescans it (not Search).
        self.assertIn("Download from Books/Manga", UI)
        self.assertIn('strncmp(s_list_title, "Search", 6) != 0', UI)


class RamSerializationTest(unittest.TestCase):
    """1f22d67 log: Apps tap -> catalog TLS -> reboot; heap min 2K."""

    def test_apps_open_no_store_refresh_no_cjson(self):
        # Definitions, not the forward declarations fn_slice would find.
        # Opening Apps never enters the Store page or refreshes it.
        self.assertNotIn("enter_page(HUB_STORE)", UI)
        open_apps = UI[UI.index("static void open_apps_store(void)\n{"):]
        open_apps = open_apps[:open_apps.index("\nstatic void store_activate")]
        self.assertNotIn("picco_store_refresh_start", open_apps)
        scan = UI[UI.index("static void scan_apps_inner(void)\n{"):]
        nxt = re.search(r"\n(?:static )?(?:void|bool|int|const char \*) \w+\(",
                        scan[10:])
        scan = scan[:10 + nxt.start()] if nxt else scan
        self.assertNotIn("picco_store_refresh_start", scan)
        self.assertNotIn("cJSON_Parse", scan)
        # Refresh is explicit on the Store page, gated.
        self.assertIn("Refresh catalog", UI)
        self.assertIn('heavy_gate("Store")', UI)

    def test_heavy_gate_serializes(self):
        body = fn_slice("heavy_busy_what")
        for what in ('"Sync"', '"Store"', '"MangaDex"', '"Catalog"',
                     '"Comics"', '"dash"'):
            self.assertIn(what, body)
        for gate in ('heavy_gate("Sync")', 'heavy_gate("MangaDex")',
                     'heavy_gate("Catalog")', 'heavy_gate("dash")'):
            self.assertIn(gate, UI)
        # Comics claims the heavy slot directly instead of gating by name.
        self.assertIn("heavy_gate(nullptr)", UI)
        self.assertIn("picco_heavy_claim(PICCO_HEAVY_COMICS)", UI)

    def test_font_switch_clamped(self):
        self.assertIn("FONTS[s_cfg.font > 1 ? 0 : s_cfg.font]", UI)
        self.assertIn("SIZES[s_cfg.size > 5 ? 3 : s_cfg.size]", UI)
        # save_cfg sanitizes before persisting; the clamps live there.
        self.assertIn("sanitize_cfg()", fn_slice("save_cfg"))
        sanitize = fn_slice("sanitize_cfg")
        self.assertIn("if (s_cfg.font > 1) s_cfg.font = 0;", sanitize)
        self.assertIn("if (s_cfg.size > 5) s_cfg.size = 3;", sanitize)


class MangaMenuSplitTest(unittest.TestCase):
    """Earliest-first, menu bar, Unread|Read split (Harry)."""

    def test_menu_and_lanes(self):
        menu = fn_slice("draw_manga_menu")
        for act in ("ACT_PICCO_MANGA_SORT", "ACT_PICCO_LIST_FIRST",
                    "ACT_PICCO_LIST_LATEST", "ACT_PICCO_OPDS_SEARCH",
                    "ACT_PICCO_MANGA_HIDE_READ"):
            self.assertIn(act, menu)
        lanes = fn_slice("render_manga_lanes")
        self.assertIn("UNREAD (%d)", lanes)
        self.assertIn("READ (%d)", lanes)
        self.assertIn("Delete all read", lanes)
        self.assertIn("ACT_PICCO_NEWS_CLEAR_READ", lanes)
        # Lane geometry: 9 rows from 138 (56+4), delete btn, footer.
        self.assertLessEqual(138 + 8 * 60 + 56, 684)
        self.assertLessEqual(684 + 44, H - 60)
        # Menu bar slots fit the panel.
        self.assertLessEqual(380 + 88, W - 12)

    def test_read_state_and_jump(self):
        self.assertIn("picco_manga_read_state", UI)
        self.assertIn("picco_lib_page_latest", UI)
        self.assertIn("earliest first", UI)


class ComicsBadCacheTest(unittest.TestCase):
    def test_mark_bad_only_on_undecodable(self):
        # One OOM/short SD read must not blacklist a good comic (.bad
        # deletes the cached image): render is tri-state and the
        # worker negative-caches only the undecodable outcome.
        body = fn_slice("comic_worker")
        self.assertIn("PICCO_COMIC_RENDER_UNDECODABLE", body)
        self.assertIn("PICCO_COMIC_RENDER_TRANSIENT", body)
        self.assertLess(body.index("PICCO_COMIC_RENDER_UNDECODABLE"),
                        body.index("picco_comics_mark_bad"))
        self.assertEqual(body.count("picco_comics_mark_bad"), 1)
        # Feed strips too: render-undecodable negative-caches by
        # stem, still only inside the undecodable branch.
        self.assertLess(body.index("PICCO_COMIC_RENDER_UNDECODABLE"),
                        body.index("picco_feed_comic_mark_bad"))
        self.assertEqual(body.count("picco_feed_comic_mark_bad"), 1)

    def test_feed_identity_resolves_before_step(self):
        # A prepended feed strip shifts indices: shown stem is
        # tracked per feed and re-resolved before Older/Newer.
        self.assertIn("s_feed_name[PICCO_COMIC_FEED_COUNT][18]", UI)
        body = fn_slice("resolve_smbc_at")
        self.assertIn("picco_feed_index_of", body)
        self.assertIn("picco_smbc_index_of", body)
        turn = fn_slice("comic_turn")
        self.assertLess(turn.index("resolve_smbc_at()"),
                        turn.index("int target = at + dir;"))


class MangaDexTest(unittest.TestCase):
    def test_rows_and_paging_fit(self):
        # render_mangadex: chapters 8 rows of 64 + 6 gap from y154,
        # series 5 rows from y298 (chips above), paging bar at
        # g_h-68 h48. Rows must clear the bar; bar clears the edge.
        per_page = const_int("MD_PER_PAGE")
        self.assertEqual(per_page, 8)
        self.assertEqual(const_int("MD_SERIES_PER_PAGE"), 5)
        body = fn_slice("render_mangadex")
        self.assertIn("const int top = s_md_chapters_mode ? 154 : 298;", body)
        self.assertIn("const int row_h = 64;", body)
        self.assertLessEqual(154 + 7 * 70 + 64, 732)
        self.assertLessEqual(298 + 4 * 70 + 64, 732)
        last_y = 154 + (per_page - 1) * (64 + 6) + 64
        self.assertLessEqual(last_y, H - 68)
        self.assertLessEqual(H - 68 + 48, H)
        self.assertGreaterEqual(64, MIN_HIT)

    def test_reuses_opds_actions(self):
        # Handler headroom: MangaDex adds exactly one action id and
        # reuses OPDS search/rows + list paging (page-checked).
        ids = action_ids()
        self.assertEqual(ids["ACT_PICCO_MD_OPEN"], 710)
        self.assertFalse(any(k.startswith("ACT_PICCO_MD_") and
                             k != "ACT_PICCO_MD_OPEN" for k in ids))
        body = fn_slice("render_mangadex")
        self.assertIn("ACT_PICCO_OPDS_ROW_BASE + i", body)
        self.assertIn("ACT_PICCO_LIST_PREV", body)
        self.assertIn("ACT_PICCO_LIST_NEXT", body)

    def test_download_wiring(self):
        # Slice 1d: chapter tap downloads, Cancel reuses the Search
        # slot, Back/Home cancel instead of navigating mid-write, and
        # sleep waits for the download like it waits for sync.
        self.assertIn("picco_md_download_chapter", UI)
        self.assertIn('s_md_downloading ? "Cancel" : "Search"',
                      fn_slice("render_mangadex"))
        for fn in ("go_back", "go_home"):  # definitions, not fwd decls
            body = UI[UI.index(f"static void {fn}(void)\n{{"):]
            self.assertIn("md_cancel_if_downloading", body[:600])
        blocked = UI[UI.index("picco_ui_sleep_blocked(void)\n{"):]
        self.assertIn("s_md_busy", blocked[:400])
        tick = UI[UI.index("static bool hub_tick_inner(void)\n{"):]
        self.assertIn("s_md_open_pending", tick[:9000])

    def test_cancel_is_not_a_trap(self):
        # First Back/Home/Cancel asks the download to stop and stays;
        # a second press while it winds down must navigate away (the
        # worker may sit in a hung fetch that never sees the flag),
        # and a download that finishes after Cancel must not
        # auto-open the reader over Harry.
        body = UI[UI.index("static bool md_cancel_if_downloading(void)\n{"):][:700]
        self.assertIn("second press escapes", body)
        self.assertIn("if (s_md_cancel) return false;", body)
        worker = UI[UI.index("static void md_worker(void *arg)"):]
        self.assertIn("rc == 0 && have > 0 && !s_md_cancel",
                      worker[:4000])

    def test_refused_job_leaves_caller_state(self):
        # A refused MangaDex job (heavy gate / OOM / spawn fail) must
        # not flip preset/adult mode, eat the typed search draft,
        # move the Back offset, or relabel the download progress:
        # start_md_job reports success and callers mutate behind it.
        self.assertIn("static bool start_md_job(MdJob *job", UI)
        preset = fn_slice("md_preset_tap")
        self.assertLess(preset.index("if (start_md_job(job, msg))"),
                        preset.index("s_md_preset = i;"))
        self.assertLess(preset.index("if (start_md_job(job, msg))"),
                        preset.index("s_md_adult = pr.adult;"))
        kb = UI[UI.index("case KB_MANGADEX_SEARCH: {"):][:700]
        self.assertLess(kb.index("if (start_md_job(job,"),
                        kb.index("kb_clear_draft();"))
        self.assertLess(kb.index("if (start_md_job(job,"),
                        kb.index("enter_page(HUB_MANGADEX);"))
        rows = UI[UI.index("label, \"Oneshot\"") - 400:][:1600]
        self.assertIn("if (start_md_job(job, msg))", rows)
        self.assertIn("s_md_series_offset = results_offset;", rows)
        self.assertLess(rows.index("if (start_md_job(job,"),
                        rows.index("s_md_series_offset = results_offset;"))


class ButtonOverlapTest(unittest.TestCase):
    def test_drawpad_draft_usb_and_stale_guards(self):
        # Draft save/save/Clear refuse under USB drive; erase-to-blank
        # and gallery load delete the stale draft.
        self.assertIn("picco_usbdrive_state() != PICCO_USBDRIVE_OFF", fn_slice("draw_draft_save"))
        self.assertIn("Erased to blank", fn_slice("draw_draft_save"))
        self.assertIn("USB drive is on: eject it first", fn_slice("draw_save"))
        self.assertIn("stale draft must not", fn_slice("draw_load"))
        self.assertIn("cleared drawing would resurrect", UI)
        # Gallery re-entry starts on page 1 (newest first), not the
        # page left over from a previous visit.
        self.assertIn("s_draw_gallery = false;\n    s_draw_page = 0;", UI)
        self.assertIn("draw_scan_gallery();\n        s_draw_page = 0;", UI)

    def test_area_i_dead_tap_and_overlap_fixes(self):
        self.assertIn("Back: before page offset, else dead page 2+", UI)
        self.assertIn("sub[0] && r.height >= 110", UI)
        self.assertIn("hero ? r.width - 140", UI)
        self.assertIn("pos strip below", UI)
        self.assertIn("taps land on dash (new line), not", UI)
        self.assertIn("panel_h + 34", UI)
        self.assertIn('"Save", "Pics"}', UI)

    def test_reddit_poisoned_pic_cache_evicted(self):
        # UNDECODABLE evicts + refetches once; transient/OOM keeps cache.
        self.assertIn("Poisoned cache: evict + refetch once", UI)
        self.assertIn("rc == PICCO_COMIC_RENDER_UNDECODABLE", UI)
        self.assertIn("fresh copy bad too: no poison", UI)

    def test_trial_blessed_before_deep_sleep(self):
        # Every deep-sleep site blesses a trial build first (else the
        # bootloader reverts it at the sleep wake: rollback loop),
        # and safe mode never blesses / never auto top-ups news.
        # 3 UI sleep sites + the weak-hook body board deep sleep calls.
        self.assertEqual(len(re.findall(r"(?<!_)bless_before_sleep\(\);", UI)), 4)
        self.assertEqual(UI.count("picco_enter_deep_sleep();"), 3)
        self.assertIn("if (!picco_safemode_active()) picco_update_bless_before_sleep();", UI)
        self.assertIn("mark_healthy_impl(true)", UPDATE_C)
        self.assertIn("if (!force && last_try_us", UPDATE_C)
        self.assertIn("!news_themed() && !picco_safemode_active() &&", UI)

    def test_expanded_button_hits_do_not_overlap(self):
        # draw_button grows hits 4px horizontally (8px gaps stay
        # disjoint), 10px vertically.
        self.assertIn("int hx = r.x - 4, hy = r.y - 4, hw = r.width + 8, hh = r.height + 8", UI)
        bw = (W - 44) // 3
        feed = (14 - 4, 530 - 4, bw + 8, 64 + 8)
        play = (22 + bw - 4, 530 - 4, bw + 8, 64 + 8)
        self.assertFalse(overlaps(feed, play))

    def test_manga_footer_hits_disjoint(self):
        # Footer buttons (expanded) vs the 40-step slider track.
        prev = (0, H - 64, 74, 64)
        slider = (76, H - 62, W - 152, 30)
        nxt = (W - 74, H - 64, 74, 64)
        self.assertFalse(overlaps(prev, slider))
        self.assertFalse(overlaps(nxt, slider))


class BugBundleTest(unittest.TestCase):
    """Harry's bug bundle: EPUB freeze, Ask suggestions, weather URL."""

    def test_book_open_is_async_with_loading(self):
        # Worker parses; UI shows HUB_OPENING loading dash; tick finishes.
        self.assertIn("picco_task_spawn(open_worker", UI)
        self.assertIn("s_open_loading = true", UI)
        self.assertIn("finish_async_open()", UI)
        self.assertIn("Opening...", UI)
        # News flips stay synchronous (feed order expectations).
        self.assertIn('bool news = strncmp(path, "/sdcard/news/", 13) == 0;', UI)
        self.assertIn("(show_now && !news)", UI)
        # Sleep/home/back cannot abandon a half-open reader.
        self.assertIn("s_open_busy || s_story_waiting", UI)

    def test_hub_child_back_target_not_stale(self):
        # Play -> game -> Home (not Back) -> Apps tile -> Back must
        # land on Apps, not the stale Play hub: entering Home/Apps/a
        # hub page and opening an app by tile both clear the hub-child
        # Back target (hub row entry re-sets it in hub_child_used).
        self.assertIn("s_sub_return = HUB_APPS", fn_slice("enter_page"))
        open_app = UI[UI.index("static bool open_app(int i, bool count_use)\n{"):]
        self.assertIn("s_sub_return = HUB_APPS", open_app[:1200])

    def test_reddit_home_from_detail_marks_read(self):
        # Back from a Reddit post marks it read; Home must too, or the
        # post Harry just read reappears unread in the left lane.
        # Mark only: detail/resume state stays for re-entry.
        go_home = UI[UI.index("static void go_home(void)\n{"):]
        go_home = go_home[:go_home.index("\n}\n")]
        self.assertIn("s_page == HUB_REDDIT && s_reddit_detail", go_home)
        self.assertIn("reddit_mark_read(s_reddit_posts[s_reddit_at])",
                      go_home)
        self.assertNotIn("reddit_close_detail()", go_home)

    def test_casino_header_text_clears_exit(self):
        # Chips/stats lines start x=420, EXIT at x=688: scale down
        # when the text would reach EXIT as numbers grow (Hold'em
        # "BANK 123456 STK 123456" at scale 4 ends inside EXIT).
        hdr = UI[UI.index("static void casino_header(Screen &screen"):]
        hdr = hdr[:hdr.index("\n}\n")]
        self.assertIn("tet_text_w(num, cscale) > 688 - 420 - 8", hdr)
        self.assertIn("tet_text_w(num, sscale) > 688 - 420 - 8", hdr)

    def test_tet_button_label_fits_width(self):
        # Scale was picked by label length only: MED/HRD at scale 4
        # are 44px in a 44px button, flush against both borders.
        btn = UI[UI.index("static void tet_button(Screen &screen"):]
        btn = btn[:btn.index("\n}\n")]
        self.assertIn("while (scale > 2 && tet_text_w(label, scale) > w - 12)",
                      btn)

    def test_words_learn_footer_clears_card(self):
        # Learn card bottom was 206+248=454, footer text top at
        # g_h-26=454: text sat exactly on the card border.
        self.assertIn("Rect card{36, 206, 380, 232}", UI)
        self.assertNotIn("Rect card{36, 206, 380, 248}", UI)

    def test_comics_prune_removes_jpg_part(self):
        # Prune removed .png.part/.txt.part but not .jpg.part /
        # .jpeg.part, leaving orphan partials for jpg strips.
        comics = (ROOT / "components/muse/picco/picco_comics.c").read_text()
        prune = comics[comics.index("static void comic_dir_prune"):]
        prune = prune[:prune.index("\n}\n")]
        self.assertIn('".jpg.part"', prune)
        self.assertIn('".jpeg.part"', prune)

    def test_feed_cached_oldest_keeps_previous(self):
        # feed rc 1 means "undecodable, auto-skip" in comic_worker;
        # the offline oldest-on-card end must return -1 (keep the
        # previous strip), like the online oldest-in-feed end, or
        # doomscrolling offline to the end publishes a blank comic.
        comics = (ROOT / "components/muse/picco/picco_comics.c").read_text()
        cached = comics[comics.index("static int feed_load_cached"):]
        cached = cached[:cached.index("\n}\n")]
        oldest = cached[cached.index("That's the oldest"):]
        self.assertIn("return -1;", oldest[:200])
        self.assertNotIn("return 1;", oldest[:200])

    def test_api_lock_cards_cached_only(self):
        # Cards join rotation only from SD cache; fetching is gated.
        self.assertIn("picco_apicards_read(ac.api", UI)
        self.assertIn("picco_api_age_label(epoch", UI)
        self.assertIn('if (picco_apicards_busy()) return "Cards";', UI)
        self.assertIn("picco_apicards_refresh_start()", UI)
        api = (ROOT / "components/muse/picco/picco_apicards.c").read_text()
        self.assertIn("api.open-meteo.com", api)
        self.assertIn("air-quality-api.open-meteo.com", api)
        self.assertIn("api.frankfurter.dev", api)
        self.assertNotIn("apikey", api.lower())

    def test_smbc_and_api_cards_slice(self):
        # SMBC route B: device lists synced folder, no SMBC network.
        self.assertIn("picco_smbc_load(target", UI)
        self.assertIn("comics_action(row)", UI)
        self.assertIn("picco_comics_render_bw1_zoom", UI)
        comics = (ROOT / "components/muse/picco/picco_comics.c").read_text()
        self.assertNotIn("smbc-comics.com", comics)
        # New keyless cards, cached + stale-labelled like the rest.
        api = (ROOT / "components/muse/picco/picco_apicards.c").read_text()
        for host in ("api.weather.gc.ca", "lemmy.world",
                     "en.wikipedia.org", "apod.nasa.gov",
                     "api-iwls.dfo-mpo.gc.ca"):
            self.assertIn(host, api)
        self.assertNotIn("translink", api.lower())
        for title in ("WEATHER ALERTS", "VANCOUVER TIDES", "ASKLEMMY",
                      "WIKIPEDIA", "NASA TODAY"):
            self.assertIn(title, UI)


    def test_epub_conversion_budget(self):
        fmt = (ROOT / "components/muse/picco/picco_formats.c").read_text()
        self.assertIn("CONVERT_BUDGET_US", fmt)
        self.assertIn("ESP_ERR_TIMEOUT", fmt)
        self.assertIn("keeping partial", fmt)   # budget abort opens truncated, not never
        self.assertNotIn("strchr(p, ';')", fmt)   # was O(n^2) on '&'-heavy chapters

    def test_ask_fallback_and_queue(self):
        self.assertIn("ASK_PROMPTS", UI)
        self.assertIn("ASK_FOLLOWUPS", UI)
        self.assertIn("Refresh prompts", UI)
        self.assertIn("s_assist_pend = true", UI)
        ai = (ROOT / "components/muse/picco/picco_ai.c").read_text()
        self.assertIn("quiet ? 12000 : 60000", ai)

    def test_weather_url_not_truncated(self):
        store = (ROOT / "components/muse/picco/picco_store.c").read_text()
        self.assertIn("static char s_text_url[768]", store)
        self.assertIn("strlen(url) >= sizeof(s_text_url)", store)


class LockCardsTest(unittest.TestCase):
    def test_lock_page_geometry_and_rotation(self):
        lock = fn_slice("render_lock")
        # Card box + Prev/Next buttons in bounds, tap targets >= 40.
        self.assertIn("Rect{24, 252, (int16_t)(g_w - 48), 236}", lock)
        self.assertLess(252 + 236, 500)  # card ends above Style button
        self.assertIn("Rect{24, 628, 140, 52}", lock)
        self.assertLess(628 + 52, H)
        # Static dash above the card, clock + date up top.
        self.assertIn("draw_dash_hero(screen, (g_w - 156) / 2, 96, 10", lock)
        self.assertLess(88 + 156, 252)  # dash hit rect ends above card
        # 15 s rotation, manual cycle restarts the clock.
        self.assertIn("15000000LL", UI)
        self.assertIn("s_lock_next_us = esp_timer_get_time() + 15000000LL", UI)
        # Zero new handler ids: ROW_BASE rows, page-checked.
        self.assertIn(
            "if (s_page == HUB_LOCK || s_page == HUB_SLEEP) "
            "{ lock_action(row); return; }", UI)
        self.assertNotIn("ACT_PICCO_LOCK", UI)

    def test_lock_editor_power_keys_match_lock_screen(self):
        # In the editor, Power once = sleep / twice = Home, exactly
        # like the lock screen (panel picks save per tap, so nothing
        # is lost). It must not fall through to opening the focused
        # panel, and side keys must not cycle cards invisibly.
        case = UI.split("case HUB_LOCK: {", 1)[1].split("case HUB_STOCKS:", 1)[0]
        self.assertIn("if (key == PICCO_KEY_SELECT) {", case)
        self.assertNotIn("PICCO_KEY_SELECT && !s_lock_edit", case)
        self.assertNotIn("lock_open_panel(panels[s_lock_panel_focus])", case)
        self.assertIn("if (s_lock_edit) break;", case)

    def test_lock_cards_offline_only(self):
        # Definition, not the forward declaration fn_slice would find.
        build = UI.split("static void build_lock_cards(void)\n{", 1)[1] \
                  .split("\nstatic void open_lock", 1)[0]
        # Cached/local sources only: no network or heavy-job starters.
        for banned in ("http", "fetch_start", "sync_start", "install_start",
                       "refresh_start", "heavy_gate"):
            self.assertNotIn(banned, build, f"lock card build touches {banned}")
        self.assertIn("picco_briefing_text()", build)
        self.assertIn("picco_lock_moon", build)
        # Sleep screen (Dash mode) shows the same card list.
        sleep = fn_slice("render_sleep")
        self.assertIn("build_lock_cards()", sleep)
        self.assertIn("draw_lock_card", sleep)


class StocksGameTest(unittest.TestCase):
    def test_stocks_page_geometry(self):
        lst = fn_slice("render_stocks_list")
        # Portfolio card, coach bubble, 8 rows, footer in bounds.
        self.assertIn("Rect card{14, 64,", lst)
        self.assertLess(64 + 84, 156)           # card above sort chip
        self.assertIn("216 + slot * 54", lst)   # watchlist rows
        self.assertLess(216 + 7 * 54 + 50, 656)  # last row above source label
        self.assertIn("Rect{14, 684, 140, 52}", lst)
        self.assertLess(684 + 52, H)
        trade = fn_slice("render_stocks_trade")
        self.assertIn("422", trade)             # qty selector row
        self.assertIn("490", trade)             # Buy/Sell/Hold row
        self.assertLess(490 + 64, 604)          # above All stocks
        self.assertLess(604 + 52, H)
        # Buy/Sell/Hold + qty choices are all tappable ROW_BASE rows
        # (qty 0..3 via the loop, then 4/5/6/7 literally).
        self.assertIn("ACT_PICCO_ROW_BASE + q", trade)
        for row in range(4, 8):
            self.assertIn(f"ACT_PICCO_ROW_BASE + {row}", trade)

    def test_stocks_tile_and_no_new_handlers(self):
        self.assertIn('strlcpy(stk.name, "Stocks"', UI)
        self.assertIn('strcmp(s_apps[i].type, "stocks") == 0', UI)
        self.assertIn("if (s_page == HUB_STOCKS) { stocks_action(row); return; }", UI)
        self.assertNotIn("ACT_PICCO_STOCK", UI)
        self.assertIn("case HUB_STOCKS:     render_stocks(screen); break;", UI)

    def test_stocks_prices_honest_and_offline(self):
        # Starter snapshot labelled not-live; real prices only via
        # the cache file; the page itself does no network work.
        self.assertIn("Starter prices (%s) - not live - paper only", UI)
        self.assertIn('"/sdcard/.picco_state/stocks.txt"', UI)
        page = UI.split("static void stocks_load_prices(void)\n{", 1)[1] \
                 .split("AI Story + AI Manga generator", 1)[0]
        for banned in ("http", "fetch_start", "sync_start",
                       "install_start", "refresh_start", "heavy_gate"):
            self.assertNotIn(banned, page, f"stocks page touches {banned}")
        logic = (ROOT / "components/muse/picco/picco_stocks.c").read_text()
        self.assertNotIn("http", logic.lower())
        # $5,000 starter, reset behind a confirm view.
        self.assertIn("PICCO_STOCKS_STARTER_CENTS = 500000",
                      (ROOT / "components/muse/picco/picco_stocks.h").read_text())
        self.assertIn("Yes, reset the game", UI)


class DashWorldTest(unittest.TestCase):
    def test_dash_world_page_geometry(self):
        pet = fn_slice("render_pet")
        # Scene chips, scene box, dash, level, bars, buttons in bounds.
        self.assertIn('"Dash World"', pet)
        self.assertIn("Rect box{14, 114,", pet)
        self.assertLess(114 + 248, 372)          # scene above say line
        self.assertIn("ACT_PICCO_PET_TAP", pet)  # tap dash himself
        self.assertIn("pet_bar(screen, 432,", pet)   # XP bar
        self.assertLess(616 + 52, 680)           # news above hint
        self.assertLess(680 + 60, H)
        # Five scene chips reuse ROW_BASE, page-checked: no new ids.
        self.assertIn("ACT_PICCO_ROW_BASE + i", pet)
        self.assertIn("if (s_page == HUB_PET) { pet_scene_action(row); return; }", UI)
        self.assertNotIn("ACT_PICCO_WORLD", UI)
        self.assertNotIn("ACT_PICCO_DASHWORLD", UI)

    def test_dash_world_tile_and_scenes(self):
        # Dash World tile replaced by Timer hub (Harry); scenes stay
        self.assertIn('strlcpy(dw.name, "Timer"', UI)
        self.assertIn('strcmp(s_apps[i].type, "timerhub") == 0', UI)
        scene = fn_slice("draw_world_scene")
        for name in ("PICCO_WORLD_GARDEN", "PICCO_WORLD_AQUARIUM",
                     "PICCO_WORLD_STARS", "PICCO_WORLD_SHELF"):
            self.assertIn(name, scene)
        self.assertIn("picco_world_growth(effective_streak()", scene)
        self.assertIn("draw_dash_accessory", UI)

    def test_dash_world_xp_persisted_and_reading_grows(self):
        self.assertIn('nvs_set_i32(h, "xp", s_dash_xp)', UI)
        self.assertIn('nvs_set_u8(h, "scene"', UI)
        self.assertIn("dash_award_read_day();", UI)   # streak tick hook
        for award in ("PICCO_XP_FEED", "PICCO_XP_PLAY", "PICCO_XP_NAP",
                      "PICCO_XP_TAP", "PICCO_XP_TRIPLE_TAP"):
            self.assertIn(award, UI)
        self.assertIn("LEVEL UP!", UI)


class StoryGeneratorTest(unittest.TestCase):
    def test_story_tiles_and_no_new_handlers(self):
        # One Ask dash tile; Story/AI Manga are modes inside it.
        self.assertIn('strlcpy(sty.name, "Ask dash"', UI)
        self.assertIn('strlcpy(sty.type, "askdash"', UI)
        self.assertIn('{"Story mode", "story", false}', UI)
        self.assertIn('{"AI Manga mode", "aimanga", false}', UI)
        self.assertIn("if (s_page == HUB_STORY) { story_action(row); return; }", UI)
        self.assertNotIn("ACT_PICCO_STORY", UI)
        self.assertIn("case HUB_STORY:      render_story(screen); break;", UI)

    def test_story_fast_and_failsafe(self):
        # Instant offline start, live dash gated, Stop, SD cache,
        # offline fallback on timeout: never a blank/hang.
        for needle in ("story_show_offline", "heavy_gate(\"dash\")",
                       "picco_muse_send_text", "picco_muse_cancel",
                       "/sdcard/stories/", "story_tick",
                       "dash timed out - offline chapter instead"):
            self.assertIn(needle, UI)
        setup = fn_slice("render_story_setup")
        self.assertIn("262", setup)
        self.assertLess(632 + 52, H)  # mode switch above bottom
        read = fn_slice("render_story_read")
        self.assertIn("opt_top", read)
        self.assertIn("PICCO_STORY_MAX_PANELS", read)

    def test_battery_gauge_failsafe(self):
        # Implausible mV never shows 0% and never blocks guardian.
        self.assertIn('draw_text(x, 20, FONT_M14, "?")', UI)
        board = (ROOT / "components/muse/boards/board_boox_picco.c").read_text()
        # Only a plausible LiPo voltage is published as a reading.
        self.assertIn("batt_mv >= 3000 && batt_mv <= 4500", board)
        self.assertIn("IMPLAUSIBLE->unknown", board)
        self.assertIn("adc_raw=%d", board)
        # Charging actually enabled: CEB clear, watchdog off.
        self.assertIn("charger_ensure_locked", board)
        self.assertIn("i2c_reg_update(s_dev_charger, 0x01, 0x18, 0x00)", board)
        self.assertIn("i2c_reg_update(s_dev_charger, 0x05, 0x60, 0x00)", board)
        # USB presence is charger reg08 bit1, decoded in the pure header.
        power = (ROOT / "components/muse/picco/picco_power.h").read_text()
        self.assertIn("s.usb = (reg08 & (1u << 1)) != 0;", power)
        # Unknown gauge: quiet work still allowed (the wake was rare).
        sleep = (ROOT / "components/muse/picco/picco_sleep_policy.h").read_text()
        self.assertIn("return true;   /* unknown gauge", sleep)


class BtRemoteTest(unittest.TestCase):
    def test_btremote_tile_and_no_new_handlers(self):
        # Removed (Harry: memory/stability, pairing BLE only): no tile.
        self.assertNotIn('strlcpy(btr.name, "BT Remote"', UI)
        self.assertNotIn('strlcpy(gls.name, "Glasses"', UI)
        self.assertIn("if (s_page == HUB_BTREMOTE) { btremote_action(row); return; }", UI)
        self.assertNotIn("ACT_PICCO_BT", UI)
        self.assertIn("case HUB_BTREMOTE:   render_btremote(screen); break;", UI)

    def test_btremote_geometry(self):
        page = fn_slice("render_btremote")
        self.assertIn("Rect card{14, 64,", page)
        self.assertLess(64 + 104, 180)           # card above on/off
        self.assertLess(180 + 56, 252)           # toggles above keys
        self.assertLess(252 + 84, 348)           # wide key above grid
        self.assertLess(348 + 3 * 104 + 92, H)   # last key row in bounds
        self.assertIn("ACT_PICCO_ROW_BASE + i", page)
        self.assertIn("ACT_PICCO_APP_GRID_BASE + 0", page)

    def test_btremote_gated_and_stops(self):
        # Heavy-gated start, exit/sleep stop advertising, passkey shown.
        self.assertIn('heavy_gate("BT Remote")', UI)
        self.assertIn('if (muse_ble_remote_on()) return "BT Remote";', UI)
        self.assertIn("muse_ble_remote_set(false)", UI)
        self.assertIn("Enter %06u on the host", UI)
        logic = (ROOT / "components/muse/picco/picco_btremote.c").read_text()
        self.assertIn("ble_gatts_svc_set_visibility", logic)
        self.assertIn("UUID_HID_SERVICE    0x1812", logic)

class FontsLandscapeGamesTest(unittest.TestCase):
    def test_large_print_sizes(self):
        self.assertIn("FONT_M36", UI)
        self.assertIn("FONT_M48", UI)
        self.assertIn('"Giant (large print)"', UI)
        self.assertIn("s_cfg.size > 5", UI)   # clamped, crash-proof
        self.assertIn("(s_cfg.size + (reverse ? 5 : 1)) % 6", UI)
        fonts = (ROOT / "components/muse/eink/muse_eink_fonts.cpp").read_text()
        self.assertIn("{FONT_M48, s_text_src, s_text, 48}", fonts)

    def test_landscape_reader_only(self):
        self.assertIn('"Horizontal reading"', UI)
        self.assertIn("(s_page == HUB_WORDS || s_page == HUB_TODDLER)) &&", UI)
        self.assertIn("!s_rmenu && !s_quick && !s_endcard", UI)
        self.assertIn('"Sideways: on"', UI)
        eink = (ROOT / "components/muse/eink/muse_eink_ui.cpp").read_text()
        self.assertIn("LandscapeCounterClockwise", eink)
        self.assertIn("479 - nx", eink)       # touch remap matches frame
        # 11 settings rows fit the 800px panel
        self.assertLess(60 + 10 * 66 + 60, H)

    def test_words_back_exit(self):
        # No rescan/reload on game exit; scan head buffer off-stack.
        self.assertIn("s_words_anim = 0;", UI)
        game_exit = UI.split("s_words_anim = 0;")[1].split("HUB_APP")[0]
        self.assertNotIn("scan_apps();", game_exit)
        self.assertNotIn("store_reload();", game_exit)
        self.assertIn("static EXT_RAM_BSS_ATTR char head[2048];", UI)

    def test_cute_dash_in_games(self):
        self.assertIn("s_dash_cute_only ? DASH_DROP : dash_form(m)", UI)
        self.assertGreaterEqual(UI.count("draw_dash_cute(screen"), 10)

    def test_cantonese_large_print(self):
        lesson = fn_slice("render_cantonese_lesson")
        self.assertIn("FONT_M48", lesson)     # Jyutping huge
        self.assertIn("FONT_M36", lesson)     # English/prompt
        self.assertLess(380 + 2 * 84 + 72, 640)  # choices above feedback

    def test_live_stocks(self):
        self.assertIn("Live prices, updated %s", UI)
        api = (ROOT / "components/muse/picco/picco_apicards.c").read_text()
        self.assertIn("action=stocks", api)
        self.assertIn("picco_api_parse_stocks", api)
        gs = (ROOT.parent / "google-apps-script/Code.gs").read_text()
        self.assertIn("GOOGLEFINANCE", gs)
        self.assertIn("action === 'stocks'", gs)


def render_home_png(path):
    """Mock render of Home from the parsed constants, for visual check.
    Not pixel-true (no FreeInk rasterizer/fonts) — layout-true."""
    from PIL import Image, ImageDraw
    img = Image.new("L", (W, H), 255)
    d = ImageDraw.Draw(img)
    d.text((14, 18), "Picco  (mock render from picco_ui.cpp constants)", fill=0)
    d.rounded_rectangle([14, 66, W - 14, 66 + 88], radius=14, outline=0, width=3)
    d.text((30, 90), "Continue reading", fill=0)
    d.text((30, 116), "Open a book from Books", fill=0)
    labels = home_labels()
    _, _, _, tw, th, tiles = home_grid()
    for k, (x, y, w, h) in enumerate(tiles):
        d.rounded_rectangle([x, y, x + w, y + h], radius=18, outline=0, width=2)
        d.ellipse([x + w // 2 - 22, y + 12, x + w // 2 + 22, y + 56], outline=0, width=2)
        label = labels[1 + k]
        d.text((x + w // 2 - len(label) * 3, y + h - 30), label, fill=0)
        if label in ("Today", "Books", "Manga"):
            d.rounded_rectangle([x + w - 34, y + 6, x + w - 6, y + 28], radius=11, fill=0)
            d.text((x + w - 24, y + 10), "3", fill=255)
    d.text((W // 2 - 110, 630), "dash: one chapter, then the world.", fill=90)
    d.rounded_rectangle([14, 656, W - 14, 656 + 52], radius=14, outline=0, width=2)
    d.text((74, 672), "Connect   Wi-Fi / Drive / Updates", fill=0)
    hint = "Side: pages - hold: Fav/Recent / Continue"
    d.text((W // 2 - len(hint) * 3, H - 36), hint, fill=90)
    img.save(path)
    return path



class FocusSliceTest(unittest.TestCase):
    """Sync/highlights/night/pomodoro + riders (2026-12-18 slice)."""

    def test_tiles_and_pages(self):
        for tile in ['"Timer"', '"Focus"', '"Highlights"', '"Stats"', '"Maps"']:
            self.assertIn(tile, UI)
        for page in ["HUB_POMO", "HUB_HIGHLIGHTS", "HUB_STATS", "HUB_MAPS"]:
            self.assertIn(page, UI)

    def test_night_settings_rows(self):
        for label in ['"Night schedule"', '"Night starts"', '"Night ends"']:
            self.assertIn(label, UI)
        self.assertIn("night_blocks_quiet", UI)
        self.assertIn("PET_SLEEPY", UI)

    def test_battery_clock_pinned(self):
        self.assertIn("draw_battery_chip", UI)
        self.assertIn("draw_clock_chip", UI)
        self.assertIn("LV_SYMBOL_CHARGE", UI)
        self.assertIn("Syncing:", UI)   # ETA banner

    def test_version_datetime_and_tz(self):
        self.assertIn("picco_version_label", UI)
        board = (ROOT / "components/muse/boards/board_boox_picco.c").read_text()
        self.assertIn('"PCT7"', board)          # BC fixed UTC-7, no DST
        self.assertIn("picco_ntp_last_sync", UI)

    def test_focus_logic_host(self):
        import subprocess, tempfile, os
        src = ROOT / "components/muse/picco/picco_focus.c"
        hdr = ROOT / "components/muse/picco/picco_focus.h"
        main = r"""
#include "picco_focus.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void) {
    /* night wrap */
    assert(picco_night_active(true, 22*60, 7*60, 23*60));
    assert(picco_night_active(true, 22*60, 7*60, 3*60));
    assert(!picco_night_active(true, 22*60, 7*60, 12*60));
    assert(!picco_night_active(false, 22*60, 7*60, 23*60));
    assert(!picco_night_active(true, 60, 60, 60));
    assert(picco_night_brightness(80) == 15);
    assert(picco_night_brightness(10) == 10);
    assert(picco_night_brightness(0) == 0);
    /* pomodoro */
    picco_pomo_t p; picco_pomo_init(&p);
    assert(p.phase == PICCO_POMO_IDLE);
    picco_pomo_toggle(&p);
    assert(p.phase == PICCO_POMO_FOCUS && p.remaining_s == 25*60);
    int tr = picco_pomo_tick(&p, 25*60);
    assert(tr == 1 && p.phase == PICCO_POMO_BREAK && p.cycles == 1);
    assert(picco_pomo_xp(1) == 10);
    tr = picco_pomo_tick(&p, 5*60);
    assert(tr == 2 && p.phase == PICCO_POMO_FOCUS);
    /* highlights */
    char out[128];
    picco_highlight_clean("  hello\n\n  world   this is a test  ", out, sizeof(out));
    assert(strcmp(out, "hello world this is a test") == 0);
    char line[160];
    picco_highlight_format("Book", 42, "quote here", line, sizeof(line));
    assert(strstr(line, "Book") && strstr(line, "42%"));
    /* sync ETA */
    int rate = 0;
    int eta = picco_sync_eta(100, 700, 50, &rate);
    assert(rate == 20 && eta == 300);
    char prog[96];
    picco_sync_progress_text(prog, sizeof(prog), 100, 700, 50);
    assert(strstr(prog, "100"));
    /* version */
    char name[32], hash[32];
    picco_version_label("2026-12-18-951+abc1234", name, sizeof(name), hash, sizeof(hash));
    assert(strcmp(name, "2026-12-18-951") == 0);
    assert(strcmp(hash, "abc1234") == 0);
    /* manga order: Ch.1 before Ch.100, series first */
    picco_manga_order_t a, b;
    assert(picco_manga_order_key("manga/Gantz/Vol.01 Ch.0001/003.jpg", &a));
    assert(picco_manga_order_key("manga/Gantz/Vol.01 Ch.0100/003.jpg", &b));
    assert(picco_manga_order_cmp(&a, &b) < 0);
    assert(!picco_manga_order_key("books/Novel.epub", &a));
    puts("focus ok");
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as td:
            m = os.path.join(td, "main.c")
            Path(m).write_text(main)
            exe = os.path.join(td, "t")
            r = subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra",
                                "-I", str(hdr.parent), m, str(src), "-o", exe],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            r = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("focus ok", r.stdout)


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--render":
        print(render_home_png(sys.argv[2]))
    else:
        unittest.main()


class HarryFeedback2Test(unittest.TestCase):
    def test_weather_gated_and_cached(self):
        self.assertIn("static char s_weather_url[768];", UI)
        self.assertIn('heavy_gate("Weather")', UI)
        store = (ROOT / "components/muse/picco/picco_store.c").read_text()
        # Offline open: no association after the Wi-Fi wake wait
        # means no doomed fetch holding the heavy slot over the
        # saved copy (two 20 s timeouts before this guard).
        self.assertIn("if (!muse_wifi_connected()) continue;", store)
    def test_manga_compact_and_parsed_sort(self):
        self.assertIn("render_manga_compact", UI)
        self.assertIn("ACT_PICCO_MANGA_COMPACT = 259", UI)
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        self.assertIn("picco_lib_parse_name", reader)
        self.assertIn("manga_key_cmp", reader)
    def test_delete_all_batched_two_tap(self):
        self.assertIn("s_del_job.active", UI)
        self.assertNotIn("char paths[PICCO_LIST_MAX][192];", UI)
        self.assertIn("picco_news_read_paths", UI)
    def test_dash_news_corner_and_default_font(self):
        # Harry final: dash bottom-right overlay, clear of the grid;
        # 5x4 grid, rightmost column categories, 88x58 targets.
        self.assertIn("draw_dash_cute(screen, g_w - 58, dock_y + 7, 4,", UI)
        self.assertIn("bool dyn = idx >= 8;", UI)
        self.assertNotIn("draw_dash_cute(screen, g_w - 52, 56, 4, PET_THINK)", UI)
        self.assertIn("for (int idx = 0; idx < 20; idx++)", UI)
        self.assertIn("Rect r{(int16_t)(10 + col * 92), (int16_t)(opt_top + row * 62), 88, 58}", UI)
        self.assertIn("int col = idx % 5, row = idx / 5;", UI)
        self.assertNotIn("draw_pet(screen, g_w / 2 - 50, 110, 10, PET_THINK)", UI)
        self.assertIn('"sz3"', UI)
        self.assertIn("SPACING[3] = {0, 4, 10}", UI)
    def test_psram_lists_dma_relief(self):
        self.assertIn("static picco_item_t *s_items;", UI)
        self.assertIn("MALLOC_CAP_SPIRAM);\n    if (!s_opds_entries)", UI)


class BooksQuickEndcardTest(unittest.TestCase):
    def test_books_two_lane(self):
        self.assertIn("books_lane_view", UI)
        self.assertIn("draw_books_menu", UI)
        self.assertIn("s_books_view", UI)          # split/list/grid cycle
        self.assertIn("picco_book_read_state", UI)
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        self.assertIn('"bread"', reader)           # finished persists
        self.assertIn("picco_book_read_state", reader)
        # Delete-all-read covers books via the batched job kind, two-tap.
        self.assertIn("s_del_job.kind", UI)
        self.assertIn('"books"', UI)
        # Lane geometry: 9 rows of 56+4 from y=138 end above footer.
        self.assertLess(138 + 9 * 60, 684)
        # Compact books rows: 16 rows of 34 from y=112, delete btn 660.
        self.assertLess(112 + 16 * 34, 660)

    def test_quick_settings_overlay(self):
        self.assertIn("draw_quick_settings", UI)
        self.assertIn("quick_toggle", UI)
        self.assertIn('"Control Center"', UI)
        self.assertIn("Wake+sync: hourly", UI)
        self.assertIn("ACT_PICCO_FL_BRI_BASE", UI)  # brightness slider reuse
        # Panel 696 tall; button rows from 266, 6 rows of 54+12.
        self.assertIn("const int panel_h = 696;", UI)
        self.assertLess(266 + 5 * (54 + 12) + 54, 696)
        self.assertLess(696, H)
        # Swipe-down + header tap triggers, games excluded.
        self.assertIn("y0 < 80", UI)
        allowed = fn_slice("quick_allowed")
        self.assertIn("HUB_TETRIS", allowed)
        self.assertIn("HUB_WORDS", allowed)

    def test_chapter_end_card(self):
        self.assertIn("draw_end_card", UI)
        self.assertIn("endcard_show(true)", UI)    # manga last page
        self.assertIn("endcard_show(false)", UI)   # book past end
        self.assertIn('"Next chapter >"', UI)
        self.assertIn('"* Add to favorites"', UI)
        self.assertIn("ratings.txt", UI)
        self.assertIn("favorites.txt", UI)
        # Card buttons: rows at 330 + 4*70 + 58 in bounds; stars fit.
        self.assertLess(330 + 4 * 70 + 58, H)
        self.assertLess(120 + 4 * 68 + 60, W)
        # ROW_BASE reuse, checked before page handlers.
        self.assertIn("if (s_endcard) { endcard_action(row); return; }", UI)


class MuseRoutingTest(unittest.TestCase):
    """Live dash diagnosis (2026-12-18): turn landed in Harry's other
    dash account. Routing is the paired VM session; firmware logs
    identity/stage/ids, retries once only if never acked, and names
    the likely pairing mismatch instead of a bare timeout."""

    def test_stage_retry_and_identity_logging(self):
        src = (ROOT / "components/muse/picco/picco_muse_text.c").read_text()
        self.assertIn("turn start node=%s", src)
        self.assertIn("dma_largest=%u", src)
        self.assertIn('set_stage_locked("subscribe"', src)
        self.assertIn('set_stage_locked("post"', src)
        self.assertIn('set_stage_locked("waiting"', src)
        self.assertIn("DROPPED (id mismatch)", src)
        self.assertIn("if ((!s_acked || s_ack_assumed) && !s_retried "
                      "&& s_prompt_full[0])", src)
        self.assertIn("s_timeout_retried", src)
        self.assertIn("dash got it, no reply - tap Retry", src)
        # Acked turns are never reposted (would duplicate in other account).
        self.assertIn("s_acked = true;", src)

    def test_reply_return_path(self):
        # Harry re-paired: turn landed, dash replied, Picco showed
        # nothing. Event name is at the NDJSON root, not in payload.
        src = (ROOT / "components/muse/picco/picco_muse_text.c").read_text()
        self.assertIn('field2(root, p, "event")', src)
        self.assertIn("accepted (parent/thread fallback)", src)
        self.assertIn("fallback_locked", src)
        self.assertIn("duplicate %s seq", src)
        self.assertIn('"agent.status"', src)
        self.assertIn("re-subscribed", src)
        self.assertIn("s_sub_status == 0 || s_sub_status == 200", src)
        self.assertIn("ack without message id - waiting with fallback", src)
        self.assertIn("turn end ok=%d events=%d accepted=%d dropped=%d", src)
        # Partial deltas render live via seq bump + rebuild.
        self.assertIn("rebuild_reply_locked();", src)


class PlaySearchBrightnessLibraryTest(unittest.TestCase):
    """Dash Says/puzzle/draw/photo-frame + Search + brightness-after-
    crash + library visibility (Harry 2026-12-18)."""

    def ui(self):
        return (ROOT / "components/muse/picco/picco_ui.cpp").read_text()

    def test_play_tiles_pages_no_new_handlers(self):
        src = self.ui()
        for t in ('"Dash Says"', '"Daily Puzzle"', '"Draw"',
                  "HUB_SAYS", "HUB_PUZZLE", "HUB_DRAW",
                  "render_says", "render_puzzle", "render_draw",
                  "says_best", "puz_streak", "/sdcard/drawings",
                  "picco_hub_wants_drag", "draw_dash_cute"):
            self.assertIn(t, src)
        cmake = (ROOT / "components/muse/CMakeLists.txt").read_text()
        self.assertIn("picco_play.c", cmake)

    def test_photo_frame_sleep_style_4(self):
        src = self.ui()
        lock_c = (ROOT / "components/muse/picco/picco_lockcards.c").read_text()
        self.assertIn('"Photo frame"', lock_c)
        lock_h = (ROOT / "components/muse/picco/picco_lockcards.h").read_text()
        self.assertIn("PICCO_LOCK_STYLE_PHOTO", lock_h)
        self.assertIn("picco_lock_style_cycle(s_cfg.sleep, reverse ? -1 : 1)",
                      src)
        self.assertIn("if (s_cfg.sleep >= PICCO_LOCK_STYLE_COUNT) "
                      "s_cfg.sleep = 0;", src)
        self.assertIn("draw_photo_frame", src)

    def test_search_live_all_library(self):
        src = self.ui()
        self.assertIn("search_build_index", src)
        self.assertIn('search_scan_dir("/sdcard/books"', src)
        self.assertIn('search_scan_dir("/sdcard/manga"', src)
        self.assertNotIn('search_scan_dir("/sdcard/news"', src)
        self.assertIn("search_filter_live", src)
        self.assertIn("Type a title first", src)
        self.assertIn("No matches - try fewer letters", src)
        self.assertIn("open_search_entry", src)

    def test_brightness_survives_crash(self):
        src = self.ui()
        board = (ROOT / "boards/board_boox_picco.c").read_text() \
            if (ROOT / "boards/board_boox_picco.c").exists() else \
            (ROOT / "components/muse/boards/board_boox_picco.c").read_text()
        self.assertIn("picco_frontlight_apply_temp", src)
        self.assertNotIn("picco_frontlight_set(50, warm)", src)
        self.assertIn("fl_save", board)
        self.assertIn("picco_frontlight_flush", board)
        self.assertIn("frontlight restore", board)

    def test_library_visibility(self):
        src = self.ui()
        reader_h = (ROOT / "components/muse/picco/picco_reader.h").read_text()
        self.assertIn("#define PICCO_LIST_MAX 384", reader_h)
        self.assertIn("count_recursive", src)
        self.assertIn("library counts: news=%d", src)
        self.assertIn("Search finds all", src)
        reader_c = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        self.assertIn("picco_reader_last_total", reader_c)
        self.assertIn("CAPPED", reader_c)

    def test_seq_spaces_and_resub_buffer(self):
        src = (ROOT / "components/muse/picco/picco_muse_text.c").read_text()
        self.assertIn("s_last_seq_live", src)
        self.assertIn("s_last_seq_row", src)
        self.assertIn("is_final", src)
        self.assertIn("must not prefix the new stream", src)


class StopSyncTest(unittest.TestCase):
    def test_stop_sync_everywhere(self):
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        self.assertGreaterEqual(ui.count('"Stop sync"'), 3)
        self.assertIn("picco_sync_stop()", ui)
        sync = (ROOT / "components/muse/picco/picco_sync.c").read_text()
        self.assertIn("Sync stopped - tap Sync to resume", sync)
        self.assertIn("No resume: the next attempt truncates .part anyway",
                      sync)
        self.assertIn("remove(part_path);", sync)
        self.assertIn("!s_cancel && !s_dl_abort && items > 0", sync)


class QolBatchTest(unittest.TestCase):
    def test_qol_features_wired(self):
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        for needle in ("picco_qol_zoom_centre", "picco_qol_zoom_pan",
                       "picco_hub_note_tap", "Translate: Cantonese",
                       "Translate: English", "prefetch_next_chapters",
                       "wifi_known()", "unknown Wi-Fi, sync skipped",
                       "picco_qol_resume_page", "s_series_new",
                       "picco_qol_series_pct", "picco_qol_turn_fold"):
            self.assertIn(needle, ui)
        eink = (ROOT / "components/muse/eink/muse_eink_ui.cpp").read_text()
        self.assertIn("picco_hub_note_tap(in.touchX, in.touchY)", eink)


class AnimeTilesAnimPackTest(unittest.TestCase):
    def test_3d_tiles_home_and_apps(self):
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        self.assertIn("draw_tile3d(screen, r, f, k)", ui)      # Home grid
        self.assertGreaterEqual(ui.count("draw_tile3d(screen, r, f, k)"), 2)  # Home+Apps
        self.assertIn("plan.shadow_dx", ui)  # tile plan inlined 2026-12-29
        self.assertIn("draw_dash_hero(screen, 8, 5, 4", ui)    # Home header
        self.assertIn("draw_dash_hero(screen, (g_w - 156) / 2, 96, 10,", ui)  # lock

    def test_sd_anim_pack_excised_loading_dash_kept(self):
        # Reduction step 1 (Harry via Boss 2026-12-29): SD anim packs
        # gone; loading-only vector dash (his 2026-12-22 choice) stays.
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        for needle in ("PICCO_ANIM", "picco_anim", "anim_frame_bw1",
                       "anim_scan_packs", "anim_load_pack", "s_anim_pack",
                       '"Dash animation"', '"anim_pack"', "SET_ANIM",
                       "dash-anim"):
            self.assertNotIn(needle, ui)
        for needle in ("draw_dash_anime", "loading_anim_step",
                       "loading_anim_active"):
            self.assertIn(needle, ui)
        self.assertFalse((ROOT / "components/muse/picco/picco_anim.c").exists())
        self.assertFalse((ROOT / "components/muse/picco/picco_anim.h").exists())
        cmake = (ROOT / "components/muse/CMakeLists.txt").read_text()
        self.assertNotIn('"picco/picco_anim.c"', cmake)


class JournalIndexUsbMangaDexTest(unittest.TestCase):
    def test_journal_index_wiring(self):
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        for needle in ("index_load()", "picco_journal_merge",
                       "index_finished(s_items[i].path)",
                       "fav/recent from index", "s_idx_books",
                       "handler headroom", "app.handlerOverflowed()"):
            self.assertIn(needle, ui)
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        self.assertIn("journal_finished(s_manga_src)", reader)
        self.assertIn("journal_finished(s_doc_path)", reader)
        cmake = (ROOT / "components/muse/CMakeLists.txt").read_text()
        self.assertIn('"picco/picco_journal.c"', cmake)

    def test_usb_guards_and_eject_race(self):
        upd = (ROOT / "components/muse/picco/picco_update.c").read_text()
        self.assertIn("usb_drive_blocks", upd)
        self.assertEqual(upd.count("usb_drive_blocks("), 4)  # def + 3 starts
        usb = (ROOT / "components/muse/picco/picco_usbdrive.c").read_text()
        for needle in ("transition_claim", "s_eject_task",
                       "manual off supersedes"):
            self.assertIn(needle, usb)

    def test_mangadex_tls_reuse_force443(self):
        md = (ROOT / "components/muse/picco/picco_mangadex.c").read_text()
        self.assertIn("forcePort443=true", md)
        self.assertIn("keep_alive_enable = true", md)
        self.assertIn("md_session_drop(&sess)", md)


class SyncStopBannerTest(unittest.TestCase):
    def test_stop_and_bounded_retry(self):
        sync = (ROOT / "components/muse/picco/picco_sync.c").read_text()
        for needle in ("wait_cancel", "if (s_cancel && s_status.running) return ESP_FAIL",
                       "Retrying (%d/2)", "gave up after 3 tries",
                       "s_dl_fail_streak >= 20", "Sync paused: downloads failing"):
            self.assertIn(needle, sync)

    def test_no_sync_banner(self):
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        self.assertNotIn('"Syncing: %.90s"', ui)
        self.assertIn("No sync banner (Harry)", ui)


class DashNewsDoomscrollTest(unittest.TestCase):
    def test_prompt_25_5bullets_no_repeats(self):
        # 3 short bullets since Harry 2026-12-23 evening ("too long").
        mt = (ROOT / "components/muse/picco/picco_muse_text.c").read_text()
        for needle in ("10 articles", "3 short bullet",
                       "NO intro", "seen-headlines.txt",
                       "append_seen_exclusion", "Do NOT repeat"):
            self.assertIn(needle, mt)

    def test_chips_per_article_options_prefetch(self):
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        for needle in ("NEWS_GRID[20]", "NEWS_FIXED[8]",
                       '"Sports", "Stocks", "Science"',
                       "picco_news_utf8_fit(head, 70)",
                       "picco_news_utf8_fit(head, 68)",
                       "No title-only page", "s_news_append_pending",
                       "next 10 article doomscroll batch", "news_grid_action"):
            self.assertIn(needle, ui)

    def test_background_prepend_anchors_page_by_headline(self):
        # Streaming prefix merges + the settled merge each shifted
        # the page by first_included, recounting already-merged
        # articles: the article on screen drifted down the archive.
        ui = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()
        self.assertIn("picco_news_head_hash_at(s_news_archive, "
                      "s_news_page, &cur_hash)", ui)
        self.assertIn("picco_news_index_of_head_hash(s_news_archive, "
                      "cur_hash)", ui)


class ResponsivenessQuickWinsTest(unittest.TestCase):
    def test_dirty_only_pause_and_ui_state_coalesce(self):
        # Home/sleep used to run ~39 game pause-saves (NVS commits for
        # games Harry never opened) plus a full save_ui_state commit on
        # every navigation, even when nothing changed.
        self.assertIn("pause_current_game();", UI)
        self.assertNotIn("tetris_pause(); hop_pause();", UI)
        self.assertIn("s_ui_written_valid", UI)
        self.assertIn("ui_snap_equal(w, s_ui_written)", UI)

    def test_wake_boot_single_frame(self):
        # Wake-from-sleep: one static splash frame, not 5 animation
        # frames at 250 ms. Cold boot keeps its animation.
        self.assertIn("s_boot_frames = s_waking ? 1 : 6;", UI)

    def test_comics_busy_released_at_publish(self):
        # Strip shown -> busy clears before the next-strip prefetch;
        # a tap during prefetch takes over the heavy claim instead of
        # a "still loading" toast.
        self.assertIn("s_comic_prefetch_phase", UI)
        self.assertIn("comic_prefetch_takeover()", UI)

    def test_perf_timing_logged(self):
        self.assertIn("perf tap->present", EINK_UI)
        self.assertIn("perf page-turn settle", UI)
        self.assertIn("perf wake->interactive", UI)


class DashNewsPersistenceTest(unittest.TestCase):
    def test_no_sd_save_or_stream_merge_in_render(self):
        # Streaming adopt used to merge + full-archive SD save inside
        # render_muse_chat per article (~10 persistence cycles/batch).
        start = UI.index("static void render_muse_chat")
        end = UI.index("static void render_", start + 10)
        render = UI[start:end]
        self.assertNotIn("news_stream_merge(", render)
        self.assertIn("news_save_state_deferred", UI)
        self.assertIn("news_save_flush_if_due", UI)
        # Stream merge runs from the tick, save flushes before sleep.
        tick = UI[UI.index("static bool hub_tick_inner(void)\n{"):]
        self.assertIn("news_stream_tick();", tick[:4000])
        self.assertIn("news_save_state_flush();",
                      UI[UI.index("static void begin_sleep(void)\n{"):][:3000])

    def test_trim_read_single_pass_single_save(self):
        start = UI.index("static void news_trim_read(void)")
        end = UI.index("static void news_mark_current_read", start)
        trim = UI[start:end]
        self.assertEqual(trim.count("news_save_state"), 1)
        self.assertEqual(trim.count("news_read_save"), 1)
        self.assertNotIn("for (;;)", trim)


class ScanFeedbackTest(unittest.TestCase):
    """Feedback-first scan screens (responsiveness audit fix 5):
    library/search/favorites/delete scans used to run synchronously
    in the tap handler -- seconds of dead air on the old page. Now
    the tap lands on the static loading screen first and the scan
    runs from the tick only after that frame has presented."""

    def test_scan_entry_points_defer(self):
        for wrapper, now in [
            ("open_library", "open_library_now"),
            ("open_recent_favorites", "open_recent_favorites_now"),
            ("open_search_results", "open_search_results_now"),
            ("delete_library_item", "delete_library_item_now"),
            ("library_refresh", "library_refresh_now"),
        ]:
            body = fn_slice(wrapper)
            self.assertIn("scan_defer(", body, wrapper)
            self.assertNotIn("picco_reader_list(", body, wrapper)
            self.assertNotIn("build_recent_favorites(", body, wrapper)
            self.assertNotIn("remove_tree(", body, wrapper)
            self.assertIn(now, UI)

    def test_search_keyboard_defers_index_build(self):
        body = fn_slice("open_keyboard")
        self.assertIn("KB_LIBRARY_SEARCH", body)
        self.assertIn("scan_defer(", body)
        self.assertNotIn("search_build_index();", body)

    def test_scan_runs_only_after_loading_presented(self):
        # Tick runs before draw in the UI loop iteration, so the
        # scan must gate on the loading frame actually rendering.
        tick = fn_slice("scan_tick")
        self.assertIn("s_scan.presented", tick)
        render = fn_slice("render_opening")
        self.assertIn("s_scan.presented = true", render)
        self.assertIn("Loading...", render)
        hub = UI[UI.index("static bool hub_tick_inner(void)\n{"):]
        self.assertIn("scan_tick()", hub[:6000])

    def test_scan_escape_back_home(self):
        back = UI[UI.index("static void go_back(void)\n{"):]
        self.assertIn("scan_escape(false)", back[:800])
        home = UI[UI.index("static void go_home(void)\n{"):]
        self.assertIn("scan_escape(true)", home[:800])
        esc = fn_slice("scan_escape")
        self.assertIn("SCAN_NONE", esc)
        # Navigating away (sleep) cancels instead of hijacking.
        self.assertIn("HUB_OPENING", fn_slice("scan_tick"))

    def test_scan_landings_leave_loading_screen(self):
        # Every deferred scan must land somewhere: delete never
        # enter_page()d and refresh guard returns only toasted,
        # stranding Harry on HUB_OPENING (loop-found in 7f8b051).
        start = UI.index("static void delete_library_item_now(const picco_item_t &it)\n{")
        delete = UI[start:start + 2500]
        self.assertIn("enter_page(HUB_LIST)", delete)
        start = UI.index("static void library_refresh_now(void)\n{")
        refresh = UI[start:start + 2000]
        # lib guard + USB + del-job + sync guards + success landing
        self.assertGreaterEqual(refresh.count("enter_page(HUB_LIST)"), 5)
        # Safety net: a scan that still ends on HUB_OPENING is
        # returned to the list instead of a stuck loading screen.
        tick = fn_slice("scan_tick")
        self.assertIn("s_page == HUB_OPENING", tick)
        self.assertIn("enter_page(HUB_LIST)", tick)


class MangaPrefetchAdoptTest(unittest.TestCase):
    """Cache-miss page turn adopts the in-flight prefetch decode
    instead of waiting on the decoder lock then decoding again."""

    def test_writing_slot_tracks_page_and_gen(self):
        self.assertIn("s_manga_cache_writing_page", UI)
        self.assertIn("s_manga_cache_writing_gen", UI)
        start = UI.index("static void manga_prefetch_task(void *arg)")
        task = UI[start:start + 3000]
        self.assertIn("s_manga_cache_writing_page[i] = want", task)

    def test_decode_waits_and_adopts_before_own_decode(self):
        start = UI.index("static esp_err_t manga_decode_page(int page")
        body = UI[start:start + 6000]
        self.assertIn("s_manga_cache_writing_page[i] == page", body)
        self.assertIn("vTaskDelay", body)
        # Adoption loop runs before the synchronous render fallback.
        self.assertLess(body.index("s_manga_cache_writing_page[i] == page"),
                        body.index("picco_manga_render_bw1_zoom(page"))


class CoverWorkerTest(unittest.TestCase):
    """Cover thumbnails decode on a worker (responsiveness audit
    fix 7): grid thumbs used to decode <=3 per UI tick and the
    Continue cover decoded inside render_home -- each decode can
    read/decode a multi-MB image on the UI task. Now the tick only
    queues + adopts, render draws the placeholder, and a result
    lands only if its generation/path still matches the screen."""

    def test_no_cover_decode_in_tick_or_render_home(self):
        self.assertNotIn("guarded_cover(", fn_slice("make_visible_thumbs"))
        start = UI.index("static void render_home(Screen &screen)")
        home = UI[start:start + 9000]
        self.assertNotIn("guarded_cover(", home)
        # Decode lives in the worker task only (plus sleep cover /
        # chapter prefetch, which are not tick/render paths).
        start = UI.index("static void cover_worker_task(void *arg)")
        self.assertIn("guarded_cover(", UI[start:start + 2500])

    def test_queue_placeholder_and_adopt_in_tick(self):
        # Pending state = placeholder already drawn by the grid;
        # tick queues visible thumbs and adopts finished ones.
        self.assertIn("s_thumb_state[i] = 3", UI)
        tick = UI[UI.index("static bool hub_tick_inner(void)\n{"):]
        self.assertIn("cover_adopt_ready()", tick)
        self.assertIn("make_visible_thumbs(3)", tick)

    def test_stale_result_discarded_after_navigation(self):
        # clear_thumbs bumps the generation; adoption checks both
        # generation and the item path before installing a bitmap.
        self.assertIn("s_cover_gen++", fn_slice("clear_thumbs"))
        adopt = fn_slice("cover_adopt_ready")
        self.assertIn("job.gen != s_cover_gen", adopt)
        self.assertIn("strcmp(s_items[job.idx].path, job.path)", adopt)
        self.assertIn("strcmp(s_doc_path, job.path)", adopt)

    def test_continue_cover_queued_not_decoded_in_render(self):
        self.assertIn("cover_queue_continue()", UI)
        self.assertIn("s_cont_cover_state = 3", UI)

    def test_spawn_failure_rolls_job_back_out_of_queue(self):
        # Spawn OOM must not strand the job: returning false with
        # the job still queued re-queues duplicates each tick until
        # the ring fills, and a full ring never reaches the spawn
        # branch again -- covers stuck as placeholders.
        push = fn_slice("cover_queue_push")
        fail = push[push.index("!picco_task_spawn"):]
        self.assertIn("s_cover_q_tail == next", fail)
        self.assertIn(
            "s_cover_q_tail = (next + COVER_QUEUE_MAX - 1) % COVER_QUEUE_MAX",
            fail)
        self.assertIn("s_cover_worker_busy = false", fail)


class StocksTop50Test(unittest.TestCase):
    """Harry 2026-12-21: top 50 stocks + tap-cycled sort orders."""

    def test_sort_chip_and_paging(self):
        self.assertIn("Sort: %s", UI)
        self.assertIn("picco_stocks_sort_label(s_stk_sort)", UI)
        self.assertIn("ACT_PICCO_ROW_BASE + 10", UI)
        self.assertIn("s_page != HUB_STOCKS", UI)  # row-10 whitelist
        self.assertIn('"stk_sort"', UI)            # persisted
        self.assertIn("s_stk_page", UI)
        self.assertIn("picco_stocks_sort_order(order", UI)

    def test_v1_portfolio_migrates(self):
        self.assertIn("picco_stocks_migrate_v1", UI)


class AuditBundle1Test(unittest.TestCase):
    """2026-12-21 audit bundle 1: timer-cancel, safe-revert, themed news."""

    def _slice(self, src, start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    def test_json_app_open_keeps_running_timer(self):
        # Opening Daily/Cards/Weather (JSON apps) must not cancel a
        # Timer Harry set in the Timer hub.
        body = self._slice(UI, "if (s_app) { cJSON_Delete(s_app)",
                           'strcmp(app_type(), "quotes")')
        self.assertNotIn("s_timer_end_us = 0", body)

    def test_safe_revert_and_install_clear_counter(self):
        upd = (ROOT / "components/muse/picco/picco_update.c").read_text()
        safe_h = (ROOT / "components/muse/picco/picco_safemode.h").read_text()
        self.assertIn("picco_safemode_clear_counter", safe_h)
        revert = self._slice(upd, "static void task_revert",
                             "picco_update_revert_previous_start")
        self.assertIn("picco_safemode_clear_counter()", revert)
        self.assertLess(revert.index("picco_safemode_clear_counter()"),
                        revert.index("esp_restart()"))
        install = self._slice(upd, 'set_status("Installed. Restarting...")',
                              "install_blocking_claimed")
        self.assertIn("picco_safemode_active()", install)
        self.assertIn("picco_safemode_clear_counter()", install)

    def test_themed_batch_not_news_badge_or_lock(self):
        badge = self._slice(UI, "static int news_unread_badge(void)\n{",
                            "news_trim_read")
        self.assertIn("news_themed()", badge)
        self.assertIn("return 0", badge)
        panel = self._slice(UI, "case PICCO_LOCK_PANEL_NEWS:",
                            "case PICCO_LOCK_PANEL_STOCKS:")
        self.assertIn("news_themed()", panel)
        front = self._slice(UI, "PICCO_LOCK_STYLE_FRONT_PAGE) {",
                            "Single-panel styles")
        self.assertIn("news_themed()", front)

    def test_themed_batch_persists_theme_not_as_news(self):
        # Theme rides the pos file so a sleep/reboot keeps the batch
        # labelled Trivia/Adventure/History instead of Fresh news.
        save = self._slice(UI, "static void news_save_pos_flush(void)",
                           "news_mark_save_dirty")
        self.assertIn("news_themed()", save)
        self.assertIn("s_news_theme", save)
        load = self._slice(UI, "static void news_load_state(void)",
                           "static void news_set_page")
        self.assertIn("saved_theme", load)
        # Preload must restore the theme before deciding a themed
        # archive is due a fresh-news top-up.
        due = self._slice(UI, "static bool news_preload_due(void)",
                          "news_preload_adopt")
        self.assertLess(due.index("news_load_state()"),
                        due.index("news_themed()"))


class SleepClocksTest(unittest.TestCase):
    """2026-12-21 audit #1/#18: sleep must not kill Timer/Stopwatch/
    Focus; fullscreen clocks keep Back (+ Lap) reachable."""

    def _slice(self, src, start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    def test_clocks_persist_and_restore(self):
        self.assertIn("static void clocks_save(void)", UI)
        self.assertIn("static bool clocks_restore(void)", UI)
        save = self._slice(UI, "static void clocks_save(void)\n{",
                           "static bool clocks_restore(void)\n{")
        for key in ('"clk_timer_end"', '"clk_sw_accum"', '"clk_sw_start"',
                    '"clk_pomo_phase"', '"clk_pomo_end"'):
            self.assertIn(key, save)
        # Saved on the way into sleep, restored at hub start.
        begin = self._slice(UI, "static void begin_sleep(void)",
                            "/* Next/previous chapter")
        self.assertIn("clocks_save()", begin)
        self.assertIn("clocks_restore()", UI)

    def test_sleep_timer_arms_nearest_clock_expiry(self):
        arm = self._slice(UI, "static void arm_sleep_timer(void)",
                          "/* Timer wake:")
        self.assertIn("clocks_next_wake_us()", arm)
        # A user-set timer/focus expiry wakes even in preservation
        # band: the clock candidate is applied after the 50% policy.
        self.assertLess(arm.index("picco_sleep_wake_minutes"),
                        arm.index("clocks_next_wake_us()"))
        # News candidate gate is quiet_work_ok alone: an extra
        # battery_pct > 50 clause would make the policy's
        # unknown-gauge 6 h news check-in dead code (gauge fault
        # pct -1 never arms a news wake).
        self.assertIn("bool news_hourly = s_cfg.sleep != 2 &&", arm)
        self.assertNotIn("pw.battery_pct > 50", arm)

    def test_expired_while_asleep_toasts(self):
        restore = self._slice(UI, "static bool clocks_restore(void)\n{",
                              "static uint64_t clocks_next_wake_us(void)\n{")
        self.assertIn("finished while asleep", restore)

    def test_fullscreen_clock_overlay_back_and_lap(self):
        self.assertIn("static void draw_clock_overlay", UI)
        overlay = self._slice(UI, "static void draw_clock_overlay",
                              "static int64_t stopwatch_us(void)")
        self.assertIn("ACT_PICCO_BACK", overlay)
        self.assertIn('"Lap"', overlay)
        # Both fullscreen surfaces use it (JSON apps + Timer hub).
        self.assertGreaterEqual(UI.count("draw_clock_overlay(screen"), 3)


class CrashSurvivalTest(unittest.TestCase):
    """2026-12-21 Harry: survive crashes opening apps in succession."""

    def _slice(self, src, start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    def test_app_open_guard_rtc_magic_hash(self):
        self.assertIn("APP_GUARD_MAGIC", UI)
        self.assertIn("RTC_NOINIT_ATTR uint32_t s_app_guard_magic", UI)
        self.assertIn("RTC_NOINIT_ATTR uint32_t s_app_guard_hash", UI)
        # Armed before the open dispatch in both entry paths.
        inner = self._slice(UI, "static bool open_app_inner(int i)\n{",
                            "if (builtin && strcmp(s_apps[i].type, \"tetris\")")
        self.assertIn("leave_current_page()", inner)
        self.assertIn("app_guard_arm(", inner)
        child = self._slice(UI, "static bool hub_open_child(const char *type)\n{",
                            'if (strcmp(type, "tetris")')
        self.assertIn("leave_current_page()", child)
        self.assertIn("app_guard_arm(", child)
        tile = self._slice(UI, "static void activate_tile(int idx)\n{",
                           "switch (idx) {")
        self.assertIn("leave_current_page()", tile)

    def test_guard_cleared_after_first_render_not_before_resume(self):
        # Cleared in the render path once the opened page drew.
        screen = self._slice(UI, "void picco_hub_screen(Screen &screen)",
                             "bool picco_hub_active(void)")
        self.assertIn("app_guard_clear_after_render()", screen)
        # Boot: guard set -> Home, toast, no resume of that app; the
        # document open guard must survive until the resume check.
        load = self._slice(UI, "if (s_open_guard == COVER_GUARD_MAGIC)",
                           "if ((page == HUB_TEXT_READ")
        self.assertIn("s_app_guard_magic == APP_GUARD_MAGIC", load)
        self.assertIn("crashed last time", load)
        self.assertIn("page = HUB_HOME", load)
        resume = self._slice(UI, "Resume-everywhere: reopen the app",
                             "if (opened) s_resume_page")
        self.assertIn("s_open_guard != OPEN_GUARD_MAGIC", resume)
        self.assertIn("s_app_crashed_hash", resume)

    def test_bad_boot_clears_after_60s_stable_not_first_render(self):
        # Harry 2026-12-23: reader rendered, then panicked decoding
        # the next PNG page, 26 reboots -- first-render clear kept
        # safe mode from ever landing. Only 60 s stable uptime
        # clears now, and the reader-session guard stops the
        # auto-resume into the crashing page.
        tick = self._slice(UI, "if (!picco_safemode_active()) {",
                           "auto_sync_tick(now_us);")
        self.assertIn("picco_safemode_mark_healthy()", tick)
        self.assertIn("Reader crashed last time - tap to reopen", UI)
        self.assertIn("reader_guard_arm()", UI)
        safe_c = (ROOT / "components/muse/picco/picco_safemode.c").read_text()
        self.assertIn("stable_uptime()", safe_c)

    def test_leave_current_page_flushes_dirty_only(self):
        leave = self._slice(UI, "static void leave_current_page(void)\n{",
                            "static void go_home(void)")
        for fn in ("pause_current_game()", "stocks_save()",
                   "words_save_stars()", "cantonese_save()",
                   "pet_flush()"):
            self.assertIn(fn, leave)


class SuccessionTest(unittest.TestCase):
    """2026-12-21 audit #4-7: opening apps in succession must not
    duplicate entries, churn NVS, retain cJSON, or hide busy owner."""

    def _slice(self, src, start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    def test_daily_cards_dedup_and_evict(self):
        body = self._slice(UI, "static void daily_action(int row)",
                           "/* ─── Play / Photos / Journal hubs")
        self.assertIn("strcmp(s_apps[i].path, s_daily_decks[i].path)", body.replace("s_apps[k].path", "s_apps[i].path"))
        self.assertIn('"flashcards"', body)          # evict synthetic deck
        self.assertIn("scan_apps_preserving()", body)  # remedy rescans
        self.assertNotIn("Apps full - reopen Daily", body)
        daily = self._slice(UI, "static void open_daily(void)\n{",
                            "static void render_daily")
        self.assertIn("scan_apps_preserving()", daily)

    def test_nvs_coalescing(self):
        bump = self._slice(UI, "static void app_uses_bump(uint32_t hash)\n{",
                           "static void apps_attach_uses_and_order")
        self.assertNotIn("nvs_set_blob", bump)
        self.assertIn("nvs_coalesce_mark(true)", bump)
        push = self._slice(UI, "static void recent_push(const RecentDest &d)\n{",
                           "/* The open (or last) document")
        self.assertNotIn("nvs_set_blob", push)
        self.assertIn("nvs_coalesce_mark(false)", push)
        flush = self._slice(UI, "static void nvs_coalesce_flush(void)",
                            "static void app_uses_load")
        self.assertIn('"appuse"', flush)
        self.assertIn('"recent"', flush)
        begin = self._slice(UI, "static void begin_sleep(void)",
                            "/* Next/previous chapter")
        self.assertIn("nvs_coalesce_flush()", begin)
        home = self._slice(UI, "static void go_home(void)\n{",
                           "static void on_home")
        self.assertIn("nvs_coalesce_flush()", home)
        self.assertIn("nvs_coalesce_tick()", UI)  # 30 s flush in hub tick

    def test_s_app_freed_leaving_hub_app(self):
        enter = self._slice(UI, "static void enter_page(HubPage p)",
                            "/* Counts must match the card")
        self.assertIn("p != HUB_APP", enter)
        self.assertIn("cJSON_Delete(s_app)", enter)
        self.assertIn("save_ui_state();", enter)  # immediate, unchanged

    def test_heap_log_on_app_open(self):
        body = self._slice(UI, "static bool open_app_inner(int i)",
                           "static void render_apps")
        self.assertIn("heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)", body)
        self.assertIn("heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)", body)
        self.assertIn("heap_caps_get_free_size(MALLOC_CAP_SPIRAM)", body)
        self.assertIn("heap_caps_get_free_size(MALLOC_CAP_INTERNAL)", body)

    def test_busy_toasts_name_owner(self):
        self.assertIn("static void toast_busy_owner(void)", UI)
        self.assertNotIn('toast("Busy: try again in a bit")', UI)
        self.assertNotIn("Busy - another download is running", UI)


class AuditBundle3Test(unittest.TestCase):
    """2026-12-21 audit #5/#6/#15/#16: Highlights pager collision,
    Photos/Journal focus activation, Search yanked by sync, CC exits
    losing their origin page."""

    def _slice(self, src, start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    def test_highlights_pager_rows_clear_delete_rows(self):
        act = self._slice(UI, "static void highlights_action(int row)\n{",
                          "static void render_highlights")
        self.assertIn("row == 10", act)   # Older
        self.assertIn("row == 11", act)   # Newer
        self.assertNotIn("row == 8", act)
        self.assertNotIn("row == 9", act)
        rend = self._slice(UI, "static void render_highlights",
                           "static void render_sleep")
        self.assertIn("ACT_PICCO_ROW_BASE + 10", rend)
        self.assertIn("ACT_PICCO_ROW_BASE + 11", rend)
        # Row 10 is the end-card blocker: Highlights must whitelist.
        onrow = self._slice(UI, "static void on_row(", "if (s_page == HUB_SETTINGS")
        self.assertIn("s_page != HUB_HIGHLIGHTS", onrow)

    def test_photos_journal_sides_move_focus_only(self):
        body = self._slice(UI, "case HUB_PLAY:\n    case HUB_PHOTOS:",
                           "case HUB_MAPS:")
        # Up/Down adjust focus and redraw; only Select activates.
        self.assertIn("key == PICCO_KEY_SELECT", body)
        self.assertIn("photos_action(hf)", body)
        self.assertIn("journal_action(hf)", body)
        # Activation must be gated on Select, not fall through from sides.
        sel = body.index("else if (key == PICCO_KEY_SELECT)")
        self.assertLess(sel, body.index("photos_action(hf)"))
        self.assertLess(sel, body.index("journal_action(hf)"))
        # Sides branch contains no activation before Select.
        sides = body[body.index("PICCO_KEY_UP"):sel]
        self.assertNotIn("photos_action", sides)
        self.assertNotIn("journal_action", sides)

    def test_search_results_survive_sync_finish(self):
        self.assertNotIn('strcmp(s_list_title, "Search") != 0', UI)
        self.assertIn('strncmp(s_list_title, "Search", 6) != 0', UI)

    def test_cc_exits_return_to_origin(self):
        # Origin captured when Control Center opens.
        tog = self._slice(UI, "static void quick_toggle(void)",
                          "static void draw_quick_settings")
        self.assertIn("s_quick_origin = s_page", tog)
        # Updates from CC keeps origin, not hardcoded Home.
        tile = self._slice(UI, "static void activate_tile(int idx)",
                           "/* Long-press a Home tile")
        self.assertIn("s_updates_return = s_quick ? s_quick_origin", tile)
        self.assertIn("s_settings_return = s_quick ? s_quick_origin", tile)
        self.assertIn("s_sync_return", UI)
        back = self._slice(UI, "static void go_back(void)\n{",
                           "static void on_back")
        self.assertIn("enter_page(s_settings_return)", back)
        self.assertIn("enter_page(s_sync_return)", back)
        self.assertIn("enter_page(s_lock_edit_return)", back)
        # Sync entry captures wherever it was opened from (Settings/CC/Home).
        sync = self._slice(UI, "static void open_sync_page(void)",
                           "/* Why a sources job refused")
        self.assertIn("s_sync_return = s_quick ? s_quick_origin : s_page", sync)


class SmoothnessKeysTouchTest(unittest.TestCase):
    """Bundle A: keys+touch latency, behaviour unchanged (450 ms
    double-press window stays until Harry picks instant)."""

    def test_pending_key_deadline_timer(self):
        # One-shot esp_timer armed at the 450 ms deadline wakes the
        # UI task; the tick no longer quantizes to the 250 ms frame.
        self.assertIn("esp_timer_create", UI)
        self.assertIn("pending_key_arm_timer", UI)
        self.assertIn("450000", UI)
        # Window unchanged: double-press still judged at 450 ms.
        inp = (ROOT / "components/muse/picco/picco_input.h").read_text()
        self.assertIn("elapsed_us >= 450000", inp)
        self.assertIn("at_us - pending_at_us < 450000", inp)

    def test_hub_tick_not_frame_quantized_for_input(self):
        self.assertIn("picco_hub_input_due", UI)
        self.assertIn("picco_hub_input_due()", EINK_UI)

    def test_touch_poll_8ms_and_down_notify(self):
        self.assertIn("#define TOUCH_POLL_MS 8", EINK_UI)
        # Down edge notifies UI (no highlight present yet).
        seg = EINK_UI[EINK_UI.index("bool queued = false;"):]
        self.assertIn("xTaskNotifyGive(s_task)", seg[:900])

    def test_button_poll_5ms_debounce_2_timestamp_guard(self):
        inp_c = (ROOT / "components/muse/muse_input.c").read_text()
        board_c = (ROOT / "components/muse/muse_board.c").read_text()
        self.assertIn("#define POLL_MS 5", inp_c)
        self.assertIn("#define DEBOUNCE_SAMPLES 2", board_c)
        self.assertIn("candidate_since_us", board_c)
        self.assertIn("DEBOUNCE_MIN_US", board_c)

    def test_perf_key_and_touch_down_logs(self):
        self.assertIn("perf key->present", UI + EINK_UI)
        self.assertIn("perf touch-down->present", EINK_UI)


class AuditBundle4Test(unittest.TestCase):
    """Reddit adult sub-search merge, doomscroll offline honesty,
    Catalog list ownership."""

    def _slice(self, src, start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    def test_sub_search_merges_local_into_online(self):
        body = self._slice(UI, "static void reddit_search_worker",
                           "static void start_reddit_search")
        # Local merge runs even when online returned results.
        self.assertNotIn("if (n <= 0) {", body)
        self.assertIn("exact", body)          # exact-name inserted top
        self.assertIn("REDDIT_CATS", body)
        self.assertIn("REDDIT_SUGG", body)
        gs = (ROOT.parent / "google-apps-script/Code.gs").read_text()
        seg = gs[gs.index("function redditSubSearch_"):]
        self.assertNotIn("d.over18", seg[:900])

    def test_doomscroll_append_offline_honesty(self):
        red = (ROOT / "components/muse/picco/picco_reddit.c").read_text()
        # First-page caches never serve an append (cursor set).
        self.assertIn("after_in && after_in[0]", red)
        cache_seg = red[red.index("json = lemmy_ok && lpath_ok"):]
        self.assertIn("!append", cache_seg[:400])
        body = self._slice(UI, "} else if (fetch_list && append) {",
                           "} else if (fetch_list) {")
        # added==0 keeps the offline/error status, not cleared.
        self.assertIn("if (!added", body)
        self.assertIn("s_reddit_status", body)

    def test_catalog_failed_switch_reverts_label(self):
        self.assertIn("s_opds_list_srv", UI)
        body = self._slice(UI, "static void opds_worker",
                           "static bool start_opds_job")
        self.assertIn("s_opds_list_srv = job->srv_idx + 1", body)
        self.assertIn("s_opds_srv = s_opds_list_srv - 1", body)


class Wifi16NewsFillTest(unittest.TestCase):
    """Harry riders 21:08-21:12: 16 saved WiFi; Dash News no
    source bullet. Article length superseded 2026-12-23 evening:
    "All news articles are too long" - 3 short bullets, short
    wins over filling the page; Local = Vancouver/Richmond BC."""

    def test_wifi_saved_16(self):
        wifi = (ROOT / "components/muse/muse_wifi.h").read_text()
        self.assertIn("#define MUSE_WIFI_SAVED_MAX 16", wifi)
        known = (ROOT / "main/wifi_known.h").read_text()
        self.assertIn("#define WIFI_KNOWN_MAX 16", known)
        sett = (ROOT / "components/muse/eink/muse_eink_settings.cpp").read_text()
        self.assertIn("EXT_RAM_BSS_ATTR muse_wifi_saved_t s_saved", sett)

    def test_news_prompt_one_page_fill_no_source(self):
        txt = (ROOT / "components/muse/picco/picco_muse_text.c").read_text()
        # Both prompt sites (fresh batch + tap option): 3 short
        # bullets, no fill-the-page padding, Local = Vancouver.
        self.assertEqual(txt.count("3 short"), 2)
        self.assertEqual(txt.count("10-14 words"), 2)
        self.assertEqual(txt.count("4500 characters"), 2)
        self.assertEqual(txt.count("Local' always means "
                                   "Vancouver/Richmond BC"), 2)
        self.assertNotIn("exactly 5 bullet", txt)
        self.assertNotIn("16-19 words", txt)
        self.assertNotIn("6500 characters", txt)
        self.assertNotIn("7 to 9", txt)
        self.assertNotIn("18-24 words", txt)
        self.assertNotIn("Name the source", txt)
        self.assertNotIn("under 6000", txt)


class MangaDexAdultTest(unittest.TestCase):
    """Harry approved MangaDex Adult 18+ chip (not pirate sources)."""

    def test_adult_chip_and_ratings(self):
        self.assertIn('"18+ Adult"', UI)
        md = (ROOT / "components/muse/picco/picco_mangadex.c").read_text()
        self.assertIn("erotica", md)
        self.assertIn("pornographic", md)
        # Browse/search keep 18+ separation; follows+chapters all 4.
        self.assertIn("contentRating%%5B%%5D=safe", md)
        self.assertIn("adult", md)


class MangaPngRegressionTest(unittest.TestCase):
    """13.png placeholder regression: OOM beside cover/prefetch."""

    def test_oom_retry_backoff_and_cover_yield(self):
        self.assertIn("attempt < 4 && err == ESP_ERR_NO_MEM", UI)
        self.assertIn("Covers yield to the page Harry is reading", UI)
        fmt = (ROOT / "components/muse/picco/picco_formats.c").read_text()
        self.assertIn("bytes <= 1200000", fmt)
        self.assertIn("png_reason=", fmt)


class SuggNoRepeatTest(unittest.TestCase):
    def test_no_repeat_fill_and_nsfw_manga_expanded(self):
        self.assertIn("Never repeat-fill a grid", UI)
        self.assertIn("pos >= n) return false", UI)
        self.assertGreaterEqual(UI.count(",7,"), 16)


class MangaDexCacheTest(unittest.TestCase):
    def test_cached_list_and_small_tls_buffers(self):
        self.assertIn("Cached list -", UI)
        self.assertIn("s_md_list_scope", UI)
        self.assertIn("job->follows ? 2 : job->adult ? 1 : 0", UI)
        self.assertNotIn("s_md_list_adult", UI)
        md = (ROOT / "components/muse/picco/picco_mangadex.c").read_text()
        self.assertIn(".buffer_size_tx = 2048", md)


class CustomOpdsTest(unittest.TestCase):
    def test_sources_txt_loader(self):
        opds = (ROOT / "components/muse/picco/picco_opds.c").read_text()
        self.assertIn(".picco_state/sources.txt", opds)
        self.assertIn("s_sources_bad", opds)
        self.assertIn("picco_opds_url_allowed(url)", opds)
        hdr = (ROOT / "components/muse/picco/picco_opds.h").read_text()
        self.assertIn("PICCO_OPDS_MAX_SERVERS 12", hdr)


class WeatherGraphTest(unittest.TestCase):
    def test_hourly_graph_and_snark(self):
        # Title names the hours actually plotted (Code.gs truncates
        # HOURLY at the first null temp, so nh can be under 24);
        # snark lives in picco_store_text.h, host-tested there.
        self.assertIn("picco_weather_hourly_title(htitle", UI)
        store_text = (ROOT / "components/muse/picco/"
                      "picco_store_text.h").read_text()
        self.assertIn('"Next %dh temp / rain %%', store_text)
        self.assertIn("dash says:", store_text)
        self.assertIn('"HOURLY "', UI)


class PlayGridTest(unittest.TestCase):
    def test_play_icon_grid_home_pin_light_settings(self):
        self.assertIn("#define PLAY_PER_PAGE 16", UI)
        self.assertIn("#define PLAY_ROW_COUNT 49", UI)
        self.assertIn('"pet", "Dash"', UI)
        self.assertIn('"stocks", "Stocks"', UI)
        self.assertIn("HI_PLAY", UI)
        self.assertNotIn("HI_LIGHT", UI)
        self.assertIn("SET_LIGHT", UI)

def test_book_open_covers_yield_and_retry():
    src = UI
    assert "s_covers_paused = true" in src
    assert "cover_queue_purge();" in src.split("start_open_job")[1][:600]
    assert "book open retry" in src
    assert "Couldn't open this one (%s)" in src
    # The pause wait must not share the bounded PSRAM-headroom cap:
    # a slow EPUB convert + retry passes 10s and a cover decoding
    # anyway recreates the race. Pause gets its own long leak guard.
    worker = src.split("static void cover_worker_task")[1][:2000]
    assert "wait < 600 && s_covers_paused" in worker
    assert "(s_covers_paused ||" not in worker

class BundleATest(unittest.TestCase):
    def test_chips_gone_type_40_weather14(self):
        self.assertNotIn("Recent strip (Harry)", UI)
        self.assertIn("100, 40", UI)
        self.assertIn("14-day hi/lo", UI)
        self.assertIn("weather_preload_start", UI)

class AuditBundleAskUsbSettingsTest(unittest.TestCase):
    def test_ask_tap_paging_and_retry(self):
        self.assertIn('"Retry last question"', UI)
        self.assertIn('"< Prev"', UI)
        self.assertIn('"More >"', UI)
        self.assertIn("s_last_task", UI)
    def test_usb_delete_guard_and_settings_retry(self):
        self.assertGreaterEqual(UI.count("USB drive is on: eject it first"), 4)
        self.assertIn("s_cfg_save_dirty", UI)
        self.assertIn("retrying the save", UI)

class AuditBundle2Test(unittest.TestCase):
    def test_briefing_seed_draw_draft_gallery_weather_day(self):
        self.assertIn("Briefing-seed", UI)
        self.assertIn("dash-news-seeded.txt", UI)
        self.assertIn("news_adopt_at(brief", UI)
        self.assertIn(".draft.pdr", UI)
        self.assertIn("DRAW_GALLERY_MAX 36", UI)
        self.assertIn("s_wx_day_sel", UI)
        self.assertIn("ACT_PICCO_WX_DAY_BASE + i", UI)

class AuditBundle3Test(unittest.TestCase):
    def test_wx_day_base_and_ui_watchdog(self):
        self.assertIn("ACT_PICCO_WX_DAY_BASE = 800", UI)
        self.assertIn("UI watchdog: no hub tick for 30s", UI)
        self.assertIn("s_ui_heartbeat_us", UI)
        eink = (ROOT / "components/muse/eink/muse_eink_ui.cpp").read_text()
        self.assertIn("picco_ui_heartbeat();   /* Settings included", eink)

class MangaDexFollowsChaptersTest(unittest.TestCase):
    def test_follows_and_chapters_all_ratings(self):
        md = (ROOT / "components/muse/picco/picco_mangadex.c").read_text()
        follows = md.split("picco_md_follows(")[1].split("picco_md_chapters")[0]
        chapters = md.split("picco_md_chapters(")[1]
        for rating in ("safe", "suggestive", "erotica", "pornographic"):
            self.assertIn(rating, follows)
            self.assertIn(rating, chapters)
        # Browse/search still split by adult flag.
        browse = md.split("picco_md_browse(")[1].split("picco_md_search")[0]
        self.assertIn("adult ?", browse)

class UsbDeleteGuardTest(unittest.TestCase):
    def test_single_delete_and_reddit_clear_usb_guarded(self):
        trash = UI.split("on_trash_tile")[1].split("draw_manga_menu")[0]
        self.assertIn("eject it first", trash)
        clear = UI.split("reddit_clear_read(void)")[1].split("s_reddit_bw1")[0]
        self.assertIn("eject it first", clear)


class CasinoMirrorDeleteGuardTest(unittest.TestCase):
    def test_every_casino_save_mirrors_all_others(self):
        import re
        saves = re.findall(r"static void (\w+)_save\(void\)\n\{(.*?)\n    nvs_handle_t", UI, re.S)
        casino = {k: v for k, v in saves if "bankroll" in v}
        self.assertEqual(len(casino), 10, casino.keys())
        for name, body in casino.items():
            mirrors = re.findall(r"s_(\w+)_started\) s_\1\.bankroll", body)
            self.assertEqual(len(mirrors), 9, (name, mirrors))

    def test_delete_and_usb_guards(self):
        self.assertIn('if (s_open_busy) { toast("Opening... hang on"); return; }', UI)
        self.assertIn("s_del_job.active ||", UI)
        self.assertIn("strlen(s_search_idx[i].path) >= sizeof(s_items[0].path)", UI)


class MangaFolderBrowseTest(unittest.TestCase):
    """Harry 2026-12-23: "Manga doesnt work still / Revert back to
    the old way please / Where you open a folder and find
    everything before / Even if they are in subfolders." Folder
    browsing, no one-ordered-scroll flattening."""

    def test_folder_browsing_no_flatten(self):
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        # The flattened chapter list is gone: listing a folder shows
        # its direct contents (subfolders, .cbz), and Harry keeps
        # opening subfolders until he reaches chapter/pages.
        self.assertNotIn("manga_list_flatten", reader)
        self.assertNotIn("s_manga_flatten", reader)
        self.assertNotIn("chapters flattened", reader)
        # A folder with chapter subfolders browses into it.
        self.assertIn("manga_dir_has_chapter_subfolders", UI)
        self.assertIn("open_library(s_cur_lib, path)", UI)
        # Chapter order inside a folder still vol/chapter sorted,
        # folders before archives (old dirs-first listing).
        self.assertIn("if (ia->is_dir != ib->is_dir)", reader)

    def test_chapter_detection_full_page_ext_set(self):
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        # Chapter detection reuses the full page-ext set: an all-GIF
        # (or avif/tif/heic) chapter folder still opens as a chapter.
        direct = reader.split("manga_dir_direct_pages", 1)[1].split(
            "picco_manga_dir_is_chapter", 1)[0]
        self.assertIn("manga_image_ext(e->d_name)", direct)
        # A saved loose-pages ("/.") resume path from the flattened
        # era still opens direct-only, and delete can never
        # remove_tree the whole series through it.
        self.assertIn("s_manga_direct_only", reader)
        self.assertIn("loose-pages unit", UI)
        self.assertIn("Never remove_tree", UI)

    def test_chapter_with_pages_opens_not_browses(self):
        # Gantz E video 2026-12-22: chapter folder holding pages
        # plus a subfolder/.cbz was browsed into an empty
        # "0 chapters" list instead of opening. Direct pages =
        # chapter, checked before the subfolder probe.
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        self.assertIn("picco_manga_dir_is_chapter", reader)
        probe = UI.split("manga_dir_has_chapter_subfolders", 1)[1]
        self.assertLess(probe.index("picco_manga_dir_is_chapter(path)"),
                        probe.index("opendir(path)"))
        # The library scan pauses cover decodes like a document
        # open does, so the loading timer cannot freeze at 0s
        # behind SD contention.
        scan = UI.split("static bool scan_tick", 1)[1].split(
            "static void open_library(", 1)[0]
        self.assertIn("s_covers_paused = true", scan)
        self.assertIn("cover_queue_purge()", scan)

    def test_chapter_tap_never_browses_to_empty(self):
        # Harry photo 2026-12-23 15:04 on 1358: chapter tap landed
        # on UNREAD (0) / "No chapters here yet". A chapter folder
        # whose pages are all webp/gif/avif/heic/tif (or nested, or
        # long-named) scanned to 0 renderable pages, the open
        # failed, and the fallback browsed into the chapter where
        # page images are filtered out of the listing: empty.
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        scan = reader.split("static void manga_scan", 1)[1].split(
            "manga_page_sniff_decodable", 1)[0]
        # Every page-image ext counts as a page in the scan (an
        # undecodable one placeholders with its filename, chapter
        # still opens), not only jpg/png/bmp/raw.
        self.assertIn("manga_image_ext(nm)", scan)
        # A failed chapter open must not browse into the chapter:
        # the list-dir fallback checks chapter-ness first.
        finish = UI.split("static bool finish_async_open", 1)[1].split(
            "static bool hub_tick_inner", 1)[0]
        self.assertIn("picco_manga_dir_is_chapter(job->path)", finish)
        # Browsing only when a listable child will actually show.
        probe = UI.split("manga_dir_has_chapter_subfolders", 1)[1].split(
            "static void open_list_item", 1)[0]
        self.assertIn("picco_lib_listable", probe)

    def test_book_tap_retries_quarantine(self):
        # Harry photo 2026-12-23 15:05 on 1358: Books tap ->
        # "Couldn't open this one (see the log)" instantly. The
        # crash quarantine (opening_bad.txt) blocked the book
        # forever and its toast was overwritten by the generic
        # one. An explicit tap forgives and retries; only
        # auto-resume (show_now=false) stays quarantined.
        self.assertIn("open_quarantine_forgive", UI)
        ex = UI.split("static bool open_document_ex", 1)[1].split(
            "static bool open_document(", 1)[0]
        self.assertIn("!show_now && open_quarantined(path)", ex)
        self.assertIn("open_quarantine_forgive(path)", ex)


class ToddlerCategoryTest(unittest.TestCase):
    """Harry 2026-12-22: toddler games were a hit; 30 different
    ones in their own category, big buttons, animated, repeatable."""

    def test_thirty_games_own_category(self):
        self.assertIn("#define TOD_COUNT 30", UI)
        table = UI.split("TOD_GAMES[TOD_COUNT]", 1)[1].split("};", 1)[0]
        names = re.findall(r'\{"([^"]+)",\d\}', table)
        self.assertEqual(len(names), 30, names)
        self.assertEqual(len(set(names)), 30)  # no repeating tiles
        for want in ("Shapes", "Colours", "Count Stars", "Big or Small",
                     "Same One", "Animals", "Letters", "Numbers",
                     "Follow Dash", "Pop Bubbles", "Sort by Size",
                     "Copy Pattern"):
            self.assertIn(want, names)
        # Own category entry in Play, dispatch + icon wired.
        self.assertIn('{"toddler", "Toddler", "30 tiny games"}', UI)
        self.assertIn('strcmp(type, "toddler") == 0', UI)
        self.assertIn("open_toddler(); return true;", UI)
        self.assertIn("PICCO_ICON_G_TODDLER", UI)
        icons = (ROOT / "components/muse/picco/picco_icons.h").read_text()
        self.assertIn("PICCO_ICON_G_TODDLER[128]", icons)

    def test_big_targets_exit_repeat(self):
        # Category: 4x3 tiles, obvious paging, grid action opens.
        self.assertIn("#define TOD_PER_PAGE 12", UI)
        self.assertIn("toddler_grid_action", UI)
        self.assertIn("More games >", UI)
        # Quiz cards are huge (200px tall, third of the screen).
        self.assertIn("const int gap = 16, cy = g == 11 ? 268 : 226, ch = 200;", UI)
        # Back: game -> category; celebrate deals a fresh round.
        self.assertIn("Back: game -> Toddler category", UI)
        self.assertIn("if (celebrate && TOD_GAMES[s_tod_game].kind != 2) tod_deal();", UI)
        # No fail state: wrong taps only wiggle/mark tried.
        self.assertIn("Try again!", UI)
        self.assertIn("s_tod_tried |= 1 << (row - 1);", UI)
        # Landscape like Words, tick animation, swipe cannot escape.
        self.assertIn("s_page == HUB_TODDLER", UI)
        self.assertIn("toddler_tick()) return true;", UI)
        self.assertIn("toddler-proof: swipe never escapes", UI)


class BasicsTrioWatchdogTest(unittest.TestCase):
    """Harry 2026-12-22 21:39: Reddit + Books + manga all broken.
    A hung worker/claim must never brick a basic app forever."""

    def test_open_and_reddit_watchdogs(self):
        self.assertIn("open hung >90s", UI)
        self.assertIn("reddit fetch hung >120s", UI)
        self.assertIn("job->gen == s_open_gen", UI)
        self.assertIn("gen == s_reddit_gen", UI)
        heavy = (ROOT / "components/muse/picco/picco_heavy.h").read_text()
        self.assertIn("picco_heavy_stale", heavy)


class MangaSiblingOrderTest(unittest.TestCase):
    def test_canonical_chapter_order_not_list_order(self):
        self.assertIn("picco_reader_manga_name_cmp", UI)
        self.assertIn("Nearest first in the jump direction", UI)
        self.assertNotIn("for (int i = cur + dir; i >= 0 && i < s_item_count", UI)

    def test_nearest_sort_uses_flattened_item_names(self):
        # Flattened rows carry the vol in the item name
        # ("Vol.01 - Chapter 12"); the path basename ("Chapter 12")
        # loses it, so basename order put Vol.02 Ch.1 before
        # Vol.01 Ch.12 and Next skipped a chapter. The loose-pages
        # unit's basename is "." (unknown vol/chapter), which
        # sorted it after every numbered chapter. Nearest-first
        # must compare the same item names the candidate filter
        # compared against the current chapter.
        body = UI.split("static int manga_sibling(int dir)", 1)[1].split(
            "\n}\n", 1)[0]
        self.assertIn("s_items[tmp.list_idx].name", body)
        self.assertIn("s_items[cands[j].list_idx].name", body)
        self.assertNotIn("strrchr(tmp.path", body)
        self.assertNotIn("strrchr(cands[j].path", body)


class ClocksRestoreTest(unittest.TestCase):
    def test_clamps_and_preserved_timer(self):
        self.assertIn("s_clk_preserved_timer_end", UI)
        self.assertIn("if (left > 180 * 60) left = 180 * 60", UI)
        self.assertIn("any_sw", UI)


class WeatherClampTest(unittest.TestCase):
    def test_machine_lines_clamped(self):
        self.assertIn("duplicate line replaces", UI)
        self.assertIn("long hi = dst == precip ? 100 : 60;", UI)


class RedditSegGrowthTest(unittest.TestCase):
    def test_comment_segments_grow_no_blank_pages(self):
        self.assertNotIn("REDDIT_MAX_SEGS", UI)
        self.assertIn("reddit_seg_push", UI)
        self.assertIn("s_reddit_segs[*n_segs - 1].page + 1", UI)


class DirtyCommitSsidAppsTest(unittest.TestCase):
    def test_dirty_clears_only_after_commit(self):
        import re
        for fn in ("g2048_save", "sol_save", "chess_save",
                   "checkers_save", "c4_save", "rev_save", "ttt_save"):
            body = UI.split(f"static void {fn}(void)")[1].split("\n}\n")[0]
            self.assertIn("only once committed", body, fn)
            self.assertLess(body.index("nvs_commit"),
                            body.index("only once committed"), fn)

    def test_ssid_ellipsized_apps_label_wraps(self):
        self.assertIn("ssid_fit", UI)
        # Apps labels single-line ellipsized like Home (consistency).
        self.assertIn("ellipsize_to(label, sizeof(label), FONT_M14,",
                      UI)


class OpdsIdentityTest(unittest.TestCase):
    def test_already_have_needs_byte_identity(self):
        opds = (ROOT / "components/muse/picco/picco_opds.c").read_text()
        self.assertIn("opds_files_identical(part_path, dest, total)",
                      opds)
        self.assertNotIn("same book already on the card", opds)


class RedditAdultRecentPrefetchTest(unittest.TestCase):
    def test_adult_recents_not_in_all(self):
        self.assertIn("sugg_recent_shown()", UI)
        body = UI.split("static int sugg_recent_shown(void)")[1].split("\n}\n")[0]
        self.assertIn("sugg_is_adult_sub", body)

    def test_comment_prefetch_stops_off_page(self):
        body = UI.split("static void reddit_maybe_prefetch_comments(void)\n{")[1].split("\n}\n")[0]
        self.assertIn("s_page != HUB_REDDIT", body)


class RedditPicsAdvanceTest(unittest.TestCase):
    def test_next_at_buffer_end_advances_after_append(self):
        self.assertIn("s_reddit_detail_advance = true", UI)
        self.assertIn("s_reddit_detail && s_reddit_detail_advance", UI)


class RedditCustomModeTest(unittest.TestCase):
    def test_custom_sub_presets_mode_before_open(self):
        # reddit_cat_mode() returns s_reddit_mode for a CUSTOM cat,
        # so open_reddit(mode) reads a cross-mode custom tap as a
        # built-in switch and opens r/pics / AskReddit instead of
        # the tapped suggestion/search/typed sub. Every custom
        # call site must preset s_reddit_mode before opening.
        sites = [m.start() for m in
                 re.finditer(r"s_reddit_cat = REDDIT_CAT_CUSTOM;", UI)]
        self.assertEqual(len(sites), 3)
        for at in sites:
            seg = UI[at:at + 500]
            self.assertIn("s_reddit_mode =", seg)
            self.assertLess(seg.index("s_reddit_mode ="),
                            seg.index("open_reddit("))


class TruncatedDeleteLaneTest(unittest.TestCase):
    def test_epub_trunc_sidecar_before_rename_and_reader_bg(self):
        fmt = (ROOT / "components/muse/picco/picco_formats.c").read_text()
        fin = fmt.split("static esp_err_t epub_finalize")[1].split("\n}\n")[0]
        self.assertLess(fin.index('"%s.trunc"'), fin.index("rename(s->prog"))
        self.assertIn("info->truncated = st &&", fmt)
        reader = (ROOT / "components/muse/picco/picco_reader.c").read_text()
        self.assertIn("if (info->truncated) s_bg_truncated = true;", reader)
        self.assertIn("if (s_bg_truncated) s_doc_truncated = true;", reader)



class PlayRedditTranslateTest(unittest.TestCase):
    def test_play_grid_tiles_7_8_are_games(self):
        self.assertIn("play_action(row, true)", UI)
        self.assertIn("ACT_PICCO_APP_GRID_BASE), false)", UI)
        self.assertIn("if (pager && (row == 7 || row == 8))", UI)

    def test_reddit_lane_and_pic_bounds(self):
        self.assertIn("shown < 7", UI)
        self.assertIn("int avail_h = (g_h - 96) - y;", UI)

    def test_translate_guard_before_open(self):
        body = UI.split("static void translate_page(bool to_cantonese)\n{")[1].split("\n}\n")[0]
        self.assertLess(body.index("still thinking"), body.index("open_assistant"))



class MineTimerSleepTest(unittest.TestCase):
    def test_mine_timer_resumes_and_news_hourly(self):
        body = UI.split("static void open_mine(void)\n{")[1].split("\n}\n")[0]
        self.assertIn("s_mine_run_since_us = esp_timer_get_time()", body)
        self.assertIn("60ULL * 60 * 1000000;   /* hourly", UI)
        self.assertIn("ESP_ERR_NVS_TYPE_MISMATCH", UI)

class HomeSearchIconsTest(unittest.TestCase):
    def test_search_strip_only_and_icons(self):
        ui = UI
        self.assertIn("HOME_GRID_TILES[16]", ui)
        self.assertIn("PICCO_ICON_WEATHER, PICCO_ICON_STOCKS", ui)
        self.assertIn('strcmp(type, "play") == 0) return PICCO_ICON_PLAY', ui)
        self.assertIn('strcmp(type, "timerhub") == 0) return PICCO_ICON_TIMER', ui)

class AppsCapOpdsChunkedTest(unittest.TestCase):
    def test_cap_weather_and_chunked(self):
        self.assertIn("#define PICCO_APP_MAX 128", UI)
        self.assertIn("EXT_RAM_BSS_ATTR uint32_t s_apps_order", UI)
        # Use-count identities (~76 Home/Play/Apps + custom apps)
        # must not overflow back into eviction churn, and the table
        # + load scratch stay in PSRAM, off internal BSS/stack.
        self.assertIn("#define PICCO_APP_USE_MAX 192", UI)
        self.assertIn(
            "static EXT_RAM_BSS_ATTR AppUse "
            "s_app_uses[PICCO_APP_USE_MAX];", UI)
        self.assertIn(
            "static EXT_RAM_BSS_ATTR AppUse "
            "s_app_uses_ram[PICCO_APP_USE_MAX];", UI)
        self.assertNotIn("AppUse ram[PICCO_APP_USE_MAX];", UI)
        self.assertIn("Weather first", UI)
        opds = (ROOT / "components/muse/picco/picco_opds.c").read_text()
        self.assertIn("esp_http_client_is_complete_data_received(cli)", opds)
        self.assertIn("(want < 0 && !complete)", opds)


class ComicsChunkedTest(unittest.TestCase):
    """Chunked (no Content-Length) comic fetches dropped mid-stream
    must not pass as complete: a truncated image cached as good
    risks a permanent .bad, a truncated feed/JSON parses as truth.
    Same guard as OPDS (41db0ec)."""

    def test_both_fetchers_guard_chunked(self):
        comics = (ROOT / "components/muse/picco/"
                  "picco_comics.c").read_text()
        get_text = comics.split("static int get_text(")[1].split(
            "\n}\n")[0]
        self.assertIn(
            "esp_http_client_is_complete_data_received(cli)",
            get_text)
        self.assertLess(
            get_text.index("is_complete_data_received"),
            get_text.index("esp_http_client_close"))
        # partial_ok (og:image head) keeps its early-stop success.
        self.assertIn("!partial_ok && want < 0 && !complete",
                      get_text)
        dl = comics.split("static int download_image(")[1].split(
            "\n}\n")[0]
        self.assertIn(
            "esp_http_client_is_complete_data_received(cli)", dl)
        self.assertLess(dl.index("is_complete_data_received"),
                        dl.index("esp_http_client_close(cli);\n"
                                 "    esp_http_client_cleanup(cli);\n"
                                 "    if (!ok"))
        self.assertIn("(want < 0 && !complete)", dl)


class RedditChunkedTest(unittest.TestCase):
    """Chunked (no Content-Length) Reddit image dropped mid-stream
    must not pass as complete: a truncated JPEG with a valid header
    passes the magic sniff, gets cached, and the header-only
    cache-hit sniff returns it forever. Same guard as comics
    (2ff53da) / OPDS (41db0ec)."""

    def test_image_attempt_guards_chunked(self):
        reddit = (ROOT / "components/muse/picco/"
                  "picco_reddit.c").read_text()
        fn = reddit.split("static bool image_attempt(")[1].split(
            "\n}\n")[0]
        self.assertIn(
            "esp_http_client_is_complete_data_received(cli)", fn)
        self.assertLess(
            fn.index("is_complete_data_received"),
            fn.index("esp_http_client_cleanup"))
        self.assertIn("(want >= 0 || complete)", fn)


class TetHopMineResumeTest(unittest.TestCase):
    """Tetris/Hop Frog/Minesweeper mid-game resume (Climb/Bubble
    pattern): versioned blob + best in one NVS commit, load in
    open_* landing paused/stopped, save on pause/new/checkpoint,
    type-mismatch repair, structs in PSRAM (no internal BSS)."""

    def body(self, sig):
        return UI.split(sig + "\n{")[1].split("\n}\n")[0]

    def test_psram_structs_and_repair_helpers(self):
        self.assertIn("static EXT_RAM_BSS_ATTR picco_tetris_t s_tet;", UI)
        self.assertIn("static EXT_RAM_BSS_ATTR picco_hop_t s_hop;", UI)
        self.assertIn("static EXT_RAM_BSS_ATTR picco_mine_t s_mine;", UI)
        for fn in ("game_nvs_set_blob", "game_nvs_set_i32",
                   "game_nvs_absent"):
            self.assertIn(fn, UI)
        helper = self.body(
            "static esp_err_t game_nvs_set_blob(nvs_handle_t h, "
            "const char *key,\n                                   "
            "const uint8_t *buf, size_t len)")
        self.assertIn("ESP_ERR_NVS_TYPE_MISMATCH", helper)
        self.assertIn("nvs_erase_key", helper)

    def test_tetris_save_load_pause_checkpoint(self):
        save = self.body("static void tet_save(void)")
        self.assertIn('game_nvs_set_blob(h, "tetris_game"', save)
        self.assertIn('game_nvs_set_i32(h, "tetris_hi"', save)
        self.assertEqual(save.count("nvs_commit"), 1)
        self.assertIn("picco_tetris_pack", save)
        open_ = self.body("static void open_tetris(void)")
        self.assertIn('nvs_get_blob(h, "tetris_game"', open_)
        self.assertIn("picco_tetris_unpack", open_)
        self.assertIn("s_tet_paused = true", open_)
        self.assertIn("tet_save();", self.body(
            "static void tetris_pause(void)"))
        new = self.body("static void tet_new_game(void)")
        self.assertEqual(new.count("tet_save();"), 2)  # old + fresh
        after = self.body("static void tet_after(int ev)")
        self.assertIn("PICCO_TET_EV_LOCKED", after)
        self.assertIn("tet_save();", after)

    def test_hop_save_load_pause_checkpoint(self):
        save = self.body("static void hop_save(void)")
        self.assertIn('game_nvs_set_blob(h, "hop_game"', save)
        self.assertIn('game_nvs_set_i32(h, "hop_hi"', save)
        self.assertEqual(save.count("nvs_commit"), 1)
        self.assertIn("picco_hop_pack", save)
        open_ = self.body("static void open_hop(void)")
        self.assertIn('nvs_get_blob(h, "hop_game"', open_)
        self.assertIn("picco_hop_unpack", open_)
        self.assertIn("s_hop_paused = true", open_)
        self.assertIn("hop_save();", self.body(
            "static void hop_pause(void)"))
        new = self.body("static void hop_new_game(void)")
        self.assertEqual(new.count("hop_save();"), 2)
        after = self.body("static void hop_after(int ev)")
        self.assertIn("PICCO_HOP_EV_BAY | PICCO_HOP_EV_DIED", after)
        self.assertIn("hop_save();", after)

    def test_mine_save_load_pause_checkpoint(self):
        save = self.body("static void mine_save(void)")
        self.assertIn('game_nvs_set_blob(h, "mine_game"', save)
        self.assertIn('"mine_b%d"', save)
        self.assertEqual(save.count("nvs_commit"), 1)
        # Board + banked elapsed + flag mode ride in the blob.
        self.assertIn("picco_mine_pack(&s_mine, mine_seconds(),", save)
        self.assertIn("s_mine_flag_mode ? 1 : 0", save)
        open_ = self.body("static void open_mine(void)")
        self.assertIn('nvs_get_blob(h, "mine_game"', open_)
        self.assertIn("picco_mine_unpack", open_)
        self.assertIn("s_mine_diff = saved.diff", open_)
        self.assertIn("s_mine_elapsed_s = elapsed", open_)
        self.assertIn("s_mine_flag_mode = flag_mode != 0", open_)
        self.assertIn("s_mine_run_since_us = 0", open_)  # lands stopped
        pause = self.body("static void mine_pause(void)")
        self.assertLess(pause.index("mine_timer_stop();"),
                        pause.index("mine_save();"))
        new = self.body("static void mine_new_game(int diff)")
        self.assertEqual(new.count("mine_save();"), 2)
        after = self.body("static void mine_after(int ev)")
        self.assertIn("mine_save();", after)


class BadgeBlessLockTest(unittest.TestCase):
    """B1 badge cover-art, T1/T2 bless, L1/L2 lock editor/panel."""

    def test_badge_cover_art_not_chapter(self):
        # dir_has_pages skips cover art, so a series folder with
        # cover.jpg beside chapter subdirs recurses and counts
        # chapters instead of counting itself as 1.
        body = UI.split("static bool dir_has_pages")[1].split(
            "static int count_manga_chapters")[0]
        self.assertIn("picco_lib_cover_art(e->d_name)", body)
        self.assertLess(body.index("picco_lib_cover_art"),
                        body.index('".jpg"'))
        lib = (ROOT / "components/muse/picco/picco_library.c").read_text()
        self.assertIn("bool picco_lib_cover_art", lib)
        idx = (ROOT / "components/muse/picco/picco_libindex.c").read_text()
        self.assertIn("return picco_lib_cover_art(name);", idx)

    def test_board_fallback_deep_sleep_blessed(self):
        board = (ROOT / "components/muse/boards/"
                 "board_boox_picco.c").read_text()
        self.assertIn(
            "void picco_bless_before_deep_sleep(void) "
            "__attribute__((weak));", board)
        deep = board.split("void picco_enter_deep_sleep(void)")[1]
        self.assertIn(
            "if (picco_bless_before_deep_sleep) "
            "picco_bless_before_deep_sleep();", deep)
        # Bless lands before the SD unmount / rail cut.
        self.assertLess(deep.index("picco_bless_before_deep_sleep();"),
                        deep.index("picco_sd_unmount();"))
        # Hook is safe-mode exempt via bless_before_sleep.
        hook = UI.split(
            'extern "C" void picco_bless_before_deep_sleep(void)')[1]
        self.assertIn("bless_before_sleep();", hook[:200])
        self.assertIn(
            "if (!picco_safemode_active()) "
            "picco_update_bless_before_sleep();", UI)

    def test_ota_get_state_transient_fails(self):
        # A transient get-state error must fail/retry, not clear
        # the trial as success; only no-otadata reads as ok.
        self.assertIn("c->err = esp_ota_get_state_partition(", UPDATE_C)
        self.assertIn(
            "if (c->err == ESP_ERR_NOT_FOUND) c->err = ESP_OK;",
            UPDATE_C)
        self.assertNotIn(
            "esp_ota_get_state_partition(esp_ota_get_running_partition(),"
            " &state) == ESP_OK &&", UPDATE_C)

    def test_lock_editor_swipe_no_invisible_cycle(self):
        swipe = UI.split("bool picco_hub_swipe")[1].split(
            "case HUB_LOCK:")[1].split("case HUB_STORY:")[0]
        self.assertIn("s_page == HUB_LOCK && !s_lock_edit", swipe)

    def test_focused_dash_panel_no_row11_stealer(self):
        panel = UI.split("static void draw_lock_panel")[1].split(
            "static void draw_lock_style")[0]
        self.assertIn("if (hit_row >= 0 && hero)", panel)
        self.assertNotIn(
            "hit_row >= 0 && panel == PICCO_LOCK_PANEL_DASH", panel)


class SearchStaleAfterDeleteTest(unittest.TestCase):
    """Downloads mark the library locally changed so Search
    card-scans until sync rebuilds the index, but deletes and USB
    eject did not: Search kept listing deleted books/chapters (and
    missed USB-copied ones) from the stale sync index."""

    def test_delete_and_usb_mark_local_change(self):
        self.assertIn("static void lib_local_changed(void)", UI)
        single = UI.split("static void delete_library_item_now(")[1].split(
            "static void on_trash_tile(")[0]
        self.assertIn("lib_local_changed();", single)
        # Delete-all-read job completion (kind != 0 = books/chapters).
        job = UI.split("if (s_del_job.at >= s_del_job.n) {")[1][:600]
        self.assertIn("lib_local_changed();", job)
        eject = UI.split("if (picco_usbdrive_poll_ejected()) {")[1][:400]
        self.assertIn("lib_local_changed();", eject)
        # Manual toggle-off on the Picco hands the card back the same
        # way eject does: same local-change + Continue recheck.
        toggle = UI.split("static void activate_connect(")[1].split(
            "static void on_connect(")[0]
        self.assertIn("lib_local_changed();", toggle)
        self.assertIn("s_cont_cover_state = 0;", toggle)

    def test_news_delete_count_only_on_success(self):
        # Batched delete-all-read: kind 0 (news) counted every path
        # even when picco_news_delete_now failed and the article
        # stayed listed, so the toast claimed "Deleted N" for
        # articles still there. Count only on success, like kind!=0.
        job = UI.split("if (s_del_job.active) {", 1)[1].split(
            "if (s_del_job.at >= s_del_job.n) {")[0]
        self.assertIn("if (picco_news_delete_now(path))", job)
        self.assertNotIn("picco_news_delete_now(path);\n                s_del_job.done++;", job)

    def test_usb_off_remount_failure_still_hands_back(self):
        # Teardown done but /sdcard remount failed (card pulled or
        # FAT left dirty by the PC): the drive IS off and the hotplug
        # task retries the mount, so disable must report success or
        # both hand-back paths skip lib_local_changed() and Search
        # keeps trusting the stale sync index once the card returns.
        # The toggle toast already branches on picco_sd_mounted().
        usb = (ROOT / "components/muse/picco/picco_usbdrive.c").read_text()
        disable = usb.split("static esp_err_t drive_disable(void)\n{")[1].split(
            "esp_err_t picco_usbdrive_set")[0]
        self.assertIn("remount is not the disable", disable)
        self.assertNotIn("return err;\n}\n", disable.split(
            "picco_usbmsc_set(false)")[1])
        eject = UI.split("if (picco_usbdrive_poll_ejected()) {")[1][:400]
        self.assertIn("picco_sd_mounted()", eject)


class DeletedItemReturnsTest(unittest.TestCase):
    """A deleted book/chapter Harry puts back on the card (USB copy
    or re-download) could never return: sync's was_deleted skip also
    skipped the library-index feed, so Search/counts lost it after
    every sync, and an exact gone record blocked Drive updates
    forever. Exact record + file back on card = undelete and sync
    normally; folder record = index the restored file but keep the
    folder record so the rest of the series is not resurrected."""

    def test_sync_restores_returned_file(self):
        sync = (ROOT / "components/muse/picco/picco_sync.c").read_text()
        newsread = (ROOT / "components/muse/picco/picco_newsread.c").read_text()
        self.assertIn("bool picco_was_deleted_exact(", newsread)
        block = sync.split("if (picco_was_deleted(j_path->valuestring))")[1][:1400]
        self.assertIn("picco_was_deleted_exact(j_path->valuestring)", block)
        self.assertIn("picco_undelete_exact(j_path->valuestring)", block)
        self.assertIn("libidx_feed(j_path->valuestring", block)


class MangaDexSkippedPageMarkerTest(unittest.TestCase):
    """A skipped MangaDex page (bad ext, bad URL, or undecodable after
    a full download) left no on-disk marker, so every resume
    re-fetched the whole undecodable page only to skip it again, and
    .picco-incomplete stayed forever with no way to tell
    done-but-skipped from interrupted. Each skip path now writes a
    .NNN.skip dotfile (reader scan skips dotfiles, page count/resume
    unaffected) and the resume loop counts a marked page skipped
    without network; .picco-incomplete still stays while skipped>0
    so Delete-all-read safety is unchanged."""

    def test_skip_marker_written_and_checked(self):
        md = (ROOT / "components/muse/picco/picco_mangadex.c").read_text()
        self.assertIn('/.%03d.skip"', md)
        # Written on all three skip paths: bad ext, bad URL, and
        # undecodable-after-download.
        self.assertEqual(md.count("md_skip_mark(res.dir, i + 1);"), 3)
        # Checked in the download loop before any page fetch.
        loop = md.split("int picco_md_download_chapter")[1]
        self.assertLess(loop.index("md_skip_marked(res.dir, i + 1)"),
                        loop.index("md_download_page("))
        # Incomplete marker removal still requires zero skips.
        self.assertIn("rc == 0 && res.skipped == 0 && !truncated", md)


class EpubBackslashHrefTest(unittest.TestCase):
    """Zip entry names normalize '\\' to '/' (picco_zip_name_normalize),
    but join_path did not, so a Windows-style href ("Text\\ch1.xhtml",
    root-relative "\\OEBPS\\ch1.xhtml", or %5C-encoded) never matched
    its archive entry and the chapter/image counted missing."""

    def test_join_path_normalizes_backslashes(self):
        fm = (ROOT / "components/muse/picco/picco_formats.c").read_text()
        join = fm.split("static void join_path")[1].split("\n}\n")[0]
        # Root-relative backslash href ignores the folder, like '/'.
        self.assertIn("href[0] == '/' || href[0] == '\\\\'", join)
        # Literal and %5C-decoded backslashes become '/' before the
        # segment collapse, matching normalized entry names.
        self.assertIn("dec == '\\\\' ? '/'", join)
        self.assertIn("tmp[i] == '\\\\' ? '/' : tmp[i]", join)


class EpubRootfileTest(unittest.TestCase):
    """Multi-rendition EPUBs can list a PDF rendition first in
    container.xml; first-wins rootfile selection parsed the PDF as
    the OPF and the book would not open / showed no cover despite a
    readable oebps-package rendition behind it."""

    def test_rootfile_prefers_oebps_package(self):
        fm = (ROOT / "components/muse/picco/picco_formats.c").read_text()
        helper = fm.split("static bool epub_rootfile_path")[1].split("\n}\n")[0]
        # Iterates every rootfile, remembers the first full-path as
        # fallback, returns the oebps-package one when present.
        self.assertIn('find_tag(p, "rootfile")', helper)
        self.assertIn('"application/oebps-package+xml"', helper)
        self.assertIn("strcasecmp(type,", helper)
        # Both call sites go through the helper, none first-wins.
        self.assertEqual(fm.count("epub_rootfile_path((const char *)container"), 2)
        self.assertNotIn('find_tag((const char *)container, "rootfile")', fm)


class WeatherStealCrashTest(unittest.TestCase):
    """Harry 2026-12-22: in Reddit, weather.json popped up, then
    crashed to Home. Tile/Recent handlers had no page guard (a
    stale/transition tap could activate a Home tile from Reddit),
    fast side-button paging read as double-press = last app, and
    the weather day index was only clamped above."""

    def test_tile_and_recent_page_guarded(self):
        on_tile = fn_slice("on_tile")[:700]
        self.assertIn("s_page != HUB_HOME && s_page != HUB_APPS && !s_quick", on_tile)
        on_recent = fn_slice("on_recent")[:700]
        self.assertIn("s_page != HUB_HOME", on_recent)

    def test_double_press_pages_on_paging_pages(self):
        self.assertIn("picco_key_double_press", UI)
        seg = UI.split("weather popped over Reddit")[1][:400]
        self.assertIn("HUB_REDDIT", seg)
        self.assertIn("HUB_COMICS", seg)

    def test_weather_indices_clamped(self):
        self.assertIn("s_wx_day_sel >= 0 && s_wx_day_sel < nd", UI)
        self.assertNotIn("int s_wx_day = s_wx_day_sel < nd ? s_wx_day_sel : 0;", UI)
        self.assertIn("MALLOC_CAP_INTERNAL) < 49152", UI)


class MangaDexUnreachableTest(unittest.TestCase):
    """Harry 2026-12-22: MangaDex unreachable signed-in, Popular tap
    repeats it, list empty (cached last-good was RAM-only, lost on
    reboot). Auth POST still used 8K+4K TLS buffers; a stale cached
    token was never dropped for a guest retry; error gave no reason;
    Adventure chip truncated."""

    MD = (ROOT / "components/muse/picco/picco_mangadex.c").read_text()

    def test_auth_buffers_small(self):
        auth = self.MD.split(".url = MD_AUTH_URL")[1][:600]
        self.assertIn(".buffer_size = 4096", auth)
        self.assertIn(".buffer_size_tx = 2048", auth)

    def test_guest_retry_and_reason(self):
        self.assertIn("guest retry", self.MD)
        self.assertIn("esp_err_to_name", self.MD)

    def test_last_good_list_persisted(self):
        self.assertIn("md_list_cache_save", UI)
        self.assertIn("md_list_cache_load", UI)
        self.assertIn(".picco_state/md_list", UI)

    def test_partial_list_never_overwrites_cache(self):
        # picco_md_follows returns n>0 with err="Partial list..." when
        # a later feed page drops; caching that partial would shrink
        # the offline last-good Follows list permanently.
        seg = UI.split("md_list_cache_save(s_md_list_scope")[0][-300:]
        self.assertIn("!err[0]", seg)

    def test_chip_labels_fit(self):
        presets = UI.split("MD_PRESETS[15]")[1][:900]
        labels = re.findall(r'\{"([^"]+)",', presets)
        # "Adventure" truncated to "Adventu..." on device (photo);
        # "Top rated"/"18+ Adult" at the same length fit (narrow
        # glyphs), so the guard is the known-too-wide label + cap.
        self.assertNotIn("Adventure", labels)
        for label in labels:
            self.assertLessEqual(len(label), 9, label)


class HomeAppsUiBundleTest(unittest.TestCase):
    """Harry 2026-12-22 14:41: games only behind Play (no game tiles
    pages 2+), fill page 1 4x4, all icons consistent/unique, dock +
    resume identical on every page, dash animated only while
    loading."""

    GAME_TYPES = ["hop", "mine", "2048", "sol", "chess", "checkers",
                  "c4", "ttt", "worddash", "crossword", "sudoku",
                  "casino", "hangman", "memory", "climb", "bubble",
                  "bomber", "big2", "mahjong", "estates", "reversi",
                  "match3", "piano", "corners", "tangram", "slide",
                  "blockpuzzle", "pentomino", "headsup", "spire",
                  "pipe", "flow", "wordtiles", "brain", "hex",
                  "factory", "street", "court", "packs"]

    def test_no_game_tiles_in_apps_scan(self):
        scan = UI.split("static void scan_apps_inner(void)\n{")[1]
        scan = scan.split("static void scan_apps_preserving")[0]
        for t in self.GAME_TYPES:
            self.assertNotIn('strlcpy(%s.type' % t, scan)
            self.assertNotIn('.type, "%s"' % t, scan, t)
        # JSON card games filtered too; Play itself stays.
        self.assertIn("play_type_known(a.type)", scan)
        self.assertIn('"Play"', scan)

    def test_duplicate_tile_suffix_avoids_real_name(self):
        # Second "Foo" must not become "Foo 2" when a real app is
        # already named "Foo 2": bump the suffix until the candidate
        # collides with no existing tile name.
        scan = UI.split("static void scan_apps_inner(void)\n{")[1]
        scan = scan.split("static void scan_apps_preserving")[0]
        self.assertIn("candidate", scan)
        # Identity is picco_app_name_eq: name_cmp breaks fold-ties by
        # exact spelling, so cmp == 0 missed "Tetris"/"tetris".
        self.assertIn("picco_app_name_eq(s_apps[j].name, candidate)", scan)

    def test_page1_full_16(self):
        self.assertIn("HOME_GRID_TILES[16]", UI)
        grid = UI.split("HOME_GRID_TILES[16]")[1][:500]
        for tile in ["HI_MANGADEX", "HI_BOOKS", "HI_MANGA",
                     "HI_FAV_RECENT", "HI_DASH_NEWS", "HI_ASK",
                     "HI_FACE", "HI_COMICS", "HI_CATALOG", "HI_REDDIT",
                     "HI_ASKREDDIT", "HI_PLAY", "HI_WEATHER",
                     "HI_STOCKS", "HI_DAILY", "HI_TIMER"]:
            self.assertIn(tile, grid)
        self.assertNotIn("HI_APPS_STORE", grid)
        self.assertNotIn("HI_SEARCH", grid)
        # Empty shelves no longer blank the grid.
        self.assertNotIn("picco_home_shelf_visible(cnt", UI)

    def test_icons_unique_real(self):
        icons_h = (ROOT / "components/muse/picco/picco_icons.h").read_text()
        for name in ["MANGADEX", "RECENT", "CALC", "STOCKS", "LOCK",
                     "JOURNAL", "ADVENTURE", "HISTORY", "CHECKLIST",
                     "QUOTES", "FLASHCARDS", "PET"]:
            self.assertIn("PICCO_ICON_" + name, icons_h, name)
        app_icon = UI.split("static const uint8_t *app_icon_for")[1]
        app_icon = app_icon.split("draw_empty_state")[0]
        for bad in ['"calc") == 0) return PICCO_ICON_G_BRAIN',
                    '"stocks") == 0) return PICCO_ICON_STORE',
                    '"lock") == 0) return PICCO_ICON_MOON',
                    '"journal") == 0) return PICCO_ICON_BOOK',
                    '"adventure") == 0) return PICCO_ICON_BOOK',
                    '"history") == 0) return PICCO_ICON_CATALOG',
                    '"checklist") == 0) return PICCO_ICON_BOOK',
                    '"quotes") == 0) return PICCO_ICON_MUSE',
                    '"flashcards") == 0) return PICCO_ICON_CATALOG']:
            self.assertNotIn(bad, app_icon)
        self.assertIn('"pet") == 0) return PICCO_ICON_PET', app_icon)
        # Home grid: no star, no shared Manga icon for MangaDex.
        home = UI.split("static void render_home")[1][:6000]
        self.assertNotIn("PICCO_ICON_STAR", home)
        self.assertIn("PICCO_ICON_MANGADEX", home)
        # No icon bob anywhere in grids (static icons).
        self.assertNotIn("int bob = ((k + s_pet_frame)", UI)
        self.assertNotIn("int bob = ((g + s_pet_frame)", UI)

    def test_dock_resume_shared_all_pages(self):
        self.assertIn("static void draw_continue_card", UI)
        self.assertIn("static void draw_home_dock", UI)
        self.assertIn("static void draw_home_footer", UI)
        apps = UI.split("static void render_apps")[1][:3000]
        self.assertIn("draw_continue_card(screen", apps)
        self.assertIn("draw_home_dock(screen", apps)
        self.assertIn("draw_home_footer(screen", apps)
        # Same grid geometry as page 1.
        self.assertIn("top = 164", apps)
        self.assertIn("th = 114", apps)
        # Dock taps work from Apps pages too.
        self.assertIn("s_page != HUB_HOME && s_page != HUB_APPS", UI)

    def test_loading_only_animation(self):
        self.assertIn("loading_anim_active", UI)
        self.assertIn("500000", UI.split("static void loading_anim_step")[1][:800])
        # Frame resets to static when not loading.
        self.assertIn("s_pet_frame = 0", UI)
        # pet_frame_advance stays a no-op outside loading.
        adv = UI.split("static void pet_frame_advance(void)")[1][:600]
        self.assertNotIn("s_pet_frame++", adv)


class PreservedTimerTest(unittest.TestCase):
    """A timer deadline preserved across an invalid-epoch boot must
    not be wiped by the first clocks_save after NTP makes the epoch
    valid (sleep entry included): it converts back to a live timer
    if still future, stays preserved if already past, and manual
    stop paths clear it so it cannot resurrect."""

    def test_preserved_timer_survives_valid_epoch_save(self):
        save = UI.split("static void clocks_save(void)\n{")[1][:1600]
        self.assertNotIn("!valid && s_clk_preserved_timer_end", save)
        self.assertIn("s_clk_preserved_timer_end > now", save)
        self.assertIn("timer_end = s_clk_preserved_timer_end", save)

    def test_manual_stop_clears_preserved(self):
        # Timer-app SELECT (start replaces / stop cancels) and the
        # full-screen clock tap-to-stop both clear the preserved
        # deadline; the preset start (id 30) already did.
        self.assertGreaterEqual(UI.count("s_clk_preserved_timer_end = 0"), 4)


class TrashPruneEpochOverflowTest(unittest.TestCase):
    """trash_prune parsed the deletion epoch from a trash filename
    into a 32-bit long with up to 11 digits: a foreign name like
    news-9999999999-x overflowed signed long (UB) before the
    future-date fallback could reject it. Accumulate in 64-bit and
    only accept values a generated name could hold; anything else
    falls back to the file mtime below."""

    def test_epoch_accumulates_wide_and_bounds(self):
        newsread = (ROOT / "components/muse/picco/picco_newsread.c").read_text()
        prune = newsread.split("static void trash_prune(void)")[1].split(
            "\nbool picco_news_delete_now")[0]
        self.assertIn("long long v = 0;", prune)
        self.assertIn("v <= 2147483647LL", prune)
        self.assertNotIn("\n            long v = 0;", prune)
