# EasySplat reference tests

`splat_model_test.cpp` checks `SplatModel` against an independent CPU reference
in `reference_rasterizer.py`.

## What is checked

- PLY loading for SH degrees 0–3, opacity sigmoid and linear `opacity_linear`
  properties, `SplatRenderMode: mip` anti-aliased compensation, quaternion/scale/covariance
  conversion, view-dependent SH colors, and RGB clamping.
- Projected quad centers, 2D covariance, and screen footprint.
- Stable far-to-near sorting, including equal-depth tie-breaks.
- Invalid splat rejection, extreme-scale clamping, outlier-resistant bounds, and tiny/zero-opacity culling.
- Near-plane crossing and large-radius handling.
- Compact degree-aware SH/model storage, load progress, cancellation, and memory budget limits.
- Rendered images on OpenGL and Vulkan: white and dark backgrounds, overlapping
  splats, rotated Gaussians, portrait and wide viewports, scene depth
  compositing, and GPU sorting of multi-block scenes (777 splats) against the
  CPU reference frame.
- SH degree selection and overlay cache invalidation on camera/viewport changes.

## Reference

`reference_rasterizer.py` implements the original 3D Gaussian Splatting
equations in double precision on the CPU:

- SH constants and sign/order from the original implementation.
- Quaternion rotation and covariance from the original `computeCov3D` layout.
- Low-pass `+0.3` screen covariance and 3-sigma quad extent.
- Per-pixel conic Gaussian alpha with 0.99 cap, 1/255 cutoff, and far-to-near
  blending.

The reference is an independent CPU implementation of the original equations,
not output from the compiled CUDA rasterizer or `gsplat`. The synthetic PLY
fixtures use the channel-major `f_rest_*` layout that the parser expects; no
external graphdeco fixture anchors that layout yet. Transparent-background/alpha
readback is not covered.

The generated PLY fixtures, reference tables, and reference PNG images are not
committed. The build generates them in the build tree with
`reference_rasterizer.py` before it builds `easy3d_easysplat_test`. The build
needs Python 3 with numpy and Pillow (`PIL`) installed. To generate them by
hand:

```sh
python3 tests/easysplat/reference_rasterizer.py --out-dir /tmp/easysplat_reference
```

## Tolerances

- Geometry centers: <= 0.02 pixels.
- Geometry 2D covariance (from quad axes): <= 0.01.
- SH color and opacity: <= 0.001.
- Rendered RGB: mean error <= 1.0/255, maximum error <= 12/255, no channel
  above 8/255.

## Run

```sh
cmake --build cmake-build-debug --target easy3d_easysplat_test
./cmake-build-debug/bin/easy3d_easysplat_test

cmake --build cmake-build-release --target easy3d_easysplat_test
./cmake-build-release/bin/easy3d_easysplat_test
```

In builds with Vulkan validation layers, pass `--validation`. CTest names are
`opengl.easysplat` and `vulkan.easysplat`; the Vulkan test gets `VK_LAYER_PATH`
from `tests/properties.cmake`.

## Benchmark

`easy3d_easysplat_benchmark`, `generate_benchmark_scenes.py`, and
`run_benchmark.py` measure loading, first frame, camera updates, and build
phases on 25k/250k/1M/4M synthetic SH3 scenes:

```sh
python3 tests/easysplat/generate_benchmark_scenes.py /tmp/easysplat_benchmark_scenes
python3 tests/easysplat/run_benchmark.py \
    ./cmake-build-release/bin/easy3d_easysplat_benchmark \
    /tmp/easysplat_benchmark_scenes --frames 5 --repeats 3 --device "RTX 2080 Ti" \
    --baseline tests/easysplat/benchmark_baseline.json
```

Each scene is timed in `--repeats` separate processes and the runner prints
medians. GPU memory is sampled in a separate memory pass (`frames=0`), not
during timed phases. `upload` is geometry realization time for new resources (Vulkan includes
staging/copy and wait; OpenGL measures host-side buffer submission); cached
command lists report zero upload. `--baseline` compares median metrics with
`benchmark_baseline.json` (multiplied by `--tolerance`, default 1.25) and exits
nonzero on regressions. `--device` is optional and selects a Vulkan device by
name substring. The benchmark scenes are large and generated
under `/tmp`; do not commit them. Baseline results and the rendering architecture
decision are in `changes/easysplat-performance.md`.
