#!/usr/bin/env python3
"""Benchmark harness for tus.exe (tradeup-solver).

Runs `tus solve` over a matrix of {snapshot} x {threads} x {warm-start} and
prints a markdown table (nodes, nodes/s, wall time, capped flag) built
entirely from the solver's own JSON stats output (wall_secs is measured by
the solver around the solve() call only -- process startup/IO is excluded).

Usage:
    python scripts/bench.py snapshots/real_consumer.json snapshots/real_industrial.json \
        --threads 1,8 --warm 0,1 --node-budget 500000 --top-k 50 --max-collections 2

Real snapshots are gitignored; this script is committed and takes any
snapshot path(s) as arguments -- nothing snapshot-specific is hardcoded.
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile


def run_one(exe, snapshot, threads, warm, node_budget, top_k, max_collections, slots,
            dp_buckets=None, dp_state_cap=None, dp_trigger=None):
    with tempfile.TemporaryDirectory() as td:
        out_path = os.path.join(td, "out.json")
        cmd = [exe, "solve", snapshot,
               "--threads", str(threads),
               "--warm", "1" if warm else "0",
               "--top-k", str(top_k),
               "--max-collections", str(max_collections),
               "--out", out_path]
        if slots is not None:
            cmd += ["--slots", str(slots)]
        if node_budget is not None:
            cmd += ["--node-budget", str(node_budget)]
        if dp_buckets is not None:
            cmd += ["--dp-buckets", str(dp_buckets)]
        if dp_state_cap is not None:
            cmd += ["--dp-state-cap", str(dp_state_cap)]
        if dp_trigger is not None:
            cmd += ["--dp-trigger", str(dp_trigger)]
        popen_kwargs = {}
        if os.name == "nt":
            # Keep the user's machine responsive: run the solver at
            # below-normal priority (wall-clock numbers are still valid --
            # nodes/dp_pruned/capped are priority-independent, and wall time
            # is reported here as "measured at below-normal priority on a
            # shared interactive machine").
            popen_kwargs["creationflags"] = subprocess.BELOW_NORMAL_PRIORITY_CLASS
        proc = subprocess.run(cmd, capture_output=True, text=True, **popen_kwargs)
        if proc.returncode != 0:
            raise RuntimeError(
                f"tus solve failed (rc={proc.returncode}) for {snapshot}: "
                f"{proc.stderr.strip() or proc.stdout.strip()}"
            )
        with open(out_path, "r", encoding="utf-8") as f:
            doc = json.load(f)
        return doc["stats"]


def fmt_rate(nodes, wall_secs):
    if wall_secs <= 0:
        return "n/a"
    rate = nodes / wall_secs
    if rate >= 1e6:
        return f"{rate / 1e6:.1f}M/s"
    if rate >= 1e3:
        return f"{rate / 1e3:.1f}K/s"
    return f"{rate:.0f}/s"


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                  formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("snapshots", nargs="+", help="one or more snapshot JSON paths")
    ap.add_argument("--threads", default="1", help="comma-separated thread counts, e.g. 1,8")
    ap.add_argument("--warm", default="1", help="comma-separated 0/1 warm-start toggles")
    ap.add_argument("--node-budget", type=int, default=None, help="passthrough --node-budget")
    ap.add_argument("--top-k", type=int, default=50, help="passthrough --top-k")
    ap.add_argument("--max-collections", type=int, default=2, help="passthrough --max-collections")
    ap.add_argument("--slots", type=int, default=None, help="passthrough --slots")
    ap.add_argument("--dp-buckets", default=None,
                    help="comma-separated dp-buckets values, e.g. 0,64,128,256 "
                         "(passthrough --dp-buckets; omit to leave solver default)")
    ap.add_argument("--dp-state-cap", type=int, default=None, help="passthrough --dp-state-cap")
    ap.add_argument("--dp-trigger", type=float, default=None, help="passthrough --dp-trigger")
    ap.add_argument("--exe", default=os.path.join("build", "Release", "tus.exe"),
                    help="path to tus(.exe) binary")
    args = ap.parse_args()

    threads_list = [int(t) for t in args.threads.split(",")]
    warm_list = [w.strip() not in ("0", "false", "False") for w in args.warm.split(",")]
    dp_buckets_list = ([int(b) for b in args.dp_buckets.split(",")]
                        if args.dp_buckets is not None else [None])

    if not os.path.exists(args.exe):
        print(f"error: solver binary not found at {args.exe} (build it first)", file=sys.stderr)
        return 1

    rows = []
    for snapshot in args.snapshots:
        name = os.path.splitext(os.path.basename(snapshot))[0]
        for threads in threads_list:
            for warm in warm_list:
                for dp_buckets in dp_buckets_list:
                    print(f"# running {name} threads={threads} warm={int(warm)} "
                          f"dp_buckets={dp_buckets} ...", file=sys.stderr)
                    stats = run_one(args.exe, snapshot, threads, warm, args.node_budget,
                                     args.top_k, args.max_collections, args.slots,
                                     dp_buckets, args.dp_state_cap, args.dp_trigger)
                    nodes = stats["nodes"]
                    wall = stats["wall_secs"]
                    capped = bool(stats["capped"])
                    rows.append({
                        "snapshot": name,
                        "threads": threads,
                        "warm": "on" if warm else "off",
                        "dp_buckets": dp_buckets,
                        "nodes": nodes,
                        "dp_pruned": stats.get("dp_pruned", 0),
                        "rate": fmt_rate(nodes, wall),
                        "wall": wall,
                        "capped": capped,
                    })

    print()
    if args.dp_buckets is not None:
        print("| snapshot | threads | warm | dp_buckets | nodes | dp_pruned | nodes/s | wall (s) | capped |")
        print("|---|---|---|---|---|---|---|---|---|")
        for r in rows:
            cap = "[CAPPED — NOT EXACT]" if r["capped"] else "exact"
            print(f"| {r['snapshot']} | {r['threads']} | {r['warm']} | {r['dp_buckets']} | "
                  f"{r['nodes']:,} | {r['dp_pruned']:,} | {r['rate']} | {r['wall']:.2f} | {cap} |")
    else:
        print("| snapshot | threads | warm | nodes | nodes/s | wall (s) | capped |")
        print("|---|---|---|---|---|---|---|")
        for r in rows:
            cap = "[CAPPED — NOT EXACT]" if r["capped"] else "exact"
            print(f"| {r['snapshot']} | {r['threads']} | {r['warm']} | {r['nodes']:,} | "
                  f"{r['rate']} | {r['wall']:.2f} | {cap} |")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
