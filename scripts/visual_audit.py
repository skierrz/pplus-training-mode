"""Automated 480i CRT Safe-Zone, Overlap, Interlace Flicker, and Contrast Visual
Audit Harness (REPORT-ONLY; zero Wii UI mutations).

  make audit-visuals [VISUAL_AUDIT_ARGS="--out-dir DIR"]

Captures headless D3D screenshots in BOTH 4:3 (640x480) and 16:9 across dark
(Final Destination) and bright (Yoshi's Story) backgrounds for key UI surfaces:
  - Boot Launcher (All Modes)
  - General Lab Menu (Left Rail & Top Tabs)
  - Live HUD Overload (Info Display + Action Log + Input Viewer + DI Vector + Timing Meter + OSDs)
  - Curated Drill HUD (Ledgedash)
  - Credits Modal

Analyzes every captured PNG with pure Python stdlib (shots.read_png):
  1. 5% CRT Action-Safe Margin Overscan Check (outer 5% border UI ink density)
  2. 480i Interlace 1-Pixel Horizontal Flicker Detector (high-contrast 1px rows)
  3. Bright vs Dark Stage Luminance & WCAG 2.1 Contrast Ratio in HUD zones
  4. 4:3 vs 16:9 Aspect Clipping Check (edge-column ink saturation)

Writes JSON metrics + a Markdown baseline report ready for owner visual triage.
"""
import argparse
import json
import os
import shutil
import sys
import time

sys.dont_write_bytecode = True

import drill_tests as DT  # noqa: E402
import emu as E  # noqa: E402
import lab_tests as LT  # noqa: E402
import loader_tests as L  # noqa: E402
import nav  # noqa: E402
import shots  # noqa: E402
import torture_tests as TT  # noqa: E402
from harness import HarnessError, Timeout  # noqa: E402


