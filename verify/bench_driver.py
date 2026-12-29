#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Repeatable driver benchmark and ABBA log comparator for Peanuts Native logs.

Parses Peanuts Native runtime logs for:
  - pace up to frame (fps, GPU busy p50/p90, recording start to GPU end p50/p90,
    replay recording wall + CPU, draws, thermal, KGSL clock floor)
  - pace cost (draws, texture prepare, submission start, commit, other records,
    draw path us)
  - pace work (queries, look-ahead, memu look-ahead, dispatches, clears,
    uniform updates, the rest)
  - pass ends (total ends, color load/clear/dont_care/store/store_dont_care)
  - error/health counters ([RED], GPU hang, CRASH/Fatal signal, MemAvailable)

Reports both a matched-draw window (closest to --match-draws) and a median
comparison over all windows with draws >= --min-draws, including deltas (B - A).
"""

from __future__ import annotations

import argparse
import json
import re
import statistics
import sys
from pathlib import Path

PACE_RE = re.compile(
    r"pace up to frame (?P<frame>\d+)\s+\((?P<dur>[0-9.]+)\s*s\):.*?"
    r"(?P<fps>[0-9.]+)\s+fps;\s*"
    r"GPU busy p50/p90\s+(?P<gpu_p50>[0-9.]+)/(?P<gpu_p90>[0-9.]+)\s*ms,\s*"
    r"recording start to GPU end p50/p90\s+(?P<span_p50>[0-9.]+)/(?P<span_p90>[0-9.]+)\s*ms;\s*"
    r"replay recording\s+(?P<rec_wall>[0-9.]+)\s*ms a frame\s*\(its CPU\s+(?P<rec_cpu>[0-9.]+)\),\s*"
    r"(?P<draws>[0-9.]+)\s+draws;"
    r"(?:.*?GPU clock floor\s+(?P<floor_kind>[A-Za-z0-9_]+)\s+(?P<floor_pct>\d+)\s*%)?"
    r"(?:.*?thermal\s+(?P<thermal>-?\d+))?"
)

COST_RE = re.compile(
    r"pace cost up to frame (?P<frame>\d+),\s+a frame:\s*"
    r"recording\s+(?P<cost_rec>[0-9.]+)\s*ms\s*=\s*"
    r"draws\s+(?P<cost_draws>[0-9.]+)\s*\+\s*"
    r"texture prepare\s+(?P<cost_tex_prep>[0-9.]+)\s*\+\s*"
    r"submission start\s+(?P<cost_sub_start>[0-9.]+)"
    r"(?:\s*\([^)]*(?:\([^)]*\)[^)]*)*\))?\s*\+\s*"
    r"commit\s+(?P<cost_commit>[0-9.]+)"
    r"(?:\s*\([^)]*\))?\s*\+\s*"
    r"other records\s+(?P<cost_other>-?[0-9.]+)"
    r"(?:.*?draw path\s+(?P<draw_path_us>[0-9.]+)\s+us a draw)?"
)

WORK_RE = re.compile(
    r"pace work up to frame (?P<frame>\d+),\s+a frame:\s*other records\s+(?P<work_other>-?[0-9.]+)\s*ms\s*=\s*(?P<body>.+)$"
)

WORK_TERM_RE = re.compile(
    r"(?P<label>[a-zA-Z0-9 _-]+?)\s+(?P<ms>-?[0-9.]+)(?:\s*\((?P<cnt>[^)]+)\))?"
)

PASS_RE = re.compile(
    r"pass ends up to frame (?P<frame>\d+)\s*\((?P<frames>\d+)\s+frames,\s*(?P<ends>\d+)\s+ends\):.*?"
    r"color\s+load=(?P<color_load>\d+)(?:/[0-9.]+MB)?\s+"
    r"clear=(?P<color_clear>\d+)\s+"
    r"dont_care=(?P<color_dont_care>\d+)\s+"
    r"store=(?P<color_store>\d+)(?:/[0-9.]+MB)?\s+"
    r"store_dont_care=(?P<color_store_dont_care>\d+)"
)

MEM_AVAIL_RE = re.compile(r"MemAvailable\s+(?P<mib>\d+)\s*MiB")
GPU_HANG_RE = re.compile(r"GPU hang", re.IGNORECASE)
CRASH_RE = re.compile(r"(?:CRASH|Fatal signal)", re.IGNORECASE)

PACE_FIELDS = (
    "fps",
    "gpu_p50",
    "gpu_p90",
    "span_p50",
    "span_p90",
    "rec_wall",
    "rec_cpu",
    "draws",
    "floor_pct",
    "thermal",
    "cost_draws",
    "cost_tex_prep",
    "cost_sub_start",
    "cost_commit",
    "cost_other",
    "draw_path_us",
    "work_queries",
    "work_look_ahead",
    "work_memu_look_ahead",
    "work_dispatches",
    "work_clears",
    "work_uniform_updates",
    "work_the_rest",
    "pass_ends",
    "color_load",
    "color_clear",
    "color_dont_care",
    "color_store",
    "color_store_dont_care",
)

WORK_KEY_MAP = {
    "queries": "work_queries",
    "look-ahead": "work_look_ahead",
    "memu look-ahead": "work_memu_look_ahead",
    "dispatches": "work_dispatches",
    "clears": "work_clears",
    "uniform updates": "work_uniform_updates",
    "the rest": "work_the_rest",
}


def resolve_log_files(path_str: str) -> list[Path]:
    p = Path(path_str)
    if p.is_file():
        return [p]
    if p.is_dir():
        logs = sorted(p.rglob("*.log"))
        if logs:
            return logs
        logs = sorted(p.rglob("*.txt"))
        if logs:
            return logs
    raise FileNotFoundError(f"No log file(s) found at: {path_str}")


def to_float(val: str | None) -> float | None:
    if val is None:
        return None
    try:
        return float(val)
    except ValueError:
        return None


def parse_logs(paths: list[Path]) -> dict:
    windows: dict[int, dict] = {}
    red_count = 0
    hang_count = 0
    crash_count = 0
    mem_avail_samples: list[float] = []

    for path in paths:
        text = path.read_text(encoding="utf-8", errors="replace")
        for line in text.splitlines():
            if "[RED]" in line:
                red_count += 1
            if GPU_HANG_RE.search(line):
                hang_count += 1
            if CRASH_RE.search(line):
                crash_count += 1

            m_mem = MEM_AVAIL_RE.search(line)
            if m_mem:
                mem_avail_samples.append(float(m_mem.group("mib")))

            m_pace = PACE_RE.search(line)
            if m_pace:
                frame = int(m_pace.group("frame"))
                rec = windows.setdefault(frame, {"frame": frame, "source": path.name})
                for k in ("fps", "gpu_p50", "gpu_p90", "span_p50", "span_p90", "rec_wall", "rec_cpu", "draws", "floor_pct", "thermal"):
                    val = to_float(m_pace.group(k))
                    if val is not None:
                        rec[k] = val
                continue

            m_cost = COST_RE.search(line)
            if m_cost:
                frame = int(m_cost.group("frame"))
                rec = windows.setdefault(frame, {"frame": frame, "source": path.name})
                for k in ("cost_draws", "cost_tex_prep", "cost_sub_start", "cost_commit", "cost_other", "draw_path_us"):
                    val = to_float(m_cost.group(k))
                    if val is not None:
                        rec[k] = val
                continue

            m_work = WORK_RE.search(line)
            if m_work:
                frame = int(m_work.group("frame"))
                rec = windows.setdefault(frame, {"frame": frame, "source": path.name})
                body = m_work.group("body")
                for part in body.split("+"):
                    m_term = WORK_TERM_RE.search(part.strip())
                    if not m_term:
                        continue
                    label = m_term.group("label").strip().lower()
                    dest = WORK_KEY_MAP.get(label)
                    if dest:
                        val = to_float(m_term.group("ms"))
                        if val is not None:
                            rec[dest] = val
                continue

            m_pass = PASS_RE.search(line)
            if m_pass:
                frame = int(m_pass.group("frame"))
                rec = windows.setdefault(frame, {"frame": frame, "source": path.name})
                rec["pass_ends"] = float(m_pass.group("ends"))
                for k in ("color_load", "color_clear", "color_dont_care", "color_store", "color_store_dont_care"):
                    rec[k] = float(m_pass.group(k))

    ordered = [windows[k] for k in sorted(windows.keys()) if "fps" in windows[k]]
    return {
        "files": [str(p) for p in paths],
        "windows": ordered,
        "health": {
            "red_count": red_count,
            "gpu_hang_count": hang_count,
            "crash_count": crash_count,
            "mem_avail_min_mib": min(mem_avail_samples) if mem_avail_samples else None,
            "mem_avail_last_mib": mem_avail_samples[-1] if mem_avail_samples else None,
            "mem_avail_samples": len(mem_avail_samples),
        },
    }


def median_metrics(windows: list[dict]) -> dict[str, float | None]:
    out: dict[str, float | None] = {}
    for field in PACE_FIELDS:
        vals = [w[field] for w in windows if isinstance(w.get(field), (int, float))]
        out[field] = round(statistics.median(vals), 3) if vals else None
    return out


def single_metrics(window: dict | None) -> dict[str, float | None]:
    if not window:
        return {field: None for field in PACE_FIELDS}
    return {
        field: (round(float(window[field]), 3) if isinstance(window.get(field), (int, float)) else None)
        for field in PACE_FIELDS
    }


def pick_matched_window(windows: list[dict], target_draws: int) -> dict | None:
    candidates = [w for w in windows if isinstance(w.get("draws"), (int, float))]
    if not candidates:
        return None
    return min(candidates, key=lambda w: abs(w["draws"] - target_draws))


def build_diff(a_metrics: dict[str, float | None], b_metrics: dict[str, float | None]) -> dict[str, dict]:
    rows: dict[str, dict] = {}
    for field in PACE_FIELDS:
        va = a_metrics.get(field)
        vb = b_metrics.get(field)
        delta = round(vb - va, 3) if (va is not None and vb is not None) else None
        pct = None
        if va not in (None, 0) and vb is not None:
            pct = round((vb - va) / abs(va) * 100.0, 2)
        rows[field] = {"a": va, "b": vb, "delta": delta, "pct": pct}
    return rows


DISPLAY_GROUPS: list[tuple[str, list[tuple[str, str]]]] = [
    (
        "Frame Pacing",
        [
            ("fps", "FPS"),
            ("draws", "Draws/frame"),
            ("gpu_p50", "GPU busy p50 (ms)"),
            ("gpu_p90", "GPU busy p90 (ms)"),
            ("span_p50", "Rec->GPU end p50 (ms)"),
            ("span_p90", "Rec->GPU end p90 (ms)"),
            ("rec_wall", "Replay wall (ms)"),
            ("rec_cpu", "Replay CPU (ms)"),
            ("floor_pct", "KGSL floor (%)"),
            ("thermal", "Thermal"),
        ],
    ),
    (
        "Pace Cost (ms/frame)",
        [
            ("cost_draws", "Draws"),
            ("cost_tex_prep", "Texture prepare"),
            ("cost_sub_start", "Submission start"),
            ("cost_commit", "Commit"),
            ("cost_other", "Other records"),
            ("draw_path_us", "Draw path (us/draw)"),
        ],
    ),
    (
        "Pace Work (ms/frame)",
        [
            ("work_queries", "Queries"),
            ("work_look_ahead", "Look-ahead"),
            ("work_memu_look_ahead", "Memu look-ahead"),
            ("work_dispatches", "Dispatches"),
            ("work_clears", "Clears"),
            ("work_uniform_updates", "Uniform updates"),
            ("work_the_rest", "The rest"),
        ],
    ),
    (
        "Pass Ends (window totals)",
        [
            ("pass_ends", "Total ends"),
            ("color_load", "Color load"),
            ("color_clear", "Color clear"),
            ("color_dont_care", "Color dont_care"),
            ("color_store", "Color store"),
            ("color_store_dont_care", "Color store_dont_care"),
        ],
    ),
]


def fmt_val(v: float | None) -> str:
    if v is None:
        return "n/a"
    if abs(v) >= 100 and float(v).is_integer():
        return f"{int(v)}"
    return f"{v:.3f}".rstrip("0").rstrip(".")


def fmt_delta(d: float | None, pct: float | None) -> str:
    if d is None:
        return "n/a"
    sign = "+" if d > 0 else ""
    d_str = f"{sign}{d:.3f}".rstrip("0").rstrip(".")
    if d_str in ("+", "-", "-0"):
        d_str = "0"
    if pct is None:
        return d_str
    p_sign = "+" if pct > 0 else ""
    return f"{d_str} ({p_sign}{pct:.1f}%)"


def render_markdown(report: dict) -> str:
    la = report["labelA"]
    lb = report["labelB"]
    lines: list[str] = [
        f"# Driver Benchmark Comparison: {lb} vs {la}",
        "",
        f"- **A ({la}):** `{', '.join(report['filesA'])}` ({report['windowCountA']} windows, {report['filteredCountA']} >= {report['minDraws']} draws)",
        f"- **B ({lb}):** `{', '.join(report['filesB'])}` ({report['windowCountB']} windows, {report['filteredCountB']} >= {report['minDraws']} draws)",
        "",
        "## Health & Stability",
        "",
        f"| Metric | {la} | {lb} | Delta (B - A) |",
        "|---|---:|---:|---:|",
    ]
    ha = report["healthA"]
    hb = report["healthB"]
    for key, label in (
        ("red_count", "[RED] lines"),
        ("gpu_hang_count", "GPU hang lines"),
        ("crash_count", "CRASH/Fatal signal"),
        ("mem_avail_min_mib", "MemAvailable min (MiB)"),
        ("mem_avail_last_mib", "MemAvailable last (MiB)"),
    ):
        va = ha.get(key)
        vb = hb.get(key)
        delta = (vb - va) if (va is not None and vb is not None) else None
        lines.append(f"| {label} | {fmt_val(va)} | {fmt_val(vb)} | {fmt_delta(delta, None)} |")

    for title, key in (
        (
            f"Matched-Draw Window (~{report['matchDraws']} draws)",
            "matched",
        ),
        (
            f"Median Across Windows (>= {report['minDraws']} draws)",
            "median",
        ),
    ):
        sec = report[key]
        lines.extend(["", f"## {title}", ""])
        if key == "matched":
            fa = sec.get("frameA")
            fb = sec.get("frameB")
            lines.append(f"Selected frames: A=frame `{fa}`, B=frame `{fb}`.")
            lines.append("")
        lines.append(f"| Metric | {la} | {lb} | Delta (B - A) |")
        lines.append("|---|---:|---:|---:|")
        diff = sec["diff"]
        for group_name, fields in DISPLAY_GROUPS:
            lines.append(f"| **{group_name}** | | | |")
            for fkey, flabel in fields:
                row = diff[fkey]
                lines.append(
                    f"| {flabel} | {fmt_val(row['a'])} | {fmt_val(row['b'])} | {fmt_delta(row['delta'], row['pct'])} |"
                )
    return "\n".join(lines) + "\n"


def render_text(report: dict) -> str:
    la = report["labelA"]
    lb = report["labelB"]
    lines: list[str] = [
        f"Benchmark Comparison: {lb} (B) vs {la} (A)",
        f"  A windows: {report['windowCountA']} total, {report['filteredCountA']} >= {report['minDraws']} draws",
        f"  B windows: {report['windowCountB']} total, {report['filteredCountB']} >= {report['minDraws']} draws",
        "",
        "Health & Stability:",
    ]
    ha = report["healthA"]
    hb = report["healthB"]
    for key, label in (
        ("red_count", "[RED]"),
        ("gpu_hang_count", "GPU hang"),
        ("crash_count", "CRASH/Fatal"),
        ("mem_avail_min_mib", "MemAvail min MiB"),
        ("mem_avail_last_mib", "MemAvail last MiB"),
    ):
        va = ha.get(key)
        vb = hb.get(key)
        delta = (vb - va) if (va is not None and vb is not None) else None
        lines.append(f"  {label:<24} A={fmt_val(va):>10}  B={fmt_val(vb):>10}  d={fmt_delta(delta, None)}")

    for title, key in (
        (f"Matched-Draw (~{report['matchDraws']} draws)", "matched"),
        (f"Median (>= {report['minDraws']} draws)", "median"),
    ):
        sec = report[key]
        extra = ""
        if key == "matched":
            extra = f" [A frame={sec.get('frameA')}, B frame={sec.get('frameB')}]"
        lines.extend(["", f"{title}{extra}:"])
        diff = sec["diff"]
        for group_name, fields in DISPLAY_GROUPS:
            lines.append(f"  [{group_name}]")
            for fkey, flabel in fields:
                row = diff[fkey]
                lines.append(
                    f"    {flabel:<24} A={fmt_val(row['a']):>9}  B={fmt_val(row['b']):>9}  d={fmt_delta(row['delta'], row['pct'])}"
                )
    return "\n".join(lines) + "\n"


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Compare two Peanuts Native driver benchmark logs or directories."
    )
    parser.add_argument("--a", required=True, help="Baseline log file or directory (A).")
    parser.add_argument("--b", required=True, help="Candidate log file or directory (B).")
    parser.add_argument("--label-a", default="A", help="Display label for A.")
    parser.add_argument("--label-b", default="B", help="Display label for B.")
    parser.add_argument(
        "--min-draws",
        type=int,
        default=1500,
        help="Minimum draws per frame for median window aggregation (default: 1500).",
    )
    parser.add_argument(
        "--match-draws",
        type=int,
        default=1755,
        help="Target draws per frame for matched-draw comparison (default: 1755).",
    )
    parser.add_argument("--json", type=Path, default=None, help="Optional JSON output path.")
    parser.add_argument("--md", type=Path, default=None, help="Optional Markdown output path.")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        files_a = resolve_log_files(args.a)
        files_b = resolve_log_files(args.b)
    except FileNotFoundError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    data_a = parse_logs(files_a)
    data_b = parse_logs(files_b)

    filt_a = [w for w in data_a["windows"] if w.get("draws", 0) >= args.min_draws]
    filt_b = [w for w in data_b["windows"] if w.get("draws", 0) >= args.min_draws]

    match_a = pick_matched_window(data_a["windows"], args.match_draws)
    match_b = pick_matched_window(data_b["windows"], args.match_draws)

    report = {
        "labelA": args.label_a,
        "labelB": args.label_b,
        "filesA": data_a["files"],
        "filesB": data_b["files"],
        "minDraws": args.min_draws,
        "matchDraws": args.match_draws,
        "windowCountA": len(data_a["windows"]),
        "windowCountB": len(data_b["windows"]),
        "filteredCountA": len(filt_a),
        "filteredCountB": len(filt_b),
        "healthA": data_a["health"],
        "healthB": data_b["health"],
        "matched": {
            "frameA": match_a.get("frame") if match_a else None,
            "frameB": match_b.get("frame") if match_b else None,
            "diff": build_diff(single_metrics(match_a), single_metrics(match_b)),
        },
        "median": {
            "diff": build_diff(median_metrics(filt_a), median_metrics(filt_b)),
        },
    }

    if args.json is not None:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8", newline="\n")

    md_text = render_markdown(report)
    if args.md is not None:
        args.md.parent.mkdir(parents=True, exist_ok=True)
        args.md.write_text(md_text, encoding="utf-8", newline="\n")

    sys.stdout.write(render_text(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
