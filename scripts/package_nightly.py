#!/usr/bin/env python3
"""Package Project+ Training Mode Mod (P+TMM) nightly pre-release assets.

Builds all three release files in --out using only the Python standard library
plus scripts/fatimage.py and scripts/sd-extract.py:

  1. TrainingMode-<tag>-Packed-SD.zip
       Patched Project+ v3.2.1 sd.raw, Launcher/Project+ Offline Launcher.dol,
       Brawlback game.json, README.txt, LICENSE, CREDITS.md, THIRD_PARTY_NOTICES.md
  2. TrainingMode-<tag>-SD-card-files.zip
       Project+/pf/plugins/TrainingMode.rel, TrainingMode-Brawlback-config.json,
       README.txt, LICENSE, CREDITS.md, THIRD_PARTY_NOTICES.md
  3. TrainingMode.rel
       Standalone TELEMETRY=0 plugin binary

Also writes checksums.sha256 and release-notes.md into --out.
"""
import argparse
import datetime
import hashlib
import importlib.util
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

sys.dont_write_bytecode = True

SCRIPTS_DIR = Path(__file__).resolve().parent
DEFAULT_REPO = SCRIPTS_DIR.parent


def _load_local_module(name, filename):
    spec = importlib.util.spec_from_file_location(name, str(SCRIPTS_DIR / filename))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


fatimage = _load_local_module("fatimage", "fatimage.py")
sd_extract = fatimage.sd_extract
write_version_mark = _load_local_module("write_version_mark", "write_version_mark.py")

OFFLINE_LAUNCHER_ARC = "Launcher/Project+ Offline Launcher.dol"
OFFLINE_LAUNCHER_SIZE = 354624
OFFLINE_LAUNCHER_SHA256 = "db143a7592a7233664af19492074f560df1f5c2f21fb3fae3c19ab5702377205"
PLUGIN_FAT_PATH = "/Project+/pf/plugins/TrainingMode.rel"
BRAWLBACK_CONFIG_NAME = "TrainingMode-Brawlback-config.json"
MAX_ZIP_BYTES = 2 * 1024 * 1024 * 1024
ZIP_DATE = (2026, 1, 1, 0, 0, 0)
MAX_COMMIT_BULLETS = 40

BRAWLBACK_KNOWN_GOOD_HASHES = [
    "d18726e6dfdc8bdbdad540b561051087",
    "d8560b021835c9234c28be7ff9bcaaeb",
    "5052e2e15f22772ab6ce4fd078221e96",
    "52ce7160ced2505ad5e397477d0ea4fe",
    "9f677c78eacb7e9b8617ab358082be32",
    "1c4d6175e3cbb2614bd805d32aea7311",
]

TAG_RE = re.compile(r"^[A-Za-z0-9._-]+$")
PREV_TAG_RE = re.compile(r"^[A-Za-z0-9._/-]+$")
COMMIT_RE = re.compile(r"^[0-9a-fA-F]{7,40}$")
PLACEHOLDER_RE = re.compile(r"\{[a-z_]+\}")


