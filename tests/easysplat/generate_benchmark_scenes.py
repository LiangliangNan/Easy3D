#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate deterministic binary SH degree 3 PLY scenes for EasySplat benchmarks.

The files are written to a caller-selected directory and are not committed.
Example:
    python3 tests/easysplat/generate_benchmark_scenes.py /tmp/easysplat_bench
"""

import argparse
from pathlib import Path

import numpy as np


NAMES = (
    ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2"]
    + [f"f_rest_{i}" for i in range(45)]
    + ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
)
DEFAULT_SIZES = (25000, 250000, 1000000, 4000000)
CHUNK = 100000


def write_scene(path, count):
    header = ["ply", "format binary_little_endian 1.0", f"element vertex {count}"]
    header += [f"property float {name}" for name in NAMES]
    header += ["end_header"]
    rng = np.random.default_rng(12345 + count)
    with open(path, "wb") as f:
        f.write(("\n".join(header) + "\n").encode("ascii"))
        remaining = count
        while remaining:
            n = min(CHUNK, remaining)
            data = np.empty((n, len(NAMES)), dtype="<f4")
            data[:, 0:3] = rng.uniform(-0.8, 0.8, (n, 3))
            data[:, 3:6] = rng.uniform(-1.0, 1.0, (n, 3))
            data[:, 6:51] = rng.normal(0.0, 0.15, (n, 45))
            data[:, 51] = rng.uniform(-1.0, 1.0, n)
            data[:, 52:55] = rng.uniform(-6.5, -4.5, (n, 3))
            q = rng.normal(size=(n, 4))
            q /= np.linalg.norm(q, axis=1, keepdims=True)
            data[:, 55:59] = q
            f.write(data.tobytes())
            remaining -= n
    print(f"{path}: {count} splats, {path.stat().st_size / (1024 * 1024):.1f} MiB")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out_dir", nargs="?", default="/tmp/easysplat_benchmark_scenes")
    parser.add_argument("--sizes", type=int, nargs="+", default=list(DEFAULT_SIZES))
    args = parser.parse_args()
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    for count in args.sizes:
        write_scene(out_dir / f"scene_{count}.ply", count)


if __name__ == "__main__":
    main()
