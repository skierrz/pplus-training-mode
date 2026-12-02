"""Unit tests for the PERF=1 Wii frame-budget evaluator in scripts/perf_tests.py."""
import json
import os
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "scripts"))

import perf_tests as PT  # noqa: E402


def make_row(avg_us, frames=600, worst_call_us=None):
    ticks = int(round(avg_us * frames * PT.TICKS_PER_US))
    wc = int(round((avg_us if worst_call_us is None else worst_call_us) * PT.TICKS_PER_US))
    return {"calls": frames, "ticks": ticks, "worst_call": wc, "worst_frame": wc}


def make_scenario(stub_avgs, main_avgs=None, frames=600, main_worst_calls=None):
    main_avgs = main_avgs or {}
    main_worst_calls = main_worst_calls or {}
    stub_rows = {k: make_row(v, frames) for k, v in stub_avgs.items()}
    main_rows = {}
    for k in set(main_avgs) | set(main_worst_calls):
        main_rows[k] = make_row(main_avgs.get(k, 0.0), frames, worst_call_us=main_worst_calls.get(k))
    return {
        "stub": {"frames": frames, "rows": stub_rows},
        "main": {"frames": frames, "rows": main_rows},
    }


def main():
    # 1. Passing everything (< 1000 us) & everything-pplus (< 1250 us) and all section caps.
    good = {
        "everything": make_scenario(
            {"render": 810.0, "pads_system": 25.0, "pads_game": 25.0, "fighter_pad": 5.0, "fighter_input": 25.0},
            {"render3d": 230.0, "info_draw": 385.0, "osd_draw": 65.0},
        ),
        "everything-pplus": make_scenario(
            {"render": 1000.0, "pads_system": 20.0, "pads_game": 25.0, "fighter_pad": 5.0, "fighter_input": 25.0},
            {"render3d": 410.0, "heatmap_draw": 168.0, "grab_viz_draw": 18.0, "info_draw": 388.0},
        ),
        "savestate": make_scenario(
            {"render": 100.0},
            main_worst_calls={"save_max_irq_off": 1800.0, "load_max_irq_off": 2200.0},
        ),
    }
    ok, lines, violations = PT.evaluate_budget(good)
    assert ok and not violations, f"expected PASS, got {violations} / {lines}"

    # 2. Exceeding 1000 us ("everything") / 1250 us ("everything-pplus") fails with structured violation.
    over_total = {
        "everything": make_scenario(
            {"render": 910.0, "pads_system": 40.0, "pads_game": 35.0, "fighter_pad": 20.0, "fighter_input": 45.0},
            {"render3d": 350.0, "info_draw": 385.0, "osd_draw": 65.0},
        ),
        "everything-pplus": make_scenario(
            {"render": 1120.0, "pads_system": 60.0, "pads_game": 50.0, "fighter_pad": 30.0, "fighter_input": 45.0},
            {"render3d": 410.0, "heatmap_draw": 168.0, "grab_viz_draw": 18.0, "info_draw": 388.0},
        ),
    }
    ok, _, violations = PT.evaluate_budget(over_total)
    assert not ok and any(v["scenario"] == "everything" and v["metric"] == "total_avg_us" and v["delta"] > 45.0 for v in violations), violations
    assert any(v["scenario"] == "everything-pplus" and v["metric"] == "total_avg_us" and v["delta"] > 50.0 for v in violations), violations

    # 3. Section-level regression fails even when total hook avg is under budget.
    over_section = {
        "everything-pplus": make_scenario(
            {"render": 900.0, "pads_system": 20.0, "pads_game": 20.0, "fighter_pad": 10.0, "fighter_input": 30.0},
            {"render3d": 300.0, "heatmap_draw": 260.0, "grab_viz_draw": 20.0, "info_draw": 350.0},
        ),
    }
    ok, _, violations = PT.evaluate_budget(over_section)
    assert not ok and any(v["metric"] == "main.heatmap_draw.avg_us" for v in violations), violations

    # 4. Zero-frame bogus result and empty results both fail cleanly.
    zero_frames = {"idle": make_scenario({"render": 10.0}, frames=0)}
    ok, _, violations = PT.evaluate_budget(zero_frames)
    assert not ok and any(v["metric"] == "frames" for v in violations), violations

    ok, _, violations = PT.evaluate_budget({"unknown-scenario": good["everything-pplus"]})
    assert not ok and any(v["metric"] == "checked_scenarios" for v in violations), violations

    # 5. Savestate IRQ-off worst_call cap catches runaway interrupt disable windows.
    bad_irq = {
        "savestate": make_scenario(
            {"render": 100.0},
            main_worst_calls={"save_max_irq_off": 6200.0, "load_max_irq_off": 1500.0},
        ),
    }
    ok, _, violations = PT.evaluate_budget(bad_irq)
    assert not ok and any(v["metric"] == "main.save_max_irq_off.worst_call_us" for v in violations), violations

    # 6. Offline --check-json CLI path returns 0 on PASS and 1 on FAIL (and works without positional rel).
    with tempfile.TemporaryDirectory() as td:
        p_ok = os.path.join(td, "ok.json")
        p_bad = os.path.join(td, "bad.json")
        with open(p_ok, "w", encoding="utf-8") as f:
            json.dump(good, f)
        with open(p_bad, "w", encoding="utf-8") as f:
            json.dump(over_total, f)
        assert PT.cmd_test_perf(["--check-json", p_ok]) == 0
        assert PT.cmd_test_perf(["dummy.rel", "--check-json", p_bad]) == 1

    # 7. Missing budgeted sections and zero-call worst_call sections FAIL instead of false-passing.
    missing_sec = {
        "everything": make_scenario(
            {"render": 400.0},
            {"render3d": 100.0, "info_draw": 100.0},  # main.osd_draw omitted
        ),
    }
    ok, _, violations = PT.evaluate_budget(missing_sec)
    assert not ok and any(v["metric"] == "main.osd_draw.missing" for v in violations), violations

    zero_call_irq = {
        "savestate": {
            "stub": {"frames": 600, "rows": {"render": make_row(100.0, 600)}},
            "main": {
                "frames": 600,
                "rows": {
                    "save_max_irq_off": {"calls": 0, "ticks": 0, "worst_call": 0, "worst_frame": 0},
                    "load_max_irq_off": make_row(0.0, 600, worst_call_us=1500.0),
                },
            },
        },
    }
    ok, _, violations = PT.evaluate_budget(zero_call_irq)
    assert not ok and any(v["metric"] == "main.save_max_irq_off.zero_calls" for v in violations), violations

    print("test_perf_budget: 7/7 PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