PACKED_SD_README = """Project+ Training Mode Mod (P+TMM), {tag} ({version_mark})
=======================================================================

This archive contains a ready-made Project+ v3.2.1 sd.raw with Training Mode
already installed, Launcher/Project+ Offline Launcher.dol for Brawl Online, and
a Brawlback game.json config. It works on Windows, macOS, and Linux.

This is an automated development build from {ref_label} ({commit_short}) and
may contain work-in-progress changes.


Brawl Online (v0.2.47+)
-----------------------

Adding P+TMM on the Games tab keeps your normal Project+ netplay card and save
untouched, and saves your settings automatically.

1. Unzip TrainingMode-{tag}-Packed-SD.zip anywhere you will not delete it (like
   Documents or Desktop).
2. In Brawl Online, click Games (left side), then click Add mod folder
   (bottom-right).
3. Pick the folder you just unzipped and click Add.
4. To play: right-click the new entry in the right-hand games list and click
   Play offline (left-clicking opens the room screen, so do not click Create
   room. Ignore the Cobalt icon if it shows one - it still opens Training Mode).

To play normal Project+ netplay again, return to Play as usual.


Brawlback
---------

Do not replace your Fresh Project+ SD card under Brawlback Settings -> Game
Files. Importing this zip keeps your regular Project+ rollback setup untouched.

1. Keep TrainingMode-{tag}-Packed-SD.zip zipped (do not unzip it).
2. Open Brawlback Settings -> Configs and drag the .zip right onto the window.
3. To play: open Play, click the Offline tab (top-right, next to Netplay),
   choose P+ Training Mode Mod (P+TMM), and click Play offline.

Switch back to Netplay -> Project+ anytime.


Standalone Project+ Dolphin
---------------------------

1. Unzip sd.raw into its own folder so your normal Project+ sd.raw stays
   untouched.
2. Open Options -> Configuration (on macOS, under the Dolphin menu), then the
   Wii tab, and look at SD Card Settings:
   - Set SD Card Path to this sd.raw.
   - Turn Insert SD Card and Allow Writes to SD Card ON.
   - Turn Automatically Sync with Folder OFF (otherwise Dolphin overwrites the
     card from your sync folder on boot).
3. Launch Project+ Offline Launcher from the game list.


Check That It Worked
--------------------

1. Start the game. It boots onto Training's character select with the Boot Menu
   open (GameCube, Classic, Nunchuk, and Sideways Wii Remote are all supported).
2. Start a match and check for "{version_mark}" in the bottom-right corner.
3. Press Start (+ on Wii controllers) in a match to open or close the Lab Menu.
4. Hold X or Y on GameCube or Classic (or Minus on Wiimote/Nunchuk) while
   booting to go straight to Versus instead.

Offline Project+ v3.2.1 only. Do not use this in netplay. You need your own
Super Smash Bros. Brawl (USA, RSBE01 rev 2) disc image.

See LICENSE (GPL-3.0-or-later), CREDITS.md, and THIRD_PARTY_NOTICES.md for
licensing and community attributions.
"""


SD_FILES_README = """Project+ Training Mode Mod (P+TMM), {tag} ({version_mark})
=======================================================================

This package contains the standalone TrainingMode.rel plugin for Project+
v3.2.1, plus TrainingMode-Brawlback-config.json for launching your own patched
sd.raw in Brawlback.

This is an automated development build from {ref_label} ({commit_short}) and
may contain work-in-progress changes.


What Is Included
----------------

- Project+/pf/plugins/TrainingMode.rel: the plugin file.
- TrainingMode-Brawlback-config.json: Brawlback game config for a custom sd.raw.
- README.txt: this file.
- LICENSE: GNU General Public License v3.0 or later.
- CREDITS.md and THIRD_PARTY_NOTICES.md: community attributions and notices.

If you use ProjectPunch, delete ProjectPunch.rel from Project+/pf/plugins/
first. Project+ does not have enough memory to run both plugins together.


Brawl Online (v0.2.47+)
-----------------------

For the fastest setup, download TrainingMode-{tag}-Packed-SD.zip instead:

1. Unzip TrainingMode-{tag}-Packed-SD.zip anywhere you will not delete it (like
   Documents or Desktop).
2. In Brawl Online, click Games (left side), then click Add mod folder
   (bottom-right).
3. Pick the folder you just unzipped and click Add.
4. To play: right-click the new entry in the right-hand games list and click
   Play offline (left-clicking opens the room screen, so do not click Create
   room. Ignore the Cobalt icon if it shows one - it still opens Training Mode).

If you are patching your own separate copy of sd.raw, add it under Games -> Add
game with Use my Brawl disc and Project+ Offline Launcher.dol as Mod launcher
(never leave Mod launcher blank and never pick Project+ Netplay Launcher.dol).


Brawlback
---------

For a one-step install, download TrainingMode-{tag}-Packed-SD.zip and drag it
onto Brawlback Settings -> Configs without extracting it.

To use your own patched sd.raw with this package:

1. Copy TrainingMode.rel into a separate copy of your Project+ v3.2.1 sd.raw
   using the Dolphin steps below (keep your Fresh Project+ SD card untouched).
2. Open Brawlback Settings -> Configs and drag TrainingMode-Brawlback-config.json
   onto the window.
3. When Brawlback prompts for an SD card image, pick your patched sd.raw.
4. To play: open Play, click the Offline tab (top-right, next to Netplay),
   choose P+ Training Mode Mod (P+TMM), and click Play offline.


Dolphin (Existing sd.raw)
-------------------------

Make a backup copy of your sd.raw first.

1. Stop the game if it is running.
2. Open Options -> Configuration -> Wii (Dolphin menu on macOS) and check
   SD Card Settings.
3. Turn Insert SD Card and Allow Writes to SD Card ON.
4. Confirm SD Sync Folder points to an empty folder, then click Unpack SD Card
   Now.
5. Copy TrainingMode.rel into Project+/pf/plugins/ inside the SD Sync Folder
   (and remove ProjectPunch.rel if present).
6. Click Pack SD Card Now and confirm.
7. Launch Project+ Offline Launcher.

If Automatically Sync with Folder is ON, skip steps 4 and 6 and copy
TrainingMode.rel into Project+/pf/plugins/ while the game is stopped.


Real Wii
--------

Automated strict-Wii Dolphin suites pass, while physical Wii hardware has not
been thoroughly tested yet. Real-Wii community reports are welcome in Discord.

1. Power off the Wii and insert its SD card into your computer.
2. Copy TrainingMode.rel into Project+/pf/plugins/ on the SD card (and delete
   ProjectPunch.rel if present).
3. Reinsert the SD card and launch Project+ normally.


Check That It Worked
--------------------

1. Start the game. It opens onto Training's character select with the Boot Menu
   open (hold X or Y on GameCube/Classic, or Minus on Wiimote/Nunchuk, to boot
   into Versus instead).
2. Start a match and confirm "{version_mark}" appears in the bottom-right corner.
3. Press Start (+ on Wii controllers) to open or close the Lab Menu.
4. Delete Project+/pf/plugins/TrainingMode.rel to uninstall (settings and
   recordings live in Project+/tm/).

Offline Project+ v3.2.1 only. Do not use this in netplay.

See LICENSE (GPL-3.0-or-later), CREDITS.md, and THIRD_PARTY_NOTICES.md for
licensing and community attributions.
"""


