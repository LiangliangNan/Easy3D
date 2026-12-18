# EasySplat reference tests

`splat_model_test.cpp` checks `SplatModel` against an independent CPU reference
in `reference_rasterizer.py`. It can also compare against images from Inria's
original 3DGS CUDA rasterizer generated in the build tree.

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
- Optional external reference images from the original CUDA rasterizer for 14
  fixed cases (SH degrees 0–3, rotated covariance, overlapping splats,
  backgrounds, alpha edge, and portrait/wide viewports), compared with both the
  CPU and GPU frames of EasySplat within the pixel tolerances below when the
  images are generated in the build tree.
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

The independent CPU reference implements the original equations in double
precision. It is supplemented, when generated, by PNG images rendered with
Inria's original
[graphdeco-inria/diff-gaussian-rasterization](https://github.com/graphdeco-inria/diff-gaussian-rasterization)
(commit `59f5f77e3ddbac3ed9db93ec2cfe99ed6c5d121d`) on an NVIDIA GeForce RTX
3090 with CUDA 12.6 and PyTorch 2.14.1+cu126. The images and a `manifest.json`
listing the cases, cameras, backgrounds, and tolerances are written to the
build tree, not the source tree.

The external comparison uses 14 cases: `sh0`, `sh0_dark`, `clamp`, `sh1`,
`sh2`, `sh3_a`, `sh3_b`, `rotated`, `overlap`, `overlap_portrait`,
`rotated_wide`, `alpha_edge`, `background_light`, and `background_dark`. Three
cases are intentionally compared only with the CPU reference: `tie` (EasySplat
defines a stable PLY-order tie-break; the original sort is not stable),
`near_plane` (the original rasterizer culls centers at depth <= 0.2 and does
not clamp screen radius), and `large_radius` (the original rasterizer does not
apply the SuperSplat screen-size clamp).

The synthetic PLY fixtures use the channel-major `f_rest_*` layout that the
parser expects; the variant fixtures cover common exporter layouts. A real
4,816,679-splat SH3 LuluSplat scene with the standard graphdeco `f_rest_0..44`
layout loaded with 0 skipped splats and a 1.12 GB compact model, which anchors
loading of an external file. Transparent-background/alpha readback and
transparent splats over scene geometry are covered.

### Generating the external reference images

This optional check needs Python 3 with PyTorch CUDA, the original
`diff-gaussian-rasterization` package built for CUDA, and the generated
fixtures from `reference_rasterizer.py`. It is not part of the normal build or
CI. The CMake target writes the images and manifest to
`<build>/tests/easysplat/external_reference`:

```sh
EASYSPLAT_RASTERIZER_COMMIT=59f5f77e3ddbac3ed9db93ec2cfe99ed6c5d121d \
cmake --build build --target easysplat_external_reference
```

You can also run the script directly:

```sh
python3 tests/easysplat/external_reference.py \
    --reference-dir build/tests/easysplat/reference \
    --out-dir build/tests/easysplat/external_reference --write \
    --rasterizer-commit 59f5f77e3ddbac3ed9db93ec2cfe99ed6c5d121d
```

EasySplat's C++ test compares its CPU and GPU frames against these generated
images automatically when the directory exists. Without the target, the test
prints `external reference: not generated` and runs the normal CPU-reference
checks only. Without `--write`, the script compares generated external images
with the CPU reference images and exits nonzero when a case exceeds tolerance.
Regenerate the images when a compared fixture or camera changes.

The generated PLY fixtures, reference tables, reference PNG images, and
external-reference outputs are not committed. The build generates the CPU
fixtures in the build tree with `reference_rasterizer.py` before it builds
`easy3d_easysplat_test`. The build needs Python 3 with numpy and Pillow (`PIL`)
installed. To generate them by hand:

```sh
python3 tests/easysplat/reference_rasterizer.py --out-dir /tmp/easysplat_reference
```

## Tolerances

- Geometry centers: <= 0.02 pixels.
- Geometry 2D covariance (from quad axes): <= 0.01.
- SH color and opacity: <= 0.001.
- Rendered RGB (CPU reference and original CUDA rasterizer): mean error <=
  1.0/255, maximum error <= 12/255, no channel above 8/255.

Measured against the generated original-rasterizer images on 2026-12-18: worst
mean error was 0.844/255 (`overlap_portrait`), worst single-channel error was
5/255 (`overlap` and `overlap_portrait`), and no channel exceeded 8/255. Both
OpenGL and Vulkan GPU frames passed the same limits.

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

## GPU validation

Validation on 2026-12-18:

| System | Backend / renderer | Result |
| --- | --- | --- |
| Linux, NVIDIA RTX 2080 Ti, driver 595.99.02 | OpenGL 4.6 (uses the OpenGL 4.3 GPU splat path), Release | Full `easy3d_easysplat_test` passed, including all GPU-vs-reference images, the 14 external-reference images, and transparent-over-scene GPU-vs-CPU (mean 0.008/255, max 1/255) |
| Linux, NVIDIA RTX 2080 Ti, driver 595.99.02 | Vulkan GPU, Release | Full `easy3d_easysplat_test` passed with the same limits and errors |
| Linux, Mesa llvmpipe LLVM 20.1.2 (software) | OpenGL 4.5 (OpenGL 4.3 GPU path), Release | Full `easy3d_easysplat_test` passed, matching the Linux CI software renderer |
| Linux, Mesa lavapipe / llvmpipe (software) | Vulkan GPU path, Release | Full `easy3d_easysplat_test` passed, matching the Linux CI software renderer |
| macOS Apple M4 Pro | Vulkan via MoltenVK 1.4.2, Release | Full model suite passed with validation layers, including GPU-vs-CPU transparent scene (mean 0.006/255, max 1/255), viewer, and 1M stress test |
| macOS Apple M4 Pro | OpenGL 4.1 GPU path, RelWithDebInfo | Model, viewer, and 1M stress tests passed; frames matched CPU reference and Vulkan within tolerance |
| macOS Apple M4 Pro | Debug OpenGL ASan/UBSan and TSan | Model, viewer, and stress tests passed under sanitizers; `leaks --atExit` reported 0 leaks on the 1M stress test |
| Linux, NVIDIA RTX 3090 | Original CUDA rasterizer (CUDA 12.6, PyTorch 2.14.1+cu126) | Generated the 14 external reference images in the build tree |

The external reference images anchored quaternion rotation, scale
exponentiation, covariance, opacity sigmoid, SH ordering/sign, view
direction, RGB clamp, and low-pass epsilon against the original CUDA
implementation. The CPU reference also checks the EasySplat-specific
stable tie-break, near-plane handling, and SuperSplat radius clamp.

### Manual GPU validation (NVIDIA, AMD, Intel, MoltenVK)

Run the model test on each graphics driver and confirm that `reference device:`
names the expected GPU, `image *_gpu:` lines are printed (the GPU splat path is
active, not the CPU fallback), and `frame transparent_scene_gpu_vs_cpu:` is
printed. Linux NVIDIA results above are from these checks. AMD and Intel
hardware is not available on the validation machine, so these remain manual
driver runs; Windows and macOS hosted CI runners have no desktop OpenGL
driver, so they build EasySplat tests but skip the desktop-labeled OpenGL
tests. macOS Vulkan is covered in CI through MoltenVK.

```sh
# OpenGL (4.3+ GPU path, or 4.1 GPU path): use a display or xvfb-run on Linux
cmake -S . -B build-gl -DCMAKE_BUILD_TYPE=Release \
    -DEasy3D_ENABLE_VULKAN=OFF -DEasy3D_BUILD_TESTS=ON \
    -DEasy3D_BUILD_TUTORIALS=OFF -DEasy3D_BUILD_PYTHON_BINDINGS=OFF
cmake --build build-gl --target easy3d_easysplat_test -j
./build-gl/bin/easy3d_easysplat_test

# Vulkan (Linux NVIDIA/AMD/Intel, Windows with a Vulkan driver, macOS MoltenVK)
cmake -S . -B build-vk -DCMAKE_BUILD_TYPE=Release \
    -DEasy3D_ENABLE_VULKAN=ON -DEasy3D_BUILD_TESTS=ON \
    -DEasy3D_BUILD_TUTORIALS=OFF -DEasy3D_BUILD_PYTHON_BINDINGS=OFF
cmake --build build-vk --target easy3d_easysplat_test -j
./build-vk/bin/easy3d_easysplat_test --validation
```

On Windows, run `build-gl\bin\Release\easy3d_easysplat_test.exe` or
`build-vk\bin\Release\easy3d_easysplat_test.exe --validation`. On Linux without
a display, run the OpenGL test under `xvfb-run -a` as CI does, and set
`LIBGL_ALWAYS_SOFTWARE=1` / `GALLIUM_DRIVER=llvmpipe` with
`__GLX_VENDOR_LIBRARY_NAME=mesa` to check the Mesa llvmpipe path. For Vulkan
software validation, point `VK_ICD_FILENAMES` (or `VK_DRIVER_FILES`) at
`lvp_icd.json`. To reproduce the external reference images, install the
original rasterizer and run `external_reference.py` with `--write` as described
above.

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

## External reference files

The optional target `easysplat_external_reference` writes 14 PNG images from
the original graphdeco CUDA rasterizer plus `manifest.json` (tool commit,
device, cases, tolerances, and excluded cases) under
`<build>/tests/easysplat/external_reference`. These generated files are not
committed. Normal builds and CI skip the external comparison because the
original CUDA rasterizer is not available there.