def _rel_luminance(r, g, b):
    def lin(c):
        x = c / 255.0
        return x / 12.92 if x <= 0.03928 else ((x + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b)


def _contrast_ratio(l1, l2):
    hi, lo = (l1, l2) if l1 >= l2 else (l2, l1)
    return (hi + 0.05) / (lo + 0.05)


def analyze_png(path):
    """Run automated 480i CRT safe-zone, interlace-flicker, edge-clip, and contrast metrics."""
    w, h, ch, rows = shots.read_png(path)
    # 5% CRT action-safe margin (standard SMPTE/Wii CRT overscan).
    mx = max(1, int(round(w * 0.05)))
    my = max(1, int(round(h * 0.05)))

    # 1. Outer 5% overscan bright-ink density (high-luminance pixels > 210 RGB).
    margin_total = 0
    margin_bright = 0
    edge_clip_cols = {"left": 0, "right": 0, "top": 0, "bottom": 0}
    for y in range(h):
        row = rows[y]
        in_y_margin = (y < my or y >= h - my)
        for x in range(w):
            in_x_margin = (x < mx or x >= w - mx)
            if not (in_x_margin or in_y_margin):
                continue
            p = x * ch
            r, g, b = row[p], row[p + 1], row[p + 2]
            bright = (r > 210 and g > 210 and b > 210) or (r > 220 and g > 190 and b < 130)
            margin_total += 1
            if bright:
                margin_bright += 1
                if x < 4:
                    edge_clip_cols["left"] += 1
                elif x >= w - 4:
                    edge_clip_cols["right"] += 1
                if y < 4:
                    edge_clip_cols["top"] += 1
                elif y >= h - 4:
                    edge_clip_cols["bottom"] += 1

    # 2. 480i 1-pixel horizontal interlace flicker detector (stride 2x across full frame):
    # Count pixels where row y jumps by >= 90 luma relative to BOTH y-1 and y+1 in the same direction.
    flicker_px = 0
    sample_px = 0
    luma_rows = []
    for y in range(h):
        row = rows[y]
        luma_rows.append([int(0.299 * row[x * ch] + 0.587 * row[x * ch + 1] + 0.114 * row[x * ch + 2]) for x in range(0, w, 2)])
    sw = len(luma_rows[0])
    for y in range(1, h - 1):
        prev_l, cur_l, next_l = luma_rows[y - 1], luma_rows[y], luma_rows[y + 1]
        for x in range(sw):
            d1 = cur_l[x] - prev_l[x]
            d2 = cur_l[x] - next_l[x]
            if (d1 >= 90 and d2 >= 90) or (d1 <= -90 and d2 <= -90):
                flicker_px += 1
            sample_px += 1

    # 3. Contrast inside 4 canonical HUD quadrants (top-left, top-right, bottom-left, bottom-right, center).
    zones = {
        "top_left":     (0.05, 0.05, 0.35, 0.35),
        "top_right":    (0.65, 0.05, 0.95, 0.35),
        "bottom_left":  (0.05, 0.65, 0.35, 0.95),
        "bottom_right": (0.65, 0.65, 0.95, 0.95),
        "center_panel": (0.15, 0.15, 0.85, 0.85),
    }
    zone_contrast = {}
    for zname, (fx0, fy0, fx1, fy1) in zones.items():
        x0, y0, x1, y1 = int(fx0 * w), int(fy0 * h), int(fx1 * w), int(fy1 * h)
        lums = []
        for y in range(y0, y1, 2):
            row = rows[y]
            for x in range(x0, x1, 2):
                p = x * ch
                lums.append(_rel_luminance(row[p], row[p + 1], row[p + 2]))
        lums.sort()
        if lums:
            p10 = lums[int(0.10 * (len(lums) - 1))]
            p50 = lums[int(0.50 * (len(lums) - 1))]
            p95 = lums[int(0.95 * (len(lums) - 1))]
            zone_contrast[zname] = {
                "p10_luma": round(p10, 4),
                "p50_luma": round(p50, 4),
                "p95_luma": round(p95, 4),
                "p95_vs_p10_ratio": round(_contrast_ratio(p95, p10), 2),
                "p95_vs_p50_ratio": round(_contrast_ratio(p95, p50), 2),
            }

    return {
        "width": w,
        "height": h,
        "margin_bright_pct": round(100.0 * margin_bright / max(1, margin_total), 3),
        "edge_clip_px": edge_clip_cols,
        "flicker_1px_pct": round(100.0 * flicker_px / max(1, sample_px), 3),
        "zones": zone_contrast,
    }


def _snap_and_record(emu, out_dir, name, aspect, stage, surface, records):
    src_path, w, h = emu.screenshot(name)
    os.makedirs(out_dir, exist_ok=True)
    dst_path = os.path.join(out_dir, f"{name}.png")
    shutil.copy2(src_path, dst_path)
    metrics = analyze_png(dst_path)
    rec = {
        "name": name,
        "file": dst_path,
        "aspect": aspect,
        "stage": stage,
        "surface": surface,
        "metrics": metrics,
    }
    records.append(rec)
    print(
        f"  [SHOT] {name:<34} {w}x{h} margin5%={metrics['margin_bright_pct']:5.2f}% "
        f"flicker1px={metrics['flicker_1px_pct']:5.2f}% "
        f"centerCR={metrics['zones']['center_panel']['p95_vs_p10_ratio']:5.2f}:1",
        flush=True,
    )


def _capture_aspect_pass(emu, aspect, out_dir, records):
    """Capture Boot Launcher, Lab Menu (Rail + Tabs), Live HUD Overload (FD + Yoshi's),
    Curated Ledgedash HUD, and Credits Modal at the given aspect ratio."""
    tag = "16x9" if aspect == "16:9" else "4x3"
    LT.set_aspect(emu, aspect, lambda _m: None)
    emu.advance(8)

    # 1. Boot Launcher (All Modes)
    if nav.drill_list_state(emu) != "open":
        emu.press(0, ["L", "R"], frames=4, after=8)
        emu.wait_for("drill list open", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
    emu.advance(10)
    _snap_and_record(emu, out_dir, f"01-boot-launcher-{tag}", aspect, "css", "Boot Launcher", records)

    # 2. General Lab on Dark FD (Left Rail + Top Tabs + Live HUD Overload + Credits)
    DT.go_to_page(emu, "All Modes", "R")
    DT.go_to_row(emu, 0)
    emu.press(0, ["A"], frames=4, after=8)
    emu.wait_for("drill list closed", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
    nav.start_training_match(emu, "mario", "fox", stage="final_destination", seed_rng=True)
    emu.advance(25)
    lab = LT.Lab(emu, [])
    cfg = lab.find_settings()

    # Enable full live HUD stack for overload audit
    emu.h.call("write_mem", addr=cfg + TT.S_ACTION_LOG, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_INPUT_VIEWER, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_HMN_INFO_SIZE, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_CPU_INFO_SIZE, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_OSD_TIMING_METER, hex="02")  # Wavedash Timing Bar
    emu.h.call("write_mem", addr=cfg + TT.S_OSD_WAVEDASH, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_OSD_FA_SHIELD, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_DI_DISPLAY, hex="01")
    emu.h.call("write_mem", addr=cfg + TT.S_DI_VECTOR, hex="01")
    # Trigger a quick jump/wavedash so OSDs/Action Log populate
    emu.press(0, ["X"], frames=2, after=5)
    emu.press(0, ["L"], stick=(210, 50), frames=3, after=14)
    _snap_and_record(emu, out_dir, f"02-live-hud-fd-{tag}", aspect, "final_destination", "Live HUD Overload (Dark FD)", records)

    # Report-only OSD fade monotonicity check (~215f..245f after 4.0s persistence).
    emu.advance(208)
    _snap_and_record(emu, out_dir, f"02b-osd-fade-mid-{tag}", aspect, "final_destination", "OSD Fade Mid (222f)", records)
    emu.advance(14)
    _snap_and_record(emu, out_dir, f"02c-osd-fade-end-{tag}", aspect, "final_destination", "OSD Fade End (236f)", records)

    # Open Lab Menu (Left Rail style = 0)
    emu.h.call("write_mem", addr=cfg + 33, hex="00")  # controls.menuStyle = Rail
    emu.press(0, ["START"], frames=3, after=14)
    _snap_and_record(emu, out_dir, f"03-lab-menu-rail-fd-{tag}", aspect, "final_destination", "Lab Menu (Left Rail)", records)

    # Open Credits Modal via Left Rail (Up x2 -> Credits -> A)
    emu.press(0, [], stick=(128, 235), frames=2, after=6)
    emu.press(0, [], stick=(128, 235), frames=2, after=6)
    emu.press(0, ["A"], frames=3, after=14)
    _snap_and_record(emu, out_dir, f"07-credits-modal-{tag}", aspect, "final_destination", "Credits Modal", records)
    emu.press(0, ["B"], frames=3, after=10)

    # Switch to Top Tabs style = 1
    emu.press(0, ["START"], frames=3, after=10)
    emu.h.call("write_mem", addr=cfg + 33, hex="01")  # controls.menuStyle = Tabs
    emu.press(0, ["START"], frames=3, after=14)
    _snap_and_record(emu, out_dir, f"04-lab-menu-tabs-fd-{tag}", aspect, "final_destination", "Lab Menu (Top Tabs)", records)
    emu.press(0, ["START"], frames=3, after=10)
    emu.h.call("write_mem", addr=cfg + 33, hex="00")  # restore Left Rail

    # Recording ARMED HUD via real controller path (Zero-Lockout Record + D-Left -> ARMED)
    emu.h.call("write_mem", addr=cfg + 211, hex="01")  # recording.startOnFirstInput = On
    emu.press(0, ["START"], frames=3, after=12)
    emu.press(0, ["DDOWN"], frames=2, after=5)  # CPU
    emu.press(0, ["DDOWN"], frames=2, after=5)  # Recording
    emu.press(0, ["A"], frames=3, after=8)      # enter Recording page (row 0 = Save Positions)
    emu.press(0, ["DDOWN"], frames=2, after=5)  # row 1 = P1 Mode
    emu.press(0, ["DRIGHT"], frames=3, after=10)  # P1 Mode -> Record (Zero-Lockout auto-save)
    emu.press(0, ["START"], frames=3, after=14)
    emu.press(0, ["DLEFT"], frames=3, after=16)  # Smart D-Left -> ARMED HUD
    _snap_and_record(emu, out_dir, f"08-recording-armed-{tag}", aspect, "final_destination", "Recording ARMED HUD", records)
    emu.press(0, ["DLEFT"], frames=3, after=14)  # Smart D-Left -> cancel ARMED cleanly
    emu.h.call("write_mem", addr=cfg + 186, hex="00")  # clear Record mode
    emu.advance(6)

    # Exit FD -> Live HUD on Bright Yoshi's Story
    nav.finish_training(emu)
    emu.advance(30)
    nav.start_training_match(emu, "mario", "fox", stage="yoshis_story", seed_rng=True)
    emu.advance(25)
    emu.press(0, ["X"], frames=2, after=5)
    emu.press(0, ["L"], stick=(210, 50), frames=3, after=14)
    _snap_and_record(emu, out_dir, f"05-live-hud-yoshis-{tag}", aspect, "yoshis_story", "Live HUD Overload (Bright Yoshi's)", records)

    # Exit Yoshi's -> Curated Ledgedash Drill HUD
    nav.finish_training(emu)
    emu.advance(30)
    if nav.drill_list_state(emu) != "open":
        emu.press(0, ["L", "R"], frames=4, after=8)
        emu.wait_for("drill list open", lambda: nav.drill_list_state(emu) == "open", 180, every=2)
    emu.advance(6)
    DT.go_to_page(emu, "All Modes", "R")
    DT.go_to_row(emu, 8)  # Ledgedash (kAllModesIndices; row 1 is Replays)
    pos = len(emu.log_text())
    pre_att = emu.log_text().count("] menu: attached")
    emu.press(0, ["A"], frames=4, after=8)
    emu.wait_for("ledgedash list closed", lambda: nav.drill_list_state(emu) == "closed", 180, every=2)
    if "drills: character select rebuilt" in emu.log_text()[pos:]:
        emu.wait_for("ledgedash CSS rebuild",
                     lambda: emu.log_text().count("] menu: attached") > pre_att
                     and nav.drill_list_state(emu) == "closed", 360, every=2)
    nav.start_training_match(emu, "fox", "fox", stage="final_destination", seed_rng=True)
    emu.advance(30)
    _snap_and_record(emu, out_dir, f"06-drill-ledgedash-{tag}", aspect, "final_destination", "Curated Drill HUD (Ledgedash)", records)

    # Clean exit back to Training CSS
    nav.finish_training(emu)
    emu.advance(30)


def write_markdown_report(records, md_path):
    lines = [
        "# Automated 480i CRT Safe-Zone, Flicker & Contrast Visual Audit Report",
        "",
        "> [!NOTE]",
        "> **Report-Only Baseline (Zero Wii UI Changes):** Generated automatically by `scripts/visual_audit.py` on headless D3D across both `16:9` and `4:3` (`640x480`), comparing dark (`Final Destination`) and bright (`Yoshi's Story`) stages.",
        "",
        "## Summary Matrix",
        "",
        "| Capture | Aspect | Stage | Surface | Size | 5% CRT Margin Bright Ink | 480i 1px Flicker Rows | Center Contrast (p95/p10) | Edge Clip (L/R/T/B px) |",
        "| --- | --- | --- | --- | --- | ---: | ---: | ---: | --- |",
    ]
    for r in records:
        m = r["metrics"]
        ec = m["edge_clip_px"]
        cr = m["zones"]["center_panel"]["p95_vs_p10_ratio"]
        lines.append(
            f"| `{r['name']}` | {r['aspect']} | {r['stage']} | {r['surface']} | "
            f"{m['width']}x{m['height']} | {m['margin_bright_pct']:.2f}% | {m['flicker_1px_pct']:.2f}% | "
            f"{cr:.2f}:1 | {ec['left']}/{ec['right']}/{ec['top']}/{ec['bottom']} |"
        )
    lines.extend(["", "## Quadrant Contrast Breakdown (Dark vs Bright Stage)", ""])
    lines.append("| Capture | Aspect | Top-Left CR | Top-Right CR | Bottom-Left CR | Bottom-Right CR |")
    lines.append("| --- | --- | ---: | ---: | ---: | ---: |")
    for r in records:
        z = r["metrics"]["zones"]
        lines.append(
            f"| `{r['name']}` | {r['aspect']} | "
            f"{z['top_left']['p95_vs_p10_ratio']:.2f}:1 | "
            f"{z['top_right']['p95_vs_p10_ratio']:.2f}:1 | "
            f"{z['bottom_left']['p95_vs_p10_ratio']:.2f}:1 | "
            f"{z['bottom_right']['p95_vs_p10_ratio']:.2f}:1 |"
        )
    lines.extend(["", "## Automated Triage Flags (For Future UI Polish Rounds)", ""])
    flags = []
    for r in records:
        m = r["metrics"]
        ec = m["edge_clip_px"]
        if m["margin_bright_pct"] > 1.5:
            flags.append(f"- **CRT 5% Margin Encroachment** on `{r['name']}` ({r['aspect']}): `{m['margin_bright_pct']:.2f}%` bright UI ink inside outer 5% overscan band (edges L/R/T/B = {ec['left']}/{ec['right']}/{ec['top']}/{ec['bottom']} px).")
        if m["flicker_1px_pct"] > 2.5:
            flags.append(f"- **480i 1px Horizontal Shimmer** on `{r['name']}` ({r['aspect']}): `{m['flicker_1px_pct']:.2f}%` isolated 1px high-contrast rows (consider >=2px strokes on CRT).")
        if r["stage"] == "yoshis_story":
            for q in ("top_left", "top_right", "bottom_left", "bottom_right"):
                cr = m["zones"][q]["p95_vs_p50_ratio"]
                if cr < 3.0:
                    flags.append(f"- **Low Bright-Stage Quadrant Contrast** on `{r['name']}` `{q}`: p95/p50 = `{cr:.2f}:1` (verify HUD backdrop alpha over Yoshi's clouds).")
    if not flags:
        lines.append("- All captured surfaces stayed within automated baseline thresholds (no critical CRT clipping or contrast collapses detected).")
    else:
        lines.extend(flags)
    lines.extend(["", "## Captured Screenshots", ""])
    for r in records:
        abs_p = r["file"].replace("\\", "/")
        lines.append(f"### `{r['name']}` ({r['aspect']}, {r['surface']})")
        lines.append(f"![{r['name']}](/{abs_p.lstrip('/')})")
        lines.append("")
    os.makedirs(os.path.dirname(os.path.abspath(md_path)), exist_ok=True)
    with open(md_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def cmd_audit_visuals(rest):
    ap = argparse.ArgumentParser(prog="emu.py audit-visuals")
    ap.add_argument("rel")
    ap.add_argument("--out-dir", default="", help="directory for copied PNGs + metrics.json")
    ap.add_argument("--report", default="", help="optional Markdown report output path")
    ap.add_argument("--aspect", choices=("both", "16:9", "4:3"), default="both")
    opts = ap.parse_args(rest)

    label = "audit-visuals"
    t0 = time.monotonic()
    out_dir = opts.out_dir or os.path.join(E.env("SCREENSHOT_DIR", required=False) or os.path.join(E.REPO, "build"), "visual_audit")
    records = []
    log_path = ""
    try:
        with E.harness_run("D3D", E.DETERMINISTIC_ARGS, allow_null=False, css_cache=False) as (_proc, emu):
            log_path = emu.log_path
            nav.boot_to_training_css(emu, drill_list="keep")
            emu.wait_for("drill list open", lambda: nav.drill_list_state(emu) == "open", 300, every=4)
            aspects = ("16:9", "4:3") if opts.aspect == "both" else (opts.aspect,)
            for asp in aspects:
                print(f"=== [{label}] capturing aspect {asp} ===", flush=True)
                _capture_aspect_pass(emu, asp, out_dir, records)
        bad = L.problems(E.read_log(log_path))
        if bad:
            return L.report(log_path, f"log problems: {bad[:3]}", label)
    except (OSError, HarnessError, Timeout, nav.NavError, LT.LabError, ValueError) as exc:
        return L.report(log_path, str(exc), label)

    os.makedirs(out_dir, exist_ok=True)
    json_path = os.path.join(out_dir, "metrics.json")
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump({"captures": records}, f, indent=2)
    if opts.report:
        write_markdown_report(records, opts.report)
        print(f"report: {opts.report}")
    print(f"metrics: {json_path} ({len(records)} captures in {time.monotonic() - t0:.1f}s)")
    print(f"{label}: PASS")
    return 0
