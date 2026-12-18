# EasySplat P0 performance results and architecture decision

Date: 2026-12-18

## Environment

- CPU: AMD Ryzen Threadripper 1950X, 16 cores / 32 threads
- RAM: 125 GiB, no swap used during runs
- GPU: NVIDIA GeForce RTX 2080 Ti, 11264 MiB, driver 595.99.02 (selected with `DeviceOptions.device_name`; an RTX 3090 24576 MiB is also present)
- OS: Linux 7.0.0-44-generic
- Compiler: GCC 13.3.0, Release build (`cmake-build-release`)
- Backend: Vulkan, 1280x720 (default) and 1920x1080 targets, single sample, color readback or no readback as stated

## Method

Scenes are generated, not committed, with:

```sh
python3 tests/easysplat/generate_benchmark_scenes.py /tmp/easysplat_benchmark_scenes
python3 tests/easysplat/run_benchmark.py \
    ./cmake-build-release/bin/easy3d_easysplat_benchmark \
    /tmp/easysplat_benchmark_scenes --frames 5 --repeats 3 --device "RTX 2080 Ti" \
    --baseline tests/easysplat/benchmark_baseline.json \
    --targets tests/easysplat/benchmark_targets.json
```

The runner times each scene in `--repeats` separate processes (default 3) and
reports the median of every numeric metric. Timed passes run no memory sampler.
A separate memory pass (`frames=0`: load, first frame, and one cached render)
polls process RSS and GPU memory; its samples do not run during any timed phase.
`--baseline` enables a regression check against the stored reference-machine
medians (`--tolerance`, default 1.25). `--targets` checks explicit maximum
targets from `tests/easysplat/benchmark_targets.json`, keyed by resolution and
splat count. The 1080p target check is:

```sh
python3 tests/easysplat/run_benchmark.py \
    ./cmake-build-release/bin/easy3d_easysplat_benchmark \
    /tmp/easysplat_benchmark_scenes --frames 5 --repeats 3 --width 1920 --height 1080 \
    --device "RTX 2080 Ti" --targets tests/easysplat/benchmark_targets.json
```

`tests/easysplat/splat_benchmark.cpp` loads one PLY scene and measures:

- `load`: `SplatModel::load_splat_ply` (PLY read, validation, covariance conversion, bounds); standard binary little-endian all-float PLY files stream directly without a temporary `PointCloud`
- `model_bytes`: compact model storage (`SplatData`) bytes after loading
- `first frame`: first `update_overlay` plus `RenderDevice::render`
- `camera update`: average of subsequent `update_overlay` plus `render` with moving camera
- `projection`, `SH`, `sort`, `geometry`: CPU build phases (all zero for camera changes on the GPU path; retained for CPU-reference measurements)
- `upload`: `RenderDevice::last_upload_ms()` for new geometry/splat resources in the frame. Cached resources report zero; first upload is reported separately as `first_upload_ms`
- `render`: `RenderDevice::render` total time with color readback, including upload, compute, draw, readback, and frame preparation. Readback synchronization dominates the fixed cost at small scene sizes
- `cached render`: render of the same command list again with color readback
- `presentation`: render of the same command list with `FrameReadback::none` (no host copy) and GPU completion wait; this measures the on-screen frame cost
- `CPU peak`: process `VmHWM` from `/proc/self/status` in timed passes, plus sampled RSS in the separate memory pass
- `GPU peak`: 50 ms polling of `nvidia-smi --query-compute-apps` in the separate memory pass; approximate, includes context/driver allocations

Each scene is deterministic binary PLY, SH degree 3, 59 float properties per
splat. Positions are uniform in `[-0.8, 0.8]^3`, DC/SH/opacity/quaternion are
random, log-scale is uniform in `[-6.5, -4.5]`, and all splats face the camera
at `(0, 0, 3)` with a 45 degree vertical field of view. The five camera-update
frames use small camera offsets; the 1M and 4M scenes use two update frames.

## Results on the persistent GPU path (median of 3 runs)

Measured on Vulkan Release with the persistent `SplatCloud` GPU path, GPU
compute projection/SH/culling, stable GPU radix sort, and persistent instanced
quad buffers. CPU projection/SH/sort and full overlay geometry rebuild are used
only for `SplatRenderer::Mode::cpu_reference`.

720p (`1280x720`):

