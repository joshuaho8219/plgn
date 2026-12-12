#!/usr/bin/env python3
# Multistream Sync - resource usage benchmark (Linux)
# SPDX-License-Identifier: GPL-2.0-or-later
"""
Measures OBS process CPU time, resident memory and thread count with and
without Multistream Sync installed, under identical workloads:

  idle      OBS running, not streaming
  streaming primary stream + one Aitum output sharing the main encoder
            (without the plugin, the Aitum output is started through Aitum's
            own vendor request so both variants do the same work)

Uses the same environment variables as run_tests.py. Results are written to
$WORKDIR/benchmark.json and printed as a table.
"""

import json
import os
import statistics
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import run_tests as t  # noqa: E402

CLK_TCK = os.sysconf("SC_CLK_TCK")
PAGE = os.sysconf("SC_PAGE_SIZE")
WINDOW = int(os.environ.get("BENCH_WINDOW_SECONDS", "60"))
ROUNDS = int(os.environ.get("BENCH_ROUNDS", "2"))


def proc_sample(pid):
    with open(f"/proc/{pid}/stat") as f:
        fields = f.read().rsplit(")", 1)[1].split()
    cpu_ticks = int(fields[11]) + int(fields[12])  # utime + stime
    threads = int(fields[17])
    with open(f"/proc/{pid}/statm") as f:
        rss_pages = int(f.read().split()[1])
    return cpu_ticks, rss_pages * PAGE, threads


def measure(pid, seconds):
    c0, _, _ = proc_sample(pid)
    t0 = time.time()
    rss, thr = [], []
    while time.time() - t0 < seconds:
        time.sleep(1)
        _, r, n = proc_sample(pid)
        rss.append(r)
        thr.append(n)
    c1, _, _ = proc_sample(pid)
    elapsed = time.time() - t0
    return {"cpu_percent": 100.0 * (c1 - c0) / CLK_TCK / elapsed,
            "rss_mb": statistics.mean(rss) / 1048576,
            "threads_max": max(thr)}


def one_run(with_plugin):
    obs = t.OBS()
    obs.write_config(install_plugin=with_plugin)
    obs.start(expect_plugin=with_plugin)
    time.sleep(10)  # let startup work settle
    pid = obs.proc.pid
    res = {"idle": measure(pid, WINDOW)}

    obs.start_stream()
    t.wait_until(lambda: t.is_publishing("twitch", t.PRIMARY_KEY), 20)
    if not with_plugin:
        obs.client.send("CallVendorRequest", {"vendorName": "aitum-multistream", "requestType": "start_output",
                                              "requestData": {"name": "YouTube"}})
        obs.client.send("CallVendorRequest", {"vendorName": "aitum-multistream", "requestType": "start_output",
                                              "requestData": {"name": "YouTube Independent"}})
    ok = t.wait_until(lambda: t.secondary_live() and t.secondary_live(t.YT2_KEY, "youtube2"), 25)
    time.sleep(3)
    res["streaming"] = measure(pid, WINDOW)
    res["secondary_live"] = ok
    obs.stop_stream()
    if not with_plugin:
        for name in ("YouTube", "YouTube Independent"):
            obs.client.send("CallVendorRequest", {"vendorName": "aitum-multistream", "requestType": "stop_output",
                                                  "requestData": {"name": name}})
    t.wait_until(t.nothing_publishing, 30)
    obs.stop()
    return res


def main():
    import shutil
    if os.path.exists(t.WORKDIR):
        shutil.rmtree(t.WORKDIR)
    os.makedirs(t.WORKDIR)
    xvfb, nginx = t.Xvfb(), t.Nginx()
    xvfb.start()
    nginx.start()
    runs = {"without": [], "with": []}
    try:
        for i in range(ROUNDS):
            order = [False, True] if i % 2 == 0 else [True, False]
            for with_plugin in order:
                key = "with" if with_plugin else "without"
                t.log(f"round {i + 1}/{ROUNDS}: {key} plugin")
                runs[key].append(one_run(with_plugin))
    finally:
        nginx.stop()
        xvfb.stop()

    summary = {}
    for key, rs in runs.items():
        summary[key] = {}
        for phase in ("idle", "streaming"):
            summary[key][phase] = {m: statistics.mean(r[phase][m] for r in rs)
                                   for m in ("cpu_percent", "rss_mb", "threads_max")}
            summary[key][phase]["cpu_percent_runs"] = [round(r[phase]["cpu_percent"], 2) for r in rs]
    json.dump({"window_seconds": WINDOW, "rounds": ROUNDS, "runs": runs, "summary": summary},
              open(os.path.join(t.WORKDIR, "benchmark.json"), "w"), indent=2)

    print(f"\nWindow {WINDOW}s x {ROUNDS} rounds per variant (OBS process totals)")
    print(f"{'phase':10} {'metric':12} {'without':>10} {'with':>10} {'delta':>10}")
    for phase in ("idle", "streaming"):
        for m in ("cpu_percent", "rss_mb", "threads_max"):
            a, b = summary["without"][phase][m], summary["with"][phase][m]
            print(f"{phase:10} {m:12} {a:10.2f} {b:10.2f} {b - a:+10.2f}")
        print(f"{'':10} {'cpu runs':12} {str(summary['without'][phase]['cpu_percent_runs']):>10} "
              f"{str(summary['with'][phase]['cpu_percent_runs']):>10}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
