#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 davdxpx
"""Where a frame's GPU time goes, from a Turnip trace.

  MESA_GPU_TRACES=print_csv MESA_GPU_TRACEFILE=<file> ... then
  trace_top.py <trace.csv[.gz]> [--frames N] [--top N] [--fps F]

An application with a present path of its own never tells Mesa that a frame ended. Give its frame
rate with --fps then, and the time span of the trace is used.

Render passes are grouped by size, mode and draw count class, compute by shader and group count.
"""
import argparse
import collections
import gzip
import re
import sys

FIELD = re.compile(r"(\w+)=([^,]*)")


def events(path):
    op = gzip.open if path.endswith(".gz") else open
    with op(path, "rt", encoding="utf-8", errors="replace") as f:
        for line in f:
            p = line.rstrip("\n").split(",", 4)
            if len(p) < 5 or not p[0].isdigit() or not p[2].isdigit():
                continue
            yield int(p[0]), int(p[1]), int(p[2]), p[3], dict((k, v.strip()) for k, v in FIELD.findall(p[4]))


def label(name, a):
    if name == "render_pass":
        why = []
        if a.get("lrz") == "false" or a.get("lrzDisabledAtDraw", "-1") not in ("-1", "0", ""):
            why.append(f"LRZ off: {a.get('lrzDisableReason', '')}@{a.get('lrzDisabledAtDraw', '')}")
        if a.get("lrzWriteDisableReason"):
            why.append(f"no LRZ write: {a['lrzWriteDisableReason']}@{a.get('lrzWriteDisabledAtDraw', '')}")
        if a.get("forceRenderModeReason"):
            why.append(f"forced: {a['forceRenderModeReason']}")
        mode = "gmem" if a.get("tiledRender") == "true" else "sysmem"
        return f"pass {a.get('width')}x{a.get('height')} att{a.get('attachment_count')} {mode} ubwc={a.get('ubwc', '')} " + "; ".join(why)
    if name.startswith("compute"):
        return f"{name} {a.get('cs_sha1', a.get('indirect', ''))[:12]} {a.get('num_groups_x', '')}x{a.get('num_groups_y', '')}x{a.get('num_groups_z', '')}"
    return name


def collect(evs):
    """Per frame: label -> [time ns, count, draws]. Only outermost begin/end pairs count."""
    frames = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0, 0]))
    open_ = {}
    for fr, batch, ns, ev, a in evs:
        ctx = a.get("ctx", "0")
        stack = open_.setdefault((ctx, batch), [])
        if ev.startswith("start_"):
            stack.append((ev[6:], ns, a))
        elif ev.startswith("end_"):
            name = ev[4:]
            while stack and stack[-1][0] != name:
                stack.pop()
            if not stack:
                continue
            _, t0, b = stack.pop()
            if any(s[0] != "cmd_buffer" and s[0] != "secondary_cmd_buffer" for s in stack) or name in ("cmd_buffer", "secondary_cmd_buffer"):
                continue
            e = frames[fr][label(name, {**b, **a})]
            e[0] += max(ns - t0, 0)
            e[1] += 1
            e[2] += int(a.get("drawCount", 0) or 0)
    return frames


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("trace")
    ap.add_argument("--frames", type=int, default=120, help="use the last N complete frames")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--fps", type=float, default=0)
    o = ap.parse_args()
    span = [None, 0]

    def timed(evs):
        for e in evs:
            span[0] = e[2] if span[0] is None else min(span[0], e[2])
            span[1] = max(span[1], e[2])
            yield e

    fr = collect(timed(events(o.trace)))
    keys = sorted(fr)[1:-1][-o.frames:]
    if o.fps:
        keys = sorted(fr)
    if not keys:
        sys.exit("no complete frames in the trace")
    tot = collections.defaultdict(lambda: [0, 0, 0])
    for k in keys:
        for lab, (t, c, d) in fr[k].items():
            x = tot[lab]
            x[0] += t
            x[1] += c
            x[2] += d
    n = (span[1] - span[0]) / 1e9 * o.fps if o.fps else len(keys)
    print(f"{n:.0f} frames, {sum(v[0] for v in tot.values()) / n / 1e6:.2f} ms GPU work a frame")
    for lab, (t, c, d) in sorted(tot.items(), key=lambda kv: -kv[1][0])[:o.top]:
        print(f"{t / n / 1e6:7.2f} ms  {c / n:6.1f}x  {d / n:7.0f} draws  {lab}")


def selftest():
    t = ["1,0,0,start_cmd_buffer,ctx=1", "1,0,10,start_render_pass,width=64, height=64, attachment_count=2, ctx=1", "1,0,11,start_draw_ib_sysmem,ctx=1",
         "1,0,29,end_draw_ib_sysmem,ctx=1", "1,0,30,end_render_pass,tiledRender=false, drawCount=7, lrz=true, ctx=1", "1,0,40,start_compute,num_groups_x=2, ctx=1",
         "1,0,45,end_compute,ctx=1", "1,0,50,end_cmd_buffer,ctx=1"]
    evs = [(int(p[0]), int(p[1]), int(p[2]), p[3], dict(FIELD.findall(p[4]))) for p in (x.split(",", 4) for x in t)]
    f = collect(evs)[1]
    assert sorted((v[0], v[1], v[2]) for v in f.values()) == [(5, 1, 0), (20, 1, 7)], dict(f)


if __name__ == "__main__":
    selftest()
    main()