| Splats | File MiB | Model MiB | Load ms | First frame ms | First upload ms | Camera update ms | Upload ms | Render ms | Cached render ms | Presentation ms | CPU RSS peak GiB | GPU peak MiB |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 25k | 5.6 | 5.5 | 13.0 | 59.8 | 7.6 | 43.1 | 0 | 43.1 | 42.8 | 1.32 | 0.20 | 30 |
| 250k | 56.3 | 55.3 | 105.2 | 128.1 | 38.4 | 44.2 | 0 | 44.2 | 44.2 | 2.55 | 0.37 | 99 |
| 1M | 225.1 | 221.3 | 409.5 | 372.9 | 154.5 | 50.3 | 0 | 50.3 | 49.5 | 7.87 | 0.97 | 328 |
| 4M | 900.3 | 885.0 | 1625.7 | 1334.3 | 621.5 | 85.9 | 0 | 85.8 | 62.1 | 39.93 | 3.50 | 1243 |

1080p (`1920x1080`) presentation and update medians:

| Splats | Camera update ms (with readback) | Presentation ms | Effective presentation FPS |
|---:|---:|---:|---:|
| 1M | 115.6 | 9.39 | 106.5 |
| 4M | 129.6 | 27.56 | 36.3 |

At 720p, 1M CPU phases report `update_ms=0.003`, `projection_ms=0`,
`sh_ms=0`, `sort_ms=0`, `geometry_ms=0`, and `upload_ms=0` on camera changes.
The GPU work is inside `render_ms`. These medians were re-measured after the
multi-block sort and tint fixes.

## Before/after findings

- A 4M camera update dropped from 3805.9 ms (CPU overlay path) to 85.9 ms at
  720p with color readback, and 129.6 ms at 1080p; presentation without readback
  is 39.93 ms at 720p and 27.56 ms at 1080p.
- 4M first frame dropped from 4232.7 ms to 1334.3 ms. First upload is 621.5 ms;
  every later camera change has zero upload and zero per-frame geometry
  allocation.
- 1M first frame dropped from 1062.6 ms to 372.9 ms. 1080p presentation is
  9.39 ms, which meets the 60 FPS target (<=16.667 ms).
- CPU RSS peak at 4M dropped from 6.84 GiB to about 3.50 GiB (sampled memory pass
  3.67 GiB), and sampled GPU memory dropped from 1577 MiB to about 1243 MiB
  (1M: 409 MiB to 328 MiB). The remaining memory is dominated by the compact
  928 MB model plus persistent base/SH/projected/sort GPU buffers and fixed
  driver overhead.
- Color readback dominates small-scene `render_ms`: at 25k, `render_ms` is
  43.1 ms while `presentation_ms` is 1.32 ms. This is why the FPS target uses
  the presentation metric rather than the color-readback benchmark metric.
- The GPU path uses one instanced quad per splat, GPU projection/covariance/SH
  evaluation, and a stable 32-pass 1-bit LSD radix sort with far-to-near
  keys (`~floatBits(depth)`, culled `0xFFFFFFFF`). Ties keep PLY order.
- Current limitation: one splat command per `SplatCloud` per frame. Drawing the
  same cloud twice in one frame with different views would share the cloud's
  projected/sort buffers; commit distinct `SplatCloud` snapshots for distinct
  models.
- Remaining optimization headroom is mostly overdraw and 32-pass sort cost at
  4M splats; a tile-based compute rasterizer or LOD remains a possible future
  step if the 4M presentation cost must approach 60 FPS.

## Load, memory, and scheduling changes

- `SplatModel` stores compact structure-of-arrays data: symmetric 3x3
  covariance in 6 floats, opacity, position, and SH coefficients sized by
  degree (3, 12, 27, or 48 floats per splat). Rotation and log-scale are
  converted at load and not retained.
- Standard binary little-endian all-float PLY files stream directly from disk
  into compact storage without a temporary `PointCloud`; other layouts fall
  back to the Easy3D PLY reader.
- `LoadOptions` supports progress, cancellation, and a memory budget (default
  4 GiB). Failed or cancelled loads leave the previous model unchanged.
- `SplatViewer` loads on a worker thread, shows progress in the window title,
  keeps the previous model visible until commit, and cancels with `C`.
- `project_splat` rejects zero/tiny-opacity splats before projection.
- `SplatModel::data_revision()` increments only on loaded data changes, so SH
  degree changes do not rebuild the GPU `SplatCloud`.

## Architecture decision and implementation

Target architecture: **GPU-instanced quads with GPU radix sort**, with the
CPU overlay path kept as a reference and fallback for small scenes.

Implemented pieces:

