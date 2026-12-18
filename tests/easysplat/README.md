# EasySplat reference tests

`splat_model_test.cpp` checks `SplatModel` against an independent CPU reference
in `reference_rasterizer.py`.

## What is checked

- PLY loading for SH degrees 0–3, opacity sigmoid and linear `opacity_linear`
  properties, `SplatRenderMode: mip` anti-aliased compensation, quaternion/scale/covariance
  conversion, view-dependent SH colors, and RGB clamping.
- Compatibility fixtures for common 3DGS PLY layouts: graphdeco-style,
  Postshot-style, Nerfstudio/gsplat-style, and Brush/LichtFeld-style files;
  binary and ASCII, reordered properties, extra `nx`/`ny`/`nz` fields, and
  missing optional `f_rest_*` fields for SH degree 0.
- Strict SH layout rejection: missing, partial, non-contiguous, duplicated, and
  malformed `f_rest_*` names fail with a clear spherical-harmonic error and do
  not change the previous model.
- Projected quad centers, 2D covariance, and screen footprint.
- Stable far-to-near sorting, including equal-depth tie-breaks.
- Invalid splat rejection, extreme-scale clamping, outlier-resistant bounds, and tiny/zero-opacity culling.
- Near-plane crossing and large-radius handling.
- Compact degree-aware SH/model storage, load progress, cancellation, and memory budget limits.
- Rendered images on OpenGL and Vulkan: white and colored backgrounds
  (`background_light`, `background_dark`), transparent background/alpha
  readback, transparent splats over opaque scene geometry (blend, occlusion,
  frame alpha, tails outside the scene, and GPU-vs-CPU frame match), overlapping
  splats, rotated Gaussians, low-opacity alpha edges (`alpha_edge`), near-plane
  crossing with clamped radius (`near_plane`), large-radius splats
  (`large_radius`), portrait and wide viewports, scene depth compositing, and
  GPU sorting of multi-block scenes (777 splats) against the CPU reference
  frame.
- SH degree selection and overlay cache invalidation on camera/viewport changes.
- Repeated load/unload stability, empty files, missing files, and clear load
  errors.
- A 1M-splat SH3 stress test (`easy3d_easysplat_stress`) checks compact memory,
  a too-small memory budget, repeated full-size load/unload, and file removal.
  It can also load an external PLY with `--ply <path>` and print its count,
  SH degree, skipped splats, and memory use.
- A windowed `easy3d_easysplat_viewer_test` checks EasySplat shortcuts before
  and after loading, async loading, background and SH-degree keys, `F` camera
  fit, HiDPI/window resize, hide/show, and minimize/restore.

## Reference

`reference_rasterizer.py` implements the original 3D Gaussian Splatting
equations in double precision on the CPU:

- SH constants and sign/order from the original implementation.
- Quaternion rotation and covariance from the original `computeCov3D` layout.
- Near-plane center culling and the SuperSplat screen-radius clamp.
- Low-pass `+0.3` screen covariance and 3-sigma quad extent.
- Per-pixel conic Gaussian alpha over the 3-sigma quad with a zero edge, 0.99
  cap, 1/255 cutoff, and far-to-near blending, matching the CPU radial texture
  and GPU fragment shader.

The reference is an independent CPU implementation of the original equations,
not output from the compiled CUDA rasterizer or `gsplat`. The synthetic PLY
fixtures use the channel-major `f_rest_*` layout that the parser expects; the
variant fixtures cover common exporter layouts. A real 4,816,679-splat SH3
LuluSplat scene with the standard graphdeco `f_rest_0..44` layout loaded with
0 skipped splats and a 1.12 GB compact model, which anchors loading of an
external file but not rendered output from an external rasterizer.
Transparent-background/alpha readback and transparent splats over scene
geometry are covered.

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

The windowed viewer test uses the same reference fixtures:

```sh
cmake --build cmake-build-relwithdebinfo --target easy3d_easysplat_viewer_test
./cmake-build-relwithdebinfo/bin/easy3d_easysplat_viewer_test
```

The 1M-splat stress test and the external PLY check:

```sh
cmake --build cmake-build-relwithdebinfo --target easy3d_easysplat_stress
./cmake-build-relwithdebinfo/bin/easy3d_easysplat_stress
./cmake-build-relwithdebinfo/bin/easy3d_easysplat_stress --ply /path/to/scene.ply
```

Local macOS validation on 2026-12-18 (Apple M4 Pro): Release Vulkan through
MoltenVK 1.4.2 passed the full model suite on the GPU splat path with Vulkan
validation layers, the windowed viewer test, and the 1M stress test. The
model suite includes the transparent-over-scene GPU-vs-CPU frame match (mean
error 0.006/255, max 1/255). RelWithDebInfo OpenGL 4.1 used the OpenGL 4.1
GPU path and passed the model, viewer, and stress tests; its reference frames
matched the CPU reference and the Vulkan results within the same tolerances.
Debug OpenGL ASan/UBSan passed the model, viewer, and stress tests; Debug
OpenGL TSan passed the model and viewer tests, including the async loader;
`leaks --atExit` reported 0 leaks on the 1M stress test. OpenGL 4.3 GPU parity
and hosted Windows and macOS desktop OpenGL runs are not available on this
machine.

## Adding test scenes

Add small synthetic splats in `build_fixtures()` and a camera/background entry
in `CASES` in `reference_rasterizer.py`, then add the generated PLY, PNG, and
TXT names to `EASYSPLAT_REFERENCE_FILES` in `CMakeLists.txt`. Add C++ checks in
`splat_model_test.cpp`. For large or external files, use
`easy3d_easysplat_stress --ply <path>` and keep the file outside the repository.

In builds with Vulkan validation layers, pass `--validation` to
`easy3d_easysplat_test`. CTest names are `opengl.easysplat`,
`vulkan.easysplat`, `opengl.easysplatviewer`, and
`vulkan.easysplatviewer`; the Vulkan tests get `VK_LAYER_PATH` from
`tests/properties.cmake`. The viewer tests need a desktop window or
`xvfb-run`, so CI runs them on Linux with Xvfb and on macOS Vulkan.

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
name substring. `--mode cpu` or `--mode gpu` forces the renderer path for a
direct benchmark run; by default it uses the GPU path when the device supports
it. The benchmark scenes are large and generated
under `/tmp`; do not commit them. Baseline results and the rendering architecture
decision are in `changes/easysplat-performance.md`.