def validate_tag(tag):
    if not tag or not TAG_RE.match(tag) or ".." in tag or tag.startswith(("-", ".")):
        raise ValueError(f"invalid release tag: {tag!r}")
    return tag


def validate_prev_tag(prev_tag):
    if not prev_tag or not PREV_TAG_RE.match(prev_tag) or ".." in prev_tag or prev_tag.startswith(("-", "/")):
        raise ValueError(f"invalid prev tag: {prev_tag!r}")
    return prev_tag


def validate_commit(commit):
    if not commit or not COMMIT_RE.match(commit):
        raise ValueError(f"invalid commit SHA: {commit!r}")
    return commit.lower()


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def crlf_bytes(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")


def brawlback_manifest(sd_card):
    return {
        "schema_version": 2,
        "type": "brawl_mod",
        "name": "P+ Training Mode Mod (P+TMM)",
        "key": "pplus-training-mode",
        "game_id": "ID-Project+ Netplay Launcher",
        "revision": 0,
        "launcher": {
            "bundled": "Project+ Netplay Launcher.dol",
        },
        "offline_launcher": {
            "bundled": "Project+ Offline Launcher.dol",
        },
        "base_disc": [
            "RSBE01",
        ],
        "frame_boundary": "vi_begin_field",
        "sd_card": sd_card,
        "controller_tags": True,
        "known_good_hashes": list(BRAWLBACK_KNOWN_GOOD_HASHES),
    }


def brawlback_json(obj):
    return json.dumps(obj, indent=2) + "\n"


def check_generated_text(label, text, check_placeholders=True):
    if "\u2013" in text or "\u2014" in text:
        raise ValueError(f"{label} contains Unicode dash")
    if ";" in text:
        raise ValueError(f"{label} contains semicolon")
    if check_placeholders:
        m = PLACEHOLDER_RE.search(text)
        if m:
            raise ValueError(f"{label} contains unfilled placeholder {m.group(0)!r}")


def sanitize_commit_subject(subject):
    cleaned = subject.replace("\u2014", " - ").replace("\u2013", "-").replace(";", ",")
    cleaned = " ".join(cleaned.split())
    return cleaned


def verify_plugin_bytes(rel_bytes, version_mark):
    if not rel_bytes:
        raise ValueError("TrainingMode.rel is empty")
    mark = write_version_mark.validate_mark(version_mark)
    if not mark:
        raise ValueError("--version-mark must be non-empty")
    mark_bytes = mark.encode("ascii") + b"\x00"
    if mark_bytes not in rel_bytes:
        raise ValueError(f"TrainingMode.rel does not contain expected NUL-terminated version mark {mark!r}")
    if b"pre4-dev" in rel_bytes:
        raise ValueError("TrainingMode.rel contains forbidden stale string 'pre4-dev'")
    return mark


def verify_offline_launcher(data, expected_size=OFFLINE_LAUNCHER_SIZE, expected_sha256=OFFLINE_LAUNCHER_SHA256):
    got_sha = sha256_bytes(data)
    if len(data) != expected_size or got_sha != expected_sha256:
        raise ValueError(
            f"{OFFLINE_LAUNCHER_ARC} mismatch: got {len(data)} bytes sha256 {got_sha}, "
            f"expected {expected_size} bytes sha256 {expected_sha256}"
        )


def _zip_add_bytes(z, arcname, data, compress_type=zipfile.ZIP_DEFLATED):
    info = zipfile.ZipInfo(arcname, ZIP_DATE)
    info.compress_type = compress_type
    info.external_attr = 0o644 << 16
    z.writestr(info, data)


def extract_base_inputs(
    card_path,
    base_sd_zip=None,
    base_sd_raw=None,
    offline_launcher_path=None,
    delete_base_zip=False,
    expected_launcher_size=OFFLINE_LAUNCHER_SIZE,
    expected_launcher_sha256=OFFLINE_LAUNCHER_SHA256,
):
    if base_sd_zip is not None and base_sd_raw is not None:
        raise ValueError("pass either --base-sd-zip or --base-sd-raw, not both")
    if base_sd_zip is not None:
        base_sd_zip = Path(base_sd_zip).resolve()
        if not base_sd_zip.is_file():
            raise FileNotFoundError(f"base SD zip not found: {base_sd_zip}")
        with zipfile.ZipFile(base_sd_zip, "r") as z:
            names = set(z.namelist())
            if OFFLINE_LAUNCHER_ARC not in names:
                raise KeyError(f"{base_sd_zip.name} missing {OFFLINE_LAUNCHER_ARC}")
            if "sd.raw" not in names:
                raise KeyError(f"{base_sd_zip.name} missing sd.raw")
            launcher_bytes = z.read(OFFLINE_LAUNCHER_ARC)
            verify_offline_launcher(launcher_bytes, expected_launcher_size, expected_launcher_sha256)
            with z.open("sd.raw", "r") as src, open(card_path, "wb") as dst:
                shutil.copyfileobj(src, dst, length=1 << 20)
        if delete_base_zip:
            base_sd_zip.unlink()
        return launcher_bytes

    if base_sd_raw is None or offline_launcher_path is None:
        raise ValueError("pass --base-sd-zip, or both --base-sd-raw and --offline-launcher")
    base_sd_raw = Path(base_sd_raw).resolve()
    offline_launcher_path = Path(offline_launcher_path).resolve()
    if not base_sd_raw.is_file():
        raise FileNotFoundError(f"base sd.raw not found: {base_sd_raw}")
    if not offline_launcher_path.is_file():
        raise FileNotFoundError(f"offline launcher not found: {offline_launcher_path}")
    launcher_bytes = offline_launcher_path.read_bytes()
    verify_offline_launcher(launcher_bytes, expected_launcher_size, expected_launcher_sha256)
    shutil.copyfile(base_sd_raw, card_path)
    return launcher_bytes


def patch_and_verify_sd(card_path, rel_bytes):
    rel_sha = sha256_bytes(rel_bytes)
    with fatimage.FatWriter(str(card_path)) as writer:
        writer.put(PLUGIN_FAT_PATH, rel_bytes)

    with sd_extract.Fat(str(card_path)) as reader:
        readback = reader.get(PLUGIN_FAT_PATH)
        readback_sha = sha256_bytes(readback)
        if len(readback) != len(rel_bytes) or readback_sha != rel_sha:
            raise RuntimeError(
                f"SD readback mismatch for {PLUGIN_FAT_PATH}: "
                f"expected {len(rel_bytes)} B ({rel_sha}), got {len(readback)} B ({readback_sha})"
            )
        if reader.nfats < 2:
            raise RuntimeError(f"expected at least 2 FAT copies in {card_path.name}, found {reader.nfats}")
        fat_len = reader.fatsz * reader.bps
        fat0 = reader._read(reader.fatstart, fat_len)
        for k in range(1, reader.nfats):
            fatk = reader._read(reader.fatstart + k * fat_len, fat_len)
            if fatk != fat0:
                raise RuntimeError(f"FAT{k + 1} does not match FAT1 byte-for-byte")
        if reader.fat32:
            bs = reader._read(0, 512)
            fsinfo_sec = struct.unpack_from("<H", bs, 48)[0]
            if 0 < fsinfo_sec < 0xFFFF:
                sec = reader._read(fsinfo_sec * reader.bps, 512)
                if sec[0:4] == b"RRaA" and sec[484:488] == b"rrAa":
                    total_secs = struct.unpack_from("<H", bs, 19)[0] or struct.unpack_from("<I", bs, 32)[0]
                    data_clusters = (total_secs * reader.bps - reader.datastart) // reader.csize
                    nclusters = min(data_clusters + 2, fat_len // 4)
                    actual_free = sum(
                        1 for (val,) in struct.iter_unpack("<I", fat0[8:nclusters * 4]) if (val & 0x0FFFFFFF) == 0
                    )
                    fsinfo_free = struct.unpack_from("<I", sec, 488)[0]
                    if fsinfo_free != actual_free:
                        raise RuntimeError(
                            f"FSInfo free cluster count ({fsinfo_free}) != actual free clusters ({actual_free})"
                        )
    return rel_sha


def _git_bin():
    win_git = Path(r"C:\Program Files\Git\cmd\git.exe")
    if os.name == "nt" and win_git.is_file():
        return str(win_git)
    return "git"


def resolve_commit(repo, requested_commit):
    if requested_commit:
        return validate_commit(requested_commit)
    cp = subprocess.run(
        [_git_bin(), "-C", str(repo), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if cp.returncode != 0:
        raise RuntimeError(f"git rev-parse HEAD failed: {cp.stderr.strip()}")
    return validate_commit(cp.stdout.strip())


def collect_commits_since(repo, prev_tag, commit):
    git = _git_bin()
    chk = subprocess.run(
        [git, "-C", str(repo), "rev-parse", "--verify", "--quiet", f"{prev_tag}^{{commit}}"],
        capture_output=True,
        text=True,
    )
    if chk.returncode != 0:
        return []
    cp = subprocess.run(
        [git, "-C", str(repo), "log", "--no-merges", "--pretty=format:%h\t%s", f"{prev_tag}..{commit}"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if cp.returncode != 0:
        return []
    out = []
    for line in cp.stdout.splitlines():
        if not line.strip():
            continue
        short_sha, _, subj = line.partition("\t")
        subj = sanitize_commit_subject(subj)
        if short_sha and subj:
            out.append((short_sha.strip(), subj))
    return out


def render_release_notes(
    tag,
    version_mark,
    commit,
    prev_tag,
    build_date,
    repo_slug,
    commits,
    asset_records,
    ref_name="dev",
    nightly=False,
):
    short_sha = commit[:7]
    packed_name = f"TrainingMode-{tag}-Packed-SD.zip"
    files_name = f"TrainingMode-{tag}-SD-card-files.zip"
    commit_url = f"https://github.com/{repo_slug}/commit/{commit}"
    compare_url = f"https://github.com/{repo_slug}/compare/{prev_tag}...{short_sha}"

    lines = [
        f"Automated development build of **Project+ Training Mode Mod (P+TMM)** for offline **Project+ v3.2.1**.",
        "",
        f"- **Build date (UTC):** `{build_date}`",
        f"- **Commit:** [`{short_sha}`]({commit_url}) (`{commit}`)",
        f"- **On-screen watermark:** `{version_mark}`",
        f"- **Status:** Rolling pre-release from `{ref_name}` (may contain work-in-progress changes)",
    ]
    if nightly:
        lines.append(
            "- **Nightly extras:** Includes **Character Training (Experimental)** in Boot Mode Select "
            "(19 drills across 21 fighters)"
        )
    lines.extend([
        "",
        "## Downloads: Which One to Pick",
        "",
        "| File | Best For | What It Contains |",
        "|---|---|---|",
        f"| **`{packed_name}`** *(Recommended)* | **Brawl Online**, **Brawlback**, and **Standalone Dolphin** users who want the fastest setup | Pre-packed Project+ v3.2.1 `sd.raw`, `Launcher/Project+ Offline Launcher.dol` (for Brawl Online), and `game.json` (for Brawlback) |",
        f"| **`{files_name}`** | **Custom Dolphin SD sync folders**, **Wii SD cards**, or **Brawlback users patching their own `sd.raw`** | `Project+/pf/plugins/TrainingMode.rel`, `TrainingMode-Brawlback-config.json`, README, and notices |",
        "| **`TrainingMode.rel`** | **Updating an existing install** (Wii or Dolphin) | Standalone `TELEMETRY=0` plugin file to drop directly into `Project+/pf/plugins/` |",
        "",
        "### Brawl Online (`v0.2.47+`)",
        f"1. Download **`{packed_name}`** and unzip it anywhere you will not delete it (like Documents or Desktop).",
        "2. In Brawl Online, click **Games** (left side), then click **Add mod folder** (bottom-right).",
        "3. Pick the folder you just unzipped and click **Add**.",
        "4. **To play:** **right-click** the new entry in the right-hand games list and click **Play offline** *(left-clicking opens the room screen, so do not click **Create room**. Ignore the Cobalt icon if it shows one - it still opens Training Mode)*.",
        "",
        "### Brawlback",
        f"1. Download **`{packed_name}`** (do **not** unzip it).",
        "2. Open Brawlback **Settings -> Configs** and drag the `.zip` right onto the window *(keeps your Fresh Project+ SD card untouched)*.",
        "3. **To play:** open **Play**, click the **Offline** tab (top-right, next to **Netplay**), choose **P+ Training Mode Mod (P+TMM)**, and click **Play offline** *(switch back to **Netplay -> Project+** anytime)*.",
        "",
        "### Standalone Dolphin or Wii",
        f"- **Standalone Dolphin:** Unzip `sd.raw` from `{packed_name}`, set it as Dolphin's **SD Card Path** (**Insert SD Card** and **Allow Writes to SD Card** ON, **Automatically Sync with Folder** OFF), and launch **Project+ Offline Launcher**.",
        "- **Wii or Existing P+ SD Card:** Copy `TrainingMode.rel` into `Project+/pf/plugins/` (remove `ProjectPunch.rel` if installed). Delete `TrainingMode.rel` to uninstall.",
        "",
        f"See [README.md#installation](https://github.com/{repo_slug}#installation) and [docs/install.md](https://github.com/{repo_slug}/blob/{commit}/docs/install.md) for full setup details and controller bindings.",
        "",
        f"## Changes Since `{prev_tag}`",
        "",
    ])

    if commits:
        shown = commits[:MAX_COMMIT_BULLETS]
        for c_sha, subj in shown:
            lines.append(f"- `{c_sha}` {subj}")
        if len(commits) > MAX_COMMIT_BULLETS:
            extra = len(commits) - MAX_COMMIT_BULLETS
            lines.append(f"- ...and {extra} earlier commit(s) ([full diff]({compare_url}))")
        else:
            lines.append("")
            lines.append(f"Full commit log: [`{prev_tag}...{short_sha}`]({compare_url})")
    else:
        lines.append(f"No commits recorded since `{prev_tag}` ([compare]({compare_url})).")

    lines.extend([
        "",
        "## Key Notes",
        "",
        "- **Offline Project+ v3.2.1 only:** Automatically inactive in Netplay.",
        "- **Not alongside ProjectPunch:** Keep only one training plugin in `Project+/pf/plugins/` at a time.",
        "- **Physical Wii hardware status:** Automated strict-Wii Dolphin suites pass, while physical Wii hardware has not been thoroughly tested yet. Real-Wii community reports are welcome in the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ).",
        "",
        "<details>",
        "<summary>SHA-256 Checksums</summary>",
        "",
        "```text",
    ])
    for name, size, digest in asset_records:
        lines.append(f"{digest}  {name} ({size:,} bytes)")
    lines.extend([
        "```",
        "",
        "</details>",
        "",
    ])
    return "\n".join(lines)


def package_nightly(
    tag,
    rel_path,
    version_mark,
    out_dir,
    repo=DEFAULT_REPO,
    commit=None,
    ref_name="dev",
    prev_tag="v1.0.1-pre4",
    base_sd_zip=None,
    base_sd_raw=None,
    offline_launcher=None,
    delete_base_zip=False,
    repo_slug="skierrz/pplus-training-mode",
    build_date=None,
    compress_level=6,
    expected_launcher_size=OFFLINE_LAUNCHER_SIZE,
    expected_launcher_sha256=OFFLINE_LAUNCHER_SHA256,
    nightly=False,
):
    tag = validate_tag(tag)
    ref_name = validate_prev_tag(ref_name)
    prev_tag = validate_prev_tag(prev_tag)
    repo = Path(repo).resolve()
    rel_path = Path(rel_path).resolve()
    out_dir = Path(out_dir).resolve()

    if not rel_path.is_file():
        raise FileNotFoundError(f"plugin binary not found: {rel_path}")
    rel_bytes = rel_path.read_bytes()
    version_mark = verify_plugin_bytes(rel_bytes, version_mark)
    commit = resolve_commit(repo, commit)
    commit_short = commit[:7]
    if not build_date:
        build_date = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")

    license_text = (repo / "LICENSE").read_text(encoding="utf-8")
    credits_text = (repo / "CREDITS.md").read_text(encoding="utf-8")
    notices_text = (repo / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")

    ref_label = ref_name
    packed_readme = PACKED_SD_README.format(
        tag=tag,
        version_mark=version_mark,
        commit_short=commit_short,
        ref_label=ref_label,
    )
    files_readme = SD_FILES_README.format(
        tag=tag,
        version_mark=version_mark,
        commit_short=commit_short,
        ref_label=ref_label,
    )
    check_generated_text("Packed-SD README.txt", packed_readme)
    check_generated_text("SD-card-files README.txt", files_readme)

    game_json_text = brawlback_json(brawlback_manifest("sd.raw"))
    export_json_text = brawlback_json({
        "brawlback_game_config": 1,
        "manifest": brawlback_manifest(""),
    })

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)

    rel_out = out_dir / "TrainingMode.rel"
    rel_out.write_bytes(rel_bytes)

    files_zip = out_dir / f"TrainingMode-{tag}-SD-card-files.zip"
    with zipfile.ZipFile(files_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=compress_level, allowZip64=True) as z:
        _zip_add_bytes(z, "Project+/pf/plugins/TrainingMode.rel", rel_bytes)
        _zip_add_bytes(z, BRAWLBACK_CONFIG_NAME, export_json_text.encode("utf-8"))
        _zip_add_bytes(z, "README.txt", crlf_bytes(files_readme))
        _zip_add_bytes(z, "LICENSE", crlf_bytes(license_text))
        _zip_add_bytes(z, "CREDITS.md", crlf_bytes(credits_text))
        _zip_add_bytes(z, "THIRD_PARTY_NOTICES.md", crlf_bytes(notices_text))

    packed_zip = out_dir / f"TrainingMode-{tag}-Packed-SD.zip"
    card_path = out_dir / "sd.raw"
    try:
        launcher_bytes = extract_base_inputs(
            card_path=card_path,
            base_sd_zip=base_sd_zip,
            base_sd_raw=base_sd_raw,
            offline_launcher_path=offline_launcher,
            delete_base_zip=delete_base_zip,
            expected_launcher_size=expected_launcher_size,
            expected_launcher_sha256=expected_launcher_sha256,
        )
        patch_and_verify_sd(card_path, rel_bytes)
        with zipfile.ZipFile(
            packed_zip,
            "w",
            compression=zipfile.ZIP_DEFLATED,
            compresslevel=compress_level,
            allowZip64=True,
        ) as z:
            z.write(card_path, "sd.raw")
            _zip_add_bytes(z, OFFLINE_LAUNCHER_ARC, launcher_bytes)
            _zip_add_bytes(z, "game.json", game_json_text.encode("utf-8"))
            _zip_add_bytes(z, "README.txt", crlf_bytes(packed_readme))
            _zip_add_bytes(z, "LICENSE", crlf_bytes(license_text))
            _zip_add_bytes(z, "CREDITS.md", crlf_bytes(credits_text))
            _zip_add_bytes(z, "THIRD_PARTY_NOTICES.md", crlf_bytes(notices_text))
    finally:
        if card_path.exists():
            card_path.unlink()

    assets = [packed_zip, files_zip, rel_out]
    for asset in assets:
        sz = asset.stat().st_size
        if asset.suffix == ".zip" and sz >= MAX_ZIP_BYTES:
            raise RuntimeError(f"{asset.name} is {sz:,} bytes (>= 2 GiB GitHub release limit)")

    asset_records = [(p.name, p.stat().st_size, sha256_file(p)) for p in assets]
    checksums_text = "".join(f"{digest}  {name}\n" for name, _, digest in asset_records)
    (out_dir / "checksums.sha256").write_text(checksums_text, encoding="utf-8", newline="\n")

    commits = collect_commits_since(repo, prev_tag, commit)
    notes_text = render_release_notes(
        tag=tag,
        version_mark=version_mark,
        commit=commit,
        prev_tag=prev_tag,
        build_date=build_date,
        repo_slug=repo_slug,
        commits=commits,
        asset_records=asset_records,
        ref_name=ref_name,
        nightly=nightly,
    )
    check_generated_text("release-notes.md", notes_text, check_placeholders=False)
    (out_dir / "release-notes.md").write_text(notes_text, encoding="utf-8", newline="\n")

    return {
        "tag": tag,
        "commit": commit,
        "version_mark": version_mark,
        "nightly": bool(nightly),
        "assets": asset_records,
        "out_dir": str(out_dir),
    }


def main(argv=None):
    ap = argparse.ArgumentParser(description="Package P+TMM nightly pre-release assets.")
    ap.add_argument("--tag", required=True, help="Release tag name (e.g. nightly or nightly-exp).")
    ap.add_argument(
        "--rel",
        default=str(DEFAULT_REPO / "build" / "release" / "TrainingMode.rel"),
        help="Path to built TELEMETRY=0 TrainingMode.rel.",
    )
    ap.add_argument("--version-mark", required=True, help="Expected TM_VERSION_MARK embedded in TrainingMode.rel.")
    ap.add_argument("--commit", default="", help="Git commit SHA (defaults to repo HEAD).")
    ap.add_argument("--ref", default="dev", help="Source git ref name shown in release notes (default: dev).")
    ap.add_argument(
        "--base-sd-zip",
        default=None,
        help="Base *Packed-SD.zip or *Dolphin-sd.zip containing sd.raw and offline launcher.",
    )
    ap.add_argument("--base-sd-raw", default=None, help="Optional raw FAT32 sd.raw path (requires --offline-launcher).")
    ap.add_argument("--offline-launcher", default=None, help="Optional Project+ Offline Launcher.dol path.")
    ap.add_argument("--out", required=True, help="Output directory for packaged release assets.")
    ap.add_argument("--prev-tag", default="v1.0.1-pre4", help="Base git tag for commit log (default: v1.0.1-pre4).")
    ap.add_argument("--repo", default=str(DEFAULT_REPO), help="Repository root containing LICENSE and notices.")
    ap.add_argument("--repo-slug", default="skierrz/pplus-training-mode", help="GitHub owner/repo for release links.")
    ap.add_argument("--build-date", default="", help="Override UTC build date (YYYY-MM-DD).")
    ap.add_argument("--compress-level", type=int, default=6, choices=range(0, 10), help="Zip compression level (0-9).")
    ap.add_argument(
        "--delete-base-zip",
        action="store_true",
        help="Delete --base-sd-zip immediately after extracting sd.raw and launcher to reduce peak disk use.",
    )
    ap.add_argument(
        "--nightly",
        action="store_true",
        help="Note nightly-only features (experimental Character Training) in release-notes.md.",
    )
    args = ap.parse_args(argv)

    result = package_nightly(
        tag=args.tag,
        rel_path=args.rel,
        version_mark=args.version_mark,
        out_dir=args.out,
        repo=args.repo,
        commit=args.commit or None,
        ref_name=args.ref,
        prev_tag=args.prev_tag,
        base_sd_zip=args.base_sd_zip,
        base_sd_raw=args.base_sd_raw,
        offline_launcher=args.offline_launcher,
        delete_base_zip=args.delete_base_zip,
        repo_slug=args.repo_slug,
        build_date=args.build_date or None,
        compress_level=args.compress_level,
        nightly=args.nightly,
    )
    print(f"Packaged {result['tag']} ({result['version_mark']}, commit {result['commit'][:7]}) -> {result['out_dir']}")
    for name, size, digest in result["assets"]:
        print(f"  {size:>12,}  {name}  sha256 {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
