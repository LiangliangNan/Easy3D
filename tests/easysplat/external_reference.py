#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare EasySplat's reference images with the original 3DGS CUDA rasterizer.

This optional developer check uses Inria's original
diff-gaussian-rasterization package (https://github.com/graphdeco-inria/diff-gaussian-rasterization)
to render the same PLY fixtures and cameras as reference_rasterizer.py.

It is not part of the normal build because it needs PyTorch, CUDA, and the
original rasterizer. Run it on a CUDA machine with those packages installed:

    python3 tests/easysplat/external_reference.py \
        --reference-dir build/tests/easysplat/reference \
        --out-dir build/tests/easysplat/external_reference --write

The --write step saves the external reference PNG images and a manifest in
the output directory (normally the build tree; do not commit them). Without
--write, the script compares generated external images with the CPU reference
images and exits nonzero when a case exceeds the tolerance. The CMake target
`easysplat_external_reference` runs the --write step for the build tree.
"""

import argparse
import json
import math
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from reference_rasterizer import CASES, read_ply, sigmoid  # noqa: E402

# Tolerances for comparison with the original CUDA rasterizer. The original
# rasterizer has a different edge rule (no 3-sigma edge subtraction) and uses
# float precision, so the limits are wider than the CPU reference tolerances.
EXTERNAL_MEAN_LIMIT = 1.0
EXTERNAL_MAX_LIMIT = 12
EXTERNAL_OVER_8_LIMIT = 0

# Cases that intentionally do not use the original rasterizer as reference:
# original equal-depth order is not stable, it culls splat centers at z <= 0.2,
# and it does not apply the SuperSplat screen-size clamp.
EXCLUDED_CASES = {
    "tie": "EasySplat defines a stable PLY-order tie-break; the original sort is not stable",
    "near_plane": "the original rasterizer culls centers at depth <= 0.2 and does not clamp screen radius",
    "large_radius": "the original rasterizer does not apply the SuperSplat screen-size clamp",
}
EXTERNAL_CASES = [case for case in CASES if case[0] not in EXCLUDED_CASES]


def build_tensors(ply_path, camera, sh_degree):
    import torch

    props, count = read_ply(ply_path)
    rest_names = sorted(
        [name for name in props if name.startswith("f_rest_")],
        key=lambda name: int(name.rsplit("_", 1)[1]),
    )
    degree = {0: 0, 9: 1, 24: 2, 45: 3}[len(rest_names)]
    if sh_degree != degree:
        raise ValueError(f"{ply_path}: fixture degree {degree} != requested {sh_degree}")
    rest_count = len(rest_names)
    per_channel = rest_count // 3
    coeff_count = (sh_degree + 1) ** 2

    means = np.column_stack([props["x"], props["y"], props["z"]]).astype(np.float32)
    scales = np.exp(np.column_stack([props["scale_0"], props["scale_1"], props["scale_2"]])).astype(np.float32)
    quats = np.column_stack([props["rot_0"], props["rot_1"], props["rot_2"], props["rot_3"]]).astype(np.float32)
    opacities = np.array([min(0.99, sigmoid(v)) for v in props["opacity"]], dtype=np.float32)

    # Original rasterizer layout: shs is [N, K, 3] (K = (degree + 1)^2),
    # with the constant term first. PLY f_rest_* is channel-major.
    colors = np.zeros((count, coeff_count, 3), dtype=np.float32)
    for channel, name in enumerate(("f_dc_0", "f_dc_1", "f_dc_2")):
        colors[:, 0, channel] = props[name]
    for channel in range(3):
        for k in range(1, coeff_count):
            colors[:, k, channel] = props[f"f_rest_{channel * per_channel + (k - 1)}"]

    # EasySplat uses the OpenGL camera convention (-Z forward). The original
    # rasterizer expects +Z forward in camera space, with the same right-handed
    # X/Y axes. Flip Z after translating to the camera position, then flip the
    # image rows when comparing.
    cam = np.asarray(camera, dtype=np.float32)
    viewmats = np.eye(4, dtype=np.float32)
    viewmats[2, 2] = -1.0
    viewmats[:3, 3] = np.array([-cam[0], -cam[1], cam[2]], dtype=np.float32)
    return (
        torch.from_numpy(means).cuda(),
        torch.from_numpy(scales).cuda(),
        torch.from_numpy(quats).cuda(),
        torch.from_numpy(opacities).cuda(),
        torch.from_numpy(colors).cuda(),
        torch.from_numpy(viewmats).cuda(),
        degree,
    )


def render_original(ply_path, camera, background, width, height, sh_degree):
    import torch
    from diff_gaussian_rasterization import GaussianRasterizationSettings, GaussianRasterizer

    means, scales, quats, opacities, colors, viewmats, degree = build_tensors(ply_path, camera, sh_degree)

    fov_y = math.pi / 4.0
    fov_x = 2.0 * math.atan(math.tan(fov_y * 0.5) * width / height)
    near, far = 0.1, 100.0
    tanfovx = math.tan(fov_x * 0.5)
    tanfovy = math.tan(fov_y * 0.5)

    # Same OpenGL-style projection as reference_rasterizer.py and gsplat's
    # rasterization_inria_wrapper: matrices are passed transposed
    # (column-major) to the CUDA rasterizer.
    world_view_transform = viewmats.transpose(0, 1)
    projection_matrix = torch.zeros((4, 4), dtype=torch.float32, device="cuda")
    znear, zfar = near, far
    top = tanfovy * znear
    bottom = -top
    right = tanfovx * znear
    left = -right
    projection_matrix[0, 0] = 2.0 * znear / (right - left)
    projection_matrix[1, 1] = 2.0 * znear / (top - bottom)
    projection_matrix[2, 2] = zfar / (zfar - znear)
    projection_matrix[2, 3] = -(zfar * znear) / (zfar - znear)
    projection_matrix[3, 2] = 1.0
    projection_matrix = projection_matrix.transpose(0, 1)
    full_proj_transform = world_view_transform @ projection_matrix
    camera_center = world_view_transform.inverse()[3, :3]

    bg = torch.tensor(background, dtype=torch.float32, device="cuda")
    settings = GaussianRasterizationSettings(
        image_height=height,
        image_width=width,
        tanfovx=tanfovx,
        tanfovy=tanfovy,
        bg=bg,
        scale_modifier=1.0,
        viewmatrix=world_view_transform,
        projmatrix=full_proj_transform,
        sh_degree=degree,
        campos=camera_center,
        prefiltered=False,
        debug=False,
    )
    rasterizer = GaussianRasterizer(raster_settings=settings)
    means2d = torch.zeros_like(means, requires_grad=True)
    rendered, _ = rasterizer(
        means3D=means,
        means2D=means2d,
        shs=colors,
        opacities=opacities.unsqueeze(-1),
        scales=scales,
        rotations=quats,
    )
    # CUDA output is [3, H, W] in row-major top-to-bottom order. The caller
    # flips it to match EasySplat's top-left image with +Y up.
    image = rendered.detach().cpu().permute(1, 2, 0).numpy()
    image = np.clip(image, 0.0, 1.0)
    return np.rint(image * 255.0).astype(np.uint8)


def compare_images(actual, expected):
    diff = np.abs(actual.astype(np.int32) - expected.astype(np.int32))
    return {
        "mean": float(diff.mean()),
        "max": int(diff.max()),
        "over8": int((diff > 8).sum()),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-dir", type=Path, required=True,
                        help="Directory with generated PLY fixtures and CPU reference PNGs")
    parser.add_argument("--out-dir", type=Path, required=True,
                        help="Directory with external reference PNGs and manifest.json")
    parser.add_argument("--write", action="store_true",
                        help="Render and save external reference PNGs into --out-dir")
    parser.add_argument("--device", type=int, default=0)
    parser.add_argument("--rasterizer-commit", default=os.environ.get(
        "EASYSPLAT_RASTERIZER_COMMIT", "unknown"),
        help="Git commit of the diff-gaussian-rasterization checkout")
    args = parser.parse_args()

    import torch
    from diff_gaussian_rasterization import __file__ as rasterizer_file

    torch.cuda.set_device(args.device)
    device_name = torch.cuda.get_device_name(args.device)
    print(f"external rasterizer device: {device_name}")
    print(f"external rasterizer module: {rasterizer_file}")

    args.out_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = args.out_dir / "manifest.json"
    manifest = {
        "description": "Reference images rendered by Inria's original 3DGS CUDA rasterizer",
        "rasterizer": "graphdeco-inria/diff-gaussian-rasterization",
        "rasterizer_commit": args.rasterizer_commit,
        "device": device_name,
        "torch": torch.__version__,
        "cuda": torch.version.cuda,
        "image_origin": "top-left",
        "coordinate_adjustment": "EasySplat -Z camera mapped to original +Z camera, image rows flipped",
        "tolerances": {
            "mean": EXTERNAL_MEAN_LIMIT,
            "max": EXTERNAL_MAX_LIMIT,
            "over8": EXTERNAL_OVER_8_LIMIT,
        },
        "excluded_cases": EXCLUDED_CASES,
        "cases": [],
    }

    failures = 0
    for name, ply_name, camera, background, width, height in EXTERNAL_CASES:
        props, _ = read_ply(args.reference_dir / ply_name)
        degree = {0: 0, 9: 1, 24: 2, 45: 3}[
            len([key for key in props if key.startswith("f_rest_")])
        ]
        if args.write:
            image = render_original(
                args.reference_dir / ply_name, camera, background, width, height, degree
            )
            # Flip vertical row order because EasySplat's top-left image has
            # the OpenGL +Y axis pointing up, while the original rasterizer's
            # pixel row index increases with +Y.
            image = image[::-1].copy()
            Image.fromarray(image, "RGB").save(args.out_dir / f"{name}.png")
            manifest["cases"].append({
                "name": name,
                "ply": ply_name,
                "camera": list(camera),
                "background": list(background),
                "width": width,
                "height": height,
                "sh_degree": degree,
            })
        else:
            external = np.asarray(Image.open(args.out_dir / f"{name}.png").convert("RGB"))
            reference = np.asarray(Image.open(args.reference_dir / f"{name}.png").convert("RGB"))
            if external.shape != reference.shape:
                print(f"  {name}: shape differs {external.shape} vs {reference.shape}")
                failures += 1
                continue
            stats = compare_images(reference, external)
            ok = (stats["mean"] <= EXTERNAL_MEAN_LIMIT and
                  stats["max"] <= EXTERNAL_MAX_LIMIT and
                  stats["over8"] <= EXTERNAL_OVER_8_LIMIT)
            print(f"  external {name}: mean={stats['mean']:.6f} max={stats['max']} "
                  f"over8={stats['over8']} {'ok' if ok else 'FAIL'}")
            if not ok:
                failures += 1
            manifest["cases"].append({"name": name})

    if args.write:
        manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"wrote {len(EXTERNAL_CASES)} external reference images to {args.out_dir}")
    else:
        if failures:
            print(f"FAIL: {failures} external reference case(s) exceed tolerance")
            return 1
        print(f"PASS: all {len(EXTERNAL_CASES)} external reference cases are within tolerance")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
