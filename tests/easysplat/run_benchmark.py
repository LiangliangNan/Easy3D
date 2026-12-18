#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the EasySplat benchmark with repeats and separate memory sampling.

Timed passes do not run any memory sampler, so polling nvidia-smi or /proc
cannot disturb the measured phases. Each scene is timed in separate runs
(default 3) and the median of each metric is printed. A separate memory-only
pass (load plus first frame, frames=0) samples process RSS and GPU memory.

Usage:
    python3 tests/easysplat/run_benchmark.py \
        /path/to/easy3d_easysplat_benchmark \
        /tmp/easysplat_benchmark_scenes --frames 5 --repeats 3
"""

import argparse
import json
import shlex
import statistics
import subprocess
import sys
import time
from pathlib import Path


STRING_KEYS = {"scene", "device", "driver"}


def gpu_memory_kb(pid):
    try:
        output = subprocess.check_output(
            ["nvidia-smi", "--query-compute-apps=pid,used_gpu_memory",
             "--format=csv,noheader,nounits"],
            stderr=subprocess.DEVNULL, text=True)
    except (OSError, subprocess.CalledProcessError):
        return 0
    for line in output.splitlines():
        parts = [p.strip() for p in line.split(",")]
        if len(parts) == 2 and parts[0] == str(pid):
            try:
                return int(float(parts[1])) * 1024
            except ValueError:
                pass
    return 0


def parse_result(output):
    result = {}
    for token in shlex.split(output.strip().splitlines()[-1]):
        if "=" in token:
            key, value = token.split("=", 1)
            result[key] = value
    return result


def run_one(binary, ply, frames, width, height, device, sample_memory):
    cmd = [binary, "--ply", str(ply), "--frames", str(frames),
           "--width", str(width), "--height", str(height)]
    if device:
        cmd += ["--device", device]
    peak_gpu = 0
    peak_rss = 0
    if sample_memory:
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        while proc.poll() is None:
            try:
                status = Path(f"/proc/{proc.pid}/status").read_text()
                for line in status.splitlines():
                    if line.startswith("VmRSS:"):
                        peak_rss = max(peak_rss, int(line.split()[1]))
            except (FileNotFoundError, ValueError):
                pass
            peak_gpu = max(peak_gpu, gpu_memory_kb(proc.pid))
            time.sleep(0.05)
        out, err = proc.communicate()
        returncode = proc.returncode
    else:
        completed = subprocess.run(cmd, capture_output=True, text=True)
        out, err, returncode = completed.stdout, completed.stderr, completed.returncode
    if returncode != 0:
        raise RuntimeError(f"{ply}: exit {returncode}: {err.strip()}")
    result = parse_result(out)
    if sample_memory:
        result["sampled_rss_peak_kb"] = str(peak_rss)
        result["sampled_gpu_peak_kb"] = str(peak_gpu)
    return result


def format_median(values, key):
    median = statistics.median(values)
    if key.endswith("_kb") or key.endswith("_bytes") or key in {"splats", "sh_degree", "width", "height"}:
        return str(int(round(median)))
    return f"{median:.3f}"


def median_result(results):
    combined = {}
    for key in results[0]:
        if key in STRING_KEYS:
            combined[key] = results[0][key]
        else:
            values = [float(result[key]) for result in results]
            combined[key] = format_median(values, key)
    return combined


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary")
    parser.add_argument("scene_dir")
    parser.add_argument("--frames", type=int, default=5)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--device", default="")
    parser.add_argument("--baseline", default="",
                        help="optional JSON baseline keyed by splat count for regression checks")
    parser.add_argument("--tolerance", type=float, default=1.25,
                        help="maximum allowed ratio over baseline metrics (default 1.25)")
    parser.add_argument("--targets", default="",
                        help="optional JSON performance targets keyed by WIDTHxHEIGHT then splat count")
    args = parser.parse_args()
    baseline = {}
    if args.baseline:
        baseline = json.loads(Path(args.baseline).read_text())
    targets = {}
    if args.targets:
        targets = json.loads(Path(args.targets).read_text()).get(f"{args.width}x{args.height}", {})
    repeats = max(1, args.repeats)
    scene_dir = Path(args.scene_dir)
    scenes = sorted(scene_dir.glob("scene_*.ply"), key=lambda p: int(p.stem.split("_")[1]))
    regression_failures = []
    target_failures = []
    for ply in scenes:
        count = int(ply.stem.split("_")[1])
        frames = args.frames if count <= 250000 else max(1, min(args.frames, 2))
        timed = [
            run_one(args.binary, ply, frames, args.width, args.height, args.device, False)
            for _ in range(repeats)
        ]
        result = median_result(timed)
        result["repeats"] = str(repeats)
        # Separate pass for memory sampling; it uses frames=0 (load plus first frame),
        # where the peak memory of loading and uploading the scene occurs.
        memory = run_one(args.binary, ply, 0, args.width, args.height, args.device, True)
        result["sampled_rss_peak_kb"] = memory["sampled_rss_peak_kb"]
        result["sampled_gpu_peak_kb"] = memory["sampled_gpu_peak_kb"]
        print(" ".join(f"{key}={value}" for key, value in result.items()), flush=True)
        limits = baseline.get(str(count), {})
        for key, limit in limits.items():
            if key in result and float(result[key]) > float(limit) * args.tolerance:
                regression_failures.append(
                    f"{count}: {key}={result[key]} exceeds baseline {limit} x {args.tolerance:.2f}")
        for key, limit in targets.get(str(count), {}).items():
            if key in result and float(result[key]) > float(limit):
                target_failures.append(
                    f"{count}: {key}={result[key]} exceeds target {limit}")
    failed = False
    for failure in regression_failures:
        print(f"REGRESSION: {failure}", file=sys.stderr)
        failed = True
    for failure in target_failures:
        print(f"TARGET MISS: {failure}", file=sys.stderr)
        failed = True
    if failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