1. **Backend-neutral API** (`easy3d/renderer/render_device.h/.cpp`):
   - `graphics::SplatCovariance` (six symmetric covariance floats) and
     immutable `graphics::SplatCloud` (positions, covariances, opacities,
     degree-sized SH floats, coefficient count).
   - `DrawCommand::splats` plus `splat_view`, `splat_projection`,
     `splat_camera_position`, `splat_near_plane`, and `splat_sh_degree`.
   - `DeviceCapabilities::splat`; `RenderDevice::last_upload_ms()` includes new
     splat cloud resource upload.
   - `FrameReadback::none` for presentation timing without host copy.
2. **EasySplat side** (`applications/EasySplat`):
   - `SplatRenderer` builds/caches one immutable `SplatCloud` per model data
     revision and submits one overlay `DrawCommand` per camera state. It retains
     `Mode::cpu_reference` for reference tests and fallback. `SplatModel` owns
     all CPU data, loading, validation, bounds, and SH degree state.
   - `SplatViewer` and the benchmark use the GPU path by default; tests compare
     CPU reference geometry/math and both GPU and CPU rendered images.
3. **Vulkan backend** (`easy3d/renderer/backends/vulkan` and
   `resources/shaders/vulkan/splat*`):
   - Validates splat commands, keeps them out of scene geometry passes, and
     draws them in the depth-tested overlay subpass with straight alpha
     blending and no depth write.
   - Caches persistent per-cloud base/SH/projected/key/index/sort buffers.
   - Compute shaders `splat_project.comp`, `splat_count.comp`,
     `splat_scan.comp`, `splat_scatter.comp`; instanced-quad shaders
     `splat.vert`/`splat.frag`.
   - CPU packing and GPU upload for a new cloud are included in
     `last_upload_ms()` once; cached frames contribute zero.
4. **OpenGL backend** (`easy3d/renderer/backends/opengl/render_device.cpp`):
   - Validates splat commands and draws them in the existing scene-depth
     overlay stage, preserving command order among depth-tested overlays.
   - Caches per-cloud base/SH/projected/key/index/sort/ping-pong SSBOs and uses
     embedded GLSL 430 compute shaders for projection, covariance, SH, culling,
     stable 32-pass 1-bit radix sort, and instanced quads with analytic
     Gaussian alpha.
   - CPU packing and GL upload are included in `last_upload_ms()` once.
5. **Tests** (`tests/easysplat`):
   - CPU reference geometry/math tests run with `Mode::cpu_reference`.
     - Reference image tests run CPU rendering and, when
     `DeviceCapabilities::splat` is true, GPU rendering against the same
     reference images on both backends.
  - A 777-splat multi-block test compares the GPU frame with the CPU reference
     frame, covering the radix-sort scatter path across several blocks.
  - Scene-depth compositing, no-readback rendering, and upload-timing tests
     exercise the GPU command path on both backends.

## Responsibility split

- `applications/EasySplat/splat_math.h/.cpp`: pure CPU splat math (SH,
  covariance projection, near-plane handling, culling, sorting). No renderer or
  `DrawCommand` dependency.
- `applications/EasySplat/splat_model.h/.cpp`: PLY loading, validation,
  bounds, SH degree, revision/data revision. No rendering or GPU state.
- `applications/EasySplat/splat_renderer.h/.cpp`: backend-neutral splat
  renderer: persistent `SplatCloud` snapshot ownership, camera cache,
  `Mode::gpu` command construction, and `Mode::cpu_reference` overlay
  fallback.
- `easy3d/renderer/render_device.*` + backends: backend-neutral `SplatCloud`
  and `DrawCommand` API; each backend owns native GPU buffers, shaders,
  pipelines, sorting resources, validation, and draw submission.
- `applications/EasySplat/splat_viewer.h/.cpp`: viewer, camera, controls, async
  loading, and submission through `SplatRenderer`.

## Targets and regression checks

Reference machine for stored thresholds: Threadripper 1950X / RTX 2080 Ti /
Vulkan Release. Targets are in `tests/easysplat/benchmark_targets.json`; stored
medians are in `tests/easysplat/benchmark_baseline.json`. The checked targets
include: 1080p 1M presentation <=16.667 ms (60 FPS, measured 9.39 ms),
1080p 4M presentation <=50 ms (measured 27.56 ms), 4M load <=2 s, first frame
<=1.8 s, first upload <=800 ms, camera update <=140 ms at 720p, zero per-frame
upload after first frame, and 4M memory <=4.5 GiB RSS / 1.5 GiB GPU. All 720p
baseline and target checks and the 1080p target checks pass on the reference
machine. On another machine, update
the baseline and targets or run without `--baseline`/`--targets`.

Remaining P0 performance work is tracked in `changes/ToDo.md`.
