# OpenGL/Vulkan backend parity matrix

This matrix describes current 3.0-preview coverage and the final local validation
recorded below. It complements the
[migration guide](Migration-guide.md),
[unification report](Vulkan-OpenGL-unification.md), and the executable
definitions in [tests/viewer/CMakeLists.txt](../tests/viewer/CMakeLists.txt) and
[tests/renderer/CMakeLists.txt](../tests/renderer/CMakeLists.txt).

## Test registration and scope

`opengl.*` and `vulkan.*` names are registered only in that backend build;
unprefixed names run in both. `desktop` labels identify tests requiring a window
system; `python.rendering` additionally requires the packaged Python module.
Registration also depends on `Easy3D_BUILD_TESTS`, and Python registration on
`Easy3D_BUILD_PYTHON_BINDINGS`. Run serially because window/device tests use
process-global platform state:

```sh
ctest --test-dir build --output-on-failure -j 1       # Vulkan
ctest --test-dir build-opengl --output-on-failure -j 1 # OpenGL
```

The generated renderer/viewer CTest metadata was checked against the current
CMake sources: 9 renderer + 29 viewer tests for OpenGL, and 17 renderer + 49
viewer tests for Vulkan. The final local serial runs on 2026-11-29 passed the full
inventories: OpenGL **126/126 in 119.35 seconds** and Vulkan **155/155 in 224.86
seconds**. Fresh isolated 3.0.0 packages and their installed consumers passed on
both backends, as did the RenderDevice section of `Tutorial_204_Offscreen`. These are local macOS/arm64
results, not a hosted Linux/Windows CI result. Hosted
[run #118](https://github.com/LiangliangNan/Easy3D/actions/runs/46296004138)
on `9b6b145` subsequently passed all six Linux/Windows/macOS backend jobs,
including Python smoke tests, installed consumers, SPIR-V validation, and
cross-backend image comparisons.

`viewer.apismoke` compiles and links the API smoke functions but its `main()`
does not invoke them. `devicecontract`, `rendersettings`, and `drawablecontract`
are CPU-only; a backend prefix on those names does not imply GPU execution.

## Public-contract parity

| Area | Shared coverage (both backends) | Backend-specific coverage | Contract and limits |
|---|---|---|---|
| Values, options, factories | `devicecontract`, `viewer.apismoke` | `vulkan.interopsmoke` | Identical public value types, defaults, validation, geometry snapshots, and command factories. `viewer.apismoke` is compile/link/start coverage, not runtime rendering. |
| Scene rendering | `viewer.offscreen`, `plainlineparity` | `opengl.render`, `opengl.renderdevice`, `opengl.counterparts`; `vulkan.render`, `vulkan.scene` | Positions, transforms, material coloring, primitive IDs, depth, MSAA, and transparent scene commands follow common conventions. The plain-line test covers plain lines, not every primitive/style combination. Rasterization and effect implementations may differ. |
| Drawable updates | `drawablecontract`, `capture` | `opengl.renderdevice` exercises CPU realization and element disabling | CPU geometry is revisioned and backend-neutral. Attribute updates do not replace point-position resources; disabling indices does not retain stale geometry. `drawablecontract` tests CPU realization/command state, not both GPU adapters. |
| Effects | `rendersettings`, `rendersettingseffects`, `effectpresentation`, `snapshoteffects` | `vulkan.ambientocclusion`, `vulkan.eyedomelighting`, `vulkan.shadow`, `vulkan.transparency`; OpenGL paths through `opengl.renderdevice`, `opengl.transparency`, and shared effect tests | `RenderSettings` controls shadow, AO, EDL, and four transparency methods. Shared tests cover selected combinations, not a full cross-product of effects, transparency methods, host types, resize, and sample counts. See residual gaps below. |
| Overlays and annotations | `annotations`, `annotationtutorials`, `independenthud`, `capture`, `offscreenqueries` | `vulkan.depthoverlay`, `vulkan.depthtexture`; `opengl.renderdevice`, `opengl.counterparts` | Flat, depth-tested, independent-depth, textured, and scene-depth overlay commands preserve scene depth and picking IDs. Overlays use straight alpha, ignore clipping, and do not write scene depth/IDs. |
| Picking and selection | `portablepick`, `portableselection`, `query`, `offscreenqueries`, `capture` | `vulkan.picking`, `vulkan.pointselection`, `vulkan.pointfallback`; OpenGL paths through `opengl.query`, `opengl.renderdevice` | Object identity, primitive provenance, visible-surface depth, hidden-object behavior, clipping, lasso selection, and source-slot mapping are checked for supported scenes. Point lasso uses compute on Vulkan and CPU snapshot evaluation on OpenGL. Native drawable override fallbacks no longer exist to test. |
| Capture and file output | `viewer.offscreen`, `capture`, `offscreenqueries`, `snapshoteffects` | Backend capture paths selected internally | `FrameImage` color is top-row-first RGBA8, depth is `[0,1]`, background IDs are `UINT32_MAX`. In-memory capture includes submitted scene/overlay commands but excludes presentation-only effects; file snapshots include supported effects. `python.rendering` checks read-only array shapes, dtypes, values, and host-independent storage. |
| Resize, DPI, viewports | `viewer.offscreen`, `query`, `offscreenqueries`, `plainlineparity` | `vulkan.window`; `opengl.counterparts` checks concrete OpenGL resize behavior | Logical/framebuffer size, DPI scale, camera dimensions, top-left viewport/scissor coordinates, and resized capture extents are checked. This is not a full resize × effect × MSAA matrix. |
| MultiViewer | `multiview`, `snapshoteffects` | `opengl.counterparts` checks a minimal concrete grid | Assignment, layout changes, divisions, coordinate conversion, per-cell picking, overlays, and snapshots are covered. Full numeric effect matrices in every cell and every OffScreen/resize/sample combination are not. |
| Python | `python.rendering`; tutorials [209](../python/tutorials/tutorial_209_render_settings.py) and [210](../python/tutorials/tutorial_210_render_device.py) | Same scripts intended for each configured backend's packaged module | `python.rendering` covers Viewer/MultiViewer/OffScreen snapshots and capture arrays, picking, model/drawable state and highlights, render settings, overlays, clipping state, low-level rendering/selection, and basic raster behavior. Tutorials 209/210 demonstrate settings and low-level commands and passed against both local Python modules. Array checks require NumPy. Low-level OpenGL creation is exercised with an `OffScreen` host supplying the current context. These checks do not cover every native-interop path or every Python subclass override. |
| Installed consumers | [tests/viewer/installed](../tests/viewer/installed) | Separate Vulkan and OpenGL package builds | Consumers use public headers and installed packages without private backend headers or native handles. The Vulkan interop consumer intentionally includes native Vulkan headers. These are package-build checks, not ordinary CTest entries. |

## Cross-backend image comparison

[tests/cross_backend/image_diff.py](../tests/cross_backend/image_diff.py) is run by
the [test workflow](../.github/workflows/tests.yml), not registered as a CTest
test. It renders matching snapshot workloads with separate backend executables.
Dimensions must match exactly and alpha must match for every pixel. RGB limits
are:

| Workload | Mean channel error | p99 max-channel error | Fraction above 16 levels |
|---|---:|---:|---:|
| `plain.rgba` | 0.25 | 2 | 0.10% |
| `ambient-occlusion.rgba` | 1.0 | 16 | 2.00% |
| `soft-shadow.rgba` | 1.5 | 24 | 4.00% |
| `average-transparency.rgba` | 1.5 | 24 | 4.00% |
| `average-textured-transparency.rgba` | 1.5 | 24 | 4.00% |
| `scaled-msaa.rgba` | 1.5 | 20 | 4.00% |

These limits accommodate rasterizer sample placement, shadow filtering, and
transparency accumulation. They are not a substitute for semantic assertions,
and they do not cover every workload in the table above. No image-diff result
was produced for this documentation update.

## Intentional tolerances and unsupported cases

- **MSAA quality requests:** host constructor counts `0` and `1` both mean
  single-sample; `RenderOptions::samples` uses `1`. Valid power-of-two requests
  step down to the largest supported count with a warning; invalid counts are
  rejected. Per-call snapshot/capture requests reject `0`. Query
  `RenderDevice::supported_sample_counts()` for the authoritative mask. No
  pipeline shades per sample: analytic impostor MSAA affects coverage, while
  per-pixel discard remains all-or-nothing.
- **Native large points:** Vulkan uses optional `largePoints` when available and
  `DeviceOptions::use_native_large_points` is true; otherwise it uses portable
  expanded points. OpenGL reports native-point capability but does not depend on
  a Vulkan feature. Covered by `vulkan.pointfallback` and the diagnostic
  `viewer.pointbenchmark`; the benchmark does not assert cross-backend speed.
- **Average-color transparency:** OpenGL needs floating-point color blending. An
  advertised float-blend extension or OpenGL 4.4 satisfies this directly; otherwise
  the device runs a one-time execution probe, because some drivers (including
  Apple's GL 4.1 stack) blend 32-bit float targets without advertising the
  capability. If the probe fails, the device warns once and falls back to sorted
  transparency. `opengl.renderdevice` checks empty-scene output on the average path.
  Vulkan implements average-color directly. Exact one-time log strings are not
  asserted.
- **Linked-list transparency:** OpenGL requires OpenGL 4.3, which the viewer
  requests by default; a lower explicit request warns once and falls back to depth
  peeling. macOS clamps any request above 4.1 to 4.1 (NSGL maps 4.x requests to the
  4.1 core profile), so linked lists are unsupported there and only the
  context-reduction warning is logged. Vulkan implements linked lists and counts
  dropped fragments when its node pool overflows. `peel_layers` is the
  layer/fragment-capacity hint. OpenGL 4.3 also reports dropped fragments, but
  reads its counter asynchronously (fenced staging copy) so presenting frames
  never stall; `oit_dropped_fragments()` there is the latest completed frame,
  and offscreen `render()` is exact. The shared effect test requests all four methods; actual
  support/fallback is device-dependent.
- **Point lasso performance:** OpenGL evaluates selection on the CPU; Vulkan uses
  a compute shader. Source-slot results agree, but throughput and upload
  diagnostics need not.
- **Primitive provenance:** primitive IDs exist only when the command supplies
  primitive/source information. Missing provenance uses `UINT32_MAX`; callers
  must not infer a primitive from an unavailable ID.
- **Clipping scope:** both adapters accept up to two view-space halfspaces.
  Triangles and line centerlines clip geometrically, plain points test centers,
  and analytic impostors clip their actual surface. Overlays ignore clipping.
  The separate primitive-discard policy rejects a primitive when a control
  vertex is outside; it is not general polygon clipping.
- **Deleted native APIs:** public effect facades, native drawable drawing,
  native texture/AO handoff, and application-owned native fallbacks have no
  current portable equivalent in those forms. Their command/settings
  replacements are tested where representable; removed native-state fixtures
  are not counted as surviving coverage.
- **Residual effect gaps:** no test captures exact fallback warning strings;
  no host-side low-capability simulation exists; AO-texture injection and
  custom native effect composition are unsupported rather than pending parity.
  OffScreen resize/sample changes and MultiViewer cells are covered by existing
  suites, but not repeated for every effect combination.
- **Presentation integration:** `Viewer`, `OffScreen`, and `MultiViewer` are the
  portable hosts. Native Vulkan surface creation is an explicit advanced interop
  API, not part of normal backend selection. `viewer.h` now uses one opaque
  `Impl`, so public class layout is identical in Vulkan and OpenGL builds.
  Both backends pace presentation at the display rate — Vulkan requests
  `VK_PRESENT_MODE_FIFO_KHR`, OpenGL sets `glfwSwapInterval(1)` — so a
  frame-rate readout reports the displayed rate on either one instead of a
  production rate. See the 2026-12-09 revision in `changes/vulkan.md`.
- **Physical-device selection:** Vulkan enumerates every device and keeps the
  first one with the best score (discrete GPUs score above integrated ones, a
  graphics queue with compute adds a point, and an equal score keeps the earlier
  device), narrowed by `DeviceOptions::device_name` when it is set. OpenGL has no
  physical-device selection: its factory rejects a non-empty `device_name` and
  the platform assigns the adapter to the context. On a machine with more than
  one GPU the two builds can therefore run on different cards, and rendering on
  the card that does not drive the display copies every frame across the bus.
- **Performance and driver output:** frame time, allocation strategy, shader
  implementation, and driver-reported strings are intentionally not equal.
  Correctness tests compare public results, not private resources.
