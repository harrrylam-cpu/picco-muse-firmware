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

"""Constant UI testing for the Picco hub (picco_ui.cpp), slice 1.

picco_ui.cpp is a 4.8k-line TU wired to ESP-IDF, FreeRTOS, NVS, Wi-Fi and
every picco_* subsystem, so it does not compile on host today (the
muse_eink tests get away with it by extracting sections). Until the hub
grows a fakeable seam, this test parses the layout constants, labels,
action ids and shortcut mapping straight out of picco_ui.cpp and asserts
the geometry Harry sees: 4x4 Home grid in bounds with no overlaps, hit
targets >= 44 px, labels fit their tiles, badges inside tiles, Today
two-lane columns disjoint with a Delete-all-read lane button, manga
footer slider/buttons in bounds, and every side-button shortcut toasting
its name. If a constant moves, the parse fails loudly instead of the
test silently passing on stale numbers.

Run: python3 -m unittest tests.test_picco_ui_layout  (from esp32/)
Mock render: python3 tests/test_picco_ui_layout.py --render out.png
"""

import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UI = (ROOT / "components/muse/picco/picco_ui.cpp").read_text()

W, H = 480, 800          # Picco panel
MIN_HIT = 44             # smallest acceptable touch target, px
# FONT_M14 is a 14 px Montserrat subset; ~8.5 px average advance is a
# deliberately pessimistic upper bound for label-fit checks.
CHAR_W_M14 = 8.5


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
        self.assertLessEqual(tiles[-1][1] + th, 630)

    def test_labels_fit_tiles(self):
        _, _, _, tw, _, _ = home_grid()
        labels = home_labels()
        # Continue + 16 grid apps + Connect.
        self.assertEqual(len(labels), 18, labels)
        for label in labels[1:17]:
            self.assertLessEqual(len(label) * CHAR_W_M14, tw - 8,
                                 f"label {label!r} too wide for {tw}px tile")
        for want in ("Today", "Books", "Manga", "Recent", "Favorites",
                     "Search", "Comics", "Store", "Dash"):
            self.assertIn(want, labels)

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
        bases = dict(re.findall(r"(ACT_PICCO_\w+) = (\d+)", UI))
        self.assertIn("ACT_PICCO_TILE_BASE", bases)
        tile_base = int(bases["ACT_PICCO_TILE_BASE"])
        # 18 home items must not collide with the next action block.
        others = sorted(int(v) for k, v in bases.items()
                        if k != "ACT_PICCO_TILE_BASE" and int(v) > tile_base)
        self.assertGreaterEqual(others[0] - tile_base, 18)
        grab(r"for \(int i = 0; i < HI_COUNT; \+\+i\) app\.on\(\(freeink::ui::ActionId\)"
             r"\(ACT_PICCO_TILE_BASE \+ i\), on_tile\)", "tile handler registration")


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
        grab(r'"Delete all read", ACT_PICCO_NEWS_CLEAR_READ', "delete-all-read button")
        grab(r'"UNREAD  %d"', "unread header")
        grab(r'"READ  %d"', "read header")


class MangaFooterTest(unittest.TestCase):
    def test_footer_geometry(self):
        bar_y = H - 64
        grab(r"const int bar_y = g_h - 64;", "footer bar")
        prev = (8, bar_y + 6, 56, 52)
        nxt = (W - 64, bar_y + 6, 56, 52)
        for r in (prev, nxt):
            self.assertGreaterEqual(r[2], MIN_HIT)
            self.assertGreaterEqual(r[3], MIN_HIT)
            self.assertLessEqual(r[0] + r[2], W)
            self.assertLessEqual(r[1] + r[3], H)
        sx, sw = 76, W - 152
        self.assertFalse(overlaps(prev, (sx, bar_y, sw, 64)))
        self.assertFalse(overlaps(nxt, (sx, bar_y, sw, 64)))
        # 40 slider steps cover the track without gaps.
        grab(r"for \(int i = 0; i < 40; \+\+i\)", "slider steps")
        step_w = sw // 40 + 1
        self.assertGreaterEqual(40 * step_w, sw)


class ShortcutTest(unittest.TestCase):
    def test_mapping_and_tooltips(self):
        # Side buttons = shortcuts only; every press toasts its name.
        for key, toast in (("PICCO_KEY_UP", "Home"),
                           ("PICCO_KEY_PREV_CHAPTER", "Favorites"),
                           ("PICCO_KEY_DOWN", "Recent"),
                           ("PICCO_KEY_NEXT_CHAPTER", "Continue")):
            grab(rf"case {key}: toast\(\"{toast}\"\);", f"shortcut {key}->{toast}")
        grab(r'toast\("Search"\);\s*\n\s*open_keyboard\(KB_LIBRARY_SEARCH',
             "double-press Search tooltip")
        # Double-press window exists so Home/Recent don't fire first.
        grab(r"now - s_pending_at_us < 450000", "double-press window")
        # Footer hint on Home documents the mapping.
        grab(r"Side: Home / Recent - hold: Favorites / Continue", "home shortcut hint")

    def test_taps_still_turn_pages(self):
        # Shortcut layer must not swallow reader tap zones: apply_key is
        # still the page-turn path and handle_key only intercepts side keys.
        grab(r"apply_key\(key\);   /\* Select/Home unchanged \*/", "apply_key fallthrough")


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
    hint = "Side: Home / Recent - hold: Favorites / Continue"
    d.text((W // 2 - len(hint) * 3, H - 36), hint, fill=90)
    img.save(path)
    return path


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--render":
        print(render_home_png(sys.argv[2]))
    else:
        unittest.main()
