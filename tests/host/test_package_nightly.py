#!/usr/bin/env python3
"""Host unit tests for scripts/package_nightly.py, scripts/fatimage.py, and scripts/write_version_mark.py.

Builds minimal synthetic FAT32 images in a temporary directory and runs fast (<1s)
end-to-end checks on FAT32 overwrites (smaller, equal, larger, empty, 13-char LFN,
non-adjacent directory growth), release packaging, Brawlback JSON manifests,
README/release-notes hygiene, and negative validation paths.
"""
import hashlib
import importlib.util
import json
import os
import struct
import sys
import tempfile
import zipfile
from pathlib import Path

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS_DIR = ROOT / "scripts"


def _load(name, filename):
    spec = importlib.util.spec_from_file_location(name, str(SCRIPTS_DIR / filename))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


fatimage = _load("fatimage", "fatimage.py")
sd_extract = fatimage.sd_extract
pkg = _load("package_nightly", "package_nightly.py")
wvm = _load("write_version_mark", "write_version_mark.py")


def make_synthetic_fat32(path, data_clusters=256, spc=4, bps=512):
    """Create a valid minimal FAT32 volume image with 2 identical FATs and FSInfo."""
    rsvd = 32
    nfats = 2
    nclusters = data_clusters + 2
    fatsz = ((nclusters * 4) + bps - 1) // bps
    total_secs = rsvd + nfats * fatsz + data_clusters * spc

    img = bytearray(total_secs * bps)

    # Boot sector (sector 0)
    img[0:3] = b"\xEB\x58\x90"
    img[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBH", img, 11, bps, spc, rsvd, nfats, 0)
    img[21] = 0xF8
    struct.pack_into("<I", img, 32, total_secs)
    struct.pack_into("<I", img, 36, fatsz)
    struct.pack_into("<H", img, 40, 0)
    struct.pack_into("<H", img, 42, 0)
    struct.pack_into("<I", img, 44, 2)  # root cluster = 2
    struct.pack_into("<H", img, 48, 1)  # FSInfo sector = 1
    struct.pack_into("<H", img, 50, 6)  # backup boot sector = 6
    img[66] = 0x29
    img[82:90] = b"FAT32   "
    img[510:512] = b"\x55\xAA"

    # FSInfo sector (sector 1)
    fs_off = 1 * bps
    img[fs_off:fs_off + 4] = b"RRaA"
    img[fs_off + 484:fs_off + 488] = b"rrAa"
    struct.pack_into("<II", img, fs_off + 488, data_clusters - 1, 3)
    img[fs_off + 508:fs_off + 512] = b"\x00\x00\x55\xAA"

    # FAT1 and FAT2: cluster 0/1 reserved, cluster 2 (root dir) EOC.
    for k in range(nfats):
        fat_off = (rsvd + k * fatsz) * bps
        struct.pack_into("<III", img, fat_off, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)

    Path(path).write_bytes(bytes(img))
    return Path(path)


def assert_fat_integrity(img_path):
    with sd_extract.Fat(str(img_path)) as r:
        assert r.fat32
        assert r.nfats == 2
        fat_len = r.fatsz * r.bps
        fat0 = r._read(r.fatstart, fat_len)
        fat1 = r._read(r.fatstart + fat_len, fat_len)
        assert fat0 == fat1, "FAT1 and FAT2 differ"
        bs = r._read(0, 512)
        fsinfo_sec = struct.unpack_from("<H", bs, 48)[0]
        sec = r._read(fsinfo_sec * r.bps, 512)
        assert sec[0:4] == b"RRaA" and sec[484:488] == b"rrAa"
        total_secs = struct.unpack_from("<I", bs, 32)[0]
        data_clusters = (total_secs * r.bps - r.datastart) // r.csize
        nclusters = min(data_clusters + 2, fat_len // 4)
        actual_free = sum(
            1 for (val,) in struct.iter_unpack("<I", fat0[8:nclusters * 4]) if (val & 0x0FFFFFFF) == 0
        )
        fsinfo_free, fsinfo_hint = struct.unpack_from("<II", sec, 488)
        assert fsinfo_free == actual_free, f"FSInfo free {fsinfo_free} != actual {actual_free}"
        assert 2 <= fsinfo_hint < nclusters, f"FSInfo hint {fsinfo_hint} out of range 2..{nclusters - 1}"
        return actual_free


def test_fatwriter_edge_cases(tmp):
    img = make_synthetic_fat32(tmp / "edge.raw", data_clusters=128, spc=4, bps=512)  # 2 KiB clusters
    initial_free = assert_fat_integrity(img)

    # 1. Create /Project+/pf/plugins/TrainingMode.rel (3000 B -> 2 clusters) + 3 dir clusters.
    data_v1 = b"V1" * 1500
    with fatimage.FatWriter(str(img)) as w:
        w.put("/Project+/pf/plugins/TrainingMode.rel", data_v1)
    assert fatimage.read_file(str(img), "/Project+/pf/plugins/TrainingMode.rel") == data_v1
    free_after_v1 = assert_fat_integrity(img)
    assert free_after_v1 == initial_free - 3 - 2  # Project+, pf, plugins dirs + 2 file clusters

    # 2. Overwrite with LARGER payload (9000 B -> 5 clusters).
    data_large = bytes((i * 31) & 0xFF for i in range(9000))
    with fatimage.FatWriter(str(img)) as w:
        w.put("/Project+/pf/plugins/TrainingMode.rel", data_large)
    assert fatimage.read_file(str(img), "/Project+/pf/plugins/TrainingMode.rel") == data_large
    free_after_large = assert_fat_integrity(img)
    assert free_after_large == free_after_v1 - 3

    # 3. Overwrite with EQUAL size payload (9000 B -> 5 clusters, zero leaked clusters).
    data_equal = bytes((i * 17 + 5) & 0xFF for i in range(9000))
    with fatimage.FatWriter(str(img)) as w:
        w.put("/Project+/pf/plugins/TrainingMode.rel", data_equal)
    assert fatimage.read_file(str(img), "/Project+/pf/plugins/TrainingMode.rel") == data_equal
    assert assert_fat_integrity(img) == free_after_large

    # 4. Overwrite with SMALLER payload (1500 B -> 1 cluster, 4 clusters freed).
    data_small = b"SMALL" * 300
    with fatimage.FatWriter(str(img)) as w:
        w.put("/Project+/pf/plugins/TrainingMode.rel", data_small)
    assert fatimage.read_file(str(img), "/Project+/pf/plugins/TrainingMode.rel") == data_small
    free_after_small = assert_fat_integrity(img)
    assert free_after_small == free_after_large + 4

    # 5. Overwrite with EMPTY payload (0 B -> 0 clusters, last cluster freed).
    with fatimage.FatWriter(str(img)) as w:
        w.put("/Project+/pf/plugins/TrainingMode.rel", b"")
    assert fatimage.read_file(str(img), "/Project+/pf/plugins/TrainingMode.rel") == b""
    assert assert_fat_integrity(img) == free_after_small + 1

    # 6. Exact 13-character LFN (no spurious empty 2nd LFN slot).
    name13 = "Thirteen12345"
    assert len(name13) == 13
    with fatimage.FatWriter(str(img)) as w:
        w.put(f"/Project+/pf/plugins/{name13}", b"ok13")
        clus = w._dir_of("/Project+/pf/plugins", False)
        slots, _ = w._locate(clus, name13)
        assert len(slots) == 2, f"expected 1 LFN + 1 short slot for 13-char name, got {len(slots)}"
    assert fatimage.read_file(str(img), f"/Project+/pf/plugins/{name13}") == b"ok13"
    assert_fat_integrity(img)

    # 7. Directory growth across non-adjacent clusters (spc=1 -> 16 dir slots/cluster).
    img_grow = make_synthetic_fat32(tmp / "grow.raw", data_clusters=96, spc=1, bps=512)
    expected_files = {}
    with fatimage.FatWriter(str(img_grow)) as w:
        for i in range(12):
            fn = f"LongFileName_{i:02d}.bin"
            payload = f"payload-{i}".encode("ascii") * 10
            w.put(f"/dir/{fn}", payload)
            expected_files[fn] = payload
    assert_fat_integrity(img_grow)
    for fn, payload in expected_files.items():
        got = fatimage.read_file(str(img_grow), f"/dir/{fn}")
        assert got == payload, f"missing or corrupt file after non-adjacent dir growth: {fn}"

    # 8. Error handling: cannot overwrite directory or traverse file as directory.
    try:
        with fatimage.FatWriter(str(img)) as w:
            w.put("/Project+/pf/plugins", b"nope")
        assert False, "expected IsADirectoryError"
    except IsADirectoryError:
        pass
    try:
        with fatimage.FatWriter(str(img)) as w:
            w.put(f"/Project+/pf/plugins/{name13}/child.bin", b"nope")
        assert False, "expected NotADirectoryError"
    except NotADirectoryError:
        pass


def test_version_mark_generator(tmp):
    hdr = tmp / "version_mark.h"
    assert wvm.write_if_changed(str(hdr), wvm.render_header("")) is True
    txt0 = hdr.read_text(encoding="utf-8")
    assert "#define TM_VERSION_MARK" not in txt0
    assert "#define TM_NIGHTLY 0" in txt0
    assert wvm.write_if_changed(str(hdr), wvm.render_header("")) is False

    mark = "P+TM n-1215-385c820"
    assert wvm.write_if_changed(str(hdr), wvm.render_header(mark)) is True
    txt_m0 = hdr.read_text(encoding="utf-8")
    assert f'#define TM_VERSION_MARK "{mark}"' in txt_m0
    assert "#define TM_NIGHTLY 0" in txt_m0
    assert wvm.write_if_changed(str(hdr), wvm.render_header(mark)) is False

    # Toggling nightly=True <-> nightly=False must rewrite version_mark.h cleanly.
    assert wvm.write_if_changed(str(hdr), wvm.render_header(mark, nightly=True)) is True
    txt_m1 = hdr.read_text(encoding="utf-8")
    assert f'#define TM_VERSION_MARK "{mark}"' in txt_m1
    assert "#define TM_NIGHTLY 1" in txt_m1
    assert wvm.write_if_changed(str(hdr), wvm.render_header(mark, nightly=True)) is False
    assert wvm.write_if_changed(str(hdr), wvm.render_header(mark, nightly=False)) is True
    assert "#define TM_NIGHTLY 0" in hdr.read_text(encoding="utf-8")

    assert wvm.parse_nightly_env("") is False
    assert wvm.parse_nightly_env("0") is False
    assert wvm.parse_nightly_env("1") is True
    for bad_ng in ("2", "true", "yes"):
        try:
            wvm.parse_nightly_env(bad_ng)
            assert False, f"expected ValueError for NIGHTLY={bad_ng!r}"
        except ValueError:
            pass

    for bad in (" " + mark, mark + " ", "P+TM " + "x" * 25, "P+TM \u2014 bad", "bad\nline"):
        try:
            wvm.validate_mark(bad)
            assert False, f"expected ValueError for {bad!r}"
        except ValueError:
            pass


def test_package_nightly_end_to_end(tmp):
    # Verify real production launcher constants remain intact.
    assert pkg.OFFLINE_LAUNCHER_SIZE == 354624
    assert pkg.OFFLINE_LAUNCHER_SHA256 == "db143a7592a7233664af19492074f560df1f5c2f21fb3fae3c19ab5702377205"

    # Build synthetic base sd.raw containing an existing pre4 TrainingMode.rel (6000 B).
    base_sd = make_synthetic_fat32(tmp / "base_sd.raw", data_clusters=256, spc=4, bps=512)
    old_rel = b"OLD_REL_HEADER" + b"P+TM v1.0.1-pre4" + (b"\xAA" * 5970)
    with fatimage.FatWriter(str(base_sd)) as w:
        w.put(pkg.PLUGIN_FAT_PATH, old_rel)
    assert_fat_integrity(base_sd)

    synth_launcher = b"SYNTH_OFFLINE_LAUNCHER_DOL" + (b"\x5A" * 4096)
    synth_launcher_sha = hashlib.sha256(synth_launcher).hexdigest()

    base_zip = tmp / "TrainingMode-1.0.1-pre4-Dolphin-sd.zip"
    with zipfile.ZipFile(base_zip, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(base_sd, "sd.raw")
        z.writestr(pkg.OFFLINE_LAUNCHER_ARC, synth_launcher)

    # New nightly plugin (larger: 11500 B, with nightly watermark).
    mark = "P+TM n-1215-385c820"
    new_rel_bytes = b"NEW_REL_HDR" + mark.encode("ascii") + b"\x00" + bytes((i * 13) & 0xFF for i in range(11470))
    new_rel = tmp / "TrainingMode.rel"
    new_rel.write_bytes(new_rel_bytes)
    new_rel_sha = hashlib.sha256(new_rel_bytes).hexdigest()

    out_dir = tmp / "dist"
    res = pkg.package_nightly(
        tag="nightly",
        rel_path=new_rel,
        version_mark=mark,
        out_dir=out_dir,
        repo=ROOT,
        commit="385c820b1234567890abcdef1234567890abcdef",
        prev_tag="v1.0.1-pre4",
        base_sd_zip=base_zip,
        delete_base_zip=True,
        build_date="2026-12-15",
        compress_level=1,
        expected_launcher_size=len(synth_launcher),
        expected_launcher_sha256=synth_launcher_sha,
    )

    assert not base_zip.exists(), "--delete-base-zip did not delete base zip"
    assert not (out_dir / "sd.raw").exists(), "temp sd.raw was not deleted"

    packed_zip = out_dir / "TrainingMode-nightly-Packed-SD.zip"
    files_zip = out_dir / "TrainingMode-nightly-SD-card-files.zip"
    rel_out = out_dir / "TrainingMode.rel"
    checksums_path = out_dir / "checksums.sha256"
    notes_path = out_dir / "release-notes.md"

    for p in (packed_zip, files_zip, rel_out, checksums_path, notes_path):
        assert p.is_file(), f"missing output file {p.name}"
    assert rel_out.read_bytes() == new_rel_bytes

    # Inspect Packed-SD.zip contents and read back patched sd.raw.
    with zipfile.ZipFile(packed_zip, "r") as z:
        names = set(z.namelist())
        expected_packed = {
            "sd.raw",
            pkg.OFFLINE_LAUNCHER_ARC,
            "game.json",
            "README.txt",
            "LICENSE",
            "CREDITS.md",
            "THIRD_PARTY_NOTICES.md",
        }
        assert names == expected_packed, f"unexpected Packed-SD entries: {names ^ expected_packed}"
        assert z.read(pkg.OFFLINE_LAUNCHER_ARC) == synth_launcher

        game_cfg = json.loads(z.read("game.json").decode("utf-8"))
        assert game_cfg["schema_version"] == 2
        assert game_cfg["key"] == "pplus-training-mode"
        assert game_cfg["name"] == "P+ Training Mode Mod (P+TMM)"
        assert game_cfg["sd_card"] == "sd.raw"
        assert game_cfg["offline_launcher"]["bundled"] == "Project+ Offline Launcher.dol"
        assert len(game_cfg["known_good_hashes"]) == 6

        sd_readme_raw = z.read("README.txt")
        assert b"\r\n" in sd_readme_raw
        sd_readme = sd_readme_raw.decode("utf-8")
        assert ";" not in sd_readme
        assert "\u2013" not in sd_readme and "\u2014" not in sd_readme
        assert mark in sd_readme
        assert "Add mod folder" in sd_readme and "Play offline" in sd_readme
        assert "Settings -> Configs" in sd_readme

        extracted_sd = tmp / "extracted_sd.raw"
        extracted_sd.write_bytes(z.read("sd.raw"))
        assert_fat_integrity(extracted_sd)
        readback = fatimage.read_file(str(extracted_sd), pkg.PLUGIN_FAT_PATH)
        assert readback == new_rel_bytes
        assert hashlib.sha256(readback).hexdigest() == new_rel_sha

    # Inspect SD-card-files.zip contents.
    with zipfile.ZipFile(files_zip, "r") as z:
        names = set(z.namelist())
        expected_files = {
            "Project+/pf/plugins/TrainingMode.rel",
            pkg.BRAWLBACK_CONFIG_NAME,
            "README.txt",
            "LICENSE",
            "CREDITS.md",
            "THIRD_PARTY_NOTICES.md",
        }
        assert names == expected_files, f"unexpected SD-card-files entries: {names ^ expected_files}"
        assert z.read("Project+/pf/plugins/TrainingMode.rel") == new_rel_bytes

        bb_cfg = json.loads(z.read(pkg.BRAWLBACK_CONFIG_NAME).decode("utf-8"))
        assert bb_cfg["brawlback_game_config"] == 1
        assert bb_cfg["manifest"]["sd_card"] == ""
        assert bb_cfg["manifest"]["key"] == "pplus-training-mode"

        files_readme_raw = z.read("README.txt")
        assert b"\r\n" in files_readme_raw
        files_readme = files_readme_raw.decode("utf-8")
        assert ";" not in files_readme
        assert "\u2013" not in files_readme and "\u2014" not in files_readme
        assert mark in files_readme

    # Verify checksums.sha256 and release-notes.md.
    checksum_lines = [ln for ln in checksums_path.read_text(encoding="utf-8").splitlines() if ln.strip()]
    assert len(checksum_lines) == 3
    notes = notes_path.read_text(encoding="utf-8")
    assert ";" not in notes, "release-notes.md must not contain semicolons"
    assert "\u2013" not in notes and "\u2014" not in notes, "release-notes.md must not contain Unicode dashes"
    assert mark in notes
    assert "385c820" in notes
    assert "TrainingMode-nightly-Packed-SD.zip" in notes
    assert "TrainingMode-nightly-SD-card-files.zip" in notes
    assert "Add mod folder" in notes and "Play offline" in notes
    assert "Settings -> Configs" in notes
    assert "physical Wii hardware has not been thoroughly tested yet" in notes
    assert "Character Training (Experimental)" not in notes
    assert "<details>" in notes and "<summary>SHA-256 Checksums</summary>" in notes

    for name, size, digest in res["assets"]:
        actual_sha = pkg.sha256_file(out_dir / name)
        assert digest == actual_sha
        assert f"{digest}  {name}" in checksum_lines
        assert f"{digest}  {name} ({size:,} bytes)" in notes

    # Test smaller overwrite + custom isolated tag via --base-sd-raw and --offline-launcher.
    launcher_file = tmp / "launcher.dol"
    launcher_file.write_bytes(synth_launcher)
    small_rel_bytes = b"SMALL_REL_" + mark.encode("ascii") + b"\x00" + (b"\x11" * 1200)
    small_rel = tmp / "TrainingModeSmall.rel"
    small_rel.write_bytes(small_rel_bytes)
    exp_out = tmp / "dist_exp"
    pkg.package_nightly(
        tag="nightly-exp",
        rel_path=small_rel,
        version_mark=mark,
        out_dir=exp_out,
        repo=ROOT,
        commit="385c820",
        ref_name="feat/character-training",
        prev_tag="v1.0.1-pre4",
        base_sd_raw=base_sd,
        offline_launcher=launcher_file,
        build_date="2026-12-15",
        compress_level=1,
        expected_launcher_size=len(synth_launcher),
        expected_launcher_sha256=synth_launcher_sha,
        nightly=True,
    )
    assert (exp_out / "TrainingMode-nightly-exp-Packed-SD.zip").is_file()
    assert (exp_out / "TrainingMode-nightly-exp-SD-card-files.zip").is_file()
    exp_notes = (exp_out / "release-notes.md").read_text(encoding="utf-8")
    assert "feat/character-training" in exp_notes
    assert "Character Training (Experimental)" in exp_notes
    assert "Boot Mode Select" in exp_notes
    assert "19 drills across 21 fighters" in exp_notes
    assert ";" not in exp_notes
    assert "\u2013" not in exp_notes and "\u2014" not in exp_notes
    with zipfile.ZipFile(exp_out / "TrainingMode-nightly-exp-Packed-SD.zip", "r") as z:
        assert "from feat/character-training (385c820)" in z.read("README.txt").decode("utf-8")
        sd2 = tmp / "extracted_sd2.raw"
        sd2.write_bytes(z.read("sd.raw"))
        assert_fat_integrity(sd2)
        assert fatimage.read_file(str(sd2), pkg.PLUGIN_FAT_PATH) == small_rel_bytes

    # Dispatching a raw commit SHA or tag must not print "from the <sha> branch".
    sha_out = tmp / "dist_sha"
    pkg.package_nightly(
        tag="nightly-sha",
        rel_path=small_rel,
        version_mark=mark,
        out_dir=sha_out,
        repo=ROOT,
        commit="385c820",
        ref_name="385c820b",
        prev_tag="v1.0.1-pre4",
        base_sd_raw=base_sd,
        offline_launcher=launcher_file,
        build_date="2026-12-15",
        compress_level=1,
        expected_launcher_size=len(synth_launcher),
        expected_launcher_sha256=synth_launcher_sha,
    )
    with zipfile.ZipFile(sha_out / "TrainingMode-nightly-sha-Packed-SD.zip", "r") as z:
        sha_readme = z.read("README.txt").decode("utf-8")
        assert "from 385c820b (385c820)" in sha_readme
        assert "from the 385c820b branch" not in sha_readme


def test_negative_guards(tmp):
    # Real default launcher SHA check rejects bogus bytes.
    try:
        pkg.verify_offline_launcher(b"not a real dol")
        assert False, "expected ValueError on bad launcher"
    except ValueError:
        pass

    # Missing version mark rejected.
    try:
        pkg.verify_plugin_bytes(b"some plugin bytes without mark", "P+TM n-1215-385c820")
        assert False, "expected ValueError on missing version mark"
    except ValueError:
        pass

    # Prefix-only (missing NUL terminator) rejected.
    try:
        pkg.verify_plugin_bytes(b"P+TM n-1215-385c820-extra\x00", "P+TM n-1215-385c820")
        assert False, "expected ValueError on non-exact prefix version mark"
    except ValueError:
        pass

    # Stale pre4-dev rejected even if mark is present.
    try:
        pkg.verify_plugin_bytes(b"P+TM n-1215-385c820\x00 ... pre4-dev ...", "P+TM n-1215-385c820")
        assert False, "expected ValueError on stale pre4-dev"
    except ValueError:
        pass

    # Unsafe tags rejected.
    for bad_tag in ("", "../evil", "nightly/bad", "-bad", ".hidden", "a;b", "a b"):
        try:
            pkg.validate_tag(bad_tag)
            assert False, f"expected ValueError for tag {bad_tag!r}"
        except ValueError:
            pass

    # Commit subject sanitization removes semicolons and Unicode dashes, and
    # brace tokens like {tag}/{id} in commit subjects must not crash release-notes checks.
    sanitized = pkg.sanitize_commit_subject("feat(x): handle {tag} and {id} \u2014 fix; part\u20132")
    assert ";" not in sanitized and "\u2013" not in sanitized and "\u2014" not in sanitized
    assert "{tag}" in sanitized and "{id}" in sanitized
    notes_with_braces = pkg.render_release_notes(
        tag="nightly",
        version_mark="P+TM n-1215-385c820",
        commit="385c820b1234567890abcdef1234567890abcdef",
        prev_tag="v1.0.1-pre4",
        build_date="2026-12-15",
        repo_slug="skierrz/pplus-training-mode",
        commits=[("385c820b", sanitized)],
        asset_records=[("TrainingMode.rel", 2066880, "0" * 64)],
        ref_name="dev",
    )
    pkg.check_generated_text("release-notes.md", notes_with_braces, check_placeholders=False)
    assert "{tag}" in notes_with_braces and ";" not in notes_with_braces
    assert "Character Training (Experimental)" not in notes_with_braces

    notes_nightly = pkg.render_release_notes(
        tag="nightly",
        version_mark="P+TM n-1215-385c820",
        commit="385c820b1234567890abcdef1234567890abcdef",
        prev_tag="v1.0.1-pre4",
        build_date="2026-12-15",
        repo_slug="skierrz/pplus-training-mode",
        commits=[("385c820b", sanitized)],
        asset_records=[("TrainingMode.rel", 2066880, "0" * 64)],
        ref_name="dev",
        nightly=True,
    )
    pkg.check_generated_text("release-notes.md", notes_nightly, check_placeholders=False)
    assert "Character Training (Experimental)" in notes_nightly
    assert "19 drills across 21 fighters" in notes_nightly
    assert ";" not in notes_nightly and "\u2013" not in notes_nightly and "\u2014" not in notes_nightly
    # Placeholder guard remains strict for .format() README templates.
    try:
        pkg.check_generated_text("README.txt", "hello {unfilled}", check_placeholders=True)
        assert False, "expected ValueError on unfilled README placeholder"
    except ValueError:
        pass


def main():
    with tempfile.TemporaryDirectory(prefix="tm_pkg_nightly_") as td:
        tmp = Path(td)
        test_fatwriter_edge_cases(tmp)
        test_version_mark_generator(tmp)
        test_package_nightly_end_to_end(tmp)
        test_negative_guards(tmp)
    print("test_package_nightly: PASS (FAT32 edge cases, version mark, packaging, hygiene, negative guards)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
