#!/usr/bin/env python3
"""Maintain versions.json for the rolling picco-latest release.

The on-device Updates page reads versions.json (newest first, at most
PICCO_UPDATE_VERSIONS_MAX=8 entries) to offer revert/pin to older builds.
Each entry must satisfy the firmware's manifest_ok(): board "boox-picco",
64-char sha256, 0 < size <= 7 MiB, https://github.com/ URL.

Usage (from picco-release.yml, rolling branch builds only):
  picco_versions.py --version V --sha256 SHA --size N --repo OWNER/REPO \
      [--old versions.json] [--seed-latest latest.json --seed-bin old.bin] \
      --out dist/versions.json --prune-out prune.txt --seed-asset-out seed.txt

--old is the currently published versions.json; a malformed file aborts
(nonzero exit) so history is never silently wiped. When there is no --old
yet (first run), --seed-latest/--seed-bin describe the build currently in
picco-firmware.bin: if its sha256 matches latest.json it is kept as the
second entry under a versioned asset name (written to --seed-asset-out,
empty when no seed) so revert works from day one. Seeding is best-effort:
any mismatch just skips the seed.

--prune-out lists versioned asset names that fell off the cap, one per
line, for the workflow to delete AFTER the new versions.json is uploaded.
"""

import argparse
import hashlib
import json
import os
import re
import sys

MAX_ENTRIES = 8
MAX_IMAGE_BYTES = 7 * 1024 * 1024
ASSET_RE = re.compile(r"^picco-firmware-[0-9a-f]{7}\.bin$")


def asset_for(version):
    """picco-firmware-<sha7>.bin from 2026-12-18-951+<sha7> (or old
    0.0.0-dev.<sha7>), else None."""
    suffix = version.rsplit("+", 1)[-1] if "+" in version else version.rsplit(".", 1)[-1]
    name = "picco-firmware-%s.bin" % suffix
    return name if ASSET_RE.match(name) else None


def entry_ok(e):
    return (
        isinstance(e, dict)
        and isinstance(e.get("version"), str)
        and isinstance(e.get("url"), str)
        and e["url"].startswith("https://github.com/")
        and isinstance(e.get("sha256"), str)
        and len(e["sha256"]) == 64
        and isinstance(e.get("size"), int)
        and 0 < e["size"] <= MAX_IMAGE_BYTES
        and e.get("board") == "boox-picco"
    )


def clean(e):
    out = {k: e[k] for k in ("version", "url", "sha256", "size", "board")}
    for k in ("name", "commit"):
        if isinstance(e.get(k), str) and e[k]:
            out[k] = e[k]
    return out


def seed_entry(args):
    """Entry for the previously published build, or (None, '')."""
    if not args.seed_latest or not os.path.exists(args.seed_latest):
        return None, ""
    try:
        with open(args.seed_latest) as f:
            old = json.load(f)
    except (OSError, ValueError) as exc:
        print("seed: cannot read %s (%s); skipping" % (args.seed_latest, exc))
        return None, ""
    if not entry_ok(old) or old["version"] == args.version:
        print("seed: latest.json not a distinct valid build; skipping")
        return None, ""
    asset = asset_for(old["version"])
    if not asset:
        print("seed: version %r has no sha7 suffix; skipping" % old["version"])
        return None, ""
    if not args.seed_bin or not os.path.exists(args.seed_bin):
        print("seed: previous binary not downloaded; skipping")
        return None, ""
    h = hashlib.sha256()
    with open(args.seed_bin, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    if h.hexdigest() != old["sha256"] or os.path.getsize(args.seed_bin) != old["size"]:
        print("seed: previous binary does not match latest.json; skipping")
        return None, ""
    e = clean(old)
    e["url"] = "https://github.com/%s/releases/download/picco-latest/%s" % (
        args.repo, asset)
    return e, asset


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--version", required=True)
    p.add_argument("--name", default="")
    p.add_argument("--commit", default="")
    p.add_argument("--sha256", required=True)
    p.add_argument("--size", required=True, type=int)
    p.add_argument("--repo", required=True)
    p.add_argument("--old")
    p.add_argument("--seed-latest")
    p.add_argument("--seed-bin")
    p.add_argument("--out", required=True)
    p.add_argument("--prune-out", required=True)
    p.add_argument("--seed-asset-out", required=True)
    args = p.parse_args()

    asset = asset_for(args.version)
    if not asset:
        sys.exit("version %r has no sha7 suffix; cannot name asset" % args.version)
    new = {
        "version": args.version,
        "name": args.name or args.version.split("+")[0],
        "commit": args.commit or (args.version.rsplit("+", 1)[-1] if "+" in args.version else ""),
        "url": "https://github.com/%s/releases/download/picco-latest/%s"
               % (args.repo, asset),
        "sha256": args.sha256,
        "size": args.size,
        "board": "boox-picco",
    }
    if not entry_ok(new):
        sys.exit("new entry fails manifest rules: %r" % new)

    entries = []
    seed_asset = ""
    if args.old and os.path.exists(args.old):
        # A present-but-unreadable history must abort the publish, not wipe it.
        try:
            with open(args.old) as f:
                old = json.load(f)
        except (OSError, ValueError) as exc:
            sys.exit("old versions.json unreadable (%s); aborting publish" % exc)
        if not isinstance(old, list):
            sys.exit("old versions.json is not a list; aborting publish")
        entries = [clean(e) for e in old if entry_ok(e)]
    else:
        seed, seed_asset = seed_entry(args)
        if seed:
            entries = [seed]

    # Newest first; a CI rerun of the same commit replaces its own entry.
    # The version embeds the build time, so a rerun's version differs
    # while its asset name (keyed by commit sha) is the same: dedupe by
    # asset, not exact version, or the stale duplicate stays in the list
    # pointing at the overwritten asset with the old sha256/size (an
    # install of it fails CRC) and wastes a slot a real older build
    # could hold. Same for duplicates already in the old history.
    seen = {asset}
    deduped = []
    for e in entries:
        key = asset_for(e["version"]) or e["version"]
        if key in seen or e["version"] == args.version:
            continue
        seen.add(key)
        deduped.append(e)
    entries = [new] + deduped
    kept, dropped = entries[:MAX_ENTRIES], entries[MAX_ENTRIES:]

    kept_assets = {e["url"].rsplit("/", 1)[-1] for e in kept}
    prune = []
    for e in dropped:
        name = e["url"].rsplit("/", 1)[-1]
        # Never prune an asset a kept entry still points at (a
        # duplicate deeper in the history shares the kept asset).
        if ASSET_RE.match(name) and name not in kept_assets and name not in prune:
            prune.append(name)

    with open(args.out, "w") as f:
        json.dump(kept, f, indent=2)
        f.write("\n")
    with open(args.prune_out, "w") as f:
        for name in prune:
            f.write(name + "\n")
    with open(args.seed_asset_out, "w") as f:
        if seed_asset:
            f.write(seed_asset + "\n")
    print("versions.json: %d entries, newest %s, prune %s, seed %s"
          % (len(kept), args.version, prune or "-", seed_asset or "-"))


if __name__ == "__main__":
    main()
