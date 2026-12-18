#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Independent CPU reference for EasySplat's 3D Gaussian Splatting math.

The equations follow the original 3D Gaussian Splatting implementation
(graphdeco-inria/gaussian-splatting and diff-gaussian-rasterization):
SH constants/order, quaternion-to-rotation, covariance, low-pass sigma,
2D conic Gaussian alpha with a zero edge, and far-to-near tile order. The rasterizer uses
double precision on the CPU so it is independent from SplatModel's code.

The build generates the reference fixtures and images with this script:
    python3 tests/easysplat/reference_rasterizer.py --out-dir <directory>

It writes or overwrites the PLY fixtures and reference images/tables in the
given output directory.
"""

import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image


WIDTH = 128
HEIGHT = 96
FOV_Y = math.pi / 4.0
NEAR = 0.1
FAR = 100.0
BACKGROUND = np.array([1.0, 1.0, 1.0], dtype=np.float64)

SH_C0 = 0.28209479177387814
SH_C1 = 0.4886025119029199
SH_C2 = [
    1.0925484305920792,
    -1.0925484305920792,
    0.31539156525252005,
    -1.0925484305920792,
    0.5462742152960396,
]
SH_C3 = [
    -0.5900435899266435,
    2.890611442640554,
    -0.4570457994644658,
    0.3731763325901154,
    -0.4570457994644658,
    1.445305721320277,
    -0.5900435899266435,
]


def projection_matrix(width, height):
    aspect = float(width) / float(height)
    f = 1.0 / math.tan(FOV_Y * 0.5)
    proj = np.zeros((4, 4), dtype=np.float64)
    proj[0, 0] = f / aspect
    proj[1, 1] = f
    proj[2, 2] = (NEAR + FAR) / (NEAR - FAR)
    proj[2, 3] = 2.0 * NEAR * FAR / (NEAR - FAR)
    proj[3, 2] = -1.0
    return proj


def view_matrix(camera_position):
    view = np.eye(4, dtype=np.float64)
    view[:3, 3] = -np.asarray(camera_position, dtype=np.float64)
    return view


def write_ply_variant(path, rows, names, ascii_format=False, comments=()):
    header = ["ply", f"format {'ascii' if ascii_format else 'binary_little_endian'} 1.0"]
    header += [f"comment {comment}" for comment in comments]
    header += [f"element vertex {len(rows)}"]
    header += [f"property float {name}" for name in names]
    header += ["end_header"]
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as f:
        f.write(("\n".join(header) + "\n").encode("ascii"))
        if ascii_format:
            for row in rows:
                assert len(row) == len(names), (len(row), len(names))
                f.write((" ".join(f"{float(value):.9g}" for value in row) + "\n").encode("ascii"))
        else:
            data = np.asarray(rows, dtype="<f4")
            assert data.shape == (len(rows), len(names)), data.shape
            f.write(data.tobytes())


def write_ply(path, splats, degree):
    rest_count = {0: 0, 1: 9, 2: 24, 3: 45}[degree]
    names = ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2"]
    names += [f"f_rest_{i}" for i in range(rest_count)]
    names += ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
    write_ply_variant(path, splats, names)


def read_ply(path):
    with open(path, "rb") as f:
        raw = f.read()
    marker = b"end_header\n"
    end = raw.index(marker) + len(marker)
    header = raw[:end].decode("ascii").splitlines()
    count = 0
    props = []
    for line in header:
        parts = line.split()
        if len(parts) >= 3 and parts[0] == "element" and parts[1] == "vertex":
            count = int(parts[2])
        elif len(parts) >= 3 and parts[0] == "property" and parts[1] == "float":
            props.append(parts[2])
    values = np.frombuffer(raw[end:], dtype="<f4", count=count * len(props)).reshape(count, len(props))
    return {name: values[:, i].astype(np.float64) for i, name in enumerate(props)}, count


def make_splat(position, dc, degree, rest=None, opacity=0.0, log_scale=(-1.5, -1.5, -1.5),
               rotation=(1.0, 0.0, 0.0, 0.0)):
    rest_count = {0: 0, 1: 9, 2: 24, 3: 45}[degree]
    rest_values = [0.0] * rest_count if rest is None else list(rest)
    assert len(rest_values) == rest_count
    return [*position, *dc, *rest_values, opacity, *log_scale, *rotation]


def variant_row(splat, degree, names):
    rest_count = {0: 0, 1: 9, 2: 24, 3: 45}[degree]
    standard = ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2"]
    standard += [f"f_rest_{i}" for i in range(rest_count)]
    standard += ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
    values = dict(zip(standard, splat))
    values.update({"nx": 0.0, "ny": 0.0, "nz": 1.0})
    return [values[name] for name in names]


def sigmoid(value):
    return 1.0 / (1.0 + math.exp(-max(-80.0, min(80.0, float(value)))))


def covariance_from_scale_quaternion(log_scale, w, x, y, z):
    """Official computeCov3D covariance matrix from scale and quaternion."""
    q = np.array([w, x, y, z], dtype=np.float64)
    length = np.linalg.norm(q)
    if length < 1e-8 or not np.isfinite(length):
        w, x, y, z = 1.0, 0.0, 0.0, 0.0
    else:
        q = q / length
        w, x, y, z = q
    # GLM stores the constructor values column-major; that code builds R^T.
    entries = [
        1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - w * z), 2.0 * (x * z + w * y),
        2.0 * (x * y + w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - w * x),
        2.0 * (x * z - w * y), 2.0 * (y * z + w * x), 1.0 - 2.0 * (x * x + y * y),
    ]
    r_glm = np.column_stack([entries[0:3], entries[3:6], entries[6:9]])
    # Official: M = S * R_glm, Sigma = transpose(M) * M = R_glm^T S^2 R_glm.
    scale = np.diag(np.exp([log_scale[0], log_scale[1], log_scale[2]]))
    m = scale @ r_glm
    return m.T @ m


def evaluate_sh(sh_dc, sh_rest, degree, direction):
    direction = np.asarray(direction, dtype=np.float64)
    norm = np.linalg.norm(direction)
    direction = direction / norm if norm > 1e-8 else np.array([0.0, 0.0, 1.0])
    x, y, z = direction
    xx, yy, zz = x * x, y * y, z * z
    xy, yz, xz = x * y, y * z, x * z
    rgb = []
    for c in range(3):
        rest = sh_rest[c * 15:c * 15 + 15] if degree > 0 else np.zeros(15)
        value = SH_C0 * sh_dc[c]
        if degree > 0:
            value += -SH_C1 * y * rest[0] + SH_C1 * z * rest[1] - SH_C1 * x * rest[2]
        if degree > 1:
            value += (
                SH_C2[0] * xy * rest[3]
                + SH_C2[1] * yz * rest[4]
                + SH_C2[2] * (2.0 * zz - xx - yy) * rest[5]
                + SH_C2[3] * xz * rest[6]
                + SH_C2[4] * (xx - yy) * rest[7]
            )
        if degree > 2:
            value += (
                SH_C3[0] * y * (3.0 * xx - yy) * rest[8]
                + SH_C3[1] * xy * z * rest[9]
                + SH_C3[2] * y * (4.0 * zz - xx - yy) * rest[10]
                + SH_C3[3] * z * (2.0 * zz - 3.0 * xx - 3.0 * yy) * rest[11]
                + SH_C3[4] * x * (4.0 * zz - xx - yy) * rest[12]
                + SH_C3[5] * z * (xx - yy) * rest[13]
                + SH_C3[6] * x * (xx - 3.0 * yy) * rest[14]
            )
        # Official forward pass clamps negative values; the final image clamps to [0, 1].
        rgb.append(max(value + 0.5, 0.0))
    return np.array(rgb, dtype=np.float64)


def project_splats(ply_path, camera_position, width=WIDTH, height=HEIGHT):
    props, count = read_ply(ply_path)
    rest_names = sorted(
        [name for name in props if name.startswith("f_rest_")],
        key=lambda name: int(name.rsplit("_", 1)[1]),
    )
    degree = {0: 0, 9: 1, 24: 2, 45: 3}[len(rest_names)]
    rest_count = len(rest_names)
    view = view_matrix(camera_position)
    projection = projection_matrix(width, height)
    camera = np.asarray(camera_position, dtype=np.float64)
    max_radius_limit = 3.0 * min(1024.0, float(min(width, height))) / math.sqrt(8.0)
    splats = []

    for i in range(count):
        position = np.array([props["x"][i], props["y"][i], props["z"][i]], dtype=np.float64)
        log_scale = (props["scale_0"][i], props["scale_1"][i], props["scale_2"][i])
        w, x, y, z = (props["rot_0"][i], props["rot_1"][i], props["rot_2"][i], props["rot_3"][i])
        opacity = min(0.99, sigmoid(props["opacity"][i]))
        if opacity <= 1e-4:
            continue
        cov = covariance_from_scale_quaternion(log_scale, w, x, y, z)

        view_pos = np.array([position[0] - camera[0], position[1] - camera[1], position[2] - camera[2], 1.0])
        view_p = view_pos[:3]
        depth = -view_p[2]
        if depth <= NEAR:
            continue
        clip = projection @ view_pos
        cx, cy, cw = clip[0], clip[1], clip[3]
        screen_x = (0.5 * cx / cw + 0.5) * width
        screen_y = (0.5 - 0.5 * cy / cw) * height

        # EWA 2D covariance from the analytic projection Jacobian at the center.
        jac = np.zeros((2, 3), dtype=np.float64)
        inv_w2 = 1.0 / (cw * cw)
        for k in range(3):
            dx = (projection[0, k] * cw - cx * projection[3, k]) * inv_w2
            dy = (projection[1, k] * cw - cy * projection[3, k]) * inv_w2
            jac[0, k] = 0.5 * width * dx
            jac[1, k] = -0.5 * height * dy
        cov2 = jac @ cov @ jac.T
        a = cov2[0, 0] + 0.3
        b = cov2[0, 1]
        c = cov2[1, 1] + 0.3
        det = a * c - b * b
        if det <= 0.0:
            continue
        mid = 0.5 * (a + c)
        disc = math.sqrt(max(0.0, 0.25 * (a - c) ** 2 + b * b))
        lambda1 = max(1e-6, mid + disc)
        lambda2 = max(1e-6, mid - disc)
        radius1 = 3.0 * math.sqrt(lambda1)
        radius2 = 3.0 * math.sqrt(lambda2)
        max_radius_unclamped = max(radius1, radius2)
        if not (max_radius_unclamped > 0.0) or not math.isfinite(max_radius_unclamped):
            continue
        # Match SuperSplat's screen-size clamp: limit the projected 3-sigma
        # radius to 3/sqrt(8) * min(1024, min(width, height)). The renderers
        # use the clamped axes, which is equivalent to scaling the 2D
        # covariance by the squared scale.
        if max_radius_unclamped > max_radius_limit:
            scale = max_radius_limit / max_radius_unclamped
            radius1 *= scale
            radius2 *= scale
            a *= scale * scale
            b *= scale * scale
            c *= scale * scale
        max_radius = max(radius1, radius2)
        if screen_x + max_radius < 0.0 or screen_x - max_radius > width or \
                screen_y + max_radius < 0.0 or screen_y - max_radius > height:
            continue
        theta = 0.5 * math.atan2(2.0 * b, a - c)
        ct, st = math.cos(theta), math.sin(theta)
        axis1 = np.array([ct * radius1, st * radius1])
        axis2 = np.array([-st * radius2, ct * radius2])
        center = np.array([screen_x, screen_y])
        p0 = center - axis1 - axis2
        p1 = center + axis1 - axis2
        p2 = center + axis1 + axis2
        p3 = center - axis1 + axis2

        dc = np.array([props["f_dc_0"][i], props["f_dc_1"][i], props["f_dc_2"][i]])
        # PLY f_rest_* is channel-major (R's coefficients, then G, then B).
        rest = np.zeros(45, dtype=np.float64)
        if degree > 0:
            per_channel = rest_count // 3
            for channel in range(3):
                for k in range(per_channel):
                    rest[channel * 15 + k] = props[f"f_rest_{channel * per_channel + k}"][i]
        direction = position - camera
        color = evaluate_sh(dc, rest, degree, direction)
        splats.append({
            "index": i,
            "depth": depth,
            "center": center,
            "cov2": (a, b, c),
            "p0": p0, "p1": p1, "p2": p2, "p3": p3,
            "color": color,
            "opacity": opacity,
        })

    # Far-to-near; equal depths keep the original order (stable tie-break).
    splats.sort(key=lambda s: (-s["depth"], s["index"]))
    return splats, degree


def render_image(splats, background=BACKGROUND, width=WIDTH, height=HEIGHT):
    # Start with the background and blend far-to-near: this equals C + T * background.
    image = np.tile(background, (height, width, 1)).astype(np.float64)
    pixels_x = np.arange(width, dtype=np.float64) + 0.5
    pixels_y = np.arange(height, dtype=np.float64) + 0.5
    xx, yy = np.meshgrid(pixels_x, pixels_y)
    edge = math.exp(-4.5)
    for splat in splats:
        a, b, c = splat["cov2"]
        det = a * c - b * b
        inv = 1.0 / det
        conic_xx = c * inv
        conic_xy = -b * inv
        conic_yy = a * inv
        dx = splat["center"][0] - xx
        dy = splat["center"][1] - yy
        power = -0.5 * (conic_xx * dx * dx + conic_yy * dy * dy) - conic_xy * dx * dy
        # The 3-sigma quad maps r2 = u^2 + v^2 = -power / 4.5, like the CPU
        # radial texture and the GPU fragment shader.
        r2 = np.maximum(-power / 4.5, 0.0)
        radial = np.where((r2 < 1.0), (np.exp(-4.5 * np.minimum(r2, 1.0)) - edge) / (1.0 - edge), 0.0)
        alpha = np.minimum(0.99, splat["opacity"] * np.clip(radial, 0.0, 1.0))
        alpha = np.where(alpha >= 1.0 / 255.0, alpha, 0.0)
        image = image * (1.0 - alpha[..., None]) + splat["color"] * alpha[..., None]
    image = np.clip(image, 0.0, 1.0)
    return np.rint(image * 255.0).astype(np.uint8)


def write_reference_table(path, degree, splats):
    with open(path, "w", encoding="ascii") as f:
        f.write(f"# degree {degree}\n")
        f.write("# p0x p0y p1x p1y p2x p2y p3x p3y r g b opacity\n")
        for splat in splats:
            values = [
                *splat["p0"], *splat["p1"], *splat["p2"], *splat["p3"],
                *splat["color"], splat["opacity"],
            ]
            f.write(" ".join(f"{value:.9g}" for value in values) + "\n")


def build_fixtures(out_dir):
    fixtures = {}

    # Degree 0: warm orange, centered splat.
    fixtures["sh0.ply"] = (0, [
        make_splat((0.0, 0.0, 0.0), (1.22, -1.08, -1.42), 0, opacity=2.0,
                   log_scale=(-1.5, -1.5, -1.5)),
    ])

    # Degree 1: off-axis direction changes the x/y/z SH terms.
    rest1 = [0.11 * ((i % 7) - 3) for i in range(9)]
    fixtures["sh1.ply"] = (1, [
        make_splat((0.4, -0.3, 0.0), (0.1, -0.2, 0.3), 1, rest=rest1, opacity=1.2,
                   log_scale=(-1.3, -1.3, -1.3)),
    ])

    rest2 = [0.08 * ((i % 11) - 5) for i in range(24)]
    fixtures["sh2.ply"] = (2, [
        make_splat((0.4, -0.3, 0.0), (0.1, -0.2, 0.3), 2, rest=rest2, opacity=1.2,
                   log_scale=(-1.3, -1.3, -1.3)),
    ])

    rest3 = [0.06 * ((i % 13) - 6) for i in range(45)]
    fixtures["sh3.ply"] = (3, [
        make_splat((0.4, -0.3, 0.0), (0.1, -0.2, 0.3), 3, rest=rest3, opacity=1.2,
                   log_scale=(-1.3, -1.3, -1.3)),
    ])

    # Rotated anisotropic Gaussian: catches rotation transpose/sign errors.
    quat = np.array([0.62, 0.28, -0.44, 0.58], dtype=np.float64)
    quat /= np.linalg.norm(quat)
    fixtures["rotated.ply"] = (0, [
        make_splat((0.0, 0.0, 0.0), (1.42, -0.354, -1.24), 0, opacity=1.8,
                   log_scale=(-2.2, -1.0, -1.6), rotation=tuple(quat)),
    ])

    # Two overlapping splats: blue far, red near.
    fixtures["overlap.ply"] = (0, [
        make_splat((-0.15, 0.0, -0.3), (-1.42, -1.063, 1.42), 0, opacity=1.4,
                   log_scale=(-1.2, -1.2, -1.2)),
        make_splat((0.15, 0.0, 0.3), (1.42, -1.24, -1.42), 0, opacity=1.4,
                   log_scale=(-1.2, -1.2, -1.2)),
    ])

    # Equal depth and equal position: stable index tie-break decides the top splat.
    fixtures["tie.ply"] = (0, [
        make_splat((0.0, 0.0, 0.0), (-1.063, 1.063, -1.063), 0, opacity=1.0,
                   log_scale=(-1.5, -1.5, -1.5)),
        make_splat((0.0, 0.0, 0.0), (1.42, 1.063, -1.42), 0, opacity=1.0,
                   log_scale=(-1.5, -1.5, -1.5)),
    ])

    # Data validation and extreme scale handling (not compared against an image reference).
    bad_rest = [float("nan")] + [0.0] * 8
    fixtures["validation.ply"] = (1, [
        make_splat((0.0, 0.0, 0.0), (-1.063, 1.063, -1.063), 1, opacity=1.0),
        make_splat((float("nan"), 0.0, 0.0), (0.0, 0.0, 0.0), 1),
        make_splat((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 1, opacity=float("inf")),
        make_splat((0.0, 0.0, 0.0), (float("nan"), 0.0, 0.0), 1),
        make_splat((0.1, 0.0, 0.0), (-1.063, 1.063, -1.063), 1, log_scale=(1000.0, -1.0, -1.0)),
        make_splat((-0.1, 0.0, 0.0), (1.063, -1.063, -1.063), 1, rotation=(0.0, 0.0, 0.0, 0.0)),
        make_splat((0.0, 0.1, 0.0), (0.0, 0.0, 0.0), 1, log_scale=(float("nan"), 0.0, 0.0)),
        make_splat((0.0, -0.1, 0.0), (0.0, 0.0, 0.0), 1, rotation=(float("nan"), 0.0, 0.0, 1.0)),
        make_splat((0.0, 0.0, 0.1), (0.0, 0.0, 0.0), 1, rest=bad_rest),
    ])

    # 301 splats: the single far outlier must not define the robust scene bounds.
    grid = []
    for i in range(300):
        x = (i % 20) / 20.0 - 0.5
        y = ((i // 20) % 15) / 15.0 - 0.5
        grid.append(make_splat((x, y, 0.0), (0.0, 0.0, 0.0), 0, opacity=0.5, log_scale=(-2.0, -2.0, -2.0)))
    grid.append(make_splat((1.0e6, 0.0, 0.0), (0.0, 0.0, 0.0), 0, opacity=0.5, log_scale=(-2.0, -2.0, -2.0)))
    fixtures["outliers.ply"] = (0, grid)

    # All-invalid PLY: load must fail with an error and no valid splats.
    fixtures["all_invalid.ply"] = (0, [
        make_splat((float("nan"), 0.0, 0.0), (0.0, 0.0, 0.0), 0),
    ])

    # RGB clamp: negative channels clamp to 0, a channel above 1 clamps at output.
    fixtures["clamp.ply"] = (0, [
        make_splat((0.0, 0.0, 0.0), (-2.0, -10.0, 2.0), 0, opacity=2.0,
                   log_scale=(-1.5, -1.5, -1.5)),
    ])

    # Near-plane crossing: the center is just in front of the near plane at depth 0.15,
    # so the radius must clamp to the screen-size limit.
    fixtures["near_plane.ply"] = (0, [
        make_splat((0.0, 0.0, 3.9), (-1.063, 1.063, -1.063), 0, opacity=1.0, log_scale=(0.0, 0.0, 0.0)),
    ])

    # Large-radius splat with a moderate depth: the projected radius is clamped.
    fixtures["large_radius.ply"] = (0, [
        make_splat((0.0, 0.0, 3.4), (1.3, -1.0, -1.2), 0, opacity=1.5,
                   log_scale=(0.1, -0.1, 0.15)),
    ])

    # Low-opacity splats: the 1/255 alpha cutoff shapes their visible edges.
    fixtures["alpha_edge.ply"] = (0, [
        make_splat((0.0, 0.0, 0.0), (1.22, -1.08, -1.42), 0, opacity=-1.2,
                   log_scale=(-1.5, -1.5, -1.5)),
        make_splat((0.12, 0.05, 0.05), (-1.42, -1.06, 1.42), 0, opacity=-3.2,
                   log_scale=(-1.9, -1.9, -1.9)),
    ])

    # Zero/tiny-opacity culling: the low-opacity splat must be dropped before projection.
    fixtures["invisible.ply"] = (0, [
        make_splat((0.0, 0.0, 0.0), (2.0, 0.0, 0.0), 0, opacity=-10.0, log_scale=(-1.5, -1.5, -1.5)),
        make_splat((0.0, 0.0, 0.0), (2.0, 0.0, 0.0), 0, opacity=10.0, log_scale=(-1.5, -1.5, -1.5)),
    ])

    for name, (degree, splats) in fixtures.items():
        write_ply(out_dir / name, splats, degree)

    # Compatibility matrix: common 3DGS exporters and layout variations.
    # Each variant has one splat with known position, DC, and first SH value.
    def variant_splat(degree, position, dc, opacity=1.0):
        rest = [0.01 * (i + 1) for i in range({0: 0, 1: 9, 2: 24, 3: 45}[degree])]
        return make_splat(position, dc, degree, rest=rest, opacity=opacity,
                          log_scale=(-1.4, -1.4, -1.4))

    graphdeco_names = ["x", "y", "z", "nx", "ny", "nz", "f_dc_0", "f_dc_1", "f_dc_2"]
    graphdeco_names += [f"f_rest_{i}" for i in range(45)]
    graphdeco_names += ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
    graphdeco_splat = variant_splat(3, (0.4, -0.3, 0.0), (0.1, -0.2, 0.3), opacity=1.2)
    write_ply_variant(out_dir / "variant_graphdeco_sh3.ply",
                      [variant_row(graphdeco_splat, 3, graphdeco_names)], graphdeco_names)

    postshot_names = ["rot_0", "rot_1", "rot_2", "rot_3", "scale_0", "scale_1", "scale_2",
                      "opacity"]
    postshot_names += [f"f_rest_{i}" for i in range(45)]
    postshot_names += ["f_dc_0", "f_dc_1", "f_dc_2", "z", "y", "x", "nx", "ny", "nz"]
    postshot_splat = variant_splat(3, (-0.2, 0.1, 0.3), (0.2, 0.1, -0.1), opacity=0.5)
    write_ply_variant(out_dir / "variant_postshot_sh3.ply",
                      [variant_row(postshot_splat, 3, postshot_names)], postshot_names,
                      comments=("postshot export",))

    nerfstudio_names = ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2"]
    nerfstudio_names += [f"f_rest_{i}" for i in range(24)]
    nerfstudio_names += ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3",
                         "nx", "ny", "nz"]
    nerfstudio_splat = variant_splat(2, (0.1, 0.2, -0.1), (-0.1, 0.3, 0.2), opacity=-0.5)
    write_ply_variant(out_dir / "variant_nerfstudio_sh2_ascii.ply",
                      [variant_row(nerfstudio_splat, 2, nerfstudio_names)], nerfstudio_names,
                      ascii_format=True, comments=("nerfstudio export",))

    brush_names = ["f_dc_0", "f_dc_1", "f_dc_2", "x", "y", "z"]
    brush_names += [f"f_rest_{i}" for i in range(9)]
    brush_names += ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
    brush_splat = variant_splat(1, (-0.3, -0.2, 0.2), (0.3, -0.1, 0.0), opacity=0.8)
    write_ply_variant(out_dir / "variant_brush_sh1.ply",
                      [variant_row(brush_splat, 1, brush_names)], brush_names)

    sh0_ascii_names = ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2",
                       "opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
    sh0_ascii_splat = variant_splat(0, (0.0, 0.0, 0.0), (0.5, -0.5, 0.25), opacity=0.0)
    write_ply_variant(out_dir / "variant_nerfstudio_sh0_ascii.ply",
                      [variant_row(sh0_ascii_splat, 0, sh0_ascii_names)], sh0_ascii_names,
                      ascii_format=True)

    # Malformed SH layouts: every file must fail with a clear SH error.
    base_names = ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2"]
    tail_names = ["opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]

    def write_malformed(name, rest_names, ascii_format=False):
        names = base_names + rest_names + tail_names
        values = [0.0, 0.0, 0.0, 0.1, 0.2, 0.3] + [0.01] * len(rest_names) + [1.0, -1.4, -1.4, -1.4, 1.0, 0.0, 0.0, 0.0]
        write_ply_variant(out_dir / name, [values], names, ascii_format=ascii_format)

    write_malformed("sh_missing.ply", [f"f_rest_{i}" for i in range(9) if i != 4])
    write_malformed("sh_partial_ascii.ply", [f"f_rest_{i}" for i in range(8)], ascii_format=True)
    write_malformed("sh_noncontiguous.ply", [f"f_rest_{i}" for i in range(8)] + ["f_rest_9"])
    write_malformed("sh_malformed_name.ply", [f"f_rest_{i}" for i in range(9)] + ["f_rest_x"])
    write_malformed("sh_duplicate.ply", [f"f_rest_{i}" for i in range(9)] + ["f_rest_0"])


CASES = [
    ("sh0", "sh0.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("sh0_dark", "sh0.ply", (0.0, 0.0, 4.0), (0.05, 0.1, 0.2), WIDTH, HEIGHT),
    ("clamp", "clamp.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("sh1", "sh1.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("sh2", "sh2.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("sh3_a", "sh3.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("sh3_b", "sh3.ply", (0.8, -0.6, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("rotated", "rotated.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("overlap", "overlap.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("tie", "tie.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("overlap_portrait", "overlap.ply", (0.0, 0.0, 4.0), BACKGROUND, 80, 128),
    ("rotated_wide", "rotated.ply", (0.0, 0.0, 4.0), BACKGROUND, 160, 72),
    ("near_plane", "near_plane.ply", (0.0, 0.0, 4.05), BACKGROUND, WIDTH, HEIGHT),
    ("large_radius", "large_radius.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("alpha_edge", "alpha_edge.ply", (0.0, 0.0, 4.0), BACKGROUND, WIDTH, HEIGHT),
    ("background_light", "overlap.ply", (0.0, 0.0, 4.0), (0.85, 0.82, 0.72), WIDTH, HEIGHT),
    ("background_dark", "overlap.ply", (0.0, 0.0, 4.0), (0.02, 0.04, 0.08), WIDTH, HEIGHT),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--fixtures-only", action="store_true")
    args = parser.parse_args()
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    build_fixtures(out_dir)
    if args.fixtures_only:
        return
    for name, ply_name, camera, background, width, height in CASES:
        splats, degree = project_splats(out_dir / ply_name, camera, width, height)
        image = render_image(splats, np.asarray(background, dtype=np.float64), width, height)
        Image.fromarray(image, "RGB").save(out_dir / f"{name}.png")
        table_name = "sh0" if name == "sh0_dark" else name
        write_reference_table(out_dir / f"{table_name}.txt", degree, splats)
        print(f"{name}: {len(splats)} visible splat(s), SH degree {degree}")


if __name__ == "__main__":
    main()
