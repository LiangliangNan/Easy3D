# Native Vulkan migration

Easy3D provides native Vulkan and OpenGL renderers and viewers. A build contains
**exactly one backend**, chosen at configure
time with `Easy3D_ENABLE_VULKAN` (default `ON`; `OFF` builds OpenGL). The shared
viewer, renderer, picking, effects, GUI, and supported tutorial workflows are
implemented for both configured backends. The Qt-based Mapple was OpenGL-only and has
been retired (the ImGui `applications/Mapple` now runs on both backends); the Qt/wx
viewer tutorials were retired; Python bindings deliberately cover the
supported backend-neutral API rather than backend internals.

**Current status (2026-11-29):** ordinary portable scene rendering, settings effects,
transparency, picking, and raw capture are implemented for both configured backends. The 3.0.0
removal preview deleted the section 8.7 deprecated public surface; the exact native fallback and
its local capture framebuffer are gone. The full backend-neutral `Viewer` PIMPL/layout decision is
complete, with identical public `Viewer` layout in both builds. Milestone 6 preparation completed a gated retirement audit, moved the remaining native OpenGL
implementation sources into the private backend source tree without changing the installed API,
deleted the Vulkan-only
`scan_visible_points()` helper, enabled CI `.github/workflows/tests.yml` (converted from the inactive
`tests.txt`), and consolidated render-settings/clipping-plane accessors. The first hosted CI run
then exposed Windows macro/type collisions, an Ubuntu GLX/EGL link mismatch, and display-label
issues; all were fixed. Hosted run `#98` then exposed the Mesa/lavapipe OIT ID-write defect, which
was reproduced and fixed locally by keeping the composite out of the ID-bearing subpass and giving
the OIT picking pipeline a non-zero color mask with no-op blending.

The complete serial suites on the final draw-path repair passed Vulkan **155/155 in 248.31 seconds**
and OpenGL **130/130 in 146.52 seconds**. The 2026-11-28 repair adds focused regressions for
invisible/unassigned custom-drawable fallback selection and prevents a presentation exception from
starting a native redraw over partial output. Hosted run `#118` later passed all six
Linux/Windows/macOS backend jobs. See
[section 8.21](Vulkan-OpenGL-unification.md#821-hosted-ci-follow-up-oit-picking-ids-on-mesalavapipe)
and [section 8.22](Vulkan-OpenGL-unification.md#822-draw-path-proofreading-and-fallback-selection-repairs)
of the unification report.

**3.0 removal preview (2026-11-29):** the coordinated removal deleted the deprecated public API,
Python bindings, forwarding headers, install entries, and test dependencies listed in section 8.7.
`RenderDevice` now exposes one `render(..., RenderOptions)` virtual plus virtual backend/capability
queries; presentation is private. `DeviceOptions` and `Viewer::set_samples()` are unified across
both builds, and effects are configured only through `RenderSettings`/`DrawCommand`. Both approved
trees rebuilt cleanly, and full serial suites passed **OpenGL 126/126 in 114.73 seconds** and
**Vulkan 155/155 in 391.63 seconds** under the lavapipe ICD. The subsequent independent audit
repaired Mapple-Qt definitions/context handling, OpenGL snapshot context protection, generated API
inventories, and tiled snapshot/effect behavior. Final all-target builds and complete serial suites
passed **OpenGL 126/126 in 113.05 seconds** and **Vulkan 155/155 in 237.15 seconds** on Apple M4
Pro/MoltenVK; fresh 3.0.0 installed consumers also passed on both backends. Section 8.8 gates 4–6
and the hosted CI rerun remain open; standalone Mapple-Qt is unvalidated because Qt is unavailable.
See [sections 8.27–8.29](Vulkan-OpenGL-unification.md#827-300-removal-preview-core-surface-validation-and-remaining-gates).
The latest follow-up reduced the first OpenGL Mapple transparency stall and corrected recording
presentation and tiled AO/shadow behavior. That stall remained because ID/depth query passes still
requested sorted transparency; the follow-up correction now skips per-triangle expansion for those
queries while leaving color-sorted presentation unchanged. The Milestone 6 resource audit also made
public `Texture`/`TextureManager` state CPU-only, removed the unused native shader fallback, and
retired nine unreferenced private OpenGL files from the build (one deleted, eight archived under
`backends/opengl/obsolete/`) while retaining all resources used by `OpenGLDevice` and its overlay
renderer. See section 8.30 of the unification report.

**Constructor simplification (2026-11-27):** all three rendering hosts now take
`easy3d::DeviceOptions` directly, with backend-specific fields selected by the build. The
temporary `VulkanOptions`/`OpenGLOptions` overloads and `DeviceOptionsTag` dispatch were
removed; the old type names and constructor symbols are not retained. Low-level
render-device creation retains the separate backend-neutral `graphics::RenderDeviceOptions`; see [section 8.18 of the unification report](Vulkan-OpenGL-unification.md#818-simplified-host-constructors).

The serial-suite and installed-consumer evidence above is local macOS/MoltenVK evidence, not
Linux/Mesa or Windows validation. `.github/workflows/tests.yml` has run on the current branch and
exposed the defects recorded in sections 8.20–8.21 of the unification report; a successful hosted
rerun after the fixes is still required. The workflow validates both backends on Ubuntu, Windows,
and macOS, including package installation, consumer smoke tests, SPIR-V validation, and image-diff
parity. The historical 2026-11-12 workflow run
[#43315089551](https://github.com/LiangliangNan/Easy3D/actions/runs/43315089551) on
`fcb7a23` predates the current branch.

**Build trees.** The IDE (CLion) owns `cmake-build-debug` and `cmake-build-release`
and reconfigures them, which can flip `Easy3D_ENABLE_VULKAN` to `OFF` and leave a
tree without the Vulkan backend. The current audit uses separate `build` (Vulkan)
and `build-opengl` (OpenGL) trees, each configured explicitly with
`-DEasy3D_ENABLE_VULKAN=ON` or `OFF`, plus isolated `/tmp` package builds. Do not
build in, or reconfigure, the IDE-owned trees.

## Migration principles (highest priority)

*Revision 2026-10-31.* These principles take precedence over every other statement in
this document. Where another section (including the history below) contradicts them,
the principles win and the other text is superseded.

**Overall guidance: migrate with minimal source changes**, in `.h`, `.cpp` and
`CMakeLists.txt` files alike. The reference is the OpenGL implementation in the
[`main` branch](https://github.com/LiangliangNan/Easy3D/tree/main). Every difference from
`main` must be necessary for Vulkan support.

**Testing policy (2026-11-04).** Only `Easy3D_BUILD_TESTS` controls tests. All
project-owned test sources, fixtures and registration live under root `tests/`.
This supersedes retired test switches and locations in the historical notes below.

**Cross-backend parity policy (2026-11-07).** When matching the two backends, always
keep in mind that **both could be wrong or have bugs**. How to make a change depends on
which is the correct/better way of implementation: which is more elegant, easy to extend,
and user-friendly, and which is the best practice. **When this happens, prompt options
to the user to make the decision** — present the candidate implementations with their
tradeoffs and let the user choose; do not silently pick one backend's behavior as the
reference. Record the chosen semantics and the reasoning in the batch section below.

**Backend architecture policy (2026-11-12).** Unify backend-independent behavior and
state, not backend implementation objects. OpenGL and Vulkan may use different pipelines
and resource models when that keeps each backend simpler. Consolidate implementations
only when their behavior is equivalent and sharing demonstrably reduces maintenance
cost without regressing correctness or performance; architectural symmetry alone is not
a reason to merge them.

**Documentation scope (2026-11-12).** Document supported public contracts, backend
limitations, intentional differences, and the shared-versus-backend-specific
architecture. Keep detailed shader, pipeline, and private-helper mechanics in code or
maintainer notes when they affect correctness; do not present internal implementation
details as supported API. Keep current status and acceptance gates synchronized with
`ToDo.md`; do not present historical batch logs as current status or duplicate them as
current guidance.

**P1. Same class names, same files.** A class has the same name and lives in the same
`.h`/`.cpp` pair for both backends, as in `main`: `Viewer` in `viewer.h/.cpp`,
`MultiViewer` in `multi_viewer.h/.cpp`, `OffScreen` in `offscreen.h/.cpp`, and likewise
for every other class. There are no `OpenGL*`/`Vulkan*` counterpart classes, no
`opengl_*`/`vulkan_*` host files and no `using Viewer = ...` aliases. Existing client
code (tutorials, applications, Python bindings, user programs) must build with no change,
or at most very little, whichever backend is configured.

**P2. Layout of a class that has counterparts.** Public API first (the unified API shared
by both backends), then backend-specific protected/private parts, each in its own
`#ifdef EASY3D_HAS_VULKAN` / `#else` branch, kept as small as possible:

```cpp
#ifdef EASY3D_HAS_VULKAN
struct DeviceOptions {
    bool validation = false;
    bool sync_validation = false;
    bool profiling = false;
    bool use_native_large_points = true;
    std::string device_name;
};
#else
struct DeviceOptions {
    int major = 3;
    int minor = 2;
    int depth_bits = 24;
    int stencil_bits = 8;
};
#endif

/// The window settings of both backends, outside the #ifdef because they are the
/// same on both.
struct WindowOptions {
    int width = 800;
    int height = 600;
    int samples = 1;
    bool full_screen = false;
    bool visible = true;
    bool resizable = true;
};

class Viewer : public ViewerBase {
public:
    explicit Viewer(const std::string& title = "Easy3D Viewer",
                    const WindowOptions& window = {},
                    const DeviceOptions& options = {});
    ~Viewer() override;
    int run(bool see_all = true) override;
    // ... some public functions: the unified APIs used by both backends

protected: /* or */ private:
#ifdef EASY3D_HAS_VULKAN
    // Vulkan-specific functions and member variables.
    // Keep this part of code minimum
#else
    // OpenGL-specific functions and member variables.
    // Keep this part of code minimum
#endif
};
```

The constructor declaration is identical on both backends: the last parameter is `DeviceOptions`
(D1), whose fields describe the configured backend. Everything before it is portable — and the
portable window settings are grouped in `WindowOptions` rather than passed positionally.
The option structs are filled the same way, by default construction plus field
assignment: default member initializers make a struct non-aggregate in C++11, so
`WindowOptions{171, 129, 4}` does not compile and `WindowOptions window; window.samples = 4;`
is the portable form.

Overriding declarations use `override` without a redundant `virtual` specifier.
Keep `virtual` on functions that introduce a virtual interface.

The two comments `// ... some public functions: the unified APIs used by both backends`
and `// Keep this part of code minimum` (in each of the two branches) are mandatory and
must always be kept in the source. `ViewerBase` stays: it declares the unified viewer API as
virtual functions and also implements some shared functions (it replaces the earlier plan to
remove it; see D3 for the files that support it).
The same layout applies to `MultiViewer`, `OffScreen` and the other classes. A member
function that exists in only one backend does not need a counterpart in the other: it is
declared inside that backend's branch and the other branch stays empty.

**P3. Classes without an exact counterpart.** Not every class needs a counterpart: a class
that exists in the OpenGL backend need not exist in the Vulkan backend, and vice versa.
Such a class keeps the same file and the same `#ifdef EASY3D_HAS_VULKAN` / `#else`
structure around the whole class (or the part that differs); a branch is simply empty when
the backend has no counterpart:

```cpp
#ifdef EASY3D_HAS_VULKAN
class Foo { /* Vulkan version, or nothing if there is no counterpart */ };
#else
class Foo { /* OpenGL version, or nothing if there is no counterpart */ };
#endif
```

**P4. Avoid new files.** Do not add files except new Vulkan shader code, new
OpenGL/Vulkan backend files, and new test files.

**P5. Keep CMake changes minimal.** Prefer leaving source lists and target definitions as
in `main`; add conditions only where a dependency or source genuinely differs by backend.

**P6. One switch.** After the migration, users only switch `Easy3D_ENABLE_VULKAN` `ON` or
`OFF` (this defines or leaves undefined the C++ macro `EASY3D_HAS_VULKAN`). Ordinary viewer
construction needs no backend conditional; code that sets backend-specific `DeviceOptions`
fields must use the fields available in the configured build.

**Decisions (2026-10-31, constructor types revised 2026-11-04, window settings grouped 2026-11-19, host options simplified 2026-11-27):**

- **D1 Constructor** (supersedes `main`'s signature): `Viewer(title, window, options)`, where
  `window` is a `WindowOptions` holding `width`, `height` and `samples` of type `int` (revised 2026-11-04)
  plus `full_screen`, `visible` and `resizable`, `samples` defaulting to **1**, and `options`
  being `easy3d::DeviceOptions`. That type has one public name on both backends: OpenGL builds
  expose GL version/depth/stencil requests, and Vulkan builds expose validation, synchronization
  validation, profiling, device name, and native large-points preference. The low-level
  `graphics::RenderDeviceOptions` used by render-device factories remains a separate backend-neutral type.
  `WindowOptions` is named *plural* because it holds a set of window settings.
  Consequences, recorded because they break
  the otherwise unchanged client code: `main`'s order was `(title, samples, gl_major,
  gl_minor, full_screen, resizable, depth_bits, stencil_bits, width, height)` and its default
  was 4 samples. A positional call such as `Viewer(title, 4, 3, 2, false, false)` no longer
  compiles: the second parameter is a struct, so the mismatch is a compile error at the call
  site — which is exactly the hazard the positional list carried, since while all six settings
  were integers that same call silently meant a 4x3 window with 2 samples.
  OpenGL viewers also no longer get 4× MSAA by
  default. In `main`, only Tutorials 202 and 207 (and `OffScreen`'s own call) pass more than a
  title; they are the only tutorial edits allowed by criterion 3, and are listed in the U6
  audit. *Status: implemented on the OpenGL and Vulkan viewers, on `MultiViewer` and on Mapple's
  own `MappleViewer`.* `WindowOptions` uses default member initializers, like `DeviceOptions`;
  default construction with `{}` works in C++11, while custom values are assigned to fields; `WindowOptions` is defined directly in `viewer.h`,
  outside the two backend structs' `#ifdef` because its fields mean the same on both backends.
  The Python bindings keep their keyword arguments (`easy3d.Viewer(title=..., width=1600, samples=4)`)
  through a lambda that fills the struct. They expose host options as
  `easy3d.DeviceOptions`; low-level `graphics::RenderDeviceOptions` is exposed separately
  as `easy3d.RenderDeviceOptions` with `easy3d.create_graphics_device()`.
  Renderer factories take validation, sync-validation, device-name, and native large-points
  preference arguments directly. Set `DeviceOptions::use_native_large_points` to `false` to
  force the portable expanded-point path for diagnostics and controlled comparisons; it
  defaults to `true` and has no effect on devices without the feature. `visible=false` keeps the
  window from being shown by `run()` in OpenGL and creates it hidden in Vulkan; `full_screen`
  uses the primary monitor's video mode in both. `samples` counts samples the way Vulkan does,
  so `1` (the default) means no MSAA and `0` is accepted as its alias; a valid
  power of two the device does not support steps down with a warning, so a request such as 4
  never makes `Viewer()` fail (non-power-of-two counts are still rejected). See "Multisampling
  and test diagnostics" for what each backend does with the number internally.
- **D2 Inheritance** follows `main`: `OffScreen : protected Viewer` and
  `MultiViewer : public Viewer`. The Vulkan device and capture code now lives in `Viewer`; its offscreen
  construction path creates neither a GLFW window nor a Vulkan surface. `ViewerBase` declares the API as virtual
  functions and implements some shared functions.
- **D3 Shared files** (`viewer_base.h/.cpp`, `viewer_input.h`, `viewer_callbacks.h`,
  `backends/glfw_runtime.*`, `backends/viewer_loop.h`): merge into the unified classes, or
  classify as backend files; decided case by case at U1. The Vulkan implementation of
  `Viewer`, `OffScreen` and the other unified classes is written **inline** in their own
  `.cpp` files (`viewer.cpp`, `offscreen.cpp`, …) inside `#ifdef EASY3D_HAS_VULKAN`, not in
  separate `vulkan_*.cpp` files.
- **D4 Vulkan-only options** enter through the fields of the last constructor parameter
  (`easy3d::DeviceOptions`) in Vulkan builds. `VulkanViewerOptions` and the convenience overload
  that took it are removed.
- **D5 `MultiViewer` and `OffScreen`** get the same options-struct treatment. Implemented as
  `MultiViewer(rows, cols, title, window, options)` (both backends), where `window` is the same
  `WindowOptions` as D1 and the row/column counts stay `int`, and `OffScreen(width, height,
  options)`. `OffScreen` keeps its own two `int` dimensions and takes no `WindowOptions`, because
  `samples`, `full_screen`, `visible` and `resizable` have no meaning for a window-less renderer,
  and `render()` takes its own sample count; its constructor builds the `WindowOptions` the base
  class needs (hidden, 4 samples) itself.
- **D6 Bounded tests** run the tutorials unchanged: a visible window (which the desktop tests
  already have under Xvfb) for a bounded number of frames, with no options injected. The
  tutorial subclasses therefore take only what `main`'s do (Tutorial 207 keeps `main`'s
  explicit 4 samples and non-resizable window). Consequences: tests resize the window after
  construction and wait for the window system (`set_size` in `tests/viewer/
  test_window.h`); a tutorial's constructor-time layout, such as the image fit of Tutorial
  306, is computed for the default window and the test refits; and the validation layers can
  no longer be enabled for tests that construct tutorial classes (they run without
  validation), while the tests that construct `Viewer` directly still pass
  `easy3d::DeviceOptions`.

## Coordinate System Conventions

*Established 2026-11-07 (Batch 35); corrected and made backend-uniform in Batch 46
(2026-11-09); consolidated onto one checked projection in Batch 47 (2026-11-10).* Easy3D uses
three distinct coordinate systems. All code must follow these
conventions consistently. Batch 46 removed the last backend divergence: legacy mouse hooks,
`Camera::screen_width()/screen_height()`, `Viewer::pick()` and the world↔window/pixel conversion API
are now logical/DPI-independent on **both** OpenGL and Vulkan. The Batch 36 claim that these
already matched was aspirational; Batch 46 is what makes it true.

### Three Coordinate Systems

1. **Logical Window Coordinates** (points, DPI-independent)
   - **Methods**: `Viewer::width()`, `Viewer::height()`, `ViewerBase::viewer_size(w, h)`, `Camera::screen_width()`, `Camera::screen_height()`
   - **Purpose**: UI layout, window events, mouse coordinates, camera operations, projection calculations
   - **Characteristics**: Represents the logical window size as the user perceives it; same on all DPI displays
   - **Key relationship**: `Camera::screen_width()/screen_height()` == `Viewer::width()/height()` for a single-view
     `Viewer` (kept in sync automatically). A `MultiViewer`'s `camera()` instead describes one cell, so its
     screen dimensions are the logical cell size, not the whole window. These dimensions are logical on
     **both** backends (Batch 46); no framebuffer-size members were added to `Camera`.

2. **Framebuffer Coordinates** (physical pixels, DPI-dependent)
   - **Methods**: `Viewer::framebuffer_width()`, `Viewer::framebuffer_height()`, `ViewerBase::framebuffer_size(w, h)`
   - **Purpose**: GPU operations, texture allocation, viewport setup, render targets
   - **Characteristics**: Physical pixel dimensions; on high-DPI displays, larger than logical size
   - **Key relationship**: `framebuffer_width = width * dpi_scaling()`

3. **Mouse/Event Coordinates**
   - **Methods**: Parameters passed to the viewer event hooks (`mouse_press_event`, `mouse_release_event`, `mouse_drag_event`, etc.)
   - **Purpose**: User interaction, picking, hover detection
   - **Characteristics**: Always in logical window coordinates with top-left origin (0,0), on **both** backends (Batch 46 unified the hooks; Vulkan previously delivered framebuffer pixels)
   - **Usage**: Use directly with `width()`/`height()` for bounds checking; pass to camera methods like `projected_coordinates_of()`

### World ↔ Window/Pixel Conversion API (Batch 46)

The old confusing names (`project_point`, `unproject_point`, `unproject_pixel`) were replaced by a
clean, self-describing pair of conversions on `ViewerBase` (inherited by `Viewer`/`MultiViewer`/`OffScreen`):

- `world_to_window(vec3 world)` / `window_to_world(vec3 window)` — between world space and **logical window**
  coordinates (`vec3(x, y, depth)`, top-left origin, depth normalized [0,1]).
- `world_to_pixel(vec3 world)` / `pixel_to_world(int x, int y, float depth)` — between world space and
  **framebuffer pixels** (GPU-only physical pixels, top-left origin). `world_to_pixel` returns the framebuffer
  pixel position plus normalized depth; `pixel_to_world` validates the pixel against the framebuffer bounds and
  the depth against [0,1].
- `point_under_pixel(x, y, found)` — convenience that reads fresh scene-only depth at a **logical window**
  position and returns the world point; it maps logical→framebuffer internally and delegates to `pixel_to_world`.
- `Viewer::pick(x, y)` — GPU picking in **logical window** coordinates on both backends (Batch 46).

Depth is normalized [0,1] (near=0, far=1); OpenGL's [-1,1] window depth is remapped at the boundary.

### Shared projection math (Batch 47)

All window↔world conversions route through one checked implementation in `renderer/transform.h`:
`transform::project` / `transform::unproject` (plus `unproject_inverse` for bulk queries that reuse
a precomputed inverse, `checked_inverse`, `scale_coordinate`, `pixel_index`). `Camera::projected_coordinates_of`/
`unprojected_coordinates_of`, `ViewerBase::world_to_window`/`window_to_world`/`world_to_pixel`/`pixel_to_world`,
the pickers, and `MultiViewer` cell mapping all delegate to it — there are no parallel hand-written
clip-space formulas left. Consequences:

- Projection is **continuous**: `y = vp.y + (0.5 - ndc.y*0.5) * vp.h` with no `height-1` term. The old
  one-unit split (Camera used `height-1-y`, the viewer used `height-y`) is gone; camera and viewer
  results now agree exactly (regression-checked in `viewer_query_test.cpp`).
- A framebuffer **pixel center** is `(x+0.5, y+0.5)`; `pixel_to_world` adds the half pixel and
  `world_to_pixel` returns continuous physical coordinates. `point_under_pixel`/`pick()` map a logical
  position to a pixel index with `floor` via the shared `window_pixel` helper.
- Invalid input (non-finite coordinates/matrices, non-positive viewports, singular matrices,
  out-of-range pixels) throws `std::invalid_argument` instead of producing NaNs.
- The `Picker::project`/`unproject`/`picking_dir` wrappers were removed; use the camera conversions
  directly (`picking_line` remains). `ViewerBase` owns `width()/height()/framebuffer_width()/framebuffer_height()`
  for all viewers; the derived-class overrides are gone.
- `MultiViewer` hit-tests cells and rebases interaction in **logical** units on both backends
  (`interaction_origin()` hook); cell cameras carry the exact logical cell bounds, so odd window
  sizes partition without gaps. Mouse state stays in whole-window coordinates; only camera frame
  actions are rebased, keeping region-zoom overlays aligned.

### When to Use Which

**Use Camera methods** (`screen_width()`, `screen_height()`) for:
- Camera operations (projection matrices, view calculations)
- Coordinate conversions (`projected_coordinates_of()`, `unprojected_coordinates_of()`)
- Picking operations
- Any camera-centric computation

**Use Viewer methods** (`width()`, `height()`) for:
- UI layout and positioning
- Window event handling
- Mouse coordinate bounds checking
- General viewer operations

**Use Viewer framebuffer methods** (`framebuffer_width()`, `framebuffer_height()`) only for:
- GPU operations (texture creation, framebuffer allocation)
- Viewport setup (`glViewport`, Vulkan viewport)
- Render target dimensions
- Any operation that requires physical pixel dimensions

### Implementation Rules

1. **Never mix coordinate systems**: Don't pass framebuffer coordinates to methods expecting logical coordinates, or vice versa.

2. **Keep camera and viewer in sync**: When the window resizes, both `Camera::set_screen_width_and_height()` and the viewer's logical size must be updated to the same values.

3. **Document coordinate expectations**: When adding new methods that take coordinates, clearly document which coordinate system they expect.

4. **Mouse events are logical**: All mouse event handlers receive logical window coordinates. Convert to framebuffer coordinates only when needed for GPU operations.

5. **Default to logical**: When in doubt, use logical window coordinates. They work for most operations and are DPI-independent.

6. **Drawable sizes are logical pixels**: `PointsDrawable::point_size()` and `LinesDrawable::line_width()`
   are expressed in **logical pixels** (DPI-independent) on both backends (Batch 46; the OpenGL-imposter
   behavior won). Impostor radii are computed once via the shared `Drawable::impostor_radius(camera, diameter)` helper
   (`diameter * camera.world_pixel_ratio(pivot) * 0.5`, world-space), so projected size is DPI-independent. Plain
   points/lines rasterize in framebuffer pixels and are scaled from logical size by the viewport-to-camera
   ratio (`Drawable::viewport_pixel_scale(camera)` on OpenGL; the target/camera ratio in Vulkan `draw_commands`).
   `Camera::world_pixel_ratio()` therefore returns world-units-per-**logical**-pixel on both backends.

### Example: Correct Coordinate Usage

```cpp
// Mouse event handler - receives logical coordinates
bool MyViewer::mouse_press_event(int x, int y, int button, int modifiers) {
    // x, y are in logical window coordinates
    // Check bounds using logical size
    if (x < 0 || y < 0 || x >= width() || y >= height())
        return false;
    
    // Use logical coordinates for picking
    Model* picked = picker_->pick(models(), x, y);
    
    // Use logical coordinates for camera operations
    vec3 world_pos = camera()->unprojected_coordinates_of(vec3(x, y, 0.5f));
    
    return true;
}

// GPU operation - needs framebuffer coordinates
void MyViewer::setup_viewport() {
    // Use framebuffer size for viewport
    glViewport(0, 0, framebuffer_width(), framebuffer_height());
}
```

### Common Pitfalls

- **Don't use `framebuffer_width()` for mouse bounds checking** - mouse events are in logical coordinates
- **Don't use `width()` for texture allocation** - textures need physical pixel dimensions
- **Don't assume logical == framebuffer** - they differ on high-DPI displays
- **Don't manually convert between systems** - use `dpi_scaling()` when needed: `framebuffer = logical * dpi_scaling()`
- **Don't use the old conversion names** - `project_point`/`unproject_point`/`unproject_pixel` are gone (Batch 46);
  use `world_to_window`/`window_to_world` (logical) and `world_to_pixel`/`pixel_to_world` (framebuffer)
- **Don't pass framebuffer pixels to `pick()`/`point_under_pixel()`** - both take logical window coordinates now

## Migration goal and backend policy

The architectural decisions and migration principles below remain in force.
Current implementation and validation status is summarized separately in
*Migration completion status*; dated status snapshots further down are historical.

The agreed migration scope supports **all retained tutorials on Vulkan** and
the applications intended to use the unified viewer, including FigureMaker.
**The Qt-based Mapple was a deliberate exception (decided 2026-11-08): it stayed OpenGL-only and
untouched** — its standalone `QOpenGLWidget` canvas (its own render loop, pickers,
effects, HUD and snapshot, built on `easy3d::renderer`/`gui` rather than the unified
`Viewer`) is not worth the toolkit-surface port, the same reason the Qt/wx tutorials
were removed in batch 42; the `Easy3D_ENABLE_QT` gate skipped Mapple when Vulkan was ON.
The Qt/wx viewer tutorials were retired by decision, and the Qt app itself was retired
on 2026-11-23 (the gate, its wiring and the CI/README installs are gone; the sources stay
in the tree for reference, standalone-buildable with the OpenGL backend). Rendering, interaction,
picking, effects, text, snapshots and custom subclasses in the supported surface
must work in both configured backends; deliberate scope exceptions are not
unfinished migration tasks.

Backend choice will be **exclusive and fixed during CMake configuration**. Each
build compiles and links either Vulkan or OpenGL, never both. The single `Viewer`, `MultiViewer` and `OffScreen` classes are compiled for
that configuration (P1); `backend()` and `fallback_reason()` are already deleted from
`ViewerBase`. Remove runtime backend selection, automatic
Vulkan-to-OpenGL fallback, runtime creation factories and the wrappers maintained
only for that selection. A Vulkan initialization failure reports its cause;
it does not create an OpenGL viewer. Use separate build directories to test or
ship the two backends. There is no headless (window-less) configuration and no
mixed-backend build: the Vulkan build always includes the GLFW window host, and
`OffScreen` is built with it (it still creates no window and needs no display).
This supersedes the earlier runtime-selection/fallback objective, the proposal to
let both backends coexist in one library, and the headless Vulkan configuration.

The render lifecycle hook is likewise unified across concrete hosts as
`virtual void draw() const`, matching the original OpenGL API. Tutorials and
custom subclasses implement this single frame hook instead of backend-specific
draw entry points.

Use exactly one backend-selection option: `Easy3D_ENABLE_VULKAN`, defaulting to
`ON` on this branch:

- `Easy3D_ENABLE_VULKAN=ON`: compile and link the Vulkan backend.
- `Easy3D_ENABLE_VULKAN=OFF`: compile and link the OpenGL backend.

In C++, use `#ifdef EASY3D_HAS_VULKAN` for Vulkan and `#else` for OpenGL.
CMake defines and exports `EASY3D_HAS_VULKAN` only when the option is ON; leave it
undefined for OpenGL. This is a presence test, not a macro defined as zero.
The option and macro are the sole sources of backend choice. Do not add a second
backend enum/cache string, inverse OpenGL flag, separate viewer/backend selector,
or derived compatibility switch. Retire `Easy3D_RENDERER_BACKEND`,
`Easy3D_ENABLE_OPENGL`, `EASY3D_NO_OPENGL` and redundant viewer-selection variants;
remove their branches and exports rather than maintaining parallel selection logic.
Feature and test options may still control their own scope, but must not select
or override a backend. Keep CMake and C++ selection logic short and direct.

Discover dependencies, compile sources, link libraries and install/export
backend-specific headers only for the selected family. Vulkan builds must not
depend on OpenGL/GLEW; OpenGL builds must not require the Vulkan SDK, loader or
shader compiler. This policy supersedes the earlier backend cache enum and
independent enable-switch proposals, including commands in the history below.

The public classes keep the `main` names and files (P1): `Viewer` (`viewer.h/.cpp`),
`MultiViewer` (`multi_viewer.h/.cpp`) and `OffScreen` (`offscreen.h/.cpp`), plus
`snapshot.cpp` as in `main`. Each implements both backends with the layout of P2; the
OpenGL part is `main`'s code, and the Vulkan part is reached through `#ifdef
EASY3D_HAS_VULKAN`. Host implementations stay inline in their class source files
(D3); renderer/device operations stay in the existing backend files.
Both backends stay in the source tree, but only the configured one is built and exposed
by a given package. This replaces the earlier `OpenGLViewer`/`VulkanViewer` pairs, their
root-level `opengl_*`/`vulkan_*` files and the `viewer.h` alias selector. The counterpart host files and class aliases are now removed (U1a/U1b).
The Vulkan implementation is inline in `viewer.cpp`, `multi_viewer.cpp` and `offscreen.cpp`.

Ordinary tutorial subclasses keep the original form, with no conditionals:

```cpp
#include <easy3d/viewer/viewer.h>
class TutorialXXX : public easy3d::Viewer {
    // Original constructor, state and overrides.
};
```

Friendship in other classes keeps the original spelling `friend class Viewer;`, which
works again because `Viewer` is a class, not an alias. Renderer headers use forward
declarations so friendship does not introduce a window dependency.

CMake propagates `EASY3D_HAS_VULKAN` through the selected library targets and
installed package so library sources and consumers agree. The package follows
`Easy3D_ENABLE_VULKAN`; it must not export a second backend-selection variable.
The header must not allow `EASY3D_TUTORIAL_VULKAN` or a per-application macro to
override the configured backend.

Remove `EASY3D_TUTORIAL_USES_VULKAN` from all tutorials, including shared tutorial
headers and helpers, and remove its definition from the final public selector.
Supported tutorials must use the common public APIs available in both configured
backends. Implement
backend differences inside the backend classes; do not replace this macro with
another tutorial backend switch. Align missing counterpart APIs before removing
each conditional, preserving the original tutorial behavior.
All targets in one build use the same selected backend; code cannot name or
instantiate the other family. There is no runtime preference or fallback.

The supported common viewer-facing API must work unchanged against either
backend, including all supported tutorials. The original OpenGL `Viewer` API is
the behavioral reference. Keep common renderer/viewer/gui operations consistent
across backends. The complete installed API is not guaranteed to be symbol
identical: backend-specific low-level extensions must remain explicit and be
guarded by `EASY3D_HAS_VULKAN`; the three host constructors share one declaration and
`easy3d::DeviceOptions` type, while advanced backend-specific fields remain conditional.
Do not reintroduce `easy3d/graphics`.
The host classes follow P1 (the `main` file names), superseding both the root-level
`opengl_*`/`vulkan_*` files and the earlier relocation into backend directories.
Device/pipeline/shader operations still belong in renderer backend implementations;
keep proven shared GLFW lifecycle and device-lifetime code where it is useful.

Prefer renaming, moving and reusing existing code over adding layers, adapters,
forwarding functions or files. Preserve legitimate subclass hooks; reduce private
and protected helper functions when their runtime-dispatch purpose disappears.
Do not add shared APIs solely to support an individual tutorial. Keep tutorial
algorithms, original file organization, manuals, hints and default Easy3D logo.
Tutorials 701–703 retain their original algorithm code without extra ownership or
configuration helpers. Match OpenGL materials, two-sided lighting/back colors,
flat/smooth shading, background and canvas behavior.

## Migration completion status

**Status update: 2026-11-29 Milestone 7.** `Viewer`, `MultiViewer`, and
`OffScreen`, supported tutorials, FigureMaker, shared GUI pickers, selection,
effects, transparency, effect-aware snapshots, and the unified Python surface are
implemented for both configured backends. The Qt/wx viewer tutorials and Qt Mapple
were retired by decision; the ImGui `applications/Mapple` runs on both backends.
Python exposes the portable host, drawable, settings, low-level graphics, and
read-only NumPy `FrameImage` APIs without native handles. These are recorded scope
decisions, not outstanding migration ports.

Milestone 7 implementation and local validation are complete, but the release is
**not yet validated complete**:

* Final serial CTest on macOS/arm64 passed Vulkan **155/155 in 224.86 seconds** and
  OpenGL **126/126 in 119.35 seconds**, including `python.rendering` on both
  backends. Both final all-target builds passed. Fresh isolated 3.0.0 packages
  installed successfully on both backends, all five installed consumer executables
  passed, and `Tutorial_313_RenderDevice` rendered on both backends. These runs do
  not establish Linux/Mesa or Windows behavior.
* Shared `viewer.offscreen`, picking, interaction, DPI, effect, transparency,
  capture, and MultiViewer regressions pass. The systematic cross-backend
  image-diff harness retains the explicit limits and measured differences recorded
  below; it is not an exact pixel-equality claim. No new image-diff result was
  produced for this documentation update.
* The historical workflow run
  [#43315089551](https://github.com/LiangliangNan/Easy3D/actions/runs/43315089551)
  passed on `fcb7a23`, but that commit predates this branch. The restored current workflow
  `.github/workflows/tests.yml` has run on this branch: the first run exposed cross-platform build
  and display-selection defects, and run `#98` exposed the Mesa/lavapipe OIT ID-write defect. Those
  failures were fixed locally; a successful hosted rerun remains pending. Windows installed-package
  consumers remain unverified. NumPy is a documented external Python/test prerequisite and is
  not explicitly installed by the workflow.
* The Milestone 5 public-header `EASY3D_HAS_VULKAN` audit is complete. `Viewer`
  now keeps backend-owned state behind one opaque `Impl`, so its public layout
  is identical in both builds; protected resize/offscreen hooks, Python resize
  trampolines, and installed-consumer backend checks are also backend-neutral.
  OpenGL's global per-viewer state map is removed. No macro remains under
  `easy3d/**/*.h`; `backends/vulkan/surface.h` is the documented optional native
  interop exception. Fresh installed-header probes measured `Viewer` as
  560 bytes with alignment 8 on both backends. See section 8.32 of the
  unification report.
  The 3.0 preview removed the remaining native overlay/capture fallbacks and public
  native effect/drawable APIs. The migration guide and backend-parity matrix are
  written; release approval, downstream-facing release notes, the 2.8.x
  deprecation-release gate, and final compatibility-wrapper removal remain open.

The tracked Mac measurement of approximately 80 FPS for the native
`largePoints` RealCamera path at 3200×1834, 4× MSAA, and zero validation errors
is a HUD measurement, not a controlled comparison. A matched-scene point-cloud
benchmark (`viewer.pointbenchmark`, 2026-11-09, Release, 3200×1834, 4× MSAA,
479187 fountain points at 5 px, 300 timed frames) now profiles the fallback and
the backend gap: Vulkan native ≈ 100 FPS, the portable expanded-point fallback
(`use_native_large_points=false`) ≈ 15 FPS (~6.5–7× slower than native, identical
ID-pass coverage), and OpenGL ≈ 310–390 FPS (figures vary run-to-run). The linked-list OIT node pool also
exposes an overflow diagnostic, `RenderDevice::oit_dropped_fragments()`.

The migration completion checklist is maintained in `ToDo.md`. It separates
correctness and platform acceptance gates from follow-up maintainability and
performance improvements. Do not treat the old U1–U6/W10 work-order snapshots
below as current.

**Renderer cleanup after batch 76.** The Vulkan-only immediate shape stubs that
only threw exceptions are removed, and the dependent manipulator frame-drawing
API is explicitly OpenGL-only. Corner-axis visibility is shared Viewer state.
The built-in HUD on both backends now uses `graphics::TextLayoutEngine`; OpenGL
realizes its commands with `opengl::OverlayRenderer`.
The legacy `easy3d::TextRenderer` (fontstash-based `sth_*` code) has been removed; the retired Qt app
(`applications/Mapple-Qt`) now draws text through `TextLayoutEngine` with its own small OpenGL helper.
Focused input/HUD checks pass on OpenGL and Vulkan, with the Vulkan text-viewer
regression passing as well.

**`RenderDevice` modularization (batch 77).** GPU point, geometry and texture
caches now have a `GpuResources` owner, color/picking render-pass caches are
grouped in `PassCache`, which now owns color and picking pass lookup/construction
while `PipelineBuilder` constructs graphics pipelines and `RenderPass` retains
their handles. Ambient-occlusion descriptor-layout and compute-pipeline setup
now lives in `AmbientOcclusionPipelineBuilder`. `Ao` manages its target images,
uniform buffer, descriptor-set allocation and per-frame writes; `VulkanDevice`
retains pipeline-handle and descriptor-pool ownership. Full-frame/pixel
readback is centralized in synchronous capture helpers. `OitDescriptorLayoutBuilder`
creates the peel, composite, and linked-list descriptor-set layouts; their
handles and the descriptor pool remain owned by `VulkanDevice`. The concise
pipeline-layout setup remains there because it assembles layouts directly from
these device-owned handles. The focused
`vulkan.resourcelifetime` test runs with synchronization validation, reuses
geometry and image addresses after source destruction, exercises frame and
pixel capture plus target resize, then repeats device teardown. Window
presentation and swapchain ownership now live in a `Presentation` helper, which
owns swapchain recreation, image acquisition, blitting, and queue presentation.
Scene, shadow, and AO command recording now live in `ScenePassEncoder`,
`ShadowPassEncoder`, and `AmbientOcclusionPassEncoder`; OIT command recording
lives in `OitPassEncoder`. Linked-list OIT buffer, build-pass, descriptor, and
pipeline construction now live in `LinkedListsBuilder`. Average/peeling target,
render-pass, framebuffer, pipeline, and composite-set construction now live in
`OitResourcesBuilder`. `VulkanDevice` retains OIT resource ownership and
descriptor-pool lifetime. `OitDescriptorCache` updates composite descriptors
and allocates/caches peel descriptors, with the cache entries still owned by
`Oit`. `OitFrameCoordinator` decides whether OIT is active for a frame, records
the OIT passes, and reads linked-list overflow after submission completes.
`FrameEncoder` coordinates shadow, OIT, an optional picking/depth prepass, AO,
the scene pass, and optional picking capture, including their depth transitions.
`ClippedGeometryCache` owns clipping-result generation, cache-key validation,
and expired-source pruning; `VulkanDevice` prunes it after the preceding
submission fence. `DrawCommandValidator` checks each command's pipeline and
feature invariants before cache pruning or resource uploads; frame-wide target
and background checks remain in `VulkanDevice`. `TransparentTriangleOrderBuilder`
generates the far-to-near triangle indices for blended draws; per-frame index
accumulation remains in `VulkanDevice`, buffer growth/upload is handled by
`DrawBufferCache`, and `ScenePassEncoder` keeps draw-level ordering.
`ImpostorUniformBuilder` packs shader-facing per-draw constants from
validated commands; `VulkanDevice` retains aligned batch packing.
`DrawBufferCache` owns the reusable uniform and transparent-index buffers,
including capacity growth, the dynamic-uniform descriptor update, and the
existing synchronous transfers. `VulkanDevice` coordinates batch creation and
upload. `FrameTargetCoordinator` selects/recreates the color and picking
targets, sizes the shadow map, and allocates or rebinds depth-preview
descriptors; the targets and shadow map remain owned by `VulkanDevice`, which
also performs AO-specific updates. The device retains command submission and
capture/presentation ownership. This is the intended extraction boundary:
`VulkanDevice` remains the device-lifetime owner and high-level frame
coordinator, while `prepare()` assembles per-frame resources and draw data.
Further splitting of its short, owner-bound setup methods would add indirection
without establishing a cohesive ownership boundary.
The existing fence wait and one-command-buffer model are unchanged. Profiling
found no current basis for multiple frames in flight or staging/suballocation,
so both remain deferred unless frame-preparation or recurring dynamic-upload
workloads show a measurable need.

The line-shader audit does not justify merging OpenGL's colored and textured
cylinder/cone variants yet: their fragment inputs and some lighting/alpha
semantics differ, so consolidating them before parity is demonstrated would
change behavior rather than remove duplication safely. `VertexArrayObject`
also remains active: Drawable buffer uploads, immediate shape helpers,
`TextRenderer`, and the Python binding depend on it. `RenderDevice` is the
Vulkan scene-execution interface; OpenGL currently reuses its command types for
overlays, not as a full device backend. Full OpenGL/Vulkan device unification is
out of scope; Vulkan pass and presentation extraction is complete. Remaining
cross-platform validation is tracked in `ToDo.md`.

## Historical implementation status (2026-11-04; superseded)

The statements below record an intermediate build and API state. They are kept
for implementation history only; their open-work labels are superseded by
*Migration completion status* and the checkboxes in `ToDo.md`.

- The remaining migration build breaks are cleared. The OpenGL-only
  (`build-opengl`), Vulkan-only (`build-ci-vulkan`) and migration
  (`build-migration`) trees compile with tutorials enabled and finish clean.
  The last cleared break was in the tutorial-reuse test sources
  (`tests/viewer` compiles tutorial sources directly): the per-source
  `main=easy3d_test_<tutorial>_main` rename was set without the matching
  `EXAMPLE_TITLE="<tutorial>"` compile definition, so `Viewer viewer(EXAMPLE_TITLE);`
  failed with `unknown type name 'EXAMPLE_TITLE'`. The source-file properties now
  set both, and the full build finishes clean again.
- The portable viewer contract no longer exposes `backend()` or
  `fallback_reason()`. Backend identity belongs to the concrete host class, and
  initialization failures report directly; runtime backend selection, the
  automatic Vulkan-to-OpenGL fallback, creation factories and the OffScreen
  facade are removed rather than bypassed.
- The render lifecycle hook is unified across concrete hosts as
  `virtual bool draw()`; `draw_frame()` drives the frame hooks and presents only
  when the frame draws.
- Remaining migration work: see *Current status and work order* (items U1–U6 and W10),
  which follow the migration principles; the former steps 3, 5 and 6 are folded into
  them and the `viewer.h` aliases are not extended.

## Historical implementation plan and work order (2026-11-04; superseded)

The following sequence records an earlier work order. Its status labels and
remaining-step descriptions are historical. See *Migration completion status*
and `ToDo.md` for current tasks. Temporary compatibility needed for intermediate
builds was to be removed by the runtime-dispatch cleanup step.

### Historical status and work order (revised 2026-11-04; superseded)

The in-progress labels in the table are an archival snapshot from that date;
they do not describe the current migration state.

Decisions in force:

- The migration principles (P1–P6) and decisions D1–D4 are the top criteria.
- `tutorials/` is the single home of all tutorials; `applications/VulkanViewer` contains
  only the demo. No headless configuration.
- Tutorials and applications end up identical to `main` (P1, P5); temporary CMake gates
  added during the migration are removed at U6.
- `ViewerBase` is kept as the declaration of the unified viewer API (P2), overriding the
  earlier decision to remove it. Parity of the two backends is checked by building every
  tutorial and one shared API test in both configurations.

| Step | State |
| --- | --- |
| 1. CMake backend choice, runtime-selection removal | done (the `OpenGL*`/`Vulkan*` class names it created are superseded by P1) |
| 2. Align constructors, hooks, state | merged into U1 |
| 3. `VulkanMultiViewer` | merged into U2 |
| 4. Remove runtime selection | done (W4) |
| 5. Tutorials on the shared API | in progress: GLFW Tutorial 202 now builds on Vulkan; the Qt/wx GUI tutorials were removed (batch 42) as redundant with the GLFW/ImGui viewers; Tutorials 501, 502, 503, 504 and 505 run on both backends through the ambient-occlusion, shadow, scene-transparency and eye-dome-lighting paths (2026-11-05); Tutorials 401/402 use shared visible-surface picking (2026-11-04); no tutorial uses backend-selection macros or CMake gates (W5) |
| 6. Renderer, interaction, GUI/application parity | in progress (W10): shared GUI picker APIs, scene transparency (per-drawable and per-triangle ordering, plus order-independent average-color and depth-peeling accumulation on Vulkan, batch 27), eye-dome lighting, horizon-based ambient occlusion (GTAO, batch 24), hard/soft shadows (quality parity in batch 21), coplanar mesh-edge depth bias, one shared snapshot implementation in `snapshot.cpp` (batch 23), which now also runs the virtual `draw()` on Vulkan so effects bracketed inside it reach the file (batch 28), simplified in batch 29 so the offscreen frame state lives in `Viewer::Impl` behind one private `snapshot_frame()` hook, file snapshots exclude the Viewer HUD as on OpenGL, and the snapshot background defaults to the current viewer color on both backends, and an OpenGL snapshot now renders as one whole-image offscreen FBO within the GL size limits (tiling only as an oversized fallback) so screen-space effects no longer seam at tile borders (batch 30), Python coverage of mesh drawable state (batch 25, including unlit highlight parity), and per-vertex-color/texture raster probes (batch 26); remaining native GUI integration remains open |

Divergence audit (updated at U6b, 2026-11-04), against local `main` at
`b2868dcd5f0cc06fdb0b7df10e1ada2ec6a28226`, including the current working tree:

| Scope | Only in `main` | Only on this branch | Shared files changed | Total differing files |
| --- | ---: | ---: | ---: | ---: |
| `easy3d/` | 0 | 89 | 61 | 150 |
| `tutorials/` | 0 | 4 | 63 | 67 |

The 89 Easy3D additions include 52 test files and 27 backend files, which P4 permits;
the 10 others were reviewed by the U6 responsibility audit (batch 39) and are retained:
`obj_materials.h/.cpp`, `render_device.h/.cpp`, `text_layout.h/.cpp`, `viewer_base.h/.cpp`,
`viewer_callbacks.h` and `viewer_input.h`. D3 retains the three viewer API files
(`viewer_base`, `viewer_callbacks`, `viewer_input`) as the shared viewer API consumed by both
backends. The three renderer pairs are justified new shared abstractions, not code displaced
from original classes: `render_device` is the backend-neutral `graphics::` annotation/type
layer plus the abstract `RenderDevice` interface (Vulkan implementation separated in
`backends/vulkan/render_device.cpp`); `text_layout` is the shared CPU TrueType layout engine;
and `obj_materials` is a renderer-side OBJ/MTL material importer that must live in `renderer/`
(a `fileio/` home would create a circular `fileio→renderer` dependency). No move or deletion is
warranted; see batch 39 for the full rationale. `snapshot.cpp` has been restored; no original
Easy3D file is missing.

The four added tutorial files are Tutorial 208's `main.cpp`/CMake file and Tutorials
311/312's `animation.h`/`point_worker.h`. Differing tutorial filenames total 24
`main.cpp`, 19 `viewer.cpp`, 18 `viewer.h`, four CMake files and those two helper
headers. Five picker-tutorial CMake files now match `main` exactly. These are
whole-tree counts including tests/backend files; the earlier U1a measurements used
a different scope and are superseded. This is an inventory, not completion of the
file-by-file necessity audit or feature parity.

Ordered work items. Each ends with a rebuild of the Vulkan and OpenGL trees and an update
of this document.

- **W1** (done) Documentation and ToDo synchronized with the real CMake options.
- **W2** (done) Build blockers. The duplicated tutorial targets are gone from
  `applications/VulkanViewer/CMakeLists.txt`, which holds only the demo. The bounded
  `vulkan.tutorialNNN` tests run generated `<Tutorial>_test` executables
  (`tests/native_tutorials`); an earlier cleanup had pointed them at the interactive
  binaries, which ignore `--frames` and never exit. `--backend` is gone from the demo
  test; `Easy3D_BUILD_RENDERER_TESTS` is declared; `enable_testing()` is restored (it
  had been dropped, so CTest registered no tests). Tutorials 401–403, 405 and 406 now link `easy3d::gui` directly (U3/U6a).
  Bounded test registration lives in `tests/native_tutorials/test_sources.cmake`
  and is included from the root (U6a); capability gates in tutorial CMake remain
  until their implementations exist.
- **W3** (done) Tutorial 208 uses `OffScreen` and only the API common to both backends.
- **W4** (done) Runtime-selection and headless leftovers removed: the `Backend` enum
  (`BackendUnavailable`, the initialization error type, stays), `VulkanViewerOptions`,
  `backend()`/`fallback_reason()`, `create_vulkan_viewer`/`create_opengl_viewer`, the
  installed-consumer test's use of them, the Python `Backend` binding and the demo's
  fallback message. The two viewer tests no longer take a `Backend` or `--opengl`.
- **W5** (complete, 2026-11-05) Removed `EASY3D_TUTORIAL_USES_VULKAN` from all tutorials and viewer.h. Effect tutorials 501–505 now build and run on both backends; the shadow gate for 502–503 is removed (batch 16).
  The Qt/wx GUI tutorials were removed in batch 42 (redundant with the GLFW/ImGui viewers); Mapple stays OpenGL-only.
  Tutorial 202 now builds on both backends (U5d); Tutorials 401/402 use shared
  visible-surface picking (2026-11-04). Tutorials 306/309 now use shared annotations
  (W5 batch 4). Tutorials 207/405/506 now use shared annotation geometry, guides
  and GPU depth previews (W5 batch 5). Tutorial 403 now shares GPU point selection
  on both backends (batch 7). Tutorial 405 (the virtual scanner, numbered 404 before batch 42) uses shared capture and reconstructs its scan locally (batch 10); see U5.
- **W6** (in progress) Run the Vulkan tests. Verified on Linux (GCC 13, Mesa lavapipe
  25.2.8, Xvfb), Vulkan tree with tutorials and tests, on upstream `a89bb2d` plus the
  fixes above (re-run 2026-10-31): 13 of 13 display-free and 55 of 56 desktop tests pass, including all 28
  tutorial smoke tests and the demo. `vulkan.interactionoverlay` fails: the 1-pixel
  blue selection border is drawn at x0−1, but the test checks x0; either a
  line-rasterization difference of this Mesa version or a real placement regression
  (needs the CI Mesa version or hardware). `vulkan.crosssection` and
  `vulkan.pickerviewer` passed 15 consecutive repetitions each; encouraging, not proof.
  This verification did not include macOS/MoltenVK (earlier stages were run there; see the
  history). OpenGL tree (`Easy3D_ENABLE_VULKAN=OFF`, tutorials and renderer tests ON) on
  the same base: builds clean (150/150); 8 of 9 tests pass under Xvfb with software GL.
  `opengl.counterparts` fails ("assigned multi-view cell did not render", after two
  `failed creating array buffer` errors). It fails identically in 3 of 3 runs on upstream
  `a89bb2d` built without any of these patches, so it predates them. Whether it is a real
  `OpenGLMultiViewer` defect or a limitation of software GL is undetermined. After the D1
  constructor change, the removal of `VulkanViewerOptions` and the D6 test changes the
  results are unchanged: Vulkan 13 of 13 display-free and 55 of 56 desktop tests (only
  `vulkan.interactionoverlay` fails), OpenGL builds clean and 8 of 9 tests pass (only
  `opengl.counterparts` fails). `vulkan.realcamera` takes 60–70 s on
  lavapipe and times out at 120 s if the machine is busy compiling; run the suite on an idle
  machine. Tests must include the bundled GLFW
  (`3rd_party/glfw/include/GLFW/glfw3.h` with `GLFW_INCLUDE_NONE`), never `<GLFW/glfw3.h>`:
  a test header that used the system include compiled on a Linux machine with `libglfw3-dev`
  installed and failed on macOS. The Vulkan tree is now also built with the system GLFW
  headers absent.
- **U1a** (done) The OpenGL hosts use `Viewer`, `OffScreen` and `MultiViewer` in
  their original files. The former `opengl_*` host files are removed.
- **U1b** (implemented 2026-11-04; validation recorded below) `Viewer` is now one
  class in `viewer.h/.cpp` for either backend. The Vulkan device/scene implementation
  is folded into it, with one owner of the protected `camera_`, `models_`, `drawables_`
  and `model_idx_` state. `VulkanViewer`, `VulkanOffScreen`, their four files and the
  public aliases are removed. `OffScreen : protected Viewer` is defined in
  `offscreen.h/.cpp`; its Vulkan path creates neither a native window nor a surface.
  Window HUD overlays are refreshed only for windowed captures. Scene caches stay
  in the Vulkan private implementation and refer to the owning Viewer's scene.
  Device/surface release still precedes native-window destruction, including failed
  construction. The existing Vulkan-only picking/selection/scan APIs remain public
  inside the Vulkan branch, per the 2026-11-01 decision, until U3/W10 can take them
  over; this step adds no tutorial-specific core API.
- **D3 classification:** keep `ViewerBase`, `ViewerInput` and `ViewerCallbacks` as
  shared API files already consumed by both backends; keep GLFW lifetime and frame
  driving in the existing backend files. No new helper file or public host wrapper
  is introduced. Native host implementations are inline in their class `.cpp` files.
- **U1** (implemented) Unify `Viewer` (P1, P2): fold `OpenGLViewer` and `VulkanViewer` into one `Viewer`
  in `viewer.h/.cpp`, with the constructor of D1 (done), `ViewerBase`
  declaring the shared API, and the Vulkan part under `#ifdef`, including the device and
  capture code of `VulkanOffScreen` (D2). Align subclass hooks and protected state with
  `main` (the former steps 2 and W7). Delete `opengl_viewer.*`, `vulkan_viewer.*` and the
  `viewer.h` aliases; settle D3.
- **U2** (implemented) `OffScreen` retains protected inheritance; `MultiViewer` now
  implements both backends in `multi_viewer.*`. File snapshots are restored to
  `snapshot.cpp`. Tutorial 205 and FigureMaker are enabled for both backends with
  their existing source unchanged. Shared-camera cells support viewport/scissor,
  MSAA, picking, input and scaled/transparent snapshots; see the U2 validation below.
  Batch 9 closes the OpenGL source-picking cell-assignment gap and exposes the
  shared query/selection/annotation operations on OffScreen.
- **U3** (implemented) The legacy effects and GUI pickers retain their original files with whole-class/
  source backend branches (P3). Vulkan branches are empty where no counterpart
  exists. Effect sources and the `gui` target are built/exported in both builds.
  Tutorial `ViewerImGui` now has both counterparts (U5d); ImGui core/GLFW build in
  both configurations and its OpenGL renderer remains conditional. Effect/picker
  feature parity remains open; see the U3 classification below. `Picker` and
  `SurfaceMeshPicker` now have shared geometric counterparts (U6/W10 batch 8);
  ModelPicker and PointCloudPicker now have Vulkan implementations in their original files (batch 11).
- **U4** (implemented) Python Viewer/MultiViewer constructors, callbacks and scene
  storage bindings follow the unified classes; both complete extensions build and
  render on macOS. The deployed-package regression runs in CTest and the two-backend
  CI matrix. Installed package exports/consumers use the final names (U1–U3).
  Linux/Windows CI execution and distributable-wheel validation remain external gates.
- **U5** (in progress) Tutorials and applications: restore `main`'s sources and remove
  backend conditionals as shared APIs become usable. U5a removes redundant constructors
  and the remaining branches in Tutorials 301, 307, 308 and 603; Tutorial 402 now has
  one file-loading override signature. U5b shares Tutorial 406's frame-driven collision
  controller across both builds, retiring its detached OpenGL timer. U5c reuses the
  built-in camera path for Tutorial 206 and shares frame-driven playback in Viewer.
  U5d implements the Vulkan ImGui counterpart and enables Tutorial 202.
  W5 batch 3 consolidates surface queries in ViewerBase and shares Tutorial 405's
  selection/drag lifecycle. W5 batch 5 shares its guide rendering and removes the
  selectors from Tutorials 207/405/506.
  Tutorial 405 (formerly 404) now uses the existing shared capture API and reconstructs points locally;
  the tutorial selector macro is removed (batch 10). Avoid
  new generic Viewer abstractions solely for a single tutorial.
- **U6** (in progress) U6a moves bounded tutorial tests out of tutorial CMake and
  restores five picker-tutorial dependency lists to `main`. U6b restores drawable
  constructors to their original class files, removes `drawable_types.cpp` and
  removes the private OpenGL selector; U6c consolidates renderer CMake class lists
  shared by both backends. U6d removes dual-build texture routing in favor of the
  original texture factories. U6e removes the redundant drawable buffer-mode switch
  and restores the two-argument Renderer constructor. U6f removes the catch-all
  unavailable-OpenGL source and puts methods in their owning files. The file-by-file
  responsibility audit is complete (batch 39): the 10 non-test/non-backend additions are
  justified (see the divergence audit above), and the batch-8 shared OpenGL query-state guard
  (`backends/opengl/query_state.h`) is a correctly placed OpenGL-only RAII helper shared by
  Viewer and the GUI pickers. Capability gates are removed only when implementations exist;
  the remaining tutorial gate is the intentional backend title label (the Qt/wx tutorial gates
  were removed with the tutorials in batch 42). U5 tutorial cleanup is effectively complete
  (remaining conditionals mirror the base constructor options type or warn about macOS GL
  limits); U5/U6 residue is deliberate tutorial behavior choices.
- **W10** Mapple, remaining Python API/tutorial coverage, shadows parity (the Qt/wx tutorials were removed in batch 42). Scene transparency and Tutorial 504 are implemented (batch 13); `AverageColorBlending` and `DualDepthPeeling` now accumulate order-independently on Vulkan through `TransparencyMethod::average`/`peeling` instead of sharing the depth-sorted pass (batch 27), matching the OpenGL legacy renderers — the peel accumulation blends each front-to-back layer *under* the running result, as OpenGL does, which removes the rotation artifacts reported after the first batch-27 runs — and both implementations were checked and validated on their configured backends on 2026-11-06 (Vulkan `vulkan.transparency` plus the full 127-test Vulkan suite; OpenGL legacy renderers plus Tutorials 504/505 in the full 90-test OpenGL suite). Eye-dome lighting and Tutorial 505 are implemented (batch 14). Depth-based ambient occlusion and Tutorial 501 are implemented (batch 15) and replaced by horizon-based GTAO on both backends (batch 24). Hard and soft shadows with Tutorials 502/503 are implemented (batch 16); matching PCF footprints, per-pixel PCSS rotation, texel radius floors and Vulkan comparison-then-bilinear filtering bring their quality in line (batch 21). Coplanar mesh edges over filled faces use the OpenGL polygon offset (batch 17); and file snapshots on both backends now share one implementation in `snapshot.cpp` that renders `frame_commands()` through the backend device (batch 23). The packaged Python test now covers mesh drawable rendering state on both backends (batch 25); per-vertex color interpolation and texture sampling, including clamp orientation and the repeat factor/wrap, are pixel-identical across backends (batch 26), closing mesh GPU/rasterization parity. Vulkan file snapshots now run the virtual `draw()` through an offscreen capture, so ambient occlusion, shadows, eye-dome lighting and the transparency method a tutorial selects reach the saved image, as they already did on OpenGL (batch 28). Batch 29 simplifies that path: the offscreen frame state moved out of `viewer.h` into `Viewer::Impl` behind a single private `snapshot_frame()` hook, file snapshots now exclude the Viewer HUD (logo, hint, frame rate, corner axes) exactly as the OpenGL snapshot does, and the public `snapshot()`/`render()` background defaults to the current viewer color (0) instead of white (1) on both backends, so a default Tutorial 502 snapshot no longer shows the pale shadow receiver against a white clear. W10's actionable remainder was resolved by design decision on 2026-11-08: Mapple stays OpenGL-only and untouched (a deliberate exception; see the migration goal), and Python is core-only — the backend-neutral `Viewer`/`MultiViewer`/`OffScreen` and drawable/renderer surface is complete and validated on both backends, while the stale auto-generated `python/bindings/unused/` tree (old AO `generate()→GL texture`, `screen_to_opengl()`, GL-only internals) is deliberately removed with no revival. The Qt/wx tutorials were removed in batch 42.

U1–U4 are complete. U5 and the independent U6 source/build cleanup are effectively complete
(batch 39 closes the file responsibility audit); the residue is deliberate tutorial behavior
choices (the Qt/wx tutorials were removed in batch 42). Remaining work is W10 feature parity, now complete: its actionable remainder was resolved by the
2026-11-08 design decision (Mapple stays OpenGL-only; Python is core-only with the unused
bindings removed); re-run the tests after each batch.

**Current status note (2026-11-08, post-batch-44 refresh; idle `-j2`).** Mac baseline:
OpenGL 105/105 (`build-u1b-opengl`), MoltenVK 139/139 (`build-migration/vulkan-macos`),
OpenGL+Qt 104/104 (`build-opengl`), Qt/CGAL/ffmpeg Vulkan Debug 144/144 (`cmake-build-debug`).
Batch 44 implemented the three remaining `#TODO` algorithm tutorials — 704 Cloud_DownSampling,
803 Mesh_Fairing and 805 Mesh_Remeshing — completing the algorithm-tutorial set; each is wired
into the bounded smoke-test suite on both backends. Batch 43 had added the other eight
(605 Delaunay2D, 603 CSG as a 2×2 MultiViewer, and 801/802/804/806/807/808 surface-mesh) plus
the core fixes they exposed (GenericPolygon range constructor, `csg::difference_of`
orientation, smoothing no-rescale default).
`vulkan.imgui`, `vulkan.window`, `vulkan.realcamera` and `opengl.imgui` are load-sensitive —
under concurrent `-j2` they can fail but pass when run alone (e.g. batch-44 Debug tree
142/144 with `vulkan.window`/`vulkan.imgui` failing, both passing alone; native OpenGL
`opengl.imgui` likewise). For imgui the earlier symptom was "File menu did not open through the
GLFW callback chain"; the `R32G32_UINT` blending validation messages it prints are non-fatal
(0 counted errors on the passing run). The Debug tree's five viewer-tutorial smoke tests
(201/202/203/205/206) were "Not Run" from stale/missing `_test` binaries after the batch-42
renumber; building the five targets clears them (the tree now runs 144 tests — recurring
IDE-tree staleness, not a regression). Tutorial_205_RealCamera's Vulkan native `largePoints` path was
re-profiled at ~80 FPS (HUD `fps: 83 (12.0 ms/frame)`; 320 presented frames / 4.0 s) at a
3200×1834 framebuffer with 4× MSAA and 0 validation errors, consistent with the earlier
~70 FPS at 1600×1200 (the visible window was clamped to the display height). Decided 2026-11-08: W10's actionable remainder is closed — Mapple stays OpenGL-only
(untouched, a deliberate exception to the all-applications-on-Vulkan goal) and Python is
core-only (the backend-neutral viewer/drawable surface is complete; the stale `unused/`
bindings are deliberately removed, no revival). Still open at that time: the Linux
`vulkan.interactionoverlay` border check (W6, 68/69), and the RealCamera
expanded-point fallback profiling on MoltenVK. Both were closed afterwards — the CI
and local Linux runs pass the interaction-overlay test, and the fallback profiling
and controlled point benchmark are recorded in ToDo.md — so this paragraph records
the 2026-11-08 state, not the current one. `VulkanOptions::use_native_large_points = false`
and `vulkan.pointfallback` now provide a deterministic way to exercise the portable path and
check primitive coverage on this device; this is not yet a RealCamera performance profile
or a controlled OpenGL/Vulkan benchmark. The same triage is
recorded in ToDo.md.

### 1. Enforce CMake backend choice and establish explicit counterparts — completed

> **Partly superseded (2026-10-31):** the `OpenGL*`/`Vulkan*` class names and root-level
> `opengl_*`/`vulkan_*` files created here are replaced by P1 (items U1–U2). The CMake and
> runtime-selection results stand.

- Use `Easy3D_ENABLE_VULKAN` alone: ON selects Vulkan; OFF selects OpenGL.
  Select renderer, viewer, GUI/application, binding and test sources/dependencies
  with this option and its `else` branch. C++ uses only `EASY3D_HAS_VULKAN` for
  backend selection. Remove mixed-backend targets and tutorial overrides.
- Finish replacing the previous selector variables/macros throughout CMake,
  renderer/viewer/gui sources, target definitions, installed package configuration,
  examples and CI. Remove obsolete options and exports without adding compatibility
  aliases. Preserve offscreen use without introducing another backend selector.
- Rename the existing OpenGL `Viewer` and `MultiViewer` classes to `OpenGLViewer`
  and `OpenGLMultiViewer`, including constructors, destructors and base references.
  Put their implementations in the root-level filename pairs listed above.
- Move the existing Vulkan viewer/offscreen implementations and declarations into
  their listed root-level pairs. Fold host-specific snapshot code into the owning
  class implementation where practical; remove the replaced source entries.
- Recover `OpenGLOffScreen` from the actual OpenGL implementation now behind the
  private `OpenGLOffScreenHost`. Do not merely rename the current runtime-selected
  `OffScreen` facade, which dispatches to both backends. Preserve hidden-context
  lifetime, pixel dimensions, scene ownership and file-render behavior.
- Inventory existing constructor overloads, virtual hooks and protected members
  used by tutorials, applications and Python bindings before renaming them.

**Gate:** the selected concrete viewer and offscreen classes build and render in
separate `Easy3D_ENABLE_VULKAN=ON` and `OFF` configurations; each contains only
its selected backend and exports the matching macro presence. OpenGL multi-view behavior is preserved. No duplicate implementation objects or
new facade layer is introduced. Existing public include compatibility can be kept
thin while the remaining steps are completed.

### 2. Align constructors, subclass hooks and state

> **Merged into U1 (2026-10-31).** Read the bullets below as requirements of the unified
> `Viewer` class.

- Constructors: `Viewer` follows D1; `MultiViewer` and `OffScreen` follow D5 (they originally kept `main`'s parameter
  lists). The OpenGL options keep their meaning; the Vulkan options are
  `VulkanOptions`. `full_screen` and `visible` are honoured by both backends.
- Align existing lifecycle, input and resize hooks and their signatures, including
  mouse press/release/drag and key press/release. Preserve meaningful `init`,
  `pre_draw`, `draw`, `post_draw` and cleanup extension behavior where supported;
  raw OpenGL drawing still requires a Vulkan implementation.
- Match the subclass-accessible camera, models/drawables, current-model state,
  manual/hint and input conventions actually used by existing code. Avoid shadow
  copies or a second owner of the same scene/window resources. Preserve teardown
  order and surviving resources when other viewers close.
- Standardize logical mouse/window coordinates versus framebuffer pixel dimensions,
  and the no-MSAA convention, at counterpart boundaries. Keep camera, snapshot,
  depth and picking semantics explicit and consistent; remove forwarding methods
  that exist solely for the runtime facade.

**Gate:** representative original tutorial subclasses compile against either
concrete viewer with the same header and common constructor form; lifecycle,
input, HiDPI, MSAA and resource-lifetime regressions pass.

### 3. Implement the Vulkan side of MultiViewer (merged into U2)

- Port the existing multi-view API: `assign` for models/drawables, `set_layout`,
  `rows`, `columns`, division visibility, picking, input and snapshots.
- Match the current OpenGL layout and shared-camera behavior first. Do not add
  independent per-cell cameras or other new multi-view features. Retain assignment
  semantics: unassigned objects do not appear in a cell; sharing a model across
  cells does not duplicate its ownership or GPU geometry.
- Handle each cell's viewport/scissor, color and depth correctly, including MSAA,
  resized/HiDPI windows, divider boundaries, active-cell mouse coordinates and
  source IDs/world-point reconstruction. Snapshots include the composed grid.
- Implement `MultiViewer` in `multi_viewer.h/.cpp` and `OffScreen` in `offscreen.h/.cpp`,
  the files of `main`, with the layout of P2. No aliases and no compatibility wrappers;
  `OffScreen` needs no visible window.

**Gate:** each explicit multi-view class renders assigned scenes correctly in its
own backend build. The same original-style `Viewer`, `MultiViewer` and `OffScreen`
client compiles in both configurations.

### 4. Remove runtime selection and its supporting scaffolding

Offscreen facade/adapters, `Viewer::create`, `--backend`, runtime preference options,
introspection and creation factories are removed (W4). `ViewerBase` is retained
as the declaration and shared implementation of the unified API (P2).

- Replace `Viewer::create`, backend-preference options, `Automatic` selection,
  `fallback_reason`, and the runtime-selected OffScreen wrapper with direct
  construction of `Viewer`, `MultiViewer` and `OffScreen`. Remove `--backend` selection
  from the demo; build/backend configuration determines its class. The portable `ViewerBase` no
  longer declares backend identity or a fallback reason.
- Delete the private viewer/offscreen factories and adapter interfaces once their
  callers are migrated. Audit `ViewerBase`, options types and callback-forwarding
  hooks: remove them where they exist only for runtime dispatch; retain useful
  behavior in the concrete classes without reproducing another facade.
- Retain the optional Vulkan loader and actionable initialization errors. Remove
  fallback-specific exception handling/tests and obsolete exports/bindings; do not
  remove unrelated device validation or lifecycle safeguards.
- Update CMake, installed headers/exports, demo clients, package consumers and
  affected Python binding names/import compatibility together. The original names
  are the classes themselves (P1).

**Gate:** no runtime backend-selection path remains in public viewer/offscreen
construction, the demo or bindings. Missing Vulkan initialization reports an
error; no OpenGL host is created as a side effect. Each package exposes only the
selected concrete family, and clients need no Vulkan SDK headers for common use.

### 5. Migrate tutorials with minimal source changes

- Tutorial sources, headers and CMake files end up identical to `main` (P1, P5), except
  for differences recorded in the U6 audit; remove repeated backend-selection includes.
- Remove every use of `EASY3D_TUTORIAL_USES_VULKAN` from tutorial sources,
  headers and shared helpers, then remove its public definition. Align constructor,
  subclass-hook and rendering APIs in the counterpart classes so tutorials use
  one implementation. Do not substitute another backend-selection macro in
  tutorials; backend-specific GPU operations belong in the backend implementations.
- Reuse original constructors and algorithms once counterpart APIs match. Preserve
  tutorial behavior while removing conditionals; do not turn tutorial-specific
  scanning or selection conveniences into new general viewer APIs.
- Recheck every tutorial in both backend configurations. Cover two-sided cloud
  lighting/materials, the flat-shaded Tutorial 304 sphere, transparent clipping
  guide, point/line size controls, default logo, manuals and screen hints.

**Gate:** original-style tutorial headers are shared; every supported tutorial
builds/runs on Vulkan and OpenGL, with remaining gaps listed individually. A source
search across all tutorials and their shared helpers finds no
`EASY3D_TUTORIAL_USES_VULKAN` uses or replacement backend-selection switches;
both backend builds compile the same tutorial API calls.

### 6. Complete renderer, interaction and GUI/application parity

- Reuse the existing capture, source picking and GPU selection implementations
  through corresponding APIs where applications need them. Preserve center-sample
  IDs/depth under MSAA, analytic impostor depth, source ownership and clipping.
  Keep the shared GPU point resource for rendering/selection; lasso uploads its
  polygon and selection flags and runs the in-polygon test on the GPU.
- Finish renderer/gui counterparts according to actual application dependencies,
  including text, effects/transparency and toolkit surface/frame integration.
  Keep GL/Vulkan device calls out of backend-independent application algorithms.
- Port FigureMaker and other applications (Mapple stays OpenGL-only by the 2026-11-08
  decision). Python exposure is core-only: the backend-neutral Viewer/MultiViewer/OffScreen
  and drawable/renderer surface is complete; the stale `python/bindings/unused/` tree is
  deliberately removed (no revival). Reuse existing extension points and avoid
  application-specific core wrappers. Track unsupported features explicitly.

**Gate:** all tutorials and targeted applications use the configured backend;
rendering, interaction and toolkit behavior meet their OpenGL counterparts.
Backend-specific extensions are documented without requiring runtime selection.

### Validation and completion criteria

**Highest-priority criteria** (from the migration principles; they are checked first and
no other gate can waive them):

1. *Names and files (P1).* No class, file or alias named `OpenGLViewer`, `VulkanViewer`,
   `OpenGLMultiViewer`, `VulkanMultiViewer`, `OpenGLOffScreen` or `VulkanOffScreen`
   remains, and neither does `VulkanViewerOptions`; `Viewer`, `MultiViewer` and `OffScreen` are defined in the same files as in
   `main`, for both backends.
2. *Layout (P2, P3).* Each unified class follows the layout of P2 with both mandatory
   comments present; classes without a counterpart follow P3. Backend-specific code is
   inside `#ifdef EASY3D_HAS_VULKAN` / `#else` branches only.
3. *Unchanged client code.* Every tutorial and application builds and runs in both
   configurations by changing only `Easy3D_ENABLE_VULKAN`; their `.h`, `.cpp` and CMake
   files equal `main`'s, except for differences listed in the U6 audit with a reason.
4. *Diff audit (minimal change).* A file-by-file diff against `main` is recorded in this
   document: files added (allowed only as shaders, backend files or tests, P4), files
   removed, and per-file change size, with an explanation for every change in a file that
   exists in `main`, including CMake files (P5).
5. *Public API.* The public API of `Viewer`, `MultiViewer` and `OffScreen` is a superset of
   `main`'s, except the `Viewer` constructor, which follows D1 (the one intentional
   break; Tutorials 202 and 207 are the only tutorials it affects).

All remaining criteria below still apply.

For each relevant step, use separate Vulkan-only and OpenGL-only build trees,
plus offscreen coverage where applicable. Configure backend selection only
with `-DEasy3D_ENABLE_VULKAN=ON` and `-DEasy3D_ENABLE_VULKAN=OFF`. Verify that ON
exports `EASY3D_HAS_VULKAN` and OFF leaves it undefined, in both build-tree and
installed consumers. Audit CMake and C++ for obsolete backend selectors; do not
reintroduce parallel flags to handle old configurations. On this Mac, run affected
Vulkan regressions with MoltenVK and validation,
plus the OpenGL counterpart regressions; broaden to the existing full suites for
structural/API changes. Reuse tests and add focused coverage only for new behavior
or a genuine gap, particularly VulkanMultiViewer. Earlier results (75 native,
56 combined and 16 headless tests, counting configurations that no longer exist) are not a baseline, and are not
evidence that the proposed architecture is already implemented. Mixed-backend
test targets are retired; preserve their relevant assertions in the corresponding
single-backend suites rather than dropping coverage with the old build mode.

Check installed-package clients without Vulkan SDK discovery, direct subclassing,
constructor overloads, selected-family class availability and consistent alias
types. Check that installed targets do not pull in the unselected backend and
that a client cannot override the configured family through tutorial macros.
Replace automatic-fallback tests with compile-time-selection initialization
failure checks. Retain meaningful rendering/depth/picking/MSAA, lifecycle and
validation coverage. Completion also requires Windows/Linux and Qt/wx testing
when those integrations are available; local MoltenVK tests do not establish
cross-platform or full application parity.

**Next implementation step:** U1 continues from the finished D1 constructor: fold
`OpenGLViewer` and `VulkanViewer` into one `Viewer`, moving the device and capture code of
`VulkanOffScreen` in (D2). D5 and D6 are decided; the tutorial subclasses already take only
`main`'s constructor arguments.

## Implementation history and current baseline

The sections below record completed work and the implementation as it existed
before this revised plan. The `OpenGLViewer`/`VulkanViewer` class pairs, the root-level
`opengl_*`/`vulkan_*` host files and the `viewer.h` aliases (superseded by the migration
principles), runtime factories/fallback, combined (dual) builds, the
headless configuration, the `Easy3D_RENDERER_BACKEND`, `Easy3D_ENABLE_OPENGL` and
`Easy3D_ENABLE_VULKAN_VIEWER` options, `ViewerBase::create` and the previous backend
source layout are historical wherever they conflict with the plan above; they are
not continuing architectural requirements. Sections known to be obsolete carry a
*Superseded* note. In the sections below, `VulkanViewer` and `VulkanOffScreen` are the
former names of the Vulkan paths of the unified `Viewer` and `OffScreen` (P1), and
`unproject_pixel()` is now `pixel_to_world()`.

## Implemented

- Backend-neutral, immutable geometry and image descriptions, draw commands and
  typed color/depth/object/primitive readback in `easy3d/renderer/render_device.h`.
- A native Vulkan 1.2 offscreen device, with no OpenGL context, window, surface,
  swapchain, Qt, GLFW or GLEW dependency in the renderer Vulkan backend.
- Indexed/nonindexed triangle lists, plain points and line lists, uniform and
  vertex colors, RGBA8 textures, basic directional lighting and depth testing.
- Portable large plain points, spheres and oriented surfels using six-vertex instanced
  quads, without geometry shaders or the optional `largePoints` feature. Sphere
  fragments compute perspective/orthographic ray intersections, silhouette discard
  and actual surface depth, retaining original point primitive IDs. Surfels use
  ray/plane disc intersections and inverse-transpose normal transforms.
- Portable plain wide lines using instanced, butt-capped screen-space ribbons,
  homogeneous near/far/eye clipping and normal triangle MSAA/depth. No `wideLines`
  feature, geometry shader or sample-rate shading is required for ribbons.
- Capped cylinder and cone line impostors with analytic side/cap intersections,
  actual surface depth, endpoint color/texture interpolation and original segment
  IDs, using instanced quads without geometry shaders or wide-line features.
- Screen-space triangle/image overlays and depth-tested translucent annotations,
  composed in color-only subpasses before final MSAA resolve. Neither writes
  scene depth or picking IDs; no independent-blend feature is required. Tutorial
  306 provides a native image viewer, and Tutorial 307 has a transparent filled
  clipping-plane guide.
- Per-viewer world-space clipping with up to two halfspaces/slabs, geometric
  triangle/line clipping, analytic impostor surface clipping and original source
  IDs. Tutorial 307 provides native plane/cross-section controls.
- Native visible-surface model/drawable picking with original SurfaceMesh face
  provenance, world points and retained source ownership. Model/drawable selection
  and primitive-range highlights work on textured geometry and every native style.
  Tutorials 401/402 provide native model/face picking hosts.
- CPU TrueType/UTF-8 text layout and immutable glyph atlases, using the native
  overlay path. Tutorial 309 provides font, kerning, spacing, alignment and origin controls.
- Shared CPU OBJ/MTL diffuse-material import, preserving material groups and UV
  seams. Tutorial 308 uses the same loader and scene logic on Vulkan and OpenGL.
- CPU-owned immutable texture data with explicit CPU-only factories, shared
  texture/scalar drawable state, vertex/halfedge UV extraction and default texture/
  scalar selection. Tutorials 303 and 305 run with Vulkan using the existing scene APIs.
- Per-image clamp/repeat and nearest/linear sampler descriptors, including a valid
  white fallback texture.
- Device-local geometry/images, staged uploads, coherent/noncoherent host memory,
  fenced submission/readback, explicit image transitions and transfer barriers.
- Independent resource realizations on multiple devices. CPU snapshots own their
  input; temporary vectors are safe. Replacing a snapshot uploads a new resource;
  expired realizations are retired after completed submissions.
- Per-device caches, transactional resource creation, resize and cleanup.
- Device-queried MSAA for capture and presentation. Color resolves use Vulkan's
  standard multisample resolve; a separate center-sample ID/depth pass preserves
  exact picking semantics without integer-MSAA or depth-resolve feature requirements.
- Vulkan-to-Metal portability enumeration and the portability subset extension
  when advertised. No geometry shaders, wide-line features or private Metal API.
- Build-time GLSL450 compilation and embedded SPIR-V: installed applications need
  a Vulkan loader/driver, but no shader compiler or source-tree shader paths.
- Optional `VulkanOffScreen`, reusing Easy3D Camera, Model, Renderer and drawable
  buffer extraction, including in Vulkan-only builds with no OpenGL link dependency.
  It creates no OpenGL context and runs with `DISPLAY` unset.
- Shared drawable constructors and CPU geometry generation separated from legacy
  OpenGL uploads/drawing in `renderer/backends/opengl`. Vulkan-only builds exclude
  legacy rendering sources and shader installation entirely; GL-only entry points
  report an explicit unavailable-operation error.
- A native `VulkanViewer`/GLFW host (enabled by default): GPU-only swapchain presentation,
  resize/hide/show, independent windows/devices, orbit/pan/zoom, projection toggle,
  file drop and depth-based world-point picking. The installed demo uses an
  embedded bunny by default and needs no source-tree model/shader files.
- Existing Tutorials 201, 206/207, 301–312, 401–406, 506, 601–603 and 701–703 build with the native Vulkan host in
  Vulkan-only window builds. Tutorial 302 uses the same sphere/surfel/cylinder/cone scene code
  as its OpenGL build, with bounded native execution for automated tests. Legacy
  OpenGL draw callbacks require explicit native implementations. Tutorial 304 exercises the native
  vector-field and plain wide-line path.
- A new finite Tutorial 208 and deterministic Vulkan tests, including actual
  bunny mesh loading, property colors, geometry updates, snapshots and picking IDs.

## Build and run

Each build tree contains one backend, chosen by `Easy3D_ENABLE_VULKAN` (default `ON`
on this branch). Existing CMake caches keep their saved values; reset the cache or
pass `-D` options to change them. `Easy3D_BUILD_TESTS` (default `OFF`) is the only
test switch: it enables all suites for the configured backend, including required
Vulkan validation. All test sources and registration live in `tests/`; see
[`tests/README.md`](../tests/README.md) for the layout and duplicate-scene mapping.

Install the Vulkan SDK (headers, loader and `glslangValidator`). On Ubuntu:

```sh
sudo apt-get install libvulkan-dev mesa-vulkan-drivers glslang-tools \
    spirv-tools vulkan-validationlayers libboost-dev \
    libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
```

Vulkan backend:

```sh
cmake -S . -B build-release -DEasy3D_ENABLE_VULKAN=ON -DEasy3D_BUILD_TUTORIALS=ON -DEasy3D_BUILD_TESTS=ON
cmake --build build-release --parallel 4
ctest --test-dir build-release --output-on-failure -LE desktop   # no display needed
./build-release/bin/Tutorial_204_Offscreen [mesh.ply] [output.png]
```

OpenGL backend (needs no Vulkan SDK):

```sh
cmake -S . -B build-opengl -DEasy3D_ENABLE_VULKAN=OFF -DEasy3D_BUILD_TUTORIALS=ON -DEasy3D_BUILD_TESTS=ON
cmake --build build-opengl --parallel 4
```

Vulkan regression CTests require Khronos/synchronization validation. Missing
layers fail those tests rather than silently disabling validation. Set
`Easy3D_BUILD_TESTS=OFF` to omit the entire suite. Synchronization validation uses
`VK_EXT_validation_features` from the Khronos validation layer.

For deterministic Linux software tests, set `VK_DRIVER_FILES` to the installed
lavapipe ICD JSON (often `/usr/share/vulkan/icd.d/lvp_icd.x86_64.json`; distributions
use different filenames). No display server is required for `-LE desktop`. This tests
Vulkan correctness, not GPU performance or macOS portability.

On macOS use a Vulkan SDK with MoltenVK and a matching loader/ICD. Follow the SDK's
runtime environment/bundling instructions. This implementation requests Vulkan
1.2 and checks target-format support. The point/impostor stage has been tested on this Mac with MoltenVK 1.4.2
and Apple M4 Pro. On Windows hardware both backends pass their full local suite (see the
2026-11-14 section below); installed-package consumers there are still unverified.

## Interactive Vulkan window

The window host is part of every Vulkan build. In a fresh build directory:

```sh
cmake -S . -B build-release -DEasy3D_ENABLE_VULKAN=ON -DEasy3D_BUILD_TUTORIALS=ON
cmake --build build-release --parallel 4
./build-release/bin/Tutorial_201_Viewer_default
# Or open your own models (Mapple accepts one or more model files):
./build-release/bin/Mapple path/to/model.ply
```

The former `applications/VulkanViewer` demo is now the bounded `vulkan.demo`
regression in `tests/viewer/demo_test.cpp`: it builds its scene from
`resource::bunny_vertices`, so it needs no data files, and it checks the presented
frame and the validation result. Configure with `-DEasy3D_BUILD_TESTS=ON` and run
`ctest --test-dir build-vulkan -R '^vulkan\.demo$'`.

Use a separate build/install directory and rebuild consumers: these interfaces
remain experimental, with source compatibility for the documented subset.
GLFW's normal platform development dependencies are required (X11 or Wayland on
Linux; native Cocoa/Win32 on macOS/Windows). The host requests `GLFW_NO_API` and
never creates an OpenGL context.

Controls: left drag rotates, right drag pans, middle drag/the wheel zoom, **F** fits
all models, **P** toggles perspective/orthographic, **F2** pauses/resumes an
available animation, and **Escape** closes. Shift-left
 click sets the camera pivot to a depth-picked surface point. You can also drop a
model file on the window. `Viewer::run_frames(N)` bounds execution from code;
`DeviceOptions::validation` (with `sync_validation`) requires the Khronos and
synchronization validation layers, and `WindowOptions::samples = 4` requests
four-sample color antialiasing (the device must support it).

For C++ consumers, link `easy3d::viewer` and use the same code as for OpenGL:

```cpp
#include <easy3d/viewer/viewer.h>
easy3d::Viewer viewer("Mesh");   // same code for both backends
viewer.add_model("mesh.ply");
viewer.run();
```

`Viewer` is a single class for both backends (P1), not an alias of backend-specific classes. Tutorials built in the Vulkan tree
use the same sources as the OpenGL tree; the supported tutorial set is listed in the work order above.

The host reuses Camera/Model/Renderer/Drawable and snapshot APIs from
`OffScreen`. `draw_frame()` plus `poll_events()` support an external loop;
input and pre/post-frame/resize hooks can be overridden. All native callbacks use
logical window coordinates (Batch 46), as on OpenGL. `point_under_pixel()`
uses the same top-left pixel convention and synchronously reads back depth on
request. Raw legacy GL drawing in `draw()` callbacks is not emulated. GL-version constructor arguments have no
native counterpart. Pass `samples` to the constructor or call `set_samples()` for MSAA.

Create/use/destroy GLFW windows on the UI/main thread. Vulkan windows retain
independent GPU devices and mutable scenes. A custom toolkit can supply required
instance extensions and a surface callback through `graphics::VulkanSurface`; the
device owns the returned surface and must be destroyed before its native window.
Borrowed Qt-owned VkDevices are not supported by that adapter yet.

Window tests require a display, unlike the renderer/capture tests:

```sh
ctest --test-dir build-release --output-on-failure -LE desktop
# Linux software WSI tests (with VK_DRIVER_FILES set to lavapipe):
xvfb-run -a ctest --test-dir build-release --output-on-failure -L desktop
```

The Vulkan window demo runs on the actual desktop on macOS/Windows; Xvfb is Linux-only.

## Similar existing APIs

```cpp
#include <easy3d/viewer/viewer.h>
#include <easy3d/core/model.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>

// The same code builds with either backend.
easy3d::OffScreen renderer(800, 600);
auto* model = renderer.add_model("bunny.ply");
if (model) {
    auto* faces = model->renderer()->get_triangles_drawable("faces");
    faces->set_uniform_coloring(easy3d::vec4(0.7f, 0.85f, 1, 1));
    renderer.camera()->show_entire_scene();
    renderer.render("bunny.png");
}
```

Standalone drawables select their buffer implementation at construction, according
to `Easy3D_ENABLE_VULKAN`. They can receive geometry before being added to a
viewer. `Renderer(model, create_drawables)` uses the same compile-time policy for
default and subsequently added drawables; there is no explicit buffer-mode switch
or constructor flag. Vulkan drawables retain CPU snapshots for device upload;
OpenGL drawable construction/uploads require a current OpenGL context.

`easy3d/viewer/viewer.h` and `offscreen.h` define a single `easy3d::OffScreen` class for both
backends (U2). This preserves common offscreen
source usage without a window or GL context on the Vulkan side. This is source
compatibility for the documented subset, not binary compatibility or parity for
GL-specific inheritance/callbacks and unsupported options.

The adapter uses the existing geometry extraction/tessellator, including polygon
faces and property coloring. Call `model->renderer()->update()` after geometry or
property changes, as before. Existing GL upload behavior stays immediate; only
explicit CPU-mode drawables retain CPU buffers. CPU mode is permanent for that
drawable. `draw(camera)`/`gl_draw()` fail explicitly in CPU mode.

For a low-level Vulkan consumer, link `easy3d::renderer`, build immutable
`graphics::Geometry`/`graphics::Image` descriptions, and submit a vector of
`graphics::DrawCommand` to `graphics::RenderDevice::render()`. See
`tests/renderer/render_test.cpp` for a complete runnable example. The CMake
package exports the normal `renderer` component and finds its Vulkan dependency.

## Multisampling and test diagnostics

### The sample-count rule, and why the backends disagree about 1

Easy3D's public API counts samples the way Vulkan does: **1 means no MSAA**, the values
2/4/8/16/32/64 request that many samples per pixel, and the constructors also accept 0 as an
alias of 1 because that is how OpenGL spells the disabled case. Internally the two APIs are
opposite about the number 1:

- **OpenGL** has no "one sample" state to ask for. `GLFW_SAMPLES` is a minimum, and GLFW counts a
  zero-sample visual as *missing* for any positive request
  (`3rd_party/glfw/src/context.c:223`); its macOS pixel-format builder sets
  `NSOpenGLPFASampleBuffers` to 0 only for a request of 0 and to 1 plus `NSOpenGLPFASamples`
  otherwise (`3rd_party/glfw/src/nsgl_context.m:291-301`). A hint of 1 therefore asks the window
  system for a real multisample buffer - measured as a 2x context on an Apple M4 Pro - and
  `GL_SAMPLES` reports 0 for a plain window. `FramebufferObject` follows the same convention:
  a request of 1 or below allocates plain single-sample storage, because
  `glTexImage2DMultisample()`/`glRenderbufferStorageMultisample()` would otherwise create a
  multisample object whose resolve path differs.
- **Vulkan** has no zero sample count: `VK_SAMPLE_COUNT_1_BIT` *is* the single-sample, no-MSAA
  value, so a count of 1 needs no arithmetic. `VK_KHR_maintenance5` (promoted into Vulkan 1.4)
  adds no "0 means 1" relaxation for pipeline sample counts, so nothing may rely on one.

Because of that, the translation happens exactly once per backend and never in the callers:
`Viewer::create_window()` maps the unified 1 to GLFW's 0, and `Viewer::samples()` maps the
received value (0 on OpenGL, never below 1 on Vulkan) back to the unified 1. The 0 alias stops at
the constructors: every per-call sample count - `set_samples()`, `capture()`, `snapshot()` and
`OffScreen::render()` - has to be a power of two from 1 to 64 in both builds, so a mistyped count
cannot mean "renders in an OpenGL build and fails in a Vulkan build". What the device can not do is
a different question and is answered the same way everywhere since batch 142: the count steps down
to the largest supported one with one warning naming both numbers.

`Viewer::capture(samples)` and `OffScreen::render(filename, scaling, samples, ...)`
now support the device's RGBA8/D32 sample counts. `capture()` defaults to one
sample; file-output `render()` defaults to four.
`RenderDevice::render()` and `present()` also accept a trailing sample-count
argument. Offer only the counts the viewer can render: `Viewer::supported_sample_mask()`
is the portable query (`GL_MAX_SAMPLES` on OpenGL, the device's color counts on Vulkan,
the same shape as the Vulkan-only `device().supported_sample_counts()`), `mask & 4` means
four samples are available, and the mask always contains 1. It warns about nothing, so a
user interface can call it on every frame; `Viewer::supported_sample_count()` resolves a
held request and says so when it changes, which is what the sample-count APIs use.
Outside the constructors a malformed count is rejected explicitly, while a well-formed
count beyond the device is reduced - by `Viewer::supported_sample_count()`, which every
sample-count entry point applies - and says so. Only `RenderDevice::render()` and
`present()` keep rejecting an unaffordable count: they take the backend's own enumerant
rather than a user request.

For a window, pass `samples` to the constructor or call
`viewer.set_samples(4)`. No-argument `capture()` uses the window's
current count. Changing the count does not recreate the swapchain; render passes
and pipelines are cached by pass kind and sample count, and framebuffer resources
are recreated safely. Rendering remains synchronous at this stage.

For MSAA, color and depth use multisampled attachments and color is resolved into
the normal output image. IDs and picking depth are rendered at pixel centers in a
second pass. This costs an extra geometry pass but works when integer formats
support only one sample, requires no depth-resolve extension, and never averages
object/primitive IDs. A partially covered color edge may have no center-sample
picking hit; this is intentional. Raw capture returns resolved RGBA values;
transparent-background image saving converts coverage-premultiplied edges to
straight alpha so PNG compositing does not produce dark fringes.

The previous scene test intentionally called the logging `render()` API with
unsupported four-sample MSAA, so it printed an error and then passed. That check
is now a positive four-sample image test where supported. Invalid sample-count
checks use the throwing capture/device APIs and catch the expected exceptions;
normal successful tests print no error diagnostics. Callback-failure tests use
the same approach. Real `render()` failures still return false and log their
cause.

## Current boundaries

| Area | Current behavior |
|---|---|
| Backend and common API | One backend per build (`Easy3D_ENABLE_VULKAN`, default ON). `Viewer`, `MultiViewer`, and `OffScreen` use the shared public classes in either build. The tutorial-facing common API is shared; some installed `Viewer` extensions are Vulkan-only, and the changed constructor order/default is a compatibility risk for old positional calls. |
| `OffScreen` defaults | Opaque mesh faces; uniform/property, texture-coordinate and scalar-property defaults follow the shared renderer selection. Plain one-pixel points/lines remain the initial style. |
| Material/lighting | Basic fixed world-space diffuse term; no full material or back-face-color parity yet. Normal transforms use the inverse transpose. Disable lighting for exact unlit colors. |
| Coplanar mesh edges | Line drawables move toward the camera by the depth-relative gap `0.0015 * (1 - d)` in color passes whenever the same model draws visible surfaces; both backends apply the gap only to line depth, so filled triangles keep their true depth for shadows and other effects and hidden edges stay occluded. Picking and depth-only queries keep the unshifted line depth, so surface points are unchanged. |
| `TrianglesDrawable::opacity()` | Effective through the scene transparency path: marked triangle commands blend straight alpha over the opaque scene, write depth/IDs and are sorted far-to-near per drawable, then per triangle within each drawable. Both backends implement `RenderSettings` transparency (`sorted`/`average`/`peeling`/`linked_lists`, with capability fallback); OpenGL checks advertised float-blend extensions/OpenGL 4.4 and, when absent, verifies float blending with a one-time execution probe so drivers such as Apple's GL 4.1 stack still get average-color output. Peeling keeps one nearest surviving fragment per peel-target sample and layer, resolves premultiplied color and under-blends front to back. The deprecated legacy `DualDepthPeeling` OpenGL path follows the same semantics (2026-11-27). |
| CPU drawable textures/scalars | `Texture` pixel snapshots, vertex/halfedge UVs and scalar fields are supported without GL calls. Clamp/repeat, nearest/linear filtering and OBJ/MTL diffuse-material groups work; no mipmap, anisotropic or PBR material pipeline yet. |
| Transparency, ambient occlusion, shadows, EDL, text, clipping | Straight-alpha scene triangles support `TrianglesDrawable::opacity()` and the deprecated legacy `AverageColorBlending`/`DualDepthPeeling` classes, ordered far-to-near per drawable and per triangle. Portable `RenderSettings` selects sorted, average-color, peeling or linked-list transparency on both backends; the legacy classes map to the corresponding frame renderer where supported. Both backends now peel front to back with exact previous-depth rejection, premultiplied under-blending and 2x supersampled layer generation resolved at output resolution; OpenGL no longer uses its historical min-max front/back pairing (2026-11-27). Eye-dome lighting, horizon-based ambient occlusion (GTAO) and hard/soft shadows are full-screen effects; EDL and the AO composite sample this frame's scene depth, GTAO marches horizon slices in a depth prepass, and shadows compare against a depth-only light-space map rendered before the scene. Shadow comparison extrapolates the receiver's tangent plane to each shadow texel and checks the blocker's local plane back at the receiver coordinate, so self-shadowing needs no slope depth bias; the plane epsilon grows with the depth-buffer reconstruction error near the far plane so distant lit surfaces do not self-shadow, contact creases stay closed, and lit corners do not pick up false shadows from adjacent geometry. Straight-alpha 2D overlays, depth-tested translucent annotations and basic horizontal TrueType/UTF-8 text are supported; shaping, bidi and automatic font fallback remain pending. The scene adapter still rejects the per-drawable AO flag; ambient occlusion is a viewer/effect overlay. |
| Clipping | Up to two per-viewer world-space halfspaces. Geometric triangle/line-centerline cuts, center-clipped plain points and front-surface analytic clipping preserve IDs/MSAA. No automatic cut caps; native plane guides use depth-tested transparent fill and outlines. |
| Point and line styles | Plain points of any positive pixel size, spheres and oriented surfels are implemented. Capped cylinders/cones and butt-capped plain wide lines are implemented; joined strokes and rounded plain-line caps remain pending. |
| Snapshot options | Device-supported MSAA (default 4); expand/crop framing, scaling, current/white/transparent background (default 0 = current viewer color, batch 29) and image saving work. A file snapshot runs the virtual `draw()` through one offscreen frame funnel in `Viewer::Impl` (a single private `snapshot_frame()` hook), so effects bracketed inside it (ambient occlusion, shadows, eye-dome lighting, a transparency method) are included, as in OpenGL (batch 28); the Viewer HUD is excluded from files on both backends (batch 29); `capture()` stays a raw scene frame and keeps the HUD per `snapshot_hud_`. No tiled oversized captures. OpenGL now matches the single-pass behavior: an in-limit snapshot renders into one whole-image offscreen FBO (with an explicit viewport), and window-sized tiling remains only as the fallback for images beyond the GL texture/renderbuffer limits, so ambient occlusion, eye-dome lighting and shadows stay continuous instead of seaming at tile borders (batch 30). |
| Readback | RGBA8, D32 and RG32UI; top row first; depth [0,1]; no-hit object/primitive IDs are `UINT32_MAX`. |
| Picking IDs | Raw captures retain model/standalone order and generated primitive indices. Shared viewer/offscreen pickers map supported visible hits to models, drawables, and original SurfaceMesh faces when provenance exists; GPU point-cloud rectangle/lasso through-selection is supported on both backends. General vertex/edge hit provenance and raw OpenGL primitive IDs are not universally available. |
| Selection/highlighting | Renderer/drawable selection and inclusive primitive ranges use the shared highlight color, after native lighting/texturing; alpha, depth, IDs and MSAA coverage are preserved. As in the OpenGL `surface.frag`, selection tints unlit draws but primitive ranges require lighting. |
| Resource scheduling | Synchronous capture/uploads and one submitted frame at a time; presentation stays on the GPU with no CPU pixel readback. Per-image presentation semaphores; queue/device idle only at swapchain recreation and destruction. Multiple frames in flight and asynchronous capture are pending. |
| Resource limits | Fixed 1,024 live texture descriptor sets; expired resources retired at the next capture. Individual allocations, not a suballocator yet. |
| Scene ownership | Like Viewer, adding a model replaces its renderer. Do not simultaneously attach the same mutable model to GL and CPU-mode hosts. Native immutable geometry can be reused across independent devices. |
| Threading | Externally synchronize device calls and model edits. CPU snapshots do not make concurrent model/property mutation safe. |
| Hosts/bindings | Native GLFW and ImGui viewers are implemented. The Qt and wxWidgets viewer tutorials were removed (batch 42); the retired Qt app Mapple-Qt is kept in the tree for reference and no longer built (retired 2026-11-23, the `Easy3D_ENABLE_QT` gate is gone); the ImGui Mapple runs on both backends. Python bindings deliberately expose the supported backend-neutral Viewer/MultiViewer/OffScreen and drawable/renderer surface; backend internals are outside their scope. |
| Presentation requirements | One queue family supporting both graphics and presentation, transfer-destination surface images, RGBA/BGRA blit support, identity surface transform. Unsupported configurations fail explicitly. FIFO presentation. UNORM formats are preferred; an sRGB-only surface introduces format conversion. |

The OpenGL sources and shaders remain in the tree and are built when
`Easy3D_ENABLE_VULKAN=OFF`. The Vulkan build excludes the legacy renderer/GUI/viewer
implementations, GLEW and ImGui; it includes GLFW for the window host. Both
configurations share the supported CPU scene APIs and tutorial-facing viewer
contract. The complete installed API is not symbol-identical: guard use of
Vulkan-only viewer extensions with `EASY3D_HAS_VULKAN`.

## Validation and remaining migration

The tracker records Mac suite results after batch 44 (2026-11-08): OpenGL
105/105, MoltenVK 139/139, OpenGL+Qt 104/104, and Vulkan Debug 144/144. These
are recorded historical results. In the local working tree based on
`563d35ec`, the configured Vulkan Debug build completed and the full 144-test
CTest run passed. After simplifying the Z-click implementation, the rebuilt
validation-enabled `vulkan.input` test passed (1/1) and verified that the camera
reaches its target using the existing Camera interpolation API. `vulkan.window`
also passed in the earlier full run and five consecutive repeats.

The 2026-11-13 Linux Debug/Release pass completed in dedicated trees: Vulkan
142/142 in both configurations and OpenGL 108/108 in both, with SPIR-V, Doxygen,
installed consumers, Python bindings and the cross-backend image comparison
green; see the Linux Debug/Release validation section below for the two defects
it exposed and fixed.

The Linux `vulkan.interactionoverlay` baseline (68/69) is closed: the test now
allows the solid selection border to rasterize within one pixel of its ideal
edge, and the hosted Mesa/Xvfb run plus the 2026-11-13 local Linux suites pass
it. Portable expanded-point fallback profiling is recorded with the controlled
point benchmark, and cross-backend image parity is recorded in the section
above. Linux package-consumer checks pass in CI and in the local Release pass. Windows
hardware now has the full local suite behind it in both backends and both
configurations, which also closed the last OpenGL-only failures in this branch;
`viewer.pointbenchmark` is the single exception and fails only because its 1600x917
window does not fit the 1600x900 desktop it was run on. Windows installed-package
consumers and a CI rerun on the current commits remain outstanding. A controlled
GPU-timestamp comparison remains open.

The archived Vulkan/OpenGL workflow is restored at
`.github/workflows/tests.yml`. Run `42612100874` was not started because
GitHub reported an account billing lock. The first run that executed,
`43074459422`, failed in both jobs for Linux-only reasons: the Vulkan job could
not compile PyEasy3D without GLU headers, and the OpenGL job's Python test
assumed a multisample window visual that llvmpipe under Xvfb does not provide.
Both causes are fixed (batch 57); the workflow must complete successfully before
Linux/Mesa, SPIR-V, or CI package-consumer checks count as validated. The retired Qt
app `Mapple-Qt` is OpenGL-only and no longer built (retired 2026-11-23; the ImGui Mapple
now runs on both backends), and the Qt/wx viewer tutorials were retired. Backend-internal
Python bindings are outside the agreed scope.

The OpenGL backend remains supported as the `Easy3D_ENABLE_VULKAN=OFF`
configuration. There is no automatic fallback between backends. See
`ToDo.md` for the checkable migration completion gates and separate
maintainability/performance follow-ups.

### Viewer API boundary

The portable API is the shared `ViewerBase`, `Viewer`, `MultiViewer`, and
`OffScreen` surface, including their common construction and rendering
operations. The intentional D1 `Viewer` constructor change is a source
compatibility hazard, and now a loud one: the six window settings are grouped in
a `WindowOptions` struct, so an old positional call such as
`Viewer(title, 4, 3, 2, false, false)` cannot compile instead of silently
changing the requested window size and sample count. Migrate by default
constructing a `WindowOptions`, assigning the fields that differ from their
defaults (`width`, `height`, `samples`, `full_screen`, `visible`, `resizable`),
and passing it as the second argument; a braced list does not work because
default member initializers make the struct non-aggregate in C++11.
No deprecated compatibility overload is provided.
The default sample count is now one. The OpenGL-era heuristic that warned when both
requested dimensions were at most 16 pixels is gone from both constructors: with
`WindowOptions` a positional misread cannot happen, and a warning would only
second-guess a caller who sized a window deliberately. `easy3d::DeviceOptions` is defined in
both builds, with backend-specific fields; `WindowOptions` has identical fields in both.

The following `Viewer` extensions are Vulkan-only, guarded by
`EASY3D_HAS_VULKAN`: `set_clipping_planes()`, `device()`, and `set_samples()`.
They are native extensions, not part of the cross-backend API; use the shared
clipping-plane, visible-surface query, and model APIs where portability is
required. Installed-package consumer sources compile the common surface under
both configurations and assert the exported backend macro matches the selected
package.

## Portable points, spheres and surfels

`PointsDrawable::PLAIN` accepts positive finite logical-pixel sizes; sizes
other than one use instanced triangle quads and never request `largePoints`.
`PointsDrawable::SPHERE` uses a view-space radius of
`point_size() * camera.world_pixel_ratio(camera.pivot_point()) / 2`, matching the legacy
radius convention. Manipulation transforms the center; radius is independent of
model scale. Model/default drawable styling remains plain one-pixel points until
explicitly changed. `PointsDrawable::SURFEL` now renders oriented circular discs
with the same radius convention. Supply point normals (for example `v:normal`
on a point cloud); missing or zero normals produce explicit errors.

Native `DrawCommand` clients set `point_size` for plain points, or set
`point_style = PointStyle::sphere`, `sphere_radius`, `model_view` and `projection`
for spheres. For discs, use `point_style = PointStyle::surfel` with the same
radius/matrices, plus a nonzero normal in each referenced `Vertex`. The latter matrices use the Easy3D/OpenGL convention; sphere centers
are transformed by `model_view`, and `projection` must be invertible. The existing
`model_view_projection` continues to control plain points/lines/triangles. Sphere
lighting uses `sphere_light` in view space; the scene adapter transforms the fixed
world-space light by the camera rotation. This is basic diffuse lighting, without
full legacy material parity. Uniform/vertex colors and native textures work.

The sphere proxy conservatively bounds the projected view-space cube, falling
back to the viewport when it crosses the eye plane. Its rasterization depth does
not clip the true surface. Fragments intersect a ray reconstructed from the
inverse projection, discard misses and clipped front surfaces, and write the
surface depth. This handles off-axis perspective views and orthographic views;
near-plane clipping can expose only a rim, and does not add a solid cap.

Color MSAA evaluates sphere intersections/depth once per pixel, as the OpenGL
backend does. Enabling `sampleRateShading` would make that `discard` silhouette
per-sample and antialiased, but batch 87 measured a 479k-point sphere cloud at
8x slower with 4 samples - and measured draws that never bind the pipeline
slowed too - so every Vulkan pipeline now shades per pixel and rim coverage is
left to analytic alpha-to-coverage. The observable consequence: a pixel the
proxy geometry only partly covers still resolves to a fractional color, while a
pixel the analytic silhouette only partly covers resolves all-or-nothing. Every
sample count the render target supports is usable for every point style; query
`device.supported_sample_counts()` for the usable
counts. Picking always uses
the existing separate center-sample pass, with the same sphere intersection and
surface depth, independently of the color sample count. Proxy triangles never
become picking primitive IDs. Per-draw matrices/parameters use an aligned dynamic
uniform buffer; push constants remain within Vulkan's guaranteed 128-byte limit.
These sample-shading requirements also apply to surfels; query
`device.supported_sample_counts()` before selecting MSAA for discs.

Local hardware verification on 2026-10-27 used the existing Debug configuration,
Apple M4 Pro and **MoltenVK 1.4.2**, explicitly selected with
`VK_DRIVER_FILES=/usr/local/share/vulkan/icd.d/MoltenVK_icd.json`. Renderer and
scene tests passed with `--validation` (Khronos plus synchronization validation);
native window/presentation tests also passed with sphere depth picking, style
switches, resize and multiple windows. Both new shaders passed
`spirv-val --target-env vulkan1.2`. Tests cover pixel
sizes, indexed/explicit point IDs, analytic sphere depth and silhouettes,
mesh/sphere occlusion in both draw orders, off-axis perspective and orthographic
views, near/far/eye clipping, four-sample coverage, unchanged center-sample
picking/depth, style changes, resize and independent draw parameters.

This MoltenVK version emits a known spurious warning about blending on the
RG32UI ID attachment even though blending is disabled. No validation errors are
reported. The upstream fix checks `blendEnable` before issuing that warning:
[MoltenVK diagnostic fix](https://skia.googlesource.com/external/github.com/KhronosGroup/MoltenVK/+/4aaf714aa1b3e78e26ecfcefa9c75e9a576c500b%5E2..4aaf714aa1b3e78e26ecfcefa9c75e9a576c500b/).

### Oriented surfel stage

Surfels reuse the instanced quad and conservative projected cube bounds. Each
fragment intersects its camera ray with the disc plane, rejects hits outside the
radius, and writes the projected plane depth. No geometry shader, large-point
feature or mesh approximation is used. Perspective and orthographic views, both
disc faces, texture/uniform/vertex colors and the existing diffuse lighting are
supported. Legacy material/back-face-color parity remains pending; the later
clipping stage adds scene planes.

The disc normal is transformed with the inverse transpose of the affine
`model_view` linear part, independently of whether lighting is enabled. Its
linear part must be invertible. Model scaling moves centers and changes normal
orientation while the radius stays in view-space units, as for spheres. Surfels
that are exactly edge-on have zero projected area and are discarded. Near/far
clipping preserves the visible portion of a tilted disc. Picking retains the
original point ID and plane depth in the center-sample pass.

On 2026-10-27 the renderer, scene and native-window regressions passed on the
Apple M4 Pro with MoltenVK 1.4.2, Khronos validation and synchronization validation.
The point shaders also passed SPIR-V validation. New checks cover an independent
CPU ray/plane oracle, nonuniform normal transforms with lighting disabled,
explicit indexed IDs, mesh/disc occlusion in both draw orders, reversed normals,
clipping, edge-on discs, invalid normals/transforms, four-sample silhouette
coverage, unchanged picking/depth, scene normal-property updates and native
presentation/depth picking while switching sphere/surfel/plain styles. The
previously documented MoltenVK integer-attachment warning persists; validation
error counts remain zero.

This completed the three `PointsDrawable` styles. The subsequent cylinder/cone
stage below enables Tutorial 302 in full on Vulkan. Native Qt/wx host integration
and the other roadmap gates remain outstanding.

## Cylinder/cone line impostors and Tutorial 302

`LinesDrawable::CYLINDER` and `LinesDrawable::CONE` are now supported by the native
scene adapter. Radius is `line_width() * camera.world_pixel_ratio(camera.pivot_point()) / 2`,
matching the existing radius convention. Cylinders have two flat caps; cones have
a base cap at the first endpoint and taper to the second endpoint. Model/view
transforms move the endpoints, while radius remains in view-space units. A
collapsed segment draws nothing. Plain lines use the separate ribbon path below
when their width differs from one.

Native clients use `LineStyle::cylinder` or `LineStyle::cone`, set `line_radius`,
and provide an affine `model_view` plus an invertible OpenGL-convention
`projection`. The shared `sphere_light` field supplies the view-space light for
all impostors. Query `supported_sample_counts()`. Like the sphere path this is
shaded once per pixel, so `supported_sample_counts()` returns the sample counts of the
render target rather than a style-dependent subset, and no device feature is
required. Each pipeline states its sample-rate shading of its own accord: the
multisample create info is shared by all seven pipelines of a pass, so until
batch 87 this path inherited whatever the plain-point pipeline built just
before it had left in that struct.

The device reads each pair of packed line endpoints as one instance and emits a
six-vertex quad bounding their projected solid. Fragment ray intersections choose
the nearest side/cap surface and write its projected depth. Stable cross-product
discriminants avoid cone-tip/grazing cancellation. Near/far clipping follows the
front surface without revealing a back surface or introducing a clip-plane cap.
Colors and native texture coordinates interpolate along the solid's axis, rather
than across its proxy triangles. Primitive IDs stay those of the original line,
including indexed geometry and explicit IDs. Full legacy material parity,
rounded caps and arbitrary profile/frustum styles are not provided by this
stage. The later clipping stage adds scene planes.

Vulkan-only window builds now produce `Tutorial_302_Imposters`, alongside Tutorial
201, even while the global legacy tutorials option is OFF. The tutorial retains
its shared scene construction code for both backends. Its native build supports:

```sh
./cmake-build-debug/bin/Tutorial_302_Imposters_test --frames 3 --samples 4 --validation
```

Without `--frames`, it remains interactive. The desktop CTest
`vulkan.tutorial302` runs a bounded three-frame tutorial; enabling
`Easy3D_VULKAN_TEST_VALIDATION` also enables its Khronos/synchronization checks.
Validation errors make the tutorial smoke test fail. The Vulkan CI workflow
validates both new line shaders and runs this test in native-only window jobs.

Local verification on 2026-10-27 used Apple M4 Pro and MoltenVK 1.4.2, explicitly
selected with `VK_DRIVER_FILES=/usr/local/share/vulkan/icd.d/MoltenVK_icd.json`.
Renderer and scene regressions passed with Khronos and synchronization validation;
native window tests verified cylinder/cone presentation and world-point picking.
The complete Tutorial 302 ran for three frames with four samples and validation.
New checks cover side/cap/tip depth, reversed segments, axis-parallel rays,
independent double-precision perspective intersections, partial near/far clipping,
eye/far rejection, mesh occlusion in both draw orders, endpoint colors/textures,
lighting, multiple indexed segments, mixed point/line uniform state, collapsed
segments and invalid inputs. Four-sample tests retain identical center picking
IDs/depth and verify actual partial edge coverage. Both new shaders pass
`spirv-val --target-env vulkan1.2`. Validation error counts remain zero; the
previously documented MoltenVK integer-attachment warning persists.

## Plain wide lines and Tutorial 304

`LinesDrawable::PLAIN` now accepts positive finite widths, including fractional
widths. The native `DrawCommand::line_width` uses framebuffer pixels and
`model_view_projection`, independently of `model_view`/`projection` and the
view-space radius used by cylinders/cones. Width one retains the existing native
line pipeline. Other widths expand each original segment into a six-vertex
screen-space ribbon. Pixel width remains constant across perspective/orthographic
views, framebuffer aspect ratios, camera distance and endpoint depths.

The vertex shader clips the centerline against homogeneous near/far/positive-W
planes before perspective division, preserving original endpoint interpolation
parameters. It offsets the clipped endpoints perpendicular to their projected
screen direction. Caps are flat at the endpoints (butt caps); segments are
independent line-list strokes with no joins or rounded caps. A segment collapsed
to one projected point draws nothing in the ribbon path. GPU viewport clipping
still permits a thick line whose centerline lies just outside the viewport.

A dedicated fragment shader uses perspective-correct endpoint colors/texture
coordinates and the rasterizer's depth, with no explicit `gl_FragDepth`, silhouette
discard or sample-rate shading. Its wide-line edges therefore get normal per-sample
triangle depth and coverage from the rasterizer alone, on every device; query
`supported_sample_counts()` for its available counts. The separate
center-sample picking pass uses the same ribbon geometry and the original segment
ID. Endpoint normal lighting follows the existing native one-pixel line convention.

Native-only window builds now also build `Tutorial_304_VectorField`, with its
original mesh, face-normal vector-field construction and three-pixel plain lines.
The sphere explicitly uses flat shading and uniform color to match its face-normal
vector field, regardless of texture coordinates stored in the example OBJ file.
The Vulkan scene adapter honors `TrianglesDrawable::smooth_shading()`: flat
snapshots assign geometric triangle normals to all three corners, preserving
vertex colors, primitive order and picking. Switching shading invalidates the
cached snapshot without requiring a model update.
Bounded execution and validation belong to the test suite in
`tests/native_tutorials/`. CMake builds separate `Tutorial_*_test` executables
from the tutorial scenes, adding test options only to copies in the build tree.
The user-facing tutorials run interactively with `viewer.run()` and have no test
option parser; their OpenGL scene paths are retained.

```sh
./cmake-build-debug/bin/Tutorial_304_VectorField_test --frames 3 --samples 4 --validation
```

Without `--frames` it runs interactively. Desktop CTest `vulkan.tutorial304` runs
three frames and honors `Easy3D_VULKAN_TEST_VALIDATION`, alongside Tutorial 302.
CI also validates both new wide-line shaders.

On 2026-10-27, Apple M4 Pro/MoltenVK 1.4.2 passed renderer and scene regressions
with Khronos and synchronization validation. Tests check horizontal/vertical,
fractional and oversized pixel widths, offscreen centerlines, a diagonal screen-space coverage/depth reference, reversed endpoints,
mesh occlusion, near/far/eye clipping, perspective color/UV interpolation,
lighting, projected degeneracy, independent per-draw widths, resize and four-sample
coverage with unchanged center picking/depth. Reference-depth comparisons allow
normal rasterizer subpixel roundoff; MSAA picking comparisons remain strict.
Native-window tests exercise wide-line presentation and depth picking. Tutorials
302 and 304 both run with four samples and validation. Both new shaders pass
SPIR-V validation, and the wide-line fragment SPIR-V has no depth-replacement or
sample-rate-shading capability. Validation error counts remain zero; the earlier
MoltenVK integer-attachment warning persists.

## Texture/scalar state and Tutorials 303/305

The scene adapter now supports `State::TEXTURED` and `State::SCALAR_FIELD` using
CPU image snapshots and the existing texture/scalar property extraction. Model
renderers select texture-coordinate/scalar properties by the same priority as
the OpenGL renderer. Vertex and halfedge UVs, texture repeat plus fractional
repeat, uniform/property switching, face/vertex scalar fields and scalar palette
replacement work with flat or smooth shading. As before, call
`model->renderer()->update()` after changing model properties or requesting a new
property extraction on an already uploaded model.

`Texture` retains an immutable `PixelData` snapshot of its input. The existing
`Texture::create()` and `TextureManager::request()` APIs select their behavior at
compile time: Vulkan retains CPU image data for GPU realization by the renderer;
OpenGL uploads textures using the current context. There are no separate public
CPU factories or CPU-only cache routes. Vulkan textures have ID zero; GL binding
is unavailable there. Texture manager ownership/release conventions remain in
effect; drawables keep borrowed `Texture` pointers and require the texture to
remain alive while used.

The shared texture factories/manager and file loading are compiled in both
configurations. GL upload, binding and destruction live separately in
`renderer/backends/opengl/texture.cpp`, excluded from Vulkan-only builds. No
OpenGL library/context is needed by native texture loading, scalar normalization
or rendering. Texture cache entries distinguish sampler choices; releasing a cached texture removes its actual cache entry. Cache lookup
and mutation are serialized for concurrent CPU requests. Callers still control
borrowed texture lifetimes and must synchronize release/termination with users.

`Texture` preserves the existing bottom-first input/file-loading convention.
The Vulkan adapter converts pixels to top-first RGBA8 and transforms texture
coordinates explicitly, including repeat factors, keeping images upright without
changing native `graphics::Image` conventions. Color and depth readback remain
top-first. Each immutable `graphics::Image` has a `Sampler` describing clamp or
repeat addressing and nearest or linear filtering. Its defaults remain
nearest/clamp for existing native clients. RGBA8 linear-filter support is checked
before realization. No mipmaps or anisotropic filtering are introduced.

Texture/palette changes do not alter geometry order or picking IDs. GPU image
snapshots are shared while bound by live drawables; the image-conversion cache
holds weak references, so replacing a binding retires unused descriptors even
when CPU texture caches retain the old pixels. A stress regression replaces more
than 1,024 live CPU snapshots on one drawable without exhausting the descriptor
pool. Scene texture alpha is sampled through the existing opaque/depth-writing pass;
this does not implement general 3D transparency. The overlay layer below supplies
explicit straight-alpha composition for screen-space content.

Constant non-boolean scalar fields map to the palette midpoint rather than
producing non-finite texture coordinates. Shared scalar extraction checks finite
values and valid clamp fractions before sorting/indexing, and computes ranges in
double precision to avoid float-range overflow. Boolean fields keep their 0/1
mapping. CPU polygon index uploads also work through the nested-index overload,
which no longer requires an OpenGL VAO for CPU-backed drawables.

Native-only window builds now include `Tutorial_303_ScalarField` and
`Tutorial_305_Texture`, using their existing scalar/texture scene code and shared
native execution options:

```sh
./cmake-build-debug/bin/Tutorial_303_ScalarField_test --frames 3 --samples 4 --validation
./cmake-build-debug/bin/Tutorial_305_Texture_test --frames 3 --samples 4 --validation
```

Desktop CTests `vulkan.tutorial303` and `vulkan.tutorial305` honor
`Easy3D_VULKAN_TEST_VALIDATION`. New headless test `vulkan.texture` covers pixel
ownership, raw/file orientation, sampler cache variants, repeat and fractional
repeat, linear filtering, vertex/halfedge UV seams, face/vertex/constant scalar
fields, invalid inputs, descriptor retirement and unchanged MSAA picking/depth.
The renderer test independently checks native sampler behavior. Dual builds also
provide desktop `opengl.texture`, exercising GL upload/readback, sampler state,
retained CPU data and cache release with a real GL context.

Local verification on 2026-10-27 used Apple M4 Pro/MoltenVK 1.4.2, selected with
`VK_DRIVER_FILES=/usr/local/share/vulkan/icd.d/MoltenVK_icd.json`. Native and dual
configurations compile. MoltenVK renderer/texture tests and the dual build's
headless suite pass with Khronos/synchronization validation. Tutorials 303/305
run with four samples and validation. The real OpenGL texture smoke test also
passes. Vulkan-only renderer linkage still contains no GL dependency. The earlier
MoltenVK integer-attachment warning persists; validation error counts stay zero.

## Screen-space overlays and Tutorial 306

`graphics::DrawCommand::overlay` selects an unlit, straight-alpha triangle draw
composited after all opaque scene commands. Ordering is preserved within each
overlay class: depth-tested annotations first, then HUD overlays. It
uses the normal texture/sampler and per-vertex color/tint state. Depth writes are
always disabled; default HUD overlays also disable depth testing. The color-only overlay subpass does not bind the
integer ID attachment, so blending requires neither `independentBlend` nor
integer-format blend support. Scene depth and IDs are preserved for picking.
RGBA8 attachment blending support is checked when selecting the physical device.

The overlay subpass writes the same color attachment/sample count as the scene.
For MSAA, final color resolve follows overlay composition, preserving geometric
coverage and the scene's per-sample colors. Picking still uses the existing
center-sample ID/depth pass and ignores overlays. A covered image is therefore
not a world-space picking hit, while overlays over a model leave that model's
world-point picking intact. This does not introduce general 3D transparency,
widget clipping, text shaping or legacy GL draw-callback emulation.

`VulkanOffScreen::set_overlays()` retains an ordered copy of immutable draw
commands and marks them as overlays. Use an identity MVP for clip-space geometry,
or `graphics::screen_space_projection(width,height)` for top-left framebuffer
pixel coordinates. Rebuild the projection/geometry when its intended viewport
placement changes; a scaled capture preserves its normalized placement. Calling
`set_overlays({})` removes them, and `clear_scene()` clears overlays too. Overlay
bounds do not affect the 3D camera's fit operation. Native `graphics::Image` data
and UVs retain their top-first convention. Transparent PNG export uses the
existing conversion from coverage-premultiplied readback to straight alpha.

Native-only window builds now also provide `Tutorial_306_ImageViewer`, using the
overlay API without an OpenGL context. Its native host handles image fitting,
wheel zoom, recentering on resize, **F** to fit, **Ctrl+O** to open, and image-file
drop/reload. Positions and dimensions use framebuffer pixels, including the
host's HiDPI conversion. The existing OpenGL tutorial host remains available in
OpenGL builds.

```sh
./cmake-build-debug/bin/Tutorial_306_ImageViewer_test --frames 3 --samples 4 --validation
```

The desktop smoke test `vulkan.tutorial306` honors
`Easy3D_VULKAN_TEST_VALIDATION`. A separate desktop `vulkan.imageviewer` test
checks orientation, aspect-ratio fitting, registered zoom/fit/resize/drop
callbacks, sample-count changes and absence of scene picking hits. Native-window
regressions check that overlays preserve all model depth/IDs and world-point
picking, and that clearing overlays restores scene color. The renderer test
checks ordered alpha blending, transparent backgrounds, top-first image UVs,
actual four-sample overlay edge coverage, unchanged scene picking, resize and
invalid input. Both overlay shaders are embedded and validated in CI.

The image viewer exposed a shared `ImageIO::load()` bug: forced channel conversion
copied the source channel count rather than the requested output count. RGB-to-
RGBA loads were truncated, while RGBA-to-RGB loads could overread decoded storage.
The loader now copies the correct checked byte count, preserves source-channel
metadata, frees decoded storage through RAII and updates output dimensions only
after success. Per-load row orientation uses stb's thread-local setting rather
than its shared global setting. Texture regressions cover both conversion
directions; existing texture/scalar and OpenGL texture paths remain covered.

On 2026-10-27, Apple M4 Pro/MoltenVK 1.4.2 passed renderer, texture, native-window,
image-viewer and bounded Tutorial 306 checks with Khronos/synchronization
validation, including four samples. Overlay shader SPIR-V validation passed. The
dual Vulkan/OpenGL regression suite also passed, including the retained OpenGL
texture smoke test. The previously documented MoltenVK integer-attachment warning
persists; Vulkan validation error counts remain zero. The next section adds basic
native text; native Qt/wx host integration remains a migration gate.


## Native text and Tutorial 309

`graphics::TextLayoutEngine` rasterizes trusted TrueType/OpenType font files on the
CPU using the bundled stb_truetype, without a graphics context. It returns a
`graphics::TextLayout` containing ordinary overlay commands, ink bounds, the last
line's advance and line height. Viewer uses this engine for its built-in HUD on
both backends: Vulkan submits the commands through `RenderDevice`, while OpenGL
realizes them through `OverlayRenderer`. The legacy immediate
OpenGL `easy3d::TextRenderer` has been removed; legacy GL callbacks are not emulated.

```cpp
#include <easy3d/renderer/text_layout.h>
easy3d::graphics::TextLayoutEngine text;
text.add_font(font_file);
easy3d::graphics::TextOptions options;
options.x = 20; options.y = 20; options.size = 28;
auto layout = text.layout(u8"Easy3D — Vulkan", viewer.width(), viewer.height(), options);
viewer.set_overlays(layout.commands);
```

All coordinates, size and character spacing use framebuffer pixels. Hosts scale
logical UI coordinates by their framebuffer/window ratio exactly once. Layout
supports UTF-8 Unicode scalar values (including non-BMP characters), explicit
font selection, horizontal kerning, character spacing, multiline spacing and
left/center/right alignment within the longest line. CRLF is one newline; tabs
expand to four spaces. With the top-left origin, `y` is the top of the first font
box and lines advance downward. With the bottom-left origin, `y` measures the
bottom of that box from the framebuffer bottom and lines advance upward. Ink
bounds always use top-left framebuffer coordinates. Malformed UTF-8, missing font
indices, non-finite options and oversized glyphs fail explicitly. Missing
characters use the selected font's glyph zero. Complex-script shaping, bidi,
automatic font fallback, wrapping, vertical text and distance-field text are
not implemented.

Glyphs are cached by font, pixel size and glyph index in paged RGBA8 atlases with
transparent gutters and linear filtering. Consecutive glyphs on the same page
batch into one draw; page transitions preserve string order. New glyphs publish
new immutable atlas snapshots, preserving previously returned layouts, including
on other devices. `clear_cache()` releases cached sizes/pages without invalidating
retained commands or loaded fonts. Rebuild layouts when viewport placement or
DPI changes; otherwise retain them. Cache use is externally synchronized, and
applications control its lifetime and size retention. The current device's
1,024-live-texture descriptor limit still applies to simultaneously retained
atlas versions. Fonts are runtime resources and should come from trusted sources;
stb_truetype is not a validator for untrusted font data.

Native-only window builds now include `Tutorial_309_TextRendering`. It loads the
resource fonts and retains the tutorial's size (`+`/`-`), character spacing
(`<`/`>`), line spacing (up/down), alignment (`L`/`C`/`R`), origin (`O`) and kerning
(space) controls. Resize/DPI changes rebuild text; unchanged frames reuse it.
Text shares the color-only overlay pass, retaining MSAA and leaving scene depth,
IDs and world-point picking untouched. The OpenGL tutorial host is retained.

```sh
./cmake-build-debug/bin/Tutorial_309_TextRendering_test --frames 3 --samples 4 --validation
./cmake-build-debug/bin/easy3d_vulkan_text_test --cpu-only
```

Headless CTest `vulkan.text` checks layout, Unicode decoding, font selection,
kerning/spacing/alignment/origins, immutable and multi-page atlases, and GPU glyph
coverage/alpha against an independent bilinear CPU reference. It also checks
one/four-sample scene depth and IDs, overlay-only no-hit readback and resize.
Desktop `vulkan.textviewer` exercises registered shortcut callbacks, resize,
sample changes, snapshots and sphere world-point picking; `vulkan.tutorial309`
is a bounded native tutorial smoke test. They honor
`Easy3D_VULKAN_TEST_VALIDATION`. Installed packages include the new text header;
the installed-consumer CI check loads an installed font and renders a text overlay.
Transparent PNG export now converts overlay alpha at both one and multiple
samples; previously the conversion only ran for multisampling, leaving dark
single-sample text/image edges in exported files.

On 2026-10-27, Apple M4 Pro/MoltenVK 1.4.2 passed the new text renderer and
native text interaction tests and Tutorial 309 with four samples, Khronos
validation and synchronization validation. The native suite passed all 13 tests;
the dual Vulkan/OpenGL suite passed all five, including the retained real OpenGL
texture check. Snapshot regressions also passed with validation after adding
one-sample straight-alpha conversion. The existing MoltenVK integer-attachment
warning persists; validation error counts remain zero.


## OBJ material import and Tutorials 301/308/310

Native-only window builds now include `Tutorial_308_TexturedMesh`, using the same
viewer source and OBJ import implementation as its OpenGL build. The import code
now lives in `easy3d/renderer/obj_materials.h`, where other applications can use it
without constructing a window or graphics context:

```cpp
#include <easy3d/renderer/obj_materials.h>
auto asset = easy3d::load_obj_materials(obj_file);
viewer.add_model(asset.mesh, false); // attach with no default drawables
asset.create_drawables();           // match the attached renderer's CPU/GL mode
viewer.fit_screen();
```

`load_obj_materials()` returns a CPU `ObjMaterialMesh` snapshot. It builds a
SurfaceMesh, retains halfedge UVs and face diffuse colors, and tessellates each
material group into a separate part. UVs participate in tessellator vertex
identity, preserving seams even when two corners share an OBJ position. Concave
polygons and relative/negative OBJ indices work. Faces with incomplete UVs form
untextured parts instead of sampling undefined coordinates. Valid `map_Kd`
textures take priority; the original tutorial's ambient/specular maps remain
color-map fallbacks when no diffuse map is available. Missing maps/UVs use the
material's `Kd` diffuse color, and absent materials default to white. Texture paths resolve against the OBJ
location (or use an explicit absolute map path), independently of the process's
working directory. This uses the bundled tinyobjloader parser; map options before
the texture filename are accepted.

`create_drawables()` creates flat-shaded triangle parts on the mesh's current
renderer. CPU renderers explicitly request CPU textures even in dual builds;
OpenGL renderers retain GL buffers/textures. Duplicate part names fail before
creating additional drawables. Each drawable owns an import snapshot in its
update callback, so a general `Renderer::update()` refreshes the material subsets
without replacing each one with the full model. The asset object can be released
after creation. Topology, UV or material edits require reimporting/rebuilding the
parts; these snapshots do not automatically follow mesh edits. Texture pointers
retain the existing borrowed TextureManager lifetime contract.

The parser checks face position/UV/material indices, finite positions/UVs/colors,
mesh-builder failures and empty tessellations before attachment. The fileio parser
owns the parsed data in standard containers, so no manual cleanup is needed and the
tutorial's previous parsed-data leak remains fixed. Tutorial 308 loads and realizes a replacement before
removing the previous models; OBJ read failures preserve the existing scene.
This is diffuse-material import, not full MTL rendering: normals are recomputed,
independent ambient/specular material lighting and MTL opacity are not applied,
and general 3D transparency and
PBR remain outstanding. The following picking stage adds original-face provenance.

`Tutorial_301_Drawables` now runs its shared standalone-drawable example on Vulkan,
including sphere points and a five-pixel wire bounding box. Its native path uses
CPU buffers and bounded execution options. `Tutorial_310_TextMesher` also uses the
shared meshing/scene code. It refreshes buffers and fits the view after appending
the second string, so both generated strings enter the initial scene bounds.
Its existing mesher can report degenerate-face diagnostics; this stage does not
change text triangulation algorithms. The retained OpenGL paths use the same
scene construction.

```sh
./cmake-build-debug/bin/Tutorial_301_Drawables_test --frames 3 --samples 4 --validation
./cmake-build-debug/bin/Tutorial_308_TexturedMesh_test --frames 3 --samples 4 --validation
./cmake-build-debug/bin/Tutorial_310_TextMesher_test --frames 3 --samples 4 --validation
```

Headless `vulkan.objmaterials` checks grouped rendering, shared-position UV seams,
diffuse texture orientation, missing texture/UV fallbacks, concave polygon
coverage, negative indices, CPU texture creation in dual builds, rejected input,
refresh/reload/resize and unchanged center-sample picking/depth with four samples.
Desktop `vulkan.objviewer` checks the native Tutorial 308 host's snapshots,
refresh, registered file-drop callback, resize and world-point picking. Desktop
`opengl.objmaterials` compiles the same tutorial host against OpenGL and checks
actual GL texture creation, rendered UV/colors, snapshots, refresh and reload.
The three bounded native tutorial CTests honor `Easy3D_VULKAN_TEST_VALIDATION`.

On 2026-10-27, Apple M4 Pro/MoltenVK 1.4.2 passed the material renderer and
native material-host regressions with Khronos/synchronization validation, plus
Tutorials 301, 308 and 310 with four samples and validation. The complete native
suite passed all 18 tests; the dual Vulkan/OpenGL suite passed all seven,
including the real OpenGL material-viewer and texture checks. Pixel probes and
snapshot inspection confirmed orientation, UV seams, concave coverage and color
fallbacks. The existing MoltenVK integer-attachment warning remains; validation
error counts stay zero. The Qt/wx integration was later retired, and the runtime
backend-selection/fallback path is removed; GUI picking/effects were completed in later
sections.


## Source picking, selection and Tutorials 401/402

`VulkanOffScreen::pick(x,y)` synchronously resolves a visible logical-window-coordinate
hit to its source. `VulkanViewer` inherits this API; its input callbacks already
pass logical cursor positions, and pick() converts them to framebuffer pixels, including HiDPI.

```cpp
const auto hit = viewer.pick(x, y); // logical window coordinates (Batch 46; was framebuffer pixels)
if (hit) {
    // hit.model is null for a standalone drawable; hit.drawable owns its source.
    const auto point = hit.position; // world-space surface position at pixel center
    if (hit.face_index >= 0) {
        auto face = easy3d::SurfaceMesh::Face(hit.face_index);
        // Use with the SurfaceMesh in hit.model.
    }
}
```

`PickResult` retains shared model/drawable ownership, generated drawable-local
`primitive`, `[0,1]` depth and world-space position. `face_index` is an original
SurfaceMesh face index when triangle provenance exists, otherwise -1. Background
and out-of-bounds coordinates return an empty result. The pick request creates
its own draw-source table alongside the submitted commands; removing/reordering
models, hidden drawables or several material drawables on one model cannot
reinterpret a previous table. Results survive source removal, but their face
indices describe the mesh at pick time, not future topology edits or garbage
collection. Externally synchronize scene edits and device access as before.

Picking uses the normal visible geometry, textures, impostor silhouettes and
analytic surface depth. It renders one sample at pixel centers, independently
of the window's MSAA count, preserving the existing center-sample selection
policy. Overlays do not block source picking. A visible point/line returns its
model/drawable and generated primitive, without a face mapping. This API does
not select a hidden face through a visible edge/point and does not implement
nearest vertex/edge picking or region/lasso selection. It currently performs a
full synchronous frame readback per request; it is not a hover-readback scheduler.
Raw `FrameImage` IDs retain their existing model/standalone order and generated
primitive semantics; only `pick()` uses the request-local drawable IDs.

CPU `Drawable::BufferData::source_faces` stores an optional original face index
per rendered triangle. Shared SurfaceMesh extraction records this mapping from
its generated triangle ranges for uniform/property/texture/scalar paths,
including polygon tessellation and deleted handle gaps. OBJ material parts keep
and re-upload their own source-face arrays. Manual position/index uploads clear
provenance. Custom CPU triangle drawables can call `set_source_faces()` after
their geometry uploads; the setter checks count and negative IDs (-1 is unknown).
Custom buffers without metadata still return their source and primitive, without
inventing a polygon handle. Call `Renderer::update()` after shared mesh edits;
OBJ import snapshots still require rebuilding after topology/attribute changes.

Renderer/drawable selection and `State::highlight_range()` are now supported by
the native scene adapter. It marks each primitive's corners with the shared
`setting::highlight_color` RGB and mixes after texture sampling and basic native
lighting. Selected models/drawables use strength 0.6; inclusive highlighted
primitive ranges use 0.8; overlapping selection/range yields 0.92. Range
highlighting is applied only while lighting is enabled, matching the OpenGL
`surface.frag` early return for unlit draws; selection still tints unlit draws.
Invalid/empty ranges select nothing. These are RGB tints: alpha, depth,
silhouette coverage and object/primitive IDs remain unchanged. Triangle,
native/large point, sphere, surfel, native/wide line, cylinder and cone paths
all support them. Geometry snapshots are rebuilt only when relevant
geometry/coloring/highlight state or (for selected/highlighted drawables) the
lighting flag changes. Low-level clients can set `graphics::Vertex::highlight` consistently on
all corners of a primitive; its default strength is zero and overlays ignore it.
No new optional device feature or push-constant space is required.

Native window builds now include `Tutorial_401_ModelPicker` and
`Tutorial_402_FacePicker`, with bounded execution and validation options. Their
native paths use the source-aware API; the OpenGL hosts retain their GUI picker
implementations. A left click toggles model selection in 401. Tutorial 402
highlights every generated triangle belonging to the chosen polygon; a
background click clears the highlight. Native modified/right clicks retain the
base host's navigation behavior. Mesh face picking remains available after
resize and sample-count changes.

```sh
./cmake-build-debug/bin/Tutorial_401_ModelPicker_test --frames 3 --samples 4 --validation
./cmake-build-debug/bin/Tutorial_402_FacePicker_test --frames 3 --samples 4 --validation
```

Headless `vulkan.picking` checks RGB highlighting on all native styles with
textures and lighting, unchanged alpha/coverage/IDs/depth at one/four samples,
model/drawable visibility and source ownership, transformed world points,
standalone sphere hits, overlays, removal/reordering, resize, polygon/deleted
handle mappings and property/UV/scalar extraction. Material regressions check
original face IDs across separate OBJ parts. Desktop `vulkan.pickerviewer`
drives the registered click callbacks for model toggle and polygon selection,
HiDPI/resize, MSAA changes, background clear and snapshots. Bounded tutorial
CTest entries are `vulkan.tutorial401` and `vulkan.tutorial402`; validation-enabled
configurations require Khronos/synchronization validation. CI validates all
modified shader binaries through the existing SPIR-V checks.

On 2026-10-27, Apple M4 Pro/MoltenVK 1.4.2 passed the new picking and registered
picker-host interaction tests with Khronos/synchronization validation, plus
Tutorials 401/402 with four samples and validation. All eight modified shaders
passed SPIR-V validation. The complete native suite passed 22 tests; the dual
Vulkan/OpenGL suite passed eight, including the retained real GL material/texture
checks. Both retained OpenGL picker tutorial sources also compile. The existing
MoltenVK integer-attachment warning persists; validation error counts remain zero.

Full-suite verification also exposed an intermittent existing text-viewer
shortcut baseline mismatch; five bounded diagnostic repeats passed. Its harness
now drains initial window/DPI callbacks, uses a smaller initial window, checks
framebuffer dimensions before comparing pixels and saves expected/actual PNGs on
a mismatch. The final complete native run passed; the original mismatch was not
reproduced with diagnostics. The Qt/wx/Python integration, the
general vertex/edge and mesh-region pickers, advanced effects and the removal of the
runtime backend selection/automatic OpenGL fallback were completed in later
sections; no backend fallback work remains.


## Portable clipping and Tutorial 307

`VulkanOffScreen::set_clipping_planes()` configures up to two world-space plane
equations for one native viewer/offscreen instance. Each equation keeps
`dot(plane, vec4(world_position,1)) >= 0`; two opposing planes form a slab.
Empty input disables these explicit planes. The setter validates and normalizes finite
coefficients with nonzero normals before changing state. Scene clearing retains
this configuration, and overlays remain unclipped and unpickable. Explicit native plane configuration remains per viewer. The shared
`ClippingPlane` controls described below now also work with Vulkan and take
precedence while enabled.

```cpp
viewer.set_clipping_planes({easy3d::vec4(1,0,0,0)}); // keep world x >= 0
viewer.set_clipping_planes({easy3d::vec4(1,0,0,0), easy3d::vec4(-1,0,0,0.2f)});
// now keep 0 <= world x <= 0.2
viewer.set_clipping_planes({});
```

Triangles are clipped geometrically in CPU-owned snapshots, preserving polygon
winding and interpolating positions, UVs and colors. Original vertex lighting is
baked before clipping, preserving its interpolation across new cut vertices.
Generated fan triangles retain the original triangle's primitive ID. Plain line
centerlines are clipped before native-line/ribbon rasterization, producing butt
caps perpendicular to the line, with interpolated endpoint colors/UVs. Plain
points retain center-based clipping, including large screen-space squares.
`State::plane_clip_discard_primitive()` additionally rejects a primitive when any
of its control vertices is outside; it applies before curved surface clipping.

Sphere, surfel, cylinder and cone impostors retain their proxy geometry and
clip their computed front-surface intersections in the fragment shader. A sphere
whose center lies outside can retain a visible partial surface. MSAA shades the
analytic paths once per pixel, exactly like the plain points and the OpenGL
backend (batch 87); no optional device feature is required.
Clipping does not synthesize caps or substitute a back intersection when the
front surface is removed. Closed cut surfaces/back-hit rendering remain future
work. Geometric cut boundaries use normal rasterizer MSAA, without requiring
`shaderClipDistance`, geometry shaders or sample-rate shading for plain geometry.

The device caches derived geometric snapshots by source, by the object-space
halfspaces the clip actually tests, and by lighting policy. Prepared commands retain their effective geometry throughout
submission; independent draws sharing one source can use different cut volumes.
Expired clipping snapshots retire with the existing fenced resource caches.
Clipping rebuilds and uploads are synchronous; large meshes with moving planes
can incur CPU/upload costs. Stable settings reuse the cached cut geometry.
Low-level `graphics::DrawCommand::clipping_planes` are **view-space** equations;
when clipping is active, provide an affine `model_view` mapping the geometry into
that view space, consistently with its MVP. The scene adapter performs world-to-
view conversion and honors model manipulation. It also records the same halfspaces
in the geometry's own space in `graphics::DrawCommand::object_clipping_planes`,
and those camera-free equations are what the cache keys on, so orbiting the camera
reuses the cached cut instead of rebuilding and re-uploading it; a caller that
supplies only view-space planes gets them pulled back through `model_view`, which
carries no camera term beyond floating-point rounding. Original primitive IDs survive
clipping, so raw readback, range highlights and `pick()` source-face mappings
continue to identify the original primitives rather than generated cut pieces.

Native-only window builds now include `Tutorial_307_CrossSection`. Left/right
drag rotates/translates its plane; **Alt+C** toggles clipping, **Alt+V** toggles the
guide, and **Alt+X** toggles a slab ending at the plane. The native tutorial uses
a slab width of 1% of the scene radius at this stage; the shared-controller
consolidation below adopts the OpenGL default instead. Its guide does not change scene bounds, depth or picking. The following
annotation stage adds depth-tested transparent fill to the initial wireframe
guide, using the shared clipping-plane color and opacity. The guide's MVP follows camera changes,
including resize; its geometry is rebuilt after plane motion. The original
OpenGL host remains available.

```sh
./cmake-build-debug/bin/Tutorial_307_CrossSection_test --frames 3 --samples 4 --validation
```

This stage also corrects native depth-to-world reconstruction. The legacy
`Camera::unprojected_coordinates_of()` uses a height-minus-one coordinate convention;
passing framebuffer pixel centers to it introduced a one-pixel Y offset.
`VulkanOffScreen::unproject_pixel()` instead reconstructs the exact top-left
framebuffer center from readback depth and the inverse MVP. `pick()` and
`VulkanViewer::point_under_pixel()` share this conversion. The common legacy
Camera/OpenGL helpers retain their existing convention. Oblique-plane tests now
verify world coordinates and clip-volume membership, rather than checking depth
alone.

Headless `vulkan.clipping` checks halfspaces/slabs, indexed source IDs,
interpolated vertex lighting/color/UVs, independent per-draw cuts, whole-primitive
rejection, point/line policy, actual sphere/surfel/cylinder/cone hits, new cut-edge
MSAA coverage, unchanged center picking/depth, world/model/camera transforms and
source-face mapping. Invalid planes/transforms fail explicitly. Desktop
`vulkan.crosssection` exercises the registered toggle/drag callbacks, guide-only
visibility, world-point reconstruction, slab membership, resize, MSAA changes and
snapshots. Bounded Tutorial 307 CTest honors `Easy3D_VULKAN_TEST_VALIDATION`, and
CI validates the modified impostor/ribbon shader binaries.

On 2026-10-27, Apple M4 Pro/MoltenVK 1.4.2 passed the new clipping and native
cross-section interaction tests with Khronos/synchronization validation,
including four samples. Tutorial 307 passed bounded four-sample execution with
validation, all five modified shader binaries passed SPIR-V validation, and the
retained OpenGL Tutorial 307 source compiles. The complete native suite passed
25 tests; the dual Vulkan/OpenGL suite passed nine, including real GL material
and texture checks. The previously documented MoltenVK integer-attachment
warning remains; validation error counts stay zero.

The recurring text-viewer shortcut harness now uses a hidden native window to
isolate synthetic key callbacks from desktop focus/input. It retains the actual
host, presentation, resize, color and depth checks; five bounded repeats and the
final full suite passed. Remaining gates include closed cut caps/back-hit clipping, Qt/wx/Python integration,
original general vertex/edge and mesh-region pickers and advanced effects. The
retired runtime backend selection/automatic OpenGL fallback work is complete.


## Depth-tested transparent guides

At this stage Tutorial 307 gained a filled translucent plane and an opaque outline, using
`setting::clipping_plane_color` (red with opacity 0.2 by default). The fill follows
the manipulated plane in both clipping and slab modes. It is visible through
the retained geometry from the cut side, and opaque surfaces nearer the camera
occlude it. Alt+V hides/shows both fill and outline; the guide remains exempt from
scene clipping, camera bounds and model picking. The private native controller also outlined the secondary slab boundary. The
shared-controller consolidation below uses the OpenGL guide instead. This is a
spatial guide, not generated mesh cut-cap geometry.

`graphics::DrawCommand::overlay_depth_test` enables this annotation path when
`overlay` is true. `VulkanOffScreen::set_overlays()` sets `overlay` automatically,
so callers can supply a triangle/image annotation and its world-to-clip MVP:

```cpp
easy3d::graphics::DrawCommand plane;
plane.geometry = plane_triangles;
plane.model_view_projection = viewer.camera()->model_view_projection_matrix();
plane.color = easy3d::vec4(1, 0, 0, 0.2f);
plane.overlay_depth_test = true;
viewer.set_overlays({plane});
```

The color render pass has three subpasses: opaque scene, depth-tested alpha
annotations, then screen/HUD overlays. The annotation subpass binds the scene's
matching sample-count depth attachment read-only and uses `LESS_OR_EQUAL`, with
depth writes disabled. It binds only RGBA color, leaving integer IDs preserved.
The final MSAA resolve occurs after both alpha passes, so opaque edge samples
occlude/blend the guide independently. A separate center-sample picking pass
continues to ignore all annotations. Depth attachment store operations and final
layout transitions have explicit synchronization dependencies, even with a
read-only fragment-test attachment. No `independentBlend`, depth-resolve feature
or new shader code is required.

Both modes use unlit straight-alpha color/texture composition and preserve scene
readback depth/IDs. HUD overlays follow the depth-tested annotations, regardless
of their interleaving in the input vector. Ordering within each mode follows
input order. Callers must sort overlapping translucent annotations back-to-front;
annotation passes do not sort triangles or perform order-independent transparency.
Scene transparency is separate: triangle commands marked `transparent` blend
straight alpha over the opaque scene after it has been drawn, are ordered far to
near by geometry-center clip depth, and still write depth and IDs. Transparent PNG
exports retain straight-alpha conversion at one and multiple samples.

Headless `vulkan.depthoverlay` checks front/behind opaque occlusion, coplanarity,
alpha readback, ordered overlapping layers, HUD precedence, resize, no-hit empty
scenes and unchanged depth/IDs. A per-sample oracle verifies the guide blends only
uncovered samples along an opaque MSAA edge before resolve. Native cross-section
checks verify filled interior color, perspective occlusion from the retained
side, guide-only visibility and unchanged picking. Scene snapshot regressions
exercise straight-alpha PNG export for both overlay modes at one/four samples.

Verified on this Mac with Apple M4 Pro / MoltenVK 1.4.2: all 26 native
Vulkan CTests and all 10 dual-backend CTests pass. The new depth-overlay and
native cross-section tests also pass with synchronization validation enabled,
as does Tutorial 307 at four samples. The previously documented MoltenVK
integer-attachment blending warning remains; validation error counts are zero.


## Native animation and Tutorial 311

Tutorial 311 now shares its animation code across Vulkan and OpenGL. A CPU-owned
copy of the embedded bunny vertices is stretched along Z and published through
`TrianglesDrawable::update_vertex_buffer(..., true)`. Each cycle recomputes from
the original positions, avoiding accumulated deformation. This replaces the
original OpenGL-only `VertexArrayObject::map_buffer()` example; native Vulkan
applications do not map an OpenGL buffer or require an OpenGL context.

`VulkanViewer` now provides `animation_func_`, `set_animation()` and
`is_animating()`, with F2 pause/resume. The callback runs on the UI thread before
`pre_draw()` and scene extraction for each renderable frame attempt. Capturing,
saving a snapshot or picking does not advance animation. Closed, iconified and
zero-sized windows skip updates. A callback can pause itself or request closure;
exceptions propagate from `draw_frame()` and are reported as failure by `run()`
and `run_frames()`.
As in the legacy Viewer, the bool callback result is advisory; stop explicitly
with `set_animation(false)`. Replace or clear a callback between frames, rather
than from inside the callable itself.

These are frame-based callbacks, not a fixed-rate simulation clock. A real-time
simulation should compute its own elapsed time. Scene mutation, drawable updates
and viewer lifetime remain UI-thread operations. Tutorial 312, described below,
uses this callback for safe worker-to-UI handoff; scene models are not thread-safe.

```sh
./cmake-build-debug/bin/Tutorial_311_Animation_test --frames 50 --samples 4 --validation
```

The native `vulkan.animation` regression checks stateful callbacks, execution
before scene extraction, F2 pause/resume, self-pause, current animated surface
picking/depth, one/four samples, resize, the tutorial's stretch/reset cycle,
finite run budgets, callback failures and closure. Tutorial 311 also joins the
bounded native tutorial CTests. The shared tutorial source remains compatible
with the retained OpenGL Viewer.

Verified on Apple M4 Pro / MoltenVK 1.4.2: all 28 native CTests and all
10 dual-backend CTests pass. The animation regression and Tutorial 311
(`--frames 50 --samples 4`) pass with Khronos/synchronization validation enabled
and zero validation errors. The retained OpenGL tutorial source also passes a
C++11 compilation check. The previously documented MoltenVK integer-attachment
blending warning remains.


## Worker-thread streaming and Tutorial 312

Tutorial 312 now shares its point-generation and scene-update code across
Vulkan and OpenGL. Its worker generates batches of 100 positions/colors using
its own random generator, then publishes an immutable CPU batch through a
mutex-protected, one-slot mailbox. Only the viewer thread appends those points
to the model and calls `Renderer::update()`, through the animation callback.
The worker never accesses a model, renderer, viewer, GLFW or a graphics API.
This replaces the former detached timer threads editing the displayed cloud.

One pending batch bounds producer memory while F2 pauses consumption or the
window is minimized. The worker waits when that slot is occupied; it does not
overwrite/drop earlier batches. Consumption during normal frames is nonblocking.
A completed-and-empty check holds the mailbox lock, so a final publication
cannot race with automatic pausing. Worker exceptions are delivered to the
consumer. A startup wait ensures even a short bounded native run consumes real
worker output rather than showing only the initial static cloud.

The default produces 66 batches at 300 ms intervals, starting immediately, on top
of the original 100 red points. Backpressure can extend this duration. The owner
interrupts pacing/backpressure waits and joins the worker before viewer teardown,
including early window closure, finite frame budgets and exception unwinding.
No detached callbacks retain pointers to destroyed scene/viewer objects.

```sh
./cmake-build-debug/bin/Tutorial_312_MultiThread_test --frames 100 --samples 4 --validation
```

`vulkan.multithread` checks finite ordered delivery, immutable retained batches,
backpressure, cancellation with pending work, destruction during a long pacing
wait, repeated stop, empty streams and invalid intervals. Its native viewer
checks that paused workers cannot modify the displayed model, that callbacks
apply updates on the UI thread, and that streamed point colors, depth and source
IDs remain correct across one/four samples and resize. It also checks final
completion and closing with pending work. Tutorial 312 joins the bounded native
tutorial CTests, completing native build coverage of Tutorials 301–312.

The existing animation regression now follows the tutorial's actual stretch
cycle instead of assuming the old 1.01 step size; the current 1.002 playback
rate is preserved. Presentation budgets are counted independently of animation
steps so swapchain retries do not change exact cycle probes.

Verified on Apple M4 Pro / MoltenVK 1.4.2: all 30 native CTests and all
10 dual-backend CTests pass. Streaming and animation regressions pass with
Khronos/synchronization validation enabled, as does Tutorial 312 for 100 frames
at four samples; validation error counts remain zero. The shared OpenGL
tutorial source passes a C++11 compilation check. The previously documented
MoltenVK integer-attachment blending warning remains.


## GPU lasso selection and Tutorial 403

Tutorial 403 now has a native Vulkan host. Shift-left drag selects and Shift-right
drag deselects point centers; releasing Shift during a drag still completes the
gesture. L chooses lasso mode (default), R chooses rectangle mode. Escape cancels
an active gesture; focus loss or framebuffer resize also cancels it. Outside a
selection gesture the normal camera controls remain available. A red transparent
fill and opaque boundary use the existing HUD path and never modify scene depth
or picking IDs, including under MSAA.

`graphics::RenderDevice::select_points(PointSelectionRequest)` binds the shared
point-position/source-ID buffer, and uploads the lasso polygon and packed
selection words. These form three shader storage buffers. An embedded GLSL450 compute shader projects each point and performs
the even-odd in-polygon test **on the GPU**. It updates one bit per source point
with `atomicOr` / `atomicAnd`, following the OpenGL SSBO lasso implementation.
Using compute avoids the optional vertex-stage storage-write/atomic feature and
requires no fragment shader, render pass, depth target or geometry shader. A
128-byte push block carries the camera/model MVP, viewport, mode and up to two
local clipping planes. Larger dispatches use a two-dimensional workgroup grid.

This is through-selection of centers, including occluded points, rather than a
visible-fragment ID query. The shader uses continuous top-left framebuffer pixel
coordinates, includes polygon boundaries, and rejects centers behind the eye,
outside the camera frustum or outside the clipping halfspaces. The native host
transforms its world-space clipping planes into each drawable's local space,
and uses the same manipulated-model MVP as rendering. Deleted vertex slots are
skipped while live source vertex indices continue to address their original
selection bits. This does not add general mesh vertex/edge hit provenance or
mesh region picking.

The operation is synchronous: per-operation polygon/flag SSBO inputs are flushed if needed,
then explicit host/compute barriers, a submission fence and noncoherent readback
invalidation make updated words available to the caller. Tutorial 403 copies the
result into `v:select` and updates per-point display colors on the UI thread.
Unmatched flags and unused tail bits are preserved. Empty/degenerate lassos do
nothing; malformed inputs and storage-buffer/dispatch limit violations fail
explicitly. The compute pipeline/descriptors are private to each device and are
created transactionally on first use. A graphics queue without compute support
reports selection as unavailable; ordinary rendering remains usable. The path
uploads the polygon/current flags and reads back flags per operation, without
asynchronous selection or persistent GPU-only selection flags. Position resources
are retained and shared with rendering, as described below.

```sh
./cmake-build-debug/bin/Tutorial_403_PointSelection_test --frames 3 --samples 4 --validation
```

The headless `vulkan.pointselection` test covers 100,003 input points, concurrent
bit-word updates, concave/even-odd polygons, boundary inclusion, orientation,
deselection, padding, nonfinite/deleted slots, clipping, transforms, input
validation, render-state preservation and independent devices. The desktop
`vulkan.pointselectionviewer` test drives native gesture handlers and registered keyboard callbacks through
lasso/rectangle selection, cancellation, modifier release, deleted/occluded
points, selection colors, unchanged depth/IDs, MSAA, model transforms and
HiDPI/resize. CI validates the new compute SPIR-V. The retained OpenGL tutorial
continues to use its existing picker and drawing implementation.

Verified on 2026-10-28 with Apple M4 Pro / MoltenVK 1.4.2: all 33 native
CTests and all 11 dual-backend CTests pass. The GPU selection and native gesture
regressions, including an explicit translucent interior-pixel check, pass with
Khronos/synchronization validation enabled and zero validation errors. Tutorial
403 passes bounded four-sample execution with validation. The compute SPIR-V
passes `spirv-val --target-env vulkan1.2`, and the retained OpenGL tutorial
sources pass a C++11 compilation check. The existing MoltenVK integer-attachment
blending warning remains. Synthetic gesture tests use explicit framebuffer
coordinates in a hidden window to avoid macOS cursor-warp/focus timing; native
event routing remains covered by the existing window tests.


## Shared point positions for rendering and selection

`graphics::PointData` is an immutable snapshot of point positions and original
source slots in point draw/instance order. `Geometry::point_data()` and
`PointSelectionRequest::points` retain the same snapshot. Each device realizes it
once as a device-local buffer with both `VERTEX_BUFFER` and `STORAGE_BUFFER`
usage. The 16-byte record contains three position floats and a source-slot ID.
Rendering binds that exact allocation as its position vertex stream; lasso
compute binds it as its read-only position/source-ID SSBO. No separate selection
position buffer or per-gesture position upload remains.

Colors, normals, UVs, generated picking IDs and highlight tints use a separate
attribute vertex buffer. A color/selection/highlight change can replace those
attributes while retaining the point-position allocation. Point-cloud extraction
keeps live source vertex indices and skips deleted slots; indexed/repeated point
instances retain their source mapping, so atomic selection bits address original
slots rather than draw order. Source IDs are distinct from generated picking
primitive IDs.

`VulkanOffScreen::point_resource(drawable)` returns the drawable's current,
unclipped snapshot. The adapter compares refreshed positions/order/source slots
and retains it across color-only rebuilds, transforms, style changes, resize and
MSAA changes. Actual position/topology changes create a new immutable resource,
uploaded once on first use. Retained older snapshots stay independently usable.
The adapter can still extract/compare CPU drawable snapshots on state updates;
this optimization removes redundant GPU position transfers rather than making
all CPU scene extraction incremental.

Plain-point center clipping and whole-impostor control rejection now run in the
point vertex shader, while sphere/surfel surface clipping remains in the fragment
shader. Moving clipping planes therefore does not rebuild/upload a filtered point
position buffer. Native one-pixel point rasterization is retained using a vertex
shader specialization; larger points and analytic impostors retain instanced
quads. Depth, MSAA and picking policies remain unchanged.

A staging upload makes the shared positions visible to vertex input and compute
reads. Per-operation polygon/selection-word transfers retain host/compute barriers,
submission fences and noncoherent flush/invalidate handling. Realizations are
private to each device and expired snapshots retire after completed submissions,
including when a scene stops drawing points.

For low-level callers, retain a `PointData` snapshot and pass it to successive
point `Geometry` objects when changing attributes, then also use it in selection:

```cpp
auto points = geometry->point_data();
easy3d::graphics::PointSelectionRequest request;
request.points = points;
request.width = width;
request.height = height;
request.polygon = lasso;
request.words = selection_words;
auto selected = device->select_points(request);
```

`RenderDevice::point_upload_count()` reports cumulative position-resource uploads
for transfer diagnostics. Regressions assert one realization for render-first and
selection-first use, no new position uploads for repeated selection, color edits,
clipping, transforms, MSAA or resize, and exactly one replacement for a position
edit or deletion. They also cover indexed/duplicate points, sparse source IDs
across bit words, retained old snapshots and independent devices.

Verified on Apple M4 Pro / MoltenVK 1.4.2: all 33 native CTests and all
11 dual-backend CTests pass. Shared-resource headless/viewer regressions and
clipping checks pass with Khronos/synchronization validation enabled and zero
validation errors. Tutorial 403 also passes bounded four-sample validation.
The modified point vertex and selection compute shaders pass Vulkan 1.2
SPIR-V validation. The previously documented MoltenVK integer-attachment
blending warning remains.


## Visible-surface scanning and Tutorial 405

## Visible-surface scanning and Tutorial 405

`Viewer::scan_visible_points()` was a Vulkan-only helper that had no production
callers (tests only). It was deleted as a Milestone 6 preparation step. In 2.8.x,
a `scan_visible_points()` tutorial demonstration will live in
`Tutorial_405_VirtualScanner`, implemented using public `Viewer`/`OffScreen`
capture APIs rather than a `Viewer` member.

Tutorial 405 now builds with the native Vulkan host. **Space** acquires the visible
scene and adds a new PointCloud; **N** toggles the shared Gaussian-noise algorithm.
Native noise sigma is `0.0001 * camera.scene_radius()` in world units. Scanned clouds
remain visible and participate in later scans, as other visible scene models do.
Acquisition attaches results with `add_model(cloud, true, false)` (`fit_scene = false`)
without refitting, keeping the complete camera state and custom matrices.
It synchronizes framebuffer dimensions if a resize
arrived before the next draw. Empty acquisitions add no model. The retained OpenGL
tutorial keeps its existing FBO implementation.


## Tutorial source-layout alignment

Tutorials 306 (image viewer), 307 (cross-section), 309 (text), 403 (point selection)
and 405 (virtual scanner) now use their original `viewer.h` / `viewer.cpp` pairs
for both backends. Each header contains one tutorial class declaration and its
state. All method definitions live out of line in `viewer.cpp`; backend-specific
includes and implementations stay in that same source file. The five parallel,
header-only `viewer_vulkan.h` files have been removed. Clients and tests include
`viewer.h` for either backend.

The shared `tutorials/viewer_backend.h` (historical; since removed together with the
`EASY3D_TUTORIAL_USES_VULKAN` and `EASY3D_TUTORIAL_VULKAN` macros, see U5/W5) selected Viewer or VulkanViewer once
and exposes the `easy3d::Viewer` alias. Tutorial headers use this common
base without repeating backend includes or per-class aliases. Remaining
constructor, hook and state differences use `EASY3D_TUTORIAL_USES_VULKAN`. Native-only builds select Vulkan as before. A private
`EASY3D_TUTORIAL_VULKAN` target definition also selects the Vulkan variant for
native tutorial tests in combined OpenGL/Vulkan-window builds. This does not
change the framework's current backend-selection policy; the retired runtime
fallback path no longer exists. OpenGL tutorial code remains in the same source
files and keeps its
existing behavior.

The native tutorial build now compiles each existing `viewer.cpp` when present,
matching the original tutorial source lists. Interaction tests link those same
implementation files instead of obtaining implementations through headers, and
include their GLFW, image I/O and model dependencies explicitly. The moved native
method bodies and retained OpenGL implementation bodies are unchanged.

This stage aligns the five existing tutorial viewer variants. Core backend
interfaces, application hosts and further tutorial ports still follow the
migration gates above; renderer-wide layout consolidation must preserve native
headless operation and supported OpenGL builds.

Combined-host regression coverage also corrected the animation test setup: it
now attaches its drawable to the native viewer before uploading data, so CPU
buffers are selected in dual-backend builds as well as Vulkan-only builds.
Production animation behavior is unchanged.

Verified on Apple M4 Pro / MoltenVK 1.4.2: all 36 native CTests and all
17 combined OpenGL/Vulkan-window CTests pass. All five refactored viewer paths
pass with Khronos/synchronization validation: image/text in the combined build,
and clipping/selection/scanning in explicit native runs. The five OpenGL
main/viewer source pairs also pass C++11 compilation checks, as do their native
viewer implementations in a dual-backend compilation context. No validation
errors were reported; the existing MoltenVK integer-attachment warning remains.


## Renderer/viewer responsibility alignment

The native drawable rendering implementation now lives in
`easy3d/renderer/backends/vulkan/drawable.h` and `drawable.cpp`, alongside the
renderer module's existing backend organization. Its internal `DrawableRenderer`
converts the shared point, line and triangle drawable state into graphics commands
and owns immutable geometry/image caches. It handles flat shading, textures,
selection/highlight colors, impostor styles and per-drawable clipping transforms.
These responsibilities were previously embedded in `VulkanOffScreen::Impl`.

`easy3d/viewer/offscreen.cpp` retains host responsibilities: scene ownership,
camera and viewport control, command ordering, picking provenance, capture,
presentation and file output. It delegates drawable conversion and cache
maintenance to the renderer implementation. The internal helper is not a new
public drawable API; callers continue to use the existing `Drawable` subclasses.
The low-level device, GPU uploads, synchronization and shader implementation stay
in `easy3d/renderer` (`render_device.h` and `backends/vulkan`).

The extraction preserves the existing conversion/cache implementation, passing
clipping planes explicitly instead of obtaining them from viewer state. Cache
invalidation, weak source ownership and shared point positions for rendering and
GPU selection retain their existing behavior. Only Vulkan-enabled configurations
compile and link this renderer implementation. OpenGL implementation files and
public viewer/drawable interfaces are unchanged. Further module consolidation
remains migration work; runtime backend selection itself is retired.

Verified on this Mac with MoltenVK: all 36 native CTests and all 17 combined
OpenGL/Vulkan CTests pass after the extraction. The combined suite enables
Khronos and synchronization validation. Native-only and combined builds succeed;
the OpenGL-only renderer/viewer target also builds with Vulkan disabled.


## Viewer and offscreen counterpart API alignment

`easy3d::VulkanViewer` is the native counterpart of `easy3d::Viewer`;
`easy3d::VulkanOffScreen` is the native counterpart of `easy3d::OffScreen`.
Their API and responsibility alignment is a requirement separate from tutorial
source organization. Shared entry points must agree on parameter meanings.
Remaining differences are migration work, not a new intended public API split.

`VulkanViewer::run(bool see_all = true)` now matches `Viewer::run()`: optionally
fit the scene, show the window and run until it closes. `run(false)` preserves
the configured camera. Previously Vulkan interpreted the argument as a frame
count, so `run(true)` stopped after one frame. Native bounded execution now uses
`run_frames(unsigned max_frames = 0)`, preserving camera/visibility and counting
only presented frames. Zero means unbounded. Native tutorials, the demo and
animation/thread tests use that explicitly named extension; external native
callers that passed frame counts to `run()` must switch to `run_frames()`.

`VulkanViewer::snapshot(filename, scaling, samples, back_ground, expand)` now
exposes the same file-output parameters/defaults as `Viewer::snapshot()`.
`VulkanOffScreen::render()` likewise defaults to four samples, matching
`OffScreen::render()`. Snapshot sampling is independent of presentation sampling;
`capture()` without arguments still uses the window's current sample count.
Unsupported sample counts fail explicitly. Expand/crop framing was still missing
at this stage and is implemented below. Snapshot rendering keeps the live camera
unchanged.

Window regression coverage checks that both boolean run modes present multiple
frames until explicitly closed, that only `run(true)` refits the camera, and that
snapshot scaling/background parameters reach image output without changing the
camera. Existing animation/thread tests retain bounded-frame/error coverage.

Verified on MoltenVK on this Mac: native and combined builds succeed; all 36
native CTests and all 17 combined OpenGL/Vulkan CTests pass, including the new
run/snapshot assertions. The combined suite enables Khronos and synchronization
validation. No validation errors were reported; the previously documented
MoltenVK integer-attachment warning remains.


## Native viewer input counterpart alignment

`VulkanViewer` now implements the same five input hooks as `Viewer`, including
`key_release_event()` state reset. The two classes share the existing Key,
Modifier and Button identifiers through `easy3d/viewer/viewer_input.h`. Existing
`Viewer::KEY_*`, `Viewer::MODIF_*` and `Viewer::BUTTON_*` source usage remains
valid; Vulkan exposes the same names. `MODIF_CTRL` uses Command on macOS and
Control elsewhere, matching the original viewer. Viewer-facing code (headers,
viewer sources and tests) now uses these identifiers exclusively; raw
`GLFW_KEY_*`/`GLFW_MOD_*`/`GLFW_MOUSE_BUTTON_*` names remain only in
`backends/glfw_runtime.cpp`, which is GLFW plumbing.

The native controls now include:

- Left-drag rotation, right-drag translation and middle-drag/wheel zoom, using
  the same camera-frame operations as OpenGL. X/Y/O constrain drag axes until
  key release; focus loss clears held key/button state. Alt-drag is reserved for
  tools, and Ctrl/Command-drag does not move the camera before region release.
- Shift-left picks the visible surface pivot or resets to scene center on a
  background click. Shift-right resets the pivot. Z-left focuses toward the
  picked point and Z-right fits the scene. Picking uses exact top-left framebuffer
  pixel centers, including HiDPI, clipping and impostor surface depth.
- Ctrl/Command-left release fits the dragged region; zero-width/height regions
  are ignored. Camera actions end on release, including region zoom.
- Arrow navigation, Ctrl/Command-arrow panning, Ctrl/Command +/- zoom, F/C scene
  or current-model fit, P projection, Space alignment and F2 animation toggling.
- M shading; E/V/B/L edges, vertices, borders and locks; +/- point size and []
  line width, clamped to at least one; comma/period current-model cycling with
  wraparound; Delete current model; D model properties; F1 usage; Alt-F4 close.
- Ctrl/Command-C/V camera copy/paste using the original seven-value clipboard
  format, with invalid/non-finite clipboard data ignored. Paste and Z-focus use
  immediate UI-thread camera updates instead of timer-driven interpolation.
- Ctrl/Command-O/S open/save and S snapshot dispatch through matching virtual
  `open()`, `save()` and `snapshot()` hooks, using the shared native file dialogs.
  Exact modifier matching prevents a modified key from invoking a plain shortcut.
- The same `bind_shortcut(Function, Model*, Key, Modifier)` mechanism for custom shortcuts,
  checked before default actions, and `set_usage()` for the F1 manual. Bound
  model pointers remain borrowed, as in the original viewer.

The offscreen scene adapter now tracks a current model separately from scene
ordering, so keyboard cycling does not alter draw/picking IDs. Adding/deleting
models selects the last model and clearing a scene clears that selection, matching
the original viewer's ownership policy. Tutorial input overrides remain virtual.

At this stage global clipping controls, corner axes, frame-rate display and
shader hot reload still lacked native counterparts. The stages below implement
clipping, axes and frame-rate display; shader hot reload remains outstanding.
Camera-path display/playback is implemented in the later stages below. Pivot/region hints and usage hints are implemented
in the stages below. Unsupported
feature shortcuts warn rather than silently invoking a different camera action;
Tutorial 307's own clipping controls remain available. This step does not claim
complete interaction or renderer parity.

Verified on MoltenVK on this Mac: all 37 native CTests and all 18 combined-backend
CTests pass. The new `vulkan.input` test covers modifier isolation, model cycling,
style/size controls, navigation, constrained pan and release, middle/region zoom,
pivot depth picking, Z-focus, focus cancellation, clipboard roundtrip, custom
bindings and virtual file actions. It restores clipboard text and substitutes
virtual file hooks to avoid dialogs during automation. The combined build enables
Khronos and synchronization validation; no validation errors were reported. The
OpenGL-only renderer/viewer build also passes with the shared input identifiers.


## Native pivot and region visual hints

`VulkanViewer` now displays the interaction hints corresponding to `Viewer`:
a black screen-space pivot cross after a successful Shift/Z surface pick, and a blue
outline with 20%-alpha blue fill during Ctrl/Command-left region zoom. Cross size
and line thickness account for HiDPI scaling. Pivot reset or a background pick
removes the cross; it expires after ten seconds using a monotonic clock. Both
explicit captures/snapshots and normal presentation refresh expiration without
background timers or callbacks that can outlive the viewer.

The host has a separate internal HUD command layer, composed after application
overlays. Calling `set_overlays()` from a tutorial or application continues to
replace only that application's commands, so text, clipping guides, images and
selection drawing cannot accidentally erase the viewer's hints. Neither HUD
layer writes scene depth or object/primitive IDs. Focus loss and framebuffer
resize cancel pixel-coordinate gestures/hints; clearing the scene clears both
layers and interaction state. Releasing the control modifier hides the region
preview; mouse release removes the preview and applies region zoom.

Screen-space shape generation lives in
`easy3d/renderer/shape.h` / `shape.cpp`, following the existing
renderer shape counterpart filenames and responsibilities. Quad fill, quad wire
and 2D line helpers return immutable triangle commands using the existing overlay
pass. They require neither geometry shaders nor native wide-line support.
`VulkanViewer` owns gesture/pivot timing, while `VulkanOffScreen` owns scene and
command composition. Cached hint geometry is replaced when input, viewport or
visibility changes, rather than rebuilt every presented frame.

The new `vulkan.interactionoverlay` regression checks alpha blending, visible
boundaries, one/four samples, unchanged depth and picking IDs, independent
application overlays, surface picking through a cross, modifier/focus cancellation,
expiry without frame callbacks, resize and scene clearing. It saves a rendered
region image for inspection in the test working directory. Remaining viewer gaps
at this stage included global clipping tools, corner axes and animated focus
transitions. The stages below implement clipping, axes and usage displays.

Verified on this Mac with MoltenVK: all 38 native CTests and all 19 combined
OpenGL/Vulkan CTests pass, including the new interaction-overlay regression.
The combined suite enables Khronos and synchronization validation, and the new
native test also passed explicitly with validation. No validation errors were
reported; the previously documented MoltenVK integer-attachment warning remains.
The OpenGL-only renderer/viewer build passes. The generated region image was
visually inspected for transparent fill, boundary and application overlay layering.


## Manuals and usage hints across viewer counterparts

Every native `VulkanViewer` now supports the OpenGL viewer's usage behavior:
print the configured manual once when execution begins, print the current manual
again on F1, and draw a nonempty usage hint in blue in the upper-left corner.
The protected `manual_` and `hint_` customization fields match `Viewer`, and
`set_usage()` retains its existing semantics: an empty manual suppresses help,
`"default"` preserves the current manual, and an empty hint removes its HUD text.
The default native manual describes supported native controls. Captures alone do
not print startup manuals; `run()`, `run_frames()` and first frame presentation do.

All currently ported viewers that customize OpenGL usage text retain that text:
Tutorials 306 (image), 307 (clipping), 309 (text), 401/402 (model/face picking),
403 (point selection) and 405 (virtual scanning). The five separate constructor
implementations use shared file-local text constants for both backends; the
shared picker constructors now set their hints for either backend. Original
OpenGL viewer/tutorial/application paths continue to use their existing usage
presentation. Viewers whose OpenGL counterparts leave a hint empty keep it empty.
For the picker tutorial tests, the shared tutorial backend selector also supports
an explicit native host in combined-backend builds.

Native usage hints use the existing CPU TrueType text renderer and bundled
Roboto Medium font, scaled to framebuffer DPI. Text layout and immutable atlas
commands are cached and refreshed when hint text, viewport or DPI changes,
including assignments directly to the protected field. Font loading is lazy;
missing resource fonts produce a warning without disabling the viewer or console
manuals. The HUD composes with application overlays and pivot/region hints, and
never writes scene depth or picking IDs. Scene clearing retains viewer usage,
matching OpenGL's persistent HUD behavior.

The new `vulkan.usage` regression covers startup output, F1, all seven custom
usage configurations, blank/default behavior, direct protected-field updates,
blue multiline HUD rendering, application-overlay isolation, scene clearing,
resize, MSAA and unchanged depth/picking data. It renders an image for visual
inspection. Native and combined builds share this coverage; OpenGL source checks
also cover all fourteen affected tutorial translation units.

Verified on MoltenVK on this Mac: all 39 native CTests and all 20 combined
OpenGL/Vulkan CTests pass. The combined suite enables Khronos/synchronization
validation, and the usage test also passed explicitly with validation. No
validation errors were reported; the existing MoltenVK integer-attachment warning
remains. The OpenGL-only viewer build and all fourteen affected OpenGL tutorial
translation units pass compilation checks. A source audit confirms that all seven
custom usage configurations preserve the original OpenGL text exactly, and the
rendered usage HUD was visually inspected.


## Tutorial 404: object manipulation

Tutorial 404 now builds on the native Vulkan host using its original `main.cpp`,
`viewer.h` and `viewer.cpp` structure. Its manual and hint strings are shared
between the OpenGL and Vulkan constructors. The hint refers to "the model"
rather than "bunny", since this example loads the Easy3D letters. Plain left-click selects/unselects a
visible model; background click clears selection. Alt-left rotates the selected
model, Alt-right translates it, and X/Y/O use the shared screen-axis constraints.
Camera controls remain available outside the object gesture. Native selection
uses the existing selection highlight without overwriting material/texture state.

The shared `Manipulator` supplies the model transform around its local bounding
box center. Local vertex positions remain unchanged; rendering and picking use
the same transformed drawable matrices. Native tool state uses weak model
ownership and verifies scene membership before every drag. Release, focus loss
and resize end the gesture. Deleting a selected model or clearing the scene is
safe even when another owner retains that model. No signal callback retains a
pointer to a destroyed viewer.

`easy3d/renderer/manipulator.h` / `manipulator.cpp` implement the
rendering counterpart of `Manipulator::draw_frame()`. The helper reuses the same
RGB abstracted box-corner geometry from `shape::create_box()`, and caches its
immutable guide command until the model/camera transform, viewport or width
changes. The native `shape::draw_box_wire()` counterpart clips segments against
homogeneous frustum planes before division and expands them into triangle ribbons.
A small guide-only depth bias avoids coplanar projection/depth rounding.
The resulting depth-tested annotation cannot write scene depth or picking IDs.
It supports normal MSAA and requires neither geometry shaders nor wide lines.
Like the original manipulation guide, it is independent of model clipping planes.

The new `vulkan.manipulation` test covers selection/unselection, transform-only
translation and rotation, axis release, unchanged camera/local geometry, picking
after manipulation, one/four-sample guides, nearer-surface occlusion, focus/resize
cancellation, deletion during a drag and model lifetime after viewer destruction.
It also checks finite near/eye-crossing guide vertices and fully clipped boxes,
and saves a manipulation snapshot. Synthetic mouse gestures use framebuffer coordinates directly, with registered
key/focus callbacks, so the test does not depend on desktop cursor warping. Native
mouse callback routing remains covered by the existing window/picker tests.
Tutorial 404 joins the bounded native tutorial CTests; its source also remains
compilable with the original OpenGL host.

Verified on MoltenVK on this Mac: the final sequential runs pass all 41 native
CTests and all 21 combined OpenGL/Vulkan CTests. The combined suite enables
Khronos/synchronization validation, and the focused native manipulation test also
passed explicitly with validation. Tutorial 404 passed a three-frame four-sample
validation run. The OpenGL-only viewer target builds, and the tutorial's OpenGL
main/viewer sources pass C++11 compilation checks. No validation errors were
reported; the existing MoltenVK integer-attachment warning remains. A manipulation
snapshot was visually inspected for the selected object, guide and usage hint.


## Tutorial 406: collision detection

Tutorial 406 now uses the native Vulkan host through its original `main.cpp`,
`viewer.h` and `viewer.cpp` pair. The OpenGL constructor/handlers and timer remain
available in the same files. Both implementations share their manual and hint
strings. The default scene loads the same bunny and mannequin and colors
intersecting triangle faces red using the shared CPU `Collider`/Opcode engine.

Native animation runs on the viewer's UI thread through `animation_func_`, not a
background timer that mutates rendering data. A monotonic per-viewer clock retains
the original 50 ms update cadence and incremental rotation rule. Delayed or
minimized frames do not trigger catch-up bursts. Plain Space and F2 share the
pause/resume state; resuming resets the next tick. Captures do not advance the
simulation. When paused, Alt-left rotates the bunny and Alt-right translates it,
then collision detection updates immediately. These gestures leave camera and
local mesh vertices unchanged. Release, focus loss and resize end the gesture.

The collider uses the shared manipulator matrices for both meshes, while per-face
`face_color` properties drive the existing renderer and Vulkan command path.
Color changes preserve source face provenance, scene depth and picking IDs,
including with MSAA. Native tool state holds weak references and checks scene
membership before access. Deleting either mesh, clearing the scene or invalidating
the configured pair stops animation, retires the collision trees and restores
base face colors, preventing stale red contacts on a remaining mesh. No model
signal callback refers to a destroyed viewer. Collision trees describe fixed
triangle geometry; derived viewers can call `initialize_collision()` to rebuild
for a new two-mesh scene. Unsupported/empty mesh pairs fail before entering the
underlying collider's triangle-only construction path.

The new `vulkan.collision` regression uses deterministic crossing triangles and
compares marked face properties against an independent shared-collider result.
It checks rendered color changes without depth/ID changes at one/four samples,
source-face picking, separated meshes, paused manipulation, focus/resize cleanup,
UI-only animation timing, captures, pause/resume, deletion, retired colors and
retained model lifetime. The tutorial joins bounded native CTests. Native and
combined builds include the same interaction regression, and the original
OpenGL main/viewer sources pass C++11 compilation checks.

Verified on MoltenVK on this Mac: final sequential runs pass all 43 native CTests
and all 22 combined OpenGL/Vulkan CTests. The combined suite enables Khronos and
synchronization validation; the focused native collision regression also passed
explicitly with validation. Tutorial 406 passed a three-frame four-sample
validation run. The OpenGL-only viewer target builds, and Tutorial 406's OpenGL
main/viewer sources pass C++11 compilation checks. No validation errors were
reported; the previously documented MoltenVK integer-attachment warning remains.
The default two-mesh scene was visually inspected for collision coloring and its
usage hint; a source audit confirms that manual and hint text match OpenGL.


## Tutorial 206: native camera interpolation

Tutorial 206 now uses the native host in its original `main.cpp`, `viewer.h` and
`viewer.cpp` pair. It retains the shared usage hint and K/Space/D controls for
recording keyframes, starting/stopping playback and deleting the path. The legacy
OpenGL constructor/drawing implementation remains in the same files.

The shared `renderer/KeyframeInterpolator` adds `start_manual_interpolation()`
and `advance_interpolation()`. Manual mode starts no worker: the host applies
one existing interpolated sample per call on the UI thread. Pause/resume retains
the next sample; completion resets the cursor for replay and emits the normal
completion signal. Empty, single-key and detached-target paths are handled
without dereferencing missing frames. Very short two-key paths retain both
endpoints instead of dividing by zero. Speeds must be positive/finite and frame
rates 1..1000; changing these stops playback, and excessive sample counts fail
explicitly. The original `start_interpolation()` timer API remains available.
Because the legacy detached timer cannot be joined, an instance that has started
timer playback cannot switch to manual playback; native hosts use fresh,
timer-free interpolators.

The tutorial advances manual playback in `pre_draw()` using a monotonic clock
and the shared interpolation period. Captures alone do not advance the camera,
and delayed frames do not cause catch-up bursts. The spline, quaternion and
keyframe math are shared with OpenGL rather than reimplemented in the viewer.
This stage implements Tutorial 206's own path workflow. The shared viewer's
global Alt/Ctrl camera-path shortcuts are implemented in the next stage below.

The native drawing counterpart lives in
`renderer/keyframe_interpolator.h` / `keyframe_interpolator.cpp`.
It reuses `shape::create_camera()` for green keyframe markers and the shared
interpolated positions for the pale-yellow path. Markers and homogeneously clipped
triangle-ribbon paths are depth-tested annotations that never write scene depth
or picking IDs. They support MSAA without geometry shaders or wide-line features.
The ribbon path approximates the OpenGL cylinder-style line visual. Marker
geometry and projected path geometry are cached until relevant keyframes,
view/projection or viewport parameters change. The native box-guide helper now
shares this 3D ribbon generation.

The new `vulkan.camerapath` regression covers explicit UI-thread stepping,
no implicit timer updates, short/single-key paths, resume/replay, invalid cadence,
record/edit/delete controls, captures, marker/path visibility and geometry reuse,
MSAA and unchanged depth/IDs. Its fixture records cameras outside the radius-20
resource sphere and saves a rendered path image for inspection. Tutorial 206 joins
the bounded native tutorial CTests. Native-only, combined and OpenGL-only viewer
builds succeed, and the tutorial's OpenGL source pair passes C++11 checks.

Verified on MoltenVK on this Mac: all 45 native CTests and all 23 combined
OpenGL/Vulkan CTests pass. The focused native test was revalidated after correcting
its camera fixture scale, and the combined suite uses that corrected fixture.
The combined suite enables Khronos/synchronization validation; the focused native
camera-path test also passed explicitly with validation. Tutorial 206 passed a
three-frame four-sample validation run. The OpenGL-only viewer target and the
tutorial's OpenGL C++11 source checks pass. No validation errors were reported;
the existing MoltenVK integer-attachment warning remains. The rendered camera
markers/path and unchanged usage hint were visually inspected.


## Shared viewer camera-path controls

> Superseded by batch 104: the base `Viewer` no longer owns a `KeyframeInterpolator`,
> a camera path or these shortcuts. The state described in this section lives in the
> consuming subclass now (Tutorial 206, `MappleViewer`).

`VulkanViewer` now implements the global camera-path shortcuts corresponding to
`Viewer`: Alt-K records a keyframe, Alt-D stops/deletes the path, Ctrl/Command-K
plays/pauses it, and Ctrl/Command-T toggles its display. `kfi_` and
`show_camera_path_` correspond to the original viewer's protected path state.
Showing a path expands scene radius to include its keyframes; hiding/deleting it
restores bounds from attached scene geometry when available. Empty scenes avoid
invalid bounding boxes. Custom shortcut bindings still take precedence.

Playback uses the shared manual interpolation API on the UI thread, after the
application animation callback and before `pre_draw()`. It does not replace
`animation_func_` or its F2 state. Pause/resume retains the next sample; captures
and snapshots refresh guide drawing without advancing either animation. Delayed
frames do not cause catch-up bursts. Tutorial-specific path controllers remain
separate, as in the OpenGL counterpart. Scene clearing preserves the viewer-owned
path, matching `Viewer`; Alt-D removes it and releases cached guide geometry.
Tutorial 206's own D action now also releases its guide cache.

A separate host-owned world-annotation layer in `VulkanOffScreen` composes global
paths independently of application overlays and the viewer HUD. Derived tutorial
`pre_draw()` implementations can continue replacing `set_overlays()` without
erasing global markers, and global path updates do not erase clipping guides,
images or text. Path/camera rendering reuses the renderer backend helper added
for Tutorial 206, with scene-depth testing and read-only scene depth/picking IDs.
The default manual lists the new controls.

The new `vulkan.viewercamerapath` regression covers registered shortcut callbacks,
modifier isolation, visibility/bounds, independent application overlays and
animation, non-advancing captures, resume, custom bindings, scene-clear retention,
independent viewers, deletion, resize and one/four-sample depth/ID invariants.
It saves a rendered global-path image, including a separate application overlay,
for visual inspection. Native-only, combined and OpenGL-only builds succeed.

Verified on MoltenVK on this Mac: all 24 combined OpenGL/Vulkan CTests pass in
one run. All 46 native checks pass across the full runs and isolated desktop
reruns: the existing picker test had an extra selection callback in one run, and
the existing OBJ-viewer post-resize picking assertion failed in another; both
passed with validation/CTest in isolation. This is not a claim of a clean native
single-pass run. The new shared-path regression passes in both configurations and
also explicitly with native validation. No new validation errors were reported;
the existing MoltenVK integer-attachment warning remains. The OpenGL-only viewer
build passes, and the rendered global path/application overlay image was visually
inspected. GPU/desktop suites were run sequentially.


## Shared viewer frame-rate HUD

`VulkanViewer` now implements Ctrl/Command-F, corresponding to `Viewer`'s
frame-rate display. It is disabled by default. Each viewer owns its own counters
and uses a monotonic clock to average successful presented frames over roughly
one-second intervals. The HUD shows `fps: N (M ms/frame)`; elapsed wall time and
successful frame count determine both values. Captures and snapshots display
existing statistics without adding frames or advancing sampling. Skipped,
minimized and failed presentation attempts do not increment the counter.
Toggling the display on starts a fresh sample window with a placeholder until a
measurement is available. Application animation and camera-path playback remain
independent.

The black frame-rate line uses the existing DPI-scaled HUD text renderer. The
blue usage hint moves below it while enabled, and returns to its original
position when hidden. Text/layout caches refresh only when their text, visibility,
viewport or DPI changes. A rate-only viewer with no usage hint still loads its
font lazily. Application overlays, pivot/region hints and path annotations retain
their independent layers; the rate display never writes scene depth or picking
IDs. Scene clearing and resizing retain the display setting. Custom bindings
still take precedence, and the aligned default manual now lists Ctrl-F.

The new `vulkan.framerate` test covers the registered shortcut, modifier isolation,
measured FPS/ms text, per-viewer state, capture purity, hint reflow and restoration,
application overlay independence, a rate-only viewer, resize, scene clearing,
custom bindings, one/four samples and unchanged scene depth/IDs. Its deliberate
sampling wait checks timing behavior; the saved image is a functional HUD check.
Native-only, combined and OpenGL-only viewer builds succeed.

Verified on this Mac with MoltenVK: all 47 native-only tests and all 25
combined-backend tests pass. The focused frame-rate test also passes with Vulkan
validation enabled, and the saved HUD image was visually inspected. Desktop
suites were run sequentially.


## Snapshot expand/crop framing

`VulkanOffScreen::render()` and `VulkanViewer::snapshot()` now accept both
`expand=true` and `expand=false`, using the perspective/orthographic frustum
choices in the OpenGL `snapshot.cpp` counterpart. Output dimensions round upwards
instead of truncating. When rounding changes the aspect ratio, expansion preserves
the existing view and cropping trims it; matching aspect ratios give identical
framing. Background and MSAA options retain their existing behavior. This does
not add tiled captures beyond device image limits.

The temporary camera resolves resize invalidation before assigning its custom
projection, preventing the camera's lazy projection calculation from overwriting
the requested frustum. Rendering leaves the live camera, scene depth and picking
state unchanged. The existing scene regression now covers both camera types,
one/four samples, equal and rounded aspect ratios, fractional up/down scaling,
transparent output, unscaled capture equivalence and live-camera preservation.

Verified on this Mac with MoltenVK: all 47 native tests and all 25 combined
OpenGL/Vulkan tests pass. The final scene regression also passes explicitly with
native Vulkan/synchronization validation. Native and combined builds and the
OpenGL-only viewer build succeed. The scaled PNG was visually inspected. The
existing MoltenVK integer-attachment warning remains; no new validation errors
were reported. Desktop suites were run sequentially.


## Shared clipping-plane controls and renderer organization

`VulkanViewer` now implements the OpenGL viewer's Alt-C (enable/disable and fit
the plane), Alt-V (guide visibility), Alt-X (cross-section) and Alt-left/right
drags (rotate/translate the plane). Translation follows the plane's local normal
constraint. Plane gestures leave the camera unchanged, custom shortcut bindings
take precedence, and the default manual lists the controls. Fitting the scene
also refits the plane, retaining its orientation, as in `Viewer`.

The existing `easy3d::ClippingPlane` owns the shared CPU state in
`renderer/clipping_plane.cpp`, now compiled in both backends. OpenGL shader setup
and drawing moved unchanged into `renderer/backends/opengl/clipping_plane.cpp`.
The corresponding Vulkan helper lives in
`renderer/backends/vulkan/clipping_plane.{h,cpp}` and owns guide geometry/cache
conversion only. Vulkan-only builds expose the shared state without linking GL;
calling its legacy OpenGL-only drawing/setup methods still fails explicitly.

`VulkanOffScreen` applies the enabled singleton to scene rendering, picking and
scanning; `clipping_planes()` exposes the effective equations for GPU point
selection. The shader halfspace/slab signs match OpenGL `set_program()`. Like
OpenGL, this plane is shared across viewers, including its fitting and enabled
state. The per-host `set_clipping_planes()` configuration remains available and
is restored when the shared plane is disabled. Scene clearing retains both.
Tutorial 307 still used its private native controller at this stage; it is
consolidated onto the shared controller below.

The plane's transparent face and wire guide use an independent scene-annotation
path, depth-tested against opaque geometry with scene depth and IDs read-only.
Guide visibility does not alter clipping. Application overlays, viewer hints and
camera-path annotations retain their layers. Guide drawing uses the capture
camera and target dimensions, including scaled snapshots. The new
`vulkan.clippingplane` test covers registered shortcuts/modifiers, plane/slab
equations, constrained drags, explicit-plane restoration, custom bindings,
transparency, independent overlays, scene clearing, snapshots and one/four-sample
depth/picking invariants.

Verified on this Mac with MoltenVK: all 48 native tests and all 26 combined
OpenGL/Vulkan tests pass. The focused clipping-plane test also passes explicitly
with native Vulkan/synchronization validation. Native and combined builds and the
OpenGL-only viewer target succeed. The native renderer has no GL/GLEW imports,
and the transparent-guide/HUD/application-overlay snapshot was visually inspected.
The existing MoltenVK integer-attachment warning remains; no new validation
errors were reported. Desktop suites were run sequentially.


## Tutorial 307 shared clipping controller

Tutorial 307 now uses `easy3d::ClippingPlane` in both backends. The tutorial enables
it and overrides unmodified left/right drags to manipulate its frame, matching
the OpenGL example. Alt-C/V/X and plane fitting come from the viewer. The native
private frame, constraint, plane equations, key/mouse setup hooks, guide caches
and `pre_draw()` overlay replacement have been removed. Only the constructor's
native window-options signature requires a backend conditional; the tutorial's
behavior and usage hint now share one implementation.

The renderer owns transparent guide drawing and refreshes it from shared state
and the capture camera. Application annotations persist across tutorial frames;
clearing them does not erase the clipping guide. The default slab thickness now
matches the OpenGL controller (`0.001 * scene radius`) instead of the old native
private controller's `0.01`. Both backends draw the primary plane face/wire using
its configured color/opacity; the former native-only secondary outline is gone.
The singleton retains OpenGL's shared lifetime and state semantics.

The existing native cross-section regression retains clipping/slab equations,
transparency, guide occlusion, picking, gestures, resize, MSAA and snapshot
coverage. It now also checks public shared-state color changes without a draw
callback, fitting and independent application overlays. Its small slab fixture
explicitly requests a 1% width so it remains visible at the test resolution. The
usage-hint regression restores shared enablement after inspecting this tutorial.

Verified on this Mac with MoltenVK: all 48 native tests and all 26 combined
OpenGL/Vulkan tests pass. The expanded cross-section test also passes explicitly
with Vulkan/synchronization validation. Both configurations build; the OpenGL-only
viewer target builds and Tutorial 307's OpenGL main/viewer sources compile and
link as C++11. The native snapshot was visually inspected. The existing MoltenVK
integer-attachment warning remains; no new validation errors were reported.
Desktop suites were run sequentially.


## Corner orientation axes and independent 3D HUD depth

`VulkanViewer::draw_corner_axes()` now corresponds to `Viewer::draw_corner_axes()`.
Axes are visible by default; unmodified A toggles visibility and custom bindings
take precedence. The default manual lists the shortcut. The viewer uses the same
RGB cylinders/cones and cyan origin sphere from the shared shape helpers, with
Vulkan's directional diffuse lighting. Geometry is immutable and reused across
frames. Camera orientation controls the triad; position, zoom and perspective/
orthographic projection do not change it. The lower-left region is 100 logical
pixels square, recalculated from each window's framebuffer DPI and dimensions.
Visibility is per viewer and survives resize and scene clearing.

`graphics::DrawCommand::overlay_independent_depth` introduces triangle HUD draws
that test and write their own cleared depth attachment. They render after scene
depth annotations and before flat application/viewer HUD overlays. Flat text and
region hints retain their existing path. Scene depth and integer picking IDs are
preserved, including in single-sample captures. This supports solid self-occluding
widgets without reserving part of the scene's depth range or reading images back
to the CPU. The viewer's separate 3D HUD layer keeps axes independent of
application overlays, global camera paths and clipping guides.

The Vulkan pass/framebuffer variant and D32 attachment are created only when a
frame requests independent HUD depth. The attachment matches the color sample
count (four bytes per pixel per sample), is cleared each frame and discarded
after use; it never contributes to depth readback or picking. Adding/removing
the layer recreates the target when the required pass variant changes. Color
composition and MSAA resolve finish after all HUD layers. The backend validates
that independent depth is only requested on triangle overlays and is not combined
with scene-depth testing. Ordinary offscreen frames retain their existing pass
and allocation. No additional optional Vulkan device feature is required.

The low-level depth-overlay regression now checks independent depth order,
per-frame clearing, lighting/normal transforms, flat-HUD ordering, preserved
scene depth/IDs, removal and invalid flag combinations at one/four samples. The
new `vulkan.corneraxes` test covers default visibility, registered shortcut and
modifier behavior, orientation-only transforms, per-window visibility, DPI
placement, resized placement, clear/resize retention, application overlays,
snapshots, MSAA coverage and unchanged picking/depth. The usage-hint color oracle
excludes the corner widget so its blue arrow cannot mask a missing hint.

Existing fixtures account for the persistent default HUD: the streaming test
hides it before comparing every point's color with source data; the hint test
compares unlabelled images at the same sample count; and the interaction-clear
test hides the retained axes before asserting an otherwise empty background.

Verified on this Mac with MoltenVK: all 27 combined OpenGL/Vulkan tests pass in
one run with validation enabled. All 49 native checks pass across the full suite
and an isolated rerun: the existing desktop picker depth comparison failed once
and passed immediately in isolation. This is not a claim of a clean single-pass
native run. The new corner-axes regression passes in both configurations, and
focused native axes/independent-depth tests pass with Vulkan/synchronization
validation. Native/combined builds and the OpenGL-only viewer target succeed.
The axes/scene/HUD snapshot was visually inspected. No new validation errors
were reported; the existing MoltenVK integer-attachment warning remains. GPU
desktop tests were run sequentially.


## Tutorial 207: native calibrated camera and image correspondence

Tutorial 207 now builds and runs with the native Vulkan host in its original
`main.cpp`, `viewer.h`, `viewer.cpp` and `read_bundler_file.cpp` organization. The
Bundler reader, camera conversion, camera-frustum geometry and ray/projection
math are shared with OpenGL. Constructor and rendering sections use the common
tutorial backend selector. The OpenGL implementation remains available.

The native example loads the existing fountain cloud and camera data. Space
cycles views, 1 uses the shared calibration conversion, 2 restores the recorded
pose/FOV conversion, and H toggles camera guides. The original usage hint is
retained. Camera/point rendering uses existing native drawable paths, including
the cylinder ray. The separate native smoke-test executable accepts `--frames`,
`--samples` and `--validation`.

The photo inset uses a cached top-row-first RGBA image with linear filtering,
triangle overlay geometry and its red border. Only the current photo is retained
by the tutorial cache; constructing temporary camera guides no longer reloads
images. Geometry/layout update when the photo, viewport or crosshair changes.
Mouse positions and margins use framebuffer pixels in the native host; margins
remain 20/120 logical units and the crosshair follows window DPI. The new
`VulkanViewer::dpi_scaling()` counterpart centralizes the same calculation already
used by native axes and usage hints.

Hovering the inset draws its source-camera ray in 3D. Hovering a visible scene
point projects the picked world point into the source photo and shows a green
crosshair. The native crosshair stays in the overlay layer rather than being
added as a world-space drawable: neither inset nor crosshair changes scene depth,
picking IDs or bounds. Leaving the image hides the ray; background or invalid
correspondence clears the crosshair. View/key changes and resize clear stale
markers, and default snapshot shortcuts see cleared marker state.

This is the original fountain calibration example, retaining its dataset-specific
image dimensions/principal point and its existing camera-conversion conventions.
It does not add lens-distortion correction or a general Bundler calibration API.

The new `vulkan.realcamera` regression runs in native-only and combined builds.
It verifies ray/projection round trips, loaded camera poses and view/image
switching, ground-truth/calibration controls, the original hint, source-image
orientation and bilinear pixel samples, DPI placement, cursor rays, green
correspondence pixels, background clearing, guide visibility, resize, snapshots
and preserved scene depth/IDs with one/four samples.

Verified on this Mac with MoltenVK: all 51 native tests and all 28 combined
OpenGL/Vulkan tests pass in single complete runs. The focused native interaction
test and a three-frame four-sample Tutorial 207 launch also pass with Vulkan/
synchronization validation. Native and combined builds succeed; the OpenGL-only
viewer target builds and Tutorial 207's main/viewer/Bundler sources compile and
link as C++11 with OpenGL. The native fountain/photo/HUD snapshot was visually
inspected. No new validation errors were reported; the existing MoltenVK
integer-attachment warning remains. Desktop suites were run sequentially.


## GPU scene-depth textures and Tutorial 506

Tutorial 506 now uses the native Vulkan host in its original `main.cpp`,
`viewer.h` and `viewer.cpp` pair. Its OpenGL framebuffer/shader implementation
remains available. The native `draw_depth()` builds a cached quarter-viewport
inset and red border through `renderer/shape::draw_depth_texture`,
corresponding to the original OpenGL shape helper. The original 20/40 logical
unit margins scale with each window's DPI. Camera controls, resizing, scene
clearing and snapshots retain the preview. The native application uses the same
fountain point cloud. Its separate test executable accepts bounded `--frames`,
`--samples` and `--validation` options.

`graphics::DrawCommand::scene_depth_texture` requests a flat triangle overlay
whose UVs sample current scene depth on the GPU. The grayscale shader maps raw
normalized depth directly: zero is black, one/clear background is white. These
are perspective-dependent depth values, not linear distances. Nearest sampling
retains the center-sample depth contract; no multisample depth averaging is used.
The overlay cannot be combined with an external image texture or either overlay
depth-test mode. Input flags and D32 sampling support are checked explicitly.

At one sample, the final HUD subpass samples the scene depth attachment in a
read-only layout. At multiple samples, the existing center-sample picking pass
runs before color composition when a preview is requested; its depth becomes the
sampled image and returns to transfer layout afterward. Explicit dependencies
cover scene writes, shader reads, attachment stores and final readback/layout
transitions. The ordinary MSAA color resolve still follows annotation/HUD
composition. Preview values include actual native clipping/impostor surface
depth; scene annotations, corner axes and flat HUDs are excluded. Scene depth
and original picking IDs are preserved everywhere, including under the inset.

The target uses its existing depth image with sampled usage and a target-owned
descriptor. Pass/pipeline variants are created lazily when depth sampling is
requested. There is no additional depth image/pass at one sample, and the MSAA
path reorders its existing picking pass instead of adding another geometry pass.
Tutorial presentation performs no CPU capture, depth upload or image conversion.
The embedded Vulkan shader requires no runtime shader compiler. Rendering without
a depth preview retains the existing pass/allocation path. This stage adds depth
inspection; ambient occlusion, shadows, eye-dome lighting and general scene
transparency remain migration work.

The new `vulkan.depthtexture` regression compares GPU pixels with current-frame
center depth across sample counts, viewports, empty scenes and surface changes.
It also checks coexistence with independent HUD depth and scene annotations,
unchanged IDs/depth and invalid flag rejection. `vulkan.depthmap` exercises the
original fountain scene, inset placement, camera movement, both projection modes,
resize, scene clearing and scaled snapshots. Tutorial 506 joins the bounded
native tutorial CTests.

Verified on this Mac with MoltenVK: all 54 native tests and all 30 combined
OpenGL/Vulkan tests pass in single complete runs. The focused depth-texture and
DepthMap regressions pass with Vulkan/synchronization validation, as does a
three-frame four-sample Tutorial 506 launch. The new SPIR-V passes `spirv-val`.
Native and combined builds and the OpenGL-only viewer target succeed; Tutorial
506's retained OpenGL sources compile and link as C++11. The rendered depth inset
was visually inspected. No new validation errors were reported; the existing
MoltenVK integer-attachment warning remains. Desktop suites ran sequentially.


## Native screen-space line drawables and Tutorials 601–603

`LinesDrawable2D` now has shared CPU buffer updates and native Vulkan rendering.
Its public class and coordinate normalization remain in
`renderer/drawable_lines_2D.{h,cpp}`; OpenGL upload and drawing moved to the matching
`renderer/backends/opengl/drawable_lines_2D.cpp`. Native conversion and immutable
geometry caching live in the existing `renderer/backends/vulkan/drawable.cpp`,
alongside the other drawable implementations. OpenGL-only draw entry points
still fail explicitly in a Vulkan-only build.

Screen positions are normalized against the viewport supplied at upload. Position
and viewport dimensions must use the same units. Resizing scales this normalized
placement, as in OpenGL; the native renderer rebuilds
triangle ribbons at the new target dimensions using the configured pixel width. These indexed or unindexed line
pairs use the existing MSAA overlay path, remain independent of camera pose and
projection, ignore world clipping/lighting, and never write scene depth or IDs.
Uniform coloring is supported; texture/per-element coloring and line impostors
remain outside this class's original contract. Invalid viewports/coordinates
are rejected before changing buffer state; bad indices/endpoint counts are
rejected before GPU submission. Camera movement and uniform color updates reuse
cached geometry.

The viewer excludes screen drawables from world fitting and camera-path bound
restoration, and from the picking source table. Adding a 2D drawable before
upload selects CPU mode in a combined build without making OpenGL calls. This
retains the same ownership API and prevents later 3D drawables from acquiring
incorrect picking provenance when mixed with screen annotations.

Tutorials 601 (tessellation), 602 (convex partition) and 603 (curves) now build and
run with the native host in their original `main.cpp` files. Their algorithm/scene
builders are shared by both backends and their regressions; no parallel native
example implementations were introduced. The tessellation/partition scenes keep
their holes, vertices, borders and sphere-style markers. The curve example keeps
its six control/curve drawables and logical control-point coordinates under
HiDPI. All three retain the default viewer manual. Their separate test executables
accept bounded native execution with `--frames`, `--samples` and `--validation`.

`vulkan.screenlines` covers indexed geometry, camera/clipping independence,
uniform color/alpha updates, visibility, one/four samples, invalid input, empty
data, normalized resize placement, world-bound isolation, scanning and later
3D picking provenance. `vulkan.geometrytutorials` invokes the actual shared
601/602/603 builders, renders the curve families, checks camera-independent UI
and resize, probes filled and empty polygon regions with face provenance, and
saves curve/tessellation/partition snapshots. It exercises four-sample curves
when supported and both sample counts for the polygon examples. The three native
tutorial entry points also join the bounded CTests.

Verified on this Mac with MoltenVK: all 59 native tests and all 32 combined
OpenGL/Vulkan tests pass in single complete runs. Focused screen-line and geometry
tutorial regressions also pass with Vulkan/synchronization validation. Native
and combined builds and the OpenGL-only viewer target succeed; all three retained
OpenGL tutorial sources compile and link as C++11. The native renderer has no
GL/GLEW imports. Curve, tessellation and partition snapshots were visually
inspected. No new validation errors were reported; the existing MoltenVK
integer-attachment warning remains. Desktop suites ran sequentially.


## Configurable screen-space line width and Tutorial 603 hints

`LinesDrawable2D::set_line_width(float)` and `line_width()` now expose width in
framebuffer pixels, with a default of 1. Positive finite fractional widths are
supported; invalid values throw before changing the previous width. Width is
part of the Vulkan ribbon cache key, so style changes rebuild the ribbons without
changing the source position buffers. MSAA coverage, camera independence and the
overlay's exclusion from scene depth, scanning and picking are preserved.

OpenGL uses a matching screen-space vertex/fragment shader pair under
`resources/shaders/screen_space/screen_space_lines.*`. An instanced triangle quad
per segment reads the existing position/index buffers through texture-buffer
views. It requires neither geometry shaders nor hardware wide-line support and
does not duplicate the position/index data. Drawing restores depth, blend, cull,
clip-distance, texture and VAO state, and leaves scene depth untouched.

Tutorial 603 shares the same controls and screen hint on both backends. All six
curves/control lines start at 3 pixels; `[` decreases width, `]` increases it
(with a demo range of 1–20), and `0` resets it to 3. The default F1 manual remains
available. The native tutorial regression exercises these controls and checks the
hint, width limits, rendered changes and exact reset. The OpenGL regression uses
the same tutorial builder to check its shortcuts/hint and renders indexed and
non-indexed widths, fractional widths, depth preservation and GL state restoration
in a real context. Native screen-line coverage also checks invalid widths and
style-only cache updates without position-buffer changes.

Verified on this Mac: 59/59 native tests and 33/33 combined OpenGL/Vulkan tests
pass, including the real OpenGL screen-line regression. The combined suite and
focused native screen-line/tutorial tests use MoltenVK with Vulkan and
synchronization validation. Native, combined and OpenGL-only viewer builds
succeed. The Tutorial 603 snapshot was visually inspected with its wider curves
and screen hint; no new validation errors were reported. The Vulkan-only renderer
still has no GL/GLEW imports. Existing local migration changes were retained.


## Native point-cloud algorithm Tutorials 701–703

Tutorials 701 (normal estimation/reorientation), 702 (Poisson surface
reconstruction) and 703 (RANSAC plane extraction) now use the shared
`Viewer` selector in their original `main.cpp` files. Their algorithms,
rendering setup and bound shortcuts are shared between OpenGL and Vulkan.
Vulkan-only builds include the three native executables and bounded CTests;
`--frames`, `--samples` and `--validation` are provided by the test-only native options helper.
The default F1 manual is retained alongside each tutorial's original screen hint.

Normal estimation/reorientation uploads the changed normal buffer through the
existing drawable API. Tutorial 701 explicitly fits after setting its front-view
camera direction, keeping the cloud visible in bounded native runs as well as
OpenGL's normal run loop. Reorientation is self-contained: it builds the Riemannian
graph with `Graph` and orients it with `GraphMinimumSpanningTree`, so no external
graph library is involved; the other algorithms do not acquire a new dependency.

Plane extraction keeps the original RANSAC parameters and segmentation property
coloring, refreshing the point drawable when labels/colors change. Reconstruction
keeps Poisson depth 6 and replaces its input cloud with the generated surface.
The original algorithm callbacks and the rendering setup, shortcut bindings and
screen hints remain in their original places; no extra tutorial helper functions
are introduced. The only callback changes select the shared viewer type.

`vulkan.cloudtutorials` and `opengl.cloudtutorials` compile and invoke the original
algorithm callbacks directly, without extracting tutorial setup functions for the
test harness. They estimate/reorient normals, render estimated-normal surfels,
extract dense cube planes and check visible property-color changes, and
reconstruct an oriented sphere. Native checks additionally verify normal-buffer
refresh without changed positions, point provenance, unchanged depth/IDs after
segmentation, reconstructed mesh face picking and zero validation errors.
Reorientation is checked in every configuration, because the algorithm module now
provides its own `GraphMinimumSpanningTree`. The bounded native tutorial tests
exercise the original
`main()` entry points, including their rendering setup and usage hints.

Verified the minimal tutorial layout on this Mac: the focused OpenGL and Vulkan
algorithm regressions pass, including MoltenVK with Vulkan/synchronization
validation. Native and combined targets build successfully, and all three
OpenGL tutorial entry points compile and link as C++11 against OpenGL-only
libraries. The native algorithm regression and bounded Tutorial 701–703 launches
also pass. No new validation errors were reported; the existing MoltenVK
integer-attachment warning remains.


## Material/default parity and the default Easy3D logo

Native point and surface drawables now forward the existing `State` lighting,
two-sided lighting, distinct back color, material ambient/specular/shininess,
normal transform, camera and shared light settings. Plain points without a normal
buffer remain unlit, matching OpenGL. Surfel impostors use their oriented normals
and view-space material lighting; sphere impostors use their analytic normals.
Shared fragment material shading replaces the simplified vertex diffuse lighting
for these drawable paths. Low-level draw commands retain their existing basic
lighting unless material state is explicitly supplied, preserving HUD geometry
and existing device-level callers. Lines retain their previous lighting path.

Per-draw material data uses the existing dynamic uniform-buffer binding, preserving
the 124-byte push-constant size and portability. Shader stages share one material
block (rather than aliasing multiple uniform blocks at one binding, which fails
MoltenVK's Metal translation). Geometric clipping preserves interpolated normals
for material shading instead of baking the older diffuse model into vertex colors.
Material changes leave position resources unchanged.

`VulkanOffScreen`/`VulkanViewer` initialize their background from
`setting::background_color`. Model attachment retains the shared Renderer defaults
for point/line styles and sizes instead of replacing them with native-only initial
values. Explicit viewer colors, application overrides and snapshot background
options retain their meanings.

The native viewer now enables `show_easy3d_logo_` by default, corresponding to the
OpenGL Viewer member. It uses the same Earth font for "Easy3D", Roboto for hints
and frame rate, DPI-scaled positions and ordered logo/FPS/hint rows. It is rendered
through the persistent color-only HUD, including bounded tutorial runs and native
snapshots, and survives scene clearing. Toggling the protected flag, resizing and
DPI changes invalidate the cached layout. Missing fonts retain the existing
explicit HUD warning. No tutorial setup helpers or new tutorial conditionals are
needed.

`rendering.parity` renders actual OpenGL and Vulkan point/surface fixtures with the
same camera/material state and compares interior pixel colors. It covers opposite
normals/front-back winding, flat/smooth shading, a rotated camera, edited material
values, two-sided and back-color toggles, unlit rendering, missing point normals,
one/four Vulkan samples, picking presence and shared
background/drawable defaults. The native usage regression checks the default logo,
its toggle/restore cache and unchanged scene depth/IDs. Tests whose oracles require
an unobstructed scene explicitly hide the logo; background-specific fixtures set
their intended background color rather than depending on native-only defaults.

This is the visual-parity stage. Consolidation of the existing graphics module and
unification of the public backend class families remain the next architecture
steps. It does not claim complete parity for line/impostor lighting, selection
composition, effects or toolkit canvases.


Verified on this Mac with MoltenVK: the final full Vulkan-only run passes 63/63
tests, and the full combined OpenGL/Vulkan run passes 36/36 with Vulkan and
synchronization validation enabled. The extended OpenGL-reference regression also
passes after adding flat shading, camera rotation and custom material values.
Fresh combined and OpenGL-only viewer builds and the native build succeed. The
four modified SPIR-V modules pass `spirv-val`; native renderer imports remain
free of GL/GLEW. Curves with logo/hints and two-color estimated-normal surfels
were visually inspected. No new validation errors remain; the existing MoltenVK
integer-attachment warning persists. The user's existing version-header edit is
preserved, and tutorial sources are unchanged in this stage.


## Renderer module consolidation

The separate `easy3d/graphics` source directory and exported `easy3d::vulkan`
library/component have been removed. Vulkan rendering now belongs to the existing
`easy3d::renderer` target, with the Vulkan SDK dependency linked by that target.
Viewer code depends on renderer through its normal module relationship.

- `renderer/render_device.{h,cpp}` owns the current backend-neutral render data,
  point resources, requests and device interface.
- `renderer/backends/vulkan/render_device.cpp` owns device/resource management,
  pipelines, submission and synchronization. Its surface interop boundary is
  `renderer/backends/vulkan/surface.h`; Vulkan types stay in this backend header.
- `renderer/backends/clipping.{h,cpp}` contains the shared primitive-clipping
  implementation used by the backend.
- `renderer/text_layout.{h,cpp}` contains the CPU font/glyph layout engine, now
  named `graphics::TextLayoutEngine` (it was introduced alongside the since-removed
  `easy3d::TextRenderer`).
- Device-only, host/scene tests and the installed consumer now live under the root `tests/`
  directory (testing policy, 2026-11-04). Their target/test names remain unchanged.

Shader compilation and embedding are configured in the renderer Vulkan backend,
with outputs under `easy3d/renderer/backends/vulkan` in the build tree. CI paths,
includes, tutorial text-layout references and installed-package consumer paths
follow the new locations. The installed consumer requests `viewer`/`renderer`
and rejects the retired component/headers in a fresh installation. There are no
forwarding headers or extra library aliases preserving the removed module.

This step consolidates ownership and packaging without changing rendering
algorithms. The temporary `graphics` namespace for low-level types and the
separate VulkanViewer/VulkanOffScreen interfaces remain migration debt; they do
not represent a new module. Unifying the public renderer/viewer/gui interfaces
remains the next stage.


Verified on this Mac: 63/63 native-window tests, 36/36 combined OpenGL/Vulkan
tests and 11/11 fresh headless tests pass. Validation and synchronization
validation are enabled in the combined/headless profiles. The OpenGL-only viewer
build succeeds. All 12 SPIR-V modules validate and are byte-identical to the
pre-relocation outputs. The fresh installed-package consumer configures, links
and renders a scene/text using the installed resources on MoltenVK without a
display, source-tree includes, a legacy Vulkan component or loader-path environment
overrides. The renderer's installed Unix runtime path includes the private Vulkan
loader directory, fixing macOS loader resolution discovered by that consumer.
The headless renderer has no GL/GLEW/GLFW imports. GitHub CI paths were updated;
the workflow itself has not been run on GitHub as part of this local change.
The `graphics` directory removal item in ToDo.md is complete; API unification
remains ongoing.


## Unified OffScreen API

> **Superseded (2026-10-30):** `OffScreen` is now an alias of `OpenGLOffScreen` or `VulkanOffScreen` selected in `viewer.h`. The single private-implementation class, `backend()`, `fallback_reason()` and the initialization fallback described here were removed.

`easy3d::OffScreen` is now one public class in all build profiles, with a private
implementation rather than a Vulkan-only alias or protected Viewer inheritance.
Its header contains no OpenGL/Vulkan SDK types or backend class includes. The
existing width/height constructor and file rendering, camera, background,
model/drawable management and scene clearing methods remain available. It also
exposes `fit_screen()` and `validation_errors()`. The normal scene/file API no
longer requires client-side backend conditionals.

```cpp
#include <easy3d/viewer/viewer.h>
easy3d::OffScreen renderer(800, 600); // backend fixed by the build configuration
renderer.add_model("bunny.ply");
renderer.render("bunny.png");
```

Because backend choice is exclusive and fixed at configuration time, the
selected backend is the class itself: in a Vulkan build `OffScreen` names the
Vulkan implementation and in an OpenGL build it names the OpenGL one. The retired
runtime-selection surface (`backend()`, `fallback_reason()`, backend options and
automatic selection) is gone from the portable API; an initialization failure
reports its cause through the selected class instead of selecting another backend.

Host-specific code is under `viewer/backends/{opengl,vulkan}/offscreen.cpp`, using
the existing renderer implementations. The OpenGL implementation owns a hidden context, uses the
requested pixel dimensions instead of the window's HiDPI framebuffer dimensions,
and maps the public sample count 1 to legacy non-multisampled FBO storage. Its
framebuffer-size override leaves interactive Viewer sizing unchanged. Both
backends start with the legacy Viewer's camera convention and fit attached
models. Attach standalone drawables before uploading their buffers so the chosen
backend can select the resource policy without a client-side CPU-buffer switch.

Python's OffScreen binding now reflects this shared API and removes generated
interactive-Viewer callback overrides that do not belong to an offscreen object.
Old undocumented protected Viewer hooks are not part of the new OffScreen
interface. Full Python-package builds
still retain their existing OpenGL build requirement; the updated offscreen
binding was additionally checked in isolation with both backend implementations.
Native-only capture, GPU
selection and low-level device extensions remain on VulkanOffScreen while their
shared equivalents are developed; VulkanViewer still uses that host internally.
This is a source-compatible step for the documented common file/scene API, not
binary compatibility with the previous class layout.

The optional Vulkan loader handles a missing or invalid loader library; the
lazy-loading backend described below replaces the original private link
dependency. OpenGL validation requests currently fail explicitly instead of
being silently ignored.
The original OpenGL/GLFW teardown restriction is addressed by the shared host
lifecycle stage below. Sharing model/drawable GPU realizations across hosts or
managing external toolkit contexts still requires further resource integration.

`viewer.offscreen` exercises the same file/scene API through the selected
backend class: colors, buffer policies, camera preservation, synchronous
resize, scaled four-sample transparent output, standalone overlays and ownership.
Separate processes with an intentionally failing Vulkan initialization verify the
explicit error path and diagnostics in Vulkan-only builds; no OpenGL fallback is
attempted or required. Invalid
requests and a surfel missing normals verify that draw failures leave the selected
backend unchanged. The installed consumer now includes an ordinary OffScreen
program without native classes, SDK headers or conditional compilation.


Verified on this Mac: 65/65 native-window tests, 38/38 combined OpenGL/Vulkan
tests and 13/13 headless tests pass. The OpenGL-only viewer build and the same
common offscreen rendering exercise also pass. The updated Python binding
compiles against the bundled pybind11 and passes an isolated Python 3.15 smoke
test using explicit Vulkan/OpenGL, resize and file rendering; the whole Python
package was not rebuilt in this stage. Both installed consumers build and run,
including the ordinary OffScreen client with no backend-specific includes, visible geometry, and the
retained native capture/text client. Validation/synchronization checks report no
new errors, and the headless viewer has no GL/GLEW/GLFW imports. The existing
MoltenVK integer-attachment warning remains. Tutorial sources are unchanged.


## Optional Vulkan loader at runtime

The renderer now opens the Vulkan loader when the configured Vulkan backend is
selected, without a load-time link to the loader library. Applications built
against the selected backend use that implementation directly; initialization
failures report their cause and no other backend is substituted. Rendering errors
never switch the selected backend.

Loader ownership and dispatch live in renderer/backends/vulkan/loader.{h,cpp}
and dispatch_functions.h. Each rendering context owns its instance/device
function table and retains the library through GPU cleanup. GLFW receives the
same vkGetInstanceProcAddr before initialization, and its runtime retains the
library until windows and toolkit state are released. No mutable global device
dispatch table is shared between contexts. The following shared host lifecycle
stage also coordinates GLFW ownership with OpenGL viewers.

Platform loader names are tried first, with macOS installation locations and an
optional build-time SDK library location as additional lookup candidates. Set
EASY3D_VULKAN_LOADER to choose one loader file explicitly. A nonempty override
is exclusive: an invalid path or missing vkGetInstanceProcAddr reports failure
instead of silently trying a different library. The SDK remains required to
build the Vulkan backend and shaders. Ordinary installed renderer/viewer clients
no longer need find_package(Vulkan), SDK headers or a Vulkan link dependency;
advanced native surface integrations can still require Vulkan headers.

The offscreen regression tests run separate processes with an absent loader
file and with a loadable test library that has no Vulkan exports. They verify
the diagnostic cause and explicit Vulkan rejection in combined builds, and
combined failure diagnostics in Vulkan-only builds; no OpenGL fallback is
exercised. Installed-consumer CI configuration explicitly disables Vulkan package lookup.
Unified interactive Viewer/GUI APIs and common equivalents of the remaining
native-only extensions are still migration work.

Verified on this Mac with MoltenVK: 67/67 native tests, 40/40 combined
OpenGL/Vulkan tests and 15/15 headless tests pass. The final cleanup guard was
also followed by the focused OffScreen tests in both backend profiles. The
OpenGL-only viewer builds, and both installed clients build with Vulkan package
lookup disabled and render successfully without a display. Binary inspection
finds no mandatory Vulkan loader dependency or unresolved vk* imports in the
renderer/viewer, and no GL/GLEW/GLFW imports in the headless libraries. Validation
and synchronization tests report no new errors; the previously documented
MoltenVK integer-attachment warning remains. Tutorial sources are unchanged.


## Shared GLFW host lifecycle

> **Superseded (2026-10-30):** mixed OpenGL/Vulkan hosts in one process are no longer a goal (a build has one backend). The shared lifecycle code is retained.

OpenGL Viewer and VulkanViewer now acquire the same private GlfwRuntime in
viewer/backends/glfw_runtime.{h,cpp}. The last Easy3D GLFW host releases the
toolkit; closing one host no longer destroys another backend's windows. If
OpenGL opens first in a window-enabled combined build, the runtime prepares the
optional Vulkan loader hint before GLFW initialization. Missing Vulkan remains
an availability diagnostic and does not prevent OpenGL use. The loader remains
alive through toolkit termination. New OpenGL windows no longer reset GLFW's
process-wide clock.

The existing OpenGL shader/texture managers are shared through a common viewer
context share group. New viewers share with a live OpenGL window; the original
window may close before later viewers are constructed. Per-viewer VAOs, scene
resources, text and camera-path objects are released with the owning context
current. Managed GPU shader/texture caches are released only when the last
OpenGL host closes. CPU-only TextureManager entries remain valid for Vulkan
hosts and are released explicitly by their users or by a final full-cache
terminate() after all consumers finish. The GPU texture teardown counterpart
lives in renderer/backends/opengl/texture_manager.cpp.

OpenGL scene mutation, initialization, snapshots, pixel picking and event
callbacks select the appropriate context. Teardown restores another previously
current GL context when it survives. Window construction failures release only
the attempted window, and Vulkan loader/driver, window and extension setup
failures report the initialization error. Viewer destruction also preserves the
shared
clipping-plane state, matching VulkanViewer, instead of changing other viewers'
clipping as a side effect.

This step supports independent OpenGL/Vulkan scenes on the main/UI thread.
Models and drawables with backend or context-local resources still belong to
one host; this does not implement sharing their GPU realizations across viewers,
independent cache domains for arbitrary external Qt/wx contexts, or concurrent
OpenGL rendering threads. Users of custom OpenGL drawing still need the owning
context current. The public Viewer class selects its implementation at build
time, while OffScreen selects the configured backend class. A unified
interactive Viewer facade and callback forwarding are in place; runtime backend
fallback is retired with the deleted backend/fallback API. Tutorials and
application code now use the unified hooks without backend conditionals.

viewer.mixedlifecycle renders textured scenes with OpenGL-first and Vulkan-first
creation, multiple GL contexts, closing/replacing the original share window,
closing the last GL host before Vulkan, and closing Vulkan before GL. It checks
shader/GPU texture survival, retained CPU textures, clipping state, toolkit time,
context restoration and rejected GL context creation. Separate missing-loader
and missing-driver processes verify repeated explicit Vulkan rejection while an
OpenGL viewer is already alive.

Verified on this Mac with MoltenVK: 67 native tests and 15 headless tests pass.
All 43 combined-backend checks pass, including a focused rerun of the new
missing-driver test after correcting its overly specific diagnostic assertion
(GLFW reports missing surface extensions on this Mac). OpenGL-only compilation
and the unified OffScreen rendering smoke test also pass. Installed headless
consumers still build without Vulkan package discovery, and binary inspection
confirms no GLFW/GL/GLEW imports in the headless viewer. No new Vulkan validation
or synchronization errors were reported. Previously documented MoltenVK and
macOS OpenGL warnings remain. No tutorial sources were changed.


## Common interactive frame execution

The OpenGL Viewer now exposes draw_frame(), run_frames(unsigned), poll_events(),
show(), hide(), request_close(), should_close() and a borrowed window() handle,
matching VulkanViewer. Both use viewer/backends/viewer_loop.h for event polling,
frame budgets and idle waits. A positive budget counts completed frames; closed,
iconified and zero-sized windows do not consume it. Bounded execution preserves
camera and visibility, including rendering explicitly hidden hosts. Zero means
run until closed. run(bool) retains its distinct meaning: show the window,
optionally fit the scene, and run until closed. An external loop can instead
poll_events() and call draw_frame() explicitly.

The OpenGL refresh callback now requests a redraw instead of presenting outside
the loop. Neither backend advances frame hooks or animation merely because
GLFW dispatches a refresh. For renderable frame attempts, animation runs before
pre_draw() in both implementations; a false result remains advisory. A callback
may pause itself, and closure during animation skips drawing. Snapshots still
do not advance interactive animation or frame hooks. OpenGL's previous fixed
animation-loop sleep is removed; real-time simulations should use elapsed time.
Idle unbounded loops wait for events with a short timeout, keeping HUD expiry
responsive without continuously rendering at full speed.

OpenGL initialization is lazy for draw_frame()/run_frames(), occurs once for
repeated runs, and selects the owning context. Camera screen dimensions are set
when the window is constructed, before application camera configuration; init()
does not reset an unchanged viewport. This fixes a first-frame projection change
found by the shared regression. Frame-rate counters are per viewer rather than
a shared static in run(). Default help, hints and logo use the existing hooks.

Input, resize, focus and refresh exceptions stay inside GLFW's C callback
boundary. The host retains the exception and requests close; draw_frame()
rethrows it, and the run methods report failure without destroying/replacing the
window. An animation close request, the final frame budget, or an event delivered
during an idle wait must not turn a callback failure into success. Ordinary frame
exceptions also report failure while leaving owned resources intact for cleanup
or application recovery. These failures never select another backend.

VulkanViewer also gains framebuffer_width(), framebuffer_height(), viewer_size()
and set_position() to match its OpenGL counterpart. viewer_size() reports logical
window units; framebuffer getters report pixels. The existing underlying camera
and input coordinate conventions are retained at this stage and still need
translation in the eventual runtime Viewer facade.

The same viewer_loop_test.cpp is compiled against each host. It verifies exact
frame budgets and hook counts, refresh behavior, animation order/pause/close,
run(false)/run(true), camera preservation, resizing, framebuffer/window getters,
snapshot color and dimensions, and retained windows after rendering failures.
It also injects input failures before a frame, from animation and from post_draw
on the final budgeted frame. Tutorials remain unchanged. The unified interactive
Viewer contract and callback forwarding are in place; GUI/effects integration
remains the next API work; this stage removed the incompatible execution-loop
contract.

Verified on this Mac with MoltenVK: 68/68 native tests, 45/45 combined-backend
tests and 15/15 headless tests pass. The final callback/close guards and portable
swapchain-retry assertions were followed by focused loop tests on both backends.
The same loop regression also builds and passes against the OpenGL-only library.
No new Vulkan validation/synchronization errors were reported, and headless
binary inspection still finds no GL/GLEW/GLFW imports. Existing platform warnings
remain as previously documented. Tutorial sources and shaders are unchanged.


## Runtime-created built-in viewers

> **Superseded (2026-10-30):** `Viewer::create`, `ViewerOptions.backend` and `Backend::Automatic` were removed. Construct `Viewer(title, window, options)` directly (D1). `ViewerBase` is retained as the declaration of the unified API (P2).

The built-in interactive viewer creation path now constructs the concrete host
directly through the common ViewerBase interface. Backend choice is exclusive
and fixed at configuration time, so ordinary clients use one scene/window API
and the configured backend class:

```cpp
#include <easy3d/viewer/viewer.h>

#ifdef EASY3D_HAS_VULKAN
auto viewer = std::make_shared<easy3d::VulkanViewer>("Easy3D Viewer", voptions);
#else
auto viewer = std::make_shared<easy3d::OpenGLViewer>("Easy3D Viewer");
#endif
if (!viewer->add_model("model.ply")) return 1;
return viewer->run();
```

Options cover logical window dimensions, visibility, resizability, samples and
validation requests. The selected host validates sample counts against its
actual support; 1 consistently means no MSAA. OpenGL cannot silently ignore
validation flags. Drawing, callback, snapshot or application errors never
trigger backend changes.
Default cameras of the concrete hosts match the original Viewer defaults:
perspective, Z up, looking
along negative X. The public-package rendering check exposed the previous native
default-camera mismatch; the host normalizes it before scene construction.
Default manuals, hints and the Easy3D logo remain those of the existing hosts.

ViewerBase covers camera and scene ownership, fitting, background, window
control, common frame execution and file snapshots. Its width()/height() and
viewer_size() use logical window units; explicit framebuffer getters use pixels.
Portable animation uses set_animation_callback(), with a ViewerBase* callback
argument. bind() likewise accepts a common callback without a Vulkan/OpenGL
viewer type. Existing typed animation_func_ and bind() entry points remain on
explicit hosts. GLFW polling still lives in the private shared runtime. No
Vulkan SDK or GLFW/OpenGL headers are required by the common interface.

The concrete host implementations under viewer/backends/{opengl,vulkan} provide
the construction entry points; no runtime backend factory remains.

The VulkanViewer demo now constructs its configured host directly and accepts
--frames, --samples and --validation. It fits its model through the common API
and reports device/validation state. The executable's existing VulkanViewer name
is retained. Bounded application tests exercise explicit Vulkan and explicit
OpenGL configurations.

This is the portable creation path for built-in viewers, not automatic backend
replacement inside existing custom subclasses. Legacy constructors, custom GL
draw()/init() hooks and the native subclass family keep their existing behavior.
The concrete host constructors are the supported creation forms. Explicit
VulkanViewer also retains its historical framebuffer
width/height and camera/input coordinates; factory clients should use the common
logical/framebuffer queries explicitly. Custom input hooks are provided by the
portable callbacks below.
Unified constructor/subclass storage and camera coordinate conventions, native capture/
picking/selection equivalents on the common interface, GUI/effects/toolkit and
Python integration remain migration work. This stage does not replace the full
public Viewer class with a backend-neutral implementation.

The viewer construction/factory tests exercise the selected backend construction
path, scene/buffer policies,
logical/framebuffer dimensions, single-sample and MSAA file output, generic
animation and key bindings, ownership and close behavior. Separate processes
force absent/invalid loaders and missing drivers, checking explicit
initialization rejection and retained validation requirements. Native-only builds
report initialization failures, and a headless build exposes the common
interface but reports that neither window host was built. The new public-package
client has no backend-specific or window-toolkit includes; CI runs it with a
display only for window-enabled packages and tests diagnostics for headless
packages. Package discovery remains independent of Vulkan SDK discovery.

Verified on this Mac with MoltenVK: focused construction/demo tests pass in both
window profiles, the OpenGL-only host smoke test passes, and clients using only
public APIs build with Vulkan package discovery disabled and render through the
selected backend. The installed headless
client builds with the same disabled SDK discovery. No new
Vulkan validation/synchronization errors were reported; previously documented
platform warnings remain. Headless libraries still import no GL/GLEW/GLFW calls,
and there is no mandatory Vulkan loader dependency. Tutorials are unchanged.

The new shared base changes the interactive classes' C++ layout/vtables; rebuild
downstream clients on this experimental branch. Existing source constructors and
subclass hooks are retained, rather than treating this as binary compatibility.


## Portable viewer input and frame hooks

Both hosts feed one shared router in ViewerBase (`handle_cursor_pos`,
`handle_mouse_button`, `handle_scroll`, `handle_key`, `handle_character`,
`handle_drop`, `handle_focus`); the GLFW callbacks only translate raw events.
Customization uses the virtual event and frame hooks instead: `ViewerBase`
declares `mouse_press_event`, `mouse_release_event`, `mouse_drag_event`,
`mouse_free_move_event`, `mouse_scroll_event`, `key_press_event`,
`key_release_event`, `char_input_event`, `drop_event` and `focus_event`, and
`Viewer` declares `pre_draw`, `post_draw` and `post_resize`. The former
`ViewerCallbacks` struct and `set_callbacks()` were removed in batch 55: they
duplicated these hooks, while virtual overrides compose through `Base::` calls
and subclasses already existed.

```cpp
struct MyViewer : easy3d::Viewer {
    using Viewer::Viewer;
    bool key_press_event(int key, int modifiers) override {
        if (key == KEY_Q && modifiers == 0) { request_close(); return true; }
        return Viewer::key_press_event(key, modifiers); // bindings, shortcuts, camera
    }
    void pre_draw() override { /* per-frame state before rendering */ }
};
```

Returning true consumes the event and skips the built-in controls; the default
implementations provide dragging/zoom/keys, picking and model loading, so a
subclass calls the base hook to extend them. Shortcuts remain the non-subclass
route: `bind_shortcut(func, model, key, modifier)` targets a model, and the
model-free `bind_shortcut(action, key, modifier)` overload takes
`std::function<bool(Viewer*)>`; both run before the built-in shortcuts.
`unbind_shortcut(key, modifier)` removes one shortcut and restores its built-in
handling; `unbind_shortcut(model)` removes every shortcut that carries that
model. The model pointers are borrowed, so `delete_model()` and `clear_scene()`
call `unbind_shortcut(model)` automatically — a deleted model can no longer
reach a bound function. Model-free actions are kept, and a model captured
inside a lambda is not tracked.

The router records the held button before invoking a press hook, so a subclass
that consumes a press must also consume its drags. Consuming the release of a
held gesture ends it without applying the built-in action (for example a region
zoom). Focus loss resets the tracked button, key, latched modifiers and
fractional scrolling, then cancels the in-flight camera/clipping-plane gesture,
on both hosts.

Common mouse positions and deltas are integer logical window coordinates with
an upper-left origin, including on HiDPI displays. Modifier lookup is shared in
the GLFW backend; drags keep the modifiers latched at press, so pressing a
modifier mid-gesture cannot switch the interaction mode. Cursor positions
outside the window still reach the free-move/drag hooks (subclasses can clear
hover state there); an unconsumed drag outside the window then pins the cursor
to the window edge so the gesture cannot run away. One shared double
accumulator carries fractional wheel deltas, so trackpad movement is not lost
by truncating each individual event.

`Viewer::notify_resize()` queries the logical and framebuffer sizes, records
them and calls `post_resize(w, h)` with logical dimensions after the host
camera/viewport state has been updated. Repeated window/framebuffer events for
the same tuple are coalesced. OpenGL listens for framebuffer changes as well as
window-size changes, and avoids resetting an unchanged camera viewport.

pre_draw runs after animation and before scene encoding; post_draw runs after a
completed frame. Vulkan swapchain retries may require more pre_draw attempts
than completed frames. Snapshots do not run these hooks or animation; the host
is initialized once before a snapshot without invoking frame hooks.

Each GLFW trampoline is the single exception boundary. An escaping hook
exception stays inside GLFW's C boundary, requests close and is reported at the
frame boundary; frame-hook exceptions propagate through the existing frame/run
error contract. Neither causes backend changes.

The shared `vulkan.events`/`opengl.events` test drives the host callbacks and
checks rendered pre_draw updates, frame counts/state, snapshot isolation and
initial depth, logical coordinates/deltas, key consumption, builtin and
model-bound/model-free actions, shortcut unbinding and model-pruned commands,
Unicode, default controls after consumed gestures, focus cleanup, fractional
scroll, consumed/default file drops, logical/framebuffer resize coalescing and
exceptions. The SDK-independent
package client overrides the frame hooks too. Tutorial sources and shaders
remain unchanged. Unified Viewer constructors/subclass storage, camera
projection/input helpers, common capture/picking/selection, GUI
effects/toolkits and Python remain future migration work.

## Portable camera coordinates and surface queries

Factory-created ViewerBase instances now expose project_point(),
unproject_point() and point_under_pixel() through the same public API on both
backends. Projection uses continuous logical window coordinates with a top-left
origin and normalized depth in [0,1]. Finite coordinates outside the frustum
can be converted; invalid homogeneous coordinates and singular inverse matrices
report invalid_argument.

```cpp
bool found = false;
const auto world = viewer->point_under_pixel(mouse_x, mouse_y, found);
if (found) {
    const auto window = viewer->project_point(world);
    const auto restored = viewer->unproject_point(window);
}
```

The integer query coordinates use the same logical units as portable mouse
callbacks. Each maps to its containing framebuffer pixel, and the returned world
point represents that pixel's center. This preserves HiDPI accuracy without
rounding through logical pixels. Queries synchronously render current scene
geometry at one sample, independently of window MSAA, then unproject its depth
using the exact live camera matrices. Analytic sphere surface depth is retained.
Background and outside-window coordinates return found=false. Geometry and
visibility updates are reflected immediately, even before the first frame.

Queries exclude HUD geometry and clipping-plane guides, while retaining scene
clipping. They do not run animation, frame callbacks or custom Viewer::draw()
hooks, alter live camera matrices, or advance the frame loop. OpenGL uses a
scoped depth framebuffer and restores the previous context, framebuffer,
viewport, pipeline, texture/buffer bindings and pixel-pack state. Vulkan uses
its existing center-sample scene ID/depth pass. These are full-scene synchronous
queries; caching or batched queries can be added separately if interaction needs
lower readback cost. Existing explicit Viewer/VulkanViewer subclass methods keep
their legacy coordinate behavior; the logical-coordinate contract applies to
ViewerBase, including factory results and portable callback arguments.

The OpenGL regression exposed a cached-shader assumption that uniform buffers
would remain bound after program creation. ShaderProgram now restores its shared
uniform-block bindings on bind(), including after scoped queries and across
shared contexts. Shader sources, tutorial algorithms and backend selection are
unchanged. Rebuild downstream binaries after the public class changes on this
experimental branch.

The common regression covers perspective/orthographic round trips, invalid
coordinates and singular matrices, custom camera matrices, initial overlapping
surface depth, samples 1 and 4, HiDPI pixel centers, visibility and fresh geometry,
sphere depth, HUD/plane-guide exclusion, resize, frame-hook isolation, subsequent
rendering and OpenGL state/context restoration. The SDK-independent package
client also queries a surface before its first frame. Common source IDs,
capture/selection results, unified Viewer constructor/subclass storage, GUI
integration and Python bindings remain migration work.

Verified on this Mac with MoltenVK: 75/75 native tests, 56/56 combined-backend
tests and 16/16 headless tests pass. The final query regression additionally
passes against the OpenGL-only library. SDK-independent public clients build
and run through Vulkan and the OpenGL-only library, plus the installed headless
package. Headless viewer/renderer binaries import no GL/GLEW/GLFW calls. No new
Vulkan validation/synchronization errors were reported; the previously noted
MoltenVK format/blending warning remains.


## Concrete viewer implementation consolidation

> **Superseded (2026-10-30):** the `viewer/backends/<api>/` layout and the creation adapters were replaced by the root-level `opengl_*` and `vulkan_*` files.

Concrete host implementations now live in matching backend files:

- `viewer/backends/opengl/viewer.cpp`: OpenGL Viewer implementation, creation
  adapter and scene-depth query.
- `viewer/backends/vulkan/viewer.cpp`: VulkanViewer implementation and creation
  adapter.
- `viewer/backends/vulkan/offscreen.cpp`: VulkanOffScreen implementation and its
  adapter for the shared OffScreen class, corresponding to the existing OpenGL
  offscreen adapter.
- `viewer/backends/opengl/snapshot.cpp` and `multi_viewer.cpp`: existing OpenGL
  snapshot and multi-view implementations, retaining their counterpart filenames.

Shared OffScreen, ViewerBase, callback and input APIs remain in the viewer
module; GLFW lifecycle/frame helpers remain in the shared backend infrastructure.
CMake compiles each implementation once and retains the same public library,
headers and dependencies in combined, Vulkan-only, headless and OpenGL-only
builds. Concrete method bodies retain their existing logic; the standalone snapshot
and multi-view files are byte-identical relocations. This isolates host code in
preparation for unifying Viewer constructor/subclass storage. It does not yet
replace the public Viewer/VulkanViewer class families.

Tutorials, public headers and rendering algorithms are unchanged by this
consolidation. No additional tutorial-specific operations were added to the
shared viewer API.

Verified on this Mac with MoltenVK: 75/75 native-window tests, 56/56
combined-backend tests and 16/16 headless tests pass. The OpenGL-only viewer
build and existing query regression pass. SDK-independent public clients run
through Vulkan and the OpenGL-only build, and the installed headless package.
The headless viewer/renderer binaries have no GL/GLEW/GLFW imports. Previously
documented platform warnings remain; no new validation errors were reported.


## Step 1: exclusive backend configuration and explicit classes

> **Superseded (2026-10-30):** `Easy3D_RENDERER_BACKEND` and the legacy-switch migration were replaced by the single `Easy3D_ENABLE_VULKAN` option; the headless configuration was dropped.

Implemented the first confirmed step. Configure separate build directories:

```sh
cmake -S . -B build-vulkan -DEasy3D_ENABLE_VULKAN=ON
cmake -S . -B build-opengl -DEasy3D_ENABLE_VULKAN=OFF
```

A build contains exactly one backend. A fresh OpenGL configuration succeeds with
Vulkan SDK discovery disabled.

The concrete OpenGL classes are now `OpenGLViewer`, `OpenGLMultiViewer` and
`OpenGLOffScreen` in their requested root-level header/source pairs. OpenGL
snapshots are folded into `opengl_viewer.cpp`. Vulkan viewer/offscreen source
files are back in `vulkan_viewer.cpp` and `vulkan_offscreen.cpp`. Explicit
implementation files initially included their explicit class headers and renderer
friendship used `OpenGLViewer`; the follow-up below supersedes both choices.
Original default titles, manuals and hints are retained.

`OpenGLOffScreen` owns the actual hidden OpenGL context through OpenGLViewer;
it is not a renamed runtime-dispatch facade. Its operations preserve pixel-sized
output, validate file-render requests and activate its own context when needed.
The existing OffScreen facade temporarily reaches it through its existing
adapter; that adapter is reduced and scheduled for deletion in step 4.

Current compatibility and remaining alignment inventory:

| Class/API | Current state and next work |
| --- | --- |
| `OpenGLViewer` | Original title/sample/GL-version/fullscreen/resizable/depth/stencil/size constructor retained. Camera, scene vectors, model index and manual/hint remain subclass-accessible as before. |
| `VulkanViewer` | Constructor `(title, width, height, samples, full_screen, visible, resizable, VulkanOptions)`. Scene/camera storage remains in VulkanOffScreen's private implementation; alignment belongs to step 2. |
| `OpenGLMultiViewer` | Original rows/columns/title constructor, assignments, division visibility, shared camera and snapshots retained. |
| `VulkanMultiViewer` | Not yet implemented; step 3. There is no placeholder alias claiming multi-view support. |
| Explicit offscreen classes | OpenGLOffScreen(width, height) and VulkanOffScreen(width, height, DeviceOptions) work directly; option/API alignment continues in step 2. |
| Alias headers | Viewer selects the configured family; multi_viewer.h retains the OpenGL compatibility alias. Full three-alias aggregation awaits step 3 and OffScreen facade removal. |
| Subclass hooks/coordinates | OpenGL init/draw/cleanup hooks and logical dimensions, versus native hooks/framebuffer dimensions, still need step-2 alignment. |
| Runtime facades | ViewerBase/factories, preference options and the existing OffScreen facade are still transitional. The build cannot contain both backends; facade deletion is step 4, not claimed complete here. |

Tutorials now obtain their transitional Viewer alias from the public
Viewer selector. Per-target Vulkan overrides are removed, and an OpenGL viewer
include rejects a conflicting legacy tutorial override. Tutorial algorithms and
headers are otherwise unchanged. VulkanMultiViewer and new general scanning APIs
are not part of this step.

Renderer tests can now be requested for either backend with
`Easy3D_BUILD_RENDERER_TESTS`. Existing OpenGL regressions run without compiling
Vulkan; mixed-backend lifecycle/parity targets are no longer configured. Relevant
OpenGL material/texture, input, depth, line and cloud-tutorial coverage remains in
the OpenGL suite, alongside the native Vulkan coverage. A focused explicit-class
regression checks offscreen MSAA/resize, surviving shared contexts, aliases and
two-cell multi-view rendering without duplicating model ownership. CI now uses
separate Vulkan/headless/OpenGL matrix entries; CI itself has not been run here.

Verified on this Mac: 75/75 Vulkan-window tests on MoltenVK with validation,
16/16 Vulkan-headless tests and 8/8 OpenGL tests pass. Configuration checks reject
both/neither backends, invalid choices and conflicting legacy switches. Binary
inspection finds no GL/GLEW imports in Vulkan-only libraries, no GL/GLEW/GLFW
imports in headless libraries, and no Vulkan imports in OpenGL-only libraries. Downstream clients must rebuild
after the OpenGL class rename; the short Viewer/MultiViewer names remain aliases.

Public package clients also configure/build with Vulkan SDK discovery disabled
and render through each selected window backend. The OpenGL offscreen consumer
passes through the transitional facade to the recovered OpenGLOffScreen, and the
installed headless viewer client reports that no window host was built. The
previously documented platform warnings remain; no new validation errors were
reported. Full constructor/hook unification and runtime-facade removal are not
claimed by these checks.

## Step 2 follow-up: selected viewer friendship and common includes (2026-10-30)

- Renderer friendships now name `Viewer` using the C++ alias-compatible spelling
  `friend Viewer;`. Selected forward declarations keep renderer headers independent
  of window-host implementation and preserve headless builds.
- Tutorial helpers and regression/package consumers now include
  `easy3d/viewer/viewer.h`. Concrete implementation source includes were changed
  too, but concurrent workspace edits restored their explicit headers; those edits
  were preserved. Finishing those source includes remains pending. Concrete headers
  keep direct base-class includes to make inheritance independent of selector order.
- The selector exposes all currently implemented classes in the selected family.
  It is installed in headless Vulkan builds too, exposing `VulkanOffScreen` without
  requiring GLFW or the window host. Interactive `Viewer` remains available only
  when the window host is enabled. VulkanMultiViewer and the final OffScreen alias
  still await steps 3 and 4; the runtime OffScreen facade is not renamed here.
- Constructor, lifecycle-hook and protected-state alignment remains the next
  step-2 work. This change adds no new viewer functions or implementation files.

Verification: all three backend configurations built, all 16 headless Vulkan tests
and all 8 OpenGL tests passed. The windowed MoltenVK suite passed 74/75 on its
first run; `vulkan.crosssection` reported `guide/MSAA changed picking depth` and
passed when rerun alone. This intermittent failure remains to be investigated;
the suite is not claimed consistently green. The installed headless consumer
also rebuilt with SDK discovery disabled and the common selector include.

## Direct offscreen aliases and obsolete-header removal (2026-10-30)

Removed `easy3d/viewer/offscreen.h/.cpp` and `multi_viewer.h`. Consumers now include
`viewer.h`, with `OffScreen` selecting the concrete configured implementation and
`MultiViewer` selecting OpenGLMultiViewer in OpenGL builds. VulkanMultiViewer is
still pending; there is no macro exposing an unimplemented class/header. OffScreen
is available in Vulkan builds with the window host disabled.

Removed the private offscreen interface, both adapter factories, runtime preference
options and fallback behavior. Python OffScreen construction now takes width and
height directly. Its obsolete backend-selection/fallback bindings are removed;
the `Backend` enum remains for backend-qualified internal tests. The old
mixed-backend lifecycle test was removed because combined builds are no
longer supported; separate backend lifetime tests remain.

VulkanOffScreen now owns the same initial camera setup formerly supplied by the
facade and used by OpenGLOffScreen. The picking fixture explicitly positions its
eye after choosing a different orthographic viewing direction, instead of relying
on the previous native default camera position. The common offscreen regression
now runs in both builds and checks material/background output, file dimensions,
resize, ownership, MSAA and transparency. Remaining step 2 constructor/subclass
alignment and step 3 VulkanMultiViewer are not claimed complete.

Validation for this step:
- OpenGL-only and Vulkan-only windowed/headless builds passed; FigureMaker and the
  configured Vulkan tutorials built. OpenGL regressions passed 9/9, including the
  new direct OffScreen test.
- Headless MoltenVK passed 12/13 initially; after fixing the explicit picking
  camera setup, the remaining picking test passed in isolation.
- Windowed MoltenVK passed 71/72; `vulkan.pickerviewer` reported a right-click
  selection-state mismatch, then passed in isolation. This intermittent desktop
  test failure remains unresolved; it is not counted as a clean full-suite run.
- Both OpenGL and Vulkan offscreen Python binding translation units passed C++11
  compilation checks. A full Python extension build/runtime was not performed.
- The installed headless consumer rebuilt without SDK discovery and rendered
  successfully using `OffScreen` through `viewer.h`; the OpenGL package consumer
  also rebuilt. The install manifest no longer lists the removed public headers.

## U1b: unified Viewer and OffScreen (2026-11-04)

`Viewer` now declares the common public API once, followed by the common subclass
state and the two backend implementation branches, with P2's mandatory comments.
OpenGL code is retained in `viewer.cpp`'s `#else` branch. The Vulkan window and
scene implementations are folded into that same file; GPU/cache state stays
private, and the common protected scene members are the sole scene owners.
`OffScreen` has protected inheritance in both builds and exposes its scene API.
Its Vulkan constructor initializes only a device and render target; `visible=false`
on a windowed Viewer remains a separate, hidden-window behavior.

Both Viewer implementations now report logical window dimensions from `width()`/
`height()` and framebuffer pixels from the explicit framebuffer accessors; OffScreen
sizes remain output pixels. Existing Vulkan tutorial branches and pixel-based tests
use explicit framebuffer extents, preserving picking, GPU lasso, image/text/depth
insets and snapshot dimensions on Retina displays. `post_resize` reports logical
window units. A shared subclass regression checks that protected scene storage is
the public/rendered scene. The offscreen regression checks protected inheritance,
window-HUD exclusion and rendering after another offscreen instance is destroyed.

The OpenGL options default arguments now use `OpenGLOptions()` rather than `{}`:
AppleClang rejects copy-list initialization through its explicit constructor.
No new viewer source/header/helper files or backend-selection flags were added.
`MultiViewer`, picker/effect parity, removal of tutorial backend conditionals and
restoration of `snapshot.cpp` remain later work.

The installed consumer now constructs the shared Viewer signature directly and
uses the ViewerBase query contract; its obsolete dependency on `test_window.h`
and removed options-style constructor is gone. OffScreen Python bindings use
lambdas for inherited members: pybind11 cannot convert member pointers through
protected inheritance. No extra public forwarding API is added for the binding.

Package verification also found a platform MSAA difference: GLFW's one-sample
OpenGL hint creates a 2x context on this Mac. A one-sample window or file-render
request now maps to OpenGL's zero-sample request, and the public sample count
reports one for no MSAA, matching Vulkan. Invalid constructor dimensions/sample
counts are rejected before native window creation in either backend.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:
- Both backend builds completed with their configured tutorials enabled. The full
  MoltenVK suite passed 69/69; the OpenGL suite passed 9/9 after the one-sample fix.
- The first Vulkan run passed 68/69: the real-camera synthetic hover was overwritten
  by native cursor events during the test's following event poll. The fixture now
  draws the injected event before polling; the isolated retry and final full suite
  passed. The tutorial/event implementation was not changed for that test fix.
- After eliminating the redundant inherited `present` and current-model-index
  helpers and simplifying snapshot dispatch, focused Vulkan regressions passed 4/4
  and OpenGL regressions passed 3/3.
- Installed OpenGL and Vulkan packages were configured with SDK discovery disabled.
  Both viewer/offscreen consumers ran successfully; the Vulkan-specific capture
  consumer also passed (1301 scene pixels). Its triangle now faces the documented
  default camera, which is aligned between both Viewer implementations.
- Both OpenGL and Vulkan OffScreen Python binding translation units passed C++11
  compilation checks. A full Python extension build/runtime remains U4/W10 work.
- Install manifests contain no retired counterpart host headers. `git diff --check`
  passed. The previously recorded Linux/software-renderer failures are not claimed
  fixed by these Mac results.

This completes the U1b structural merge. The legacy concrete surface-query and
native mouse-hook coordinate conventions are preserved; ViewerBase's portable
queries use logical coordinates. Their remaining semantic alignment, effect/picker
parity and removal of tutorial backend branches remain U5/W10 work. The next
implementation step is U2's Vulkan MultiViewer and restoration of snapshot.cpp.


### 2026-11-04 — U2: shared MultiViewer and snapshot source layout

`MultiViewer` now implements both backends in `multi_viewer.h/.cpp`, retaining
`public Viewer` inheritance, the original assignment API and one shared camera.
Tutorial 205 and FigureMaker are enabled in both configurations; their application
sources are unchanged. File snapshot implementations are restored to `snapshot.cpp`.
No runtime backend selector or new backend option was introduced.

Vulkan draw commands carry a framebuffer viewport/scissor. Every cell uses its own
projection and picking source mapping while sharing cached geometry, including the
GPU point resource. Analytic sphere/surfel and cylinder/cone reconstruction subtracts
the viewport origin and uses cell dimensions, preserving impostor depth under MSAA.
Integer cell boundaries cover odd and HiDPI extents without gaps. Target dimensions
remain separate from camera cell dimensions. Camera interaction uses the pressed
cell's origin; projection uses that active cell, and unprojection resolves its cell
from canvas coordinates. Custom projection and view matrices are retained.

Snapshots compose the assigned scenes and dividers, without global viewer HUD,
at scaled resolution with expand/crop and transparent output. Camera matrices and
OpenGL context/framebuffer/viewport state are restored. OpenGL snapshots use a
composed FBO and therefore remain subject to device framebuffer size limits rather
than providing unlimited tiled output. Transparent MSAA edge colors are converted
to straight alpha. Deleting models/drawables removes borrowed cell assignments.

The shared `multi_viewer_test.cpp` exercises odd-sized grids, model/drawable
assignment, visibility, resizing, coordinate conversion, custom matrices, depth,
input, scaled/transparent snapshots, ownership and FigureMaker's original virtual
file-add/delete flow. Vulkan checks also cover 1x/4x samples, picking IDs, viewport
scissoring, divider exclusion from depth/picking and one point upload across cells.
The original Tutorial 205 is included in the bounded tutorial smoke tests.

Python's MultiViewer trampoline now matches the shared draw/snapshot signatures;
syntax checks pass in both configurations. This is not a complete Python extension
build; full Python rendering remains U4/W10. Installed-package consumers now also
exercise MultiViewer through the public header without Vulkan SDK includes.

Next: U3, classify existing renderer/GUI effects and pickers under P3 and retain
same-file backend branches. Do not add placeholder public APIs solely to make a
counterpart appear to exist. U4–U6 and W10 remain open.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Full Vulkan build and final CTest run: **71/71 passed** (58 desktop tests).
- Full OpenGL build and final CTest run: **10/10 passed**.
- Both installed packages build and run the public Viewer/MultiViewer and OffScreen
  consumers with Vulkan package discovery disabled in the consumer configuration;
  the Vulkan package's additional native consumer also passes.
- Python MultiViewer binding syntax checks pass for both backend definitions.
- An earlier full Vulkan run passed 69/71: manipulation input and sphere-window
  presentation failed once; both passed isolated retries and the final full run.
  The pre-existing MoltenVK integer-attachment blending diagnostic still appears;
  this step does not claim a warning-free validation log or resolve that diagnostic.

Linux/Xvfb was not tested in this step. U6 must refresh the historical main-branch
divergence counts and move bounded tutorial test registration out of tutorial CMake.


### 2026-11-04 — U3: classes without Vulkan counterparts

The existing files now use P3's `#ifdef EASY3D_HAS_VULKAN` / `#else` layout.
OpenGL implementation bodies are preserved; the Vulkan branch has no class or
implementation where no counterpart exists. There are no substitute classes,
aliases, backend-specific host filenames or new selection macros.

| Existing classes/files | OpenGL | Vulkan |
| --- | --- | --- |
| `AmbientOcclusion` | Depth-only horizon-based GTAO fragment pass and normal-aware blur; a standalone `generate()` still draws the models into the projection buffer (batches 24, 78) | Single-sample depth+ID prepass, GTAO and denoise compute dispatches, AO-texture composite overlay; `begin()/end()` publishes camera-keyed radius/bias/intensity/projection (batches 15, 24, 78) |
| `EyeDomeLighting` | Original implementation | Depth-based multiplicative overlay; camera-keyed near/far/scene size (batch 14) |
| `Shadow`, `SoftShadow` | Original implementations | Depth-only light-space shadow map plus a PCSS full-screen overlay; `begin()/end()` publishes camera-keyed surfaces and frame parameters (batch 16) |
| `Transparency`, `AverageColorBlending`, `DualDepthPeeling` | Original implementations | Shared camera-keyed scene pass: both subclasses draw straight-alpha triangles sorted far-to-near per drawable and per triangle (batch 18); true accumulation/peeling pending |
| `Picker`, `ModelPicker`, `PointCloudPicker`, `SurfaceMeshPicker` | Original implementations | No counterpart yet |
| Tutorial 202 `ViewerImGui` (`viewer.h/.cpp`) | Original implementation | No counterpart yet |

Effect headers/sources are listed once for both configurations in renderer CMake.
The original `gui` target and its picker files are built, installed and exported in
both builds. In Vulkan it currently contains no picker symbols; finding the `gui`
component does not imply picker capability. Its headers can be included without
OpenGL headers/dependencies. Existing native viewer picking and GPU point-selection
operations remain available in their current Vulkan branch, as decided on Nov 1;
they are not exact counterparts of the camera-only legacy picker classes.

Low-level OpenGL helpers and dependency discovery remain backend-specific. Bundled
third-party ImGui remains unmodified and only builds with its existing OpenGL
backend. At the time of this audit, Tutorial 202 and effect tutorials 501–503 and 505
remained gated in Vulkan; supplementing their rendering behavior belonged to W10.
Their absence was explicit, rather than represented by no-op APIs. (Superseded for
Tutorials 202/505 by batches 14 and U5d, for Tutorial 501 by batch 15, and for
Tutorials 502/503 by batch 16; no effect tutorial remains gated.)

The installed public-header consumer now requests/links `easy3d::gui` and includes
all effect and picker headers in both configurations. This checks header installation,
component export and dependency isolation with Vulkan discovery disabled in the
consumer build. The Vulkan Tutorial 202 source also passes a standalone syntax check
without ImGui/OpenGL include paths. No new source files were introduced.

Next is U4: audit Python binding sources and package/CI consumers against the final
class names, signatures and backend availability. Keep unavailable features explicit
and retain the original binding files; do not add placeholders to expose missing APIs.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Complete Vulkan and OpenGL builds passed, including original OpenGL ImGui/effect tutorials.
- Vulkan CTest: **71/71 passed**; OpenGL CTest: **10/10 passed**.
- Both installed packages' Viewer/MultiViewer and OffScreen consumers built and ran;
  the additional Vulkan consumer also passed. Consumers request `gui` and disable
  Vulkan package discovery.
- Vulkan GUI has no picker symbols; renderer/GUI dynamic dependencies contain no
  OpenGL/GLEW dependency. OpenGL GUI retains its original picker symbols.
- OpenGL contents in all 23 guarded headers/sources match their pre-U3 contents
  after removing the added backend guards (ignoring trailing newlines).
- Standalone Vulkan syntax check of Tutorial 202's guarded viewer source passed.

No Linux/Xvfb or full Python-extension validation was performed in U3. The existing
MoltenVK integer-attachment blending diagnostic remains outside this structural step.


### 2026-11-04 — U4: complete Python viewer builds and rendering

The original binding files now compile the complete `PyEasy3D` extension with
Vulkan or OpenGL. `Viewer` and `MultiViewer` use the common constructor order and
unsigned dimensions/sample count at that stage (superseded by the later signed-int
constructor revision), defaulting to one sample. Width/height, visibility
and resizability can be passed by keyword; the historical positional OpenGL
version/depth constructor arguments are removed, matching D1. Backend-specific
options remain at their C++ defaults in these Python constructors.

Viewer's draw trampoline returns `bool`, file snapshots dispatch to Python overrides,
and the low-level OpenGL callback-event trampolines stay in the OpenGL branch.
`models()`/`drawables()` bind the actual shared scene vectors, and added
models/drawables return the same shared resources, retaining Python references safely
after scene removal. Generated drawable copy constructors
and assignment bindings were removed because their C++ classes are non-copyable;
these caused full-extension compilation to fail in both configurations. No C++ viewer
API or new backend selector was introduced.

Python now exposes the existing `run_frames`, `samples`, `fit_screen`,
`project_point` and `unproject_point` methods. The output-reference form of
`point_under_pixel` is represented as `(point, found)` instead of a Python boolean
argument that could never receive the C++ output. Both viewers use the shared fresh
scene query with logical window coordinates, including per-cell reconstruction.
Python query overrides likewise return `(point, found)`.

The new `tests/python/rendering.py` imports the deployed package, renders a known
red triangle through Viewer, MultiViewer and OffScreen, and checks image dimensions
and pixel colors. It exercises per-cell assignment/picking, shared scene identity,
projection round trips, frame callbacks, bool draw overrides, C++ virtual dispatch
to Python's snapshot override, layout access and scene cleanup. No NumPy,
Pillow or backend-specific Python code is required by the test. `python.rendering`
is registered with the desktop CTest label when renderer tests are enabled.

The existing Vulkan/OpenGL CI matrix now builds Python in both configurations,
installs Python development headers and patchelf, and runs the packaged test under
its existing Xvfb desktop step. The installed C++ package consumer already checks
Viewer/MultiViewer/OffScreen and the GUI component with Vulkan discovery disabled;
U4's source audit found no retired host class names or alternate backend selectors
in the active bindings, package configuration or workflows. Python build instructions
now document only `Easy3D_ENABLE_VULKAN` and the shared API.

This does not implement legacy effects, toolkit hosts or every Python tutorial path.
Linux/Windows workflow execution, wheel portability and additional API coverage remain
validation work; macOS build/import/render results do not establish those outcomes.
Next: U5, reduce tutorial/application backend conditionals using the existing shared
APIs, keeping original code and avoiding tutorial-only core abstractions.

Validation on this Mac (Apple M4 Pro, Python 3.12, MoltenVK), 2026-11-04:

- Complete Vulkan and OpenGL Python extensions built and deployed successfully.
- Final complete suites with Python enabled: **72/72 Vulkan**, **11/11 OpenGL**.
- The same packaged Python regression passes in both builds, including retaining
  file-loaded models after scene removal and OffScreen deletion.
- An earlier Vulkan full run passed 70/72: the manipulation guide/depth assertion
  failed once and passed an isolated retry; the new Python lifetime assertion exposed
  the borrowed-model issue before its rebuilt shared-ownership binding was deployed.
  The ownership regression passes with the fix, and the final full run passes both.
- Workflow YAML parses locally. The updated GitHub Actions jobs were not executed
  from this session. Package/wheel validation on Linux/Windows is not claimed.
- The deployed Vulkan extension links the expected Easy3D libraries without an
  OpenGL dependency. The pre-existing MoltenVK integer-attachment diagnostic remains.

All work stayed on `Easy3D-Vulkan`; no commit or publication was made.


### 2026-11-04 — U5a: remove already-unnecessary tutorial branches

This batch changes tutorial sources only, with no new viewer/renderer methods,
files, selectors or CMake gates. It removes 21 backend conditionals (70 → 49,
counting `#if`/`#ifdef` directives naming either backend macro in tutorial C++
headers/sources). Duplicate constructor declarations/definitions use the original
OpenGL spelling wherever the two branches were equivalent apart from whitespace.

- Tutorial 301 uploads standalone drawable data through the original API before
  adding it to the viewer. Explicit Vulkan `enable_cpu_buffers()` calls are removed:
  Drawable's existing constructor already chooses the configured storage backend.
- Tutorials 307 and 308 have one constructor path, with no backend conditionals
  anywhere in their headers/sources. Their clipping-plane controls, OBJ loading and
  rendering behavior are retained.
- Tutorial 603 uses `viewer.width()`/`viewer.height()` for its 2D coordinate domain,
  as in the original tutorial, on both backends. The framebuffer/DPI calculation
  was redundant with the native viewer's logical size. Existing adjustable line
  widths and screen hints remain.
- Tutorial 402 declares one `add_model(file, create_drawables, fit_scene)` override
  (`fit_scene` became a defaulted parameter in batch 50),
  matching Viewer for both builds. OpenGL's old one-argument overload hid the base
  virtual file loader. The shared implementation forwards the flags and enables
  edges only when an edges drawable exists, so suppressing default drawables does
  not dereference a null drawable.
- Constructor branches are also removed from Tutorials 206, 207, 306, 309, 401,
  403, 405 and 506. Their actual backend-specific implementations remain intact.

Four more tutorials (301, 307, 308, 603) now contain no backend conditionals.
The tutorial-specific selector remains in 11 tutorials; it was not replaced with
`EASY3D_HAS_VULKAN` to disguise the missing shared API work. Tutorial 202's empty
Vulkan class branch remains the intentional U3/P3 classification, not an implemented
ImGui counterpart. Tutorials 202 and 501–505 remain gated for Vulkan.

U5 is not complete. Next batches must address the real renderer/picker contracts
behind camera-path/real-camera, image/text, selection/manipulation, scanner and depth
examples, preserving original tutorial logic. Keep shared GPU point resources for
selection and avoid adding core APIs solely to rewrite Tutorial 404. U6's source/diff
and smoke-test-registration audit remains pending.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Complete Vulkan and OpenGL builds passed, including the affected tutorials.
- Complete suites with Python enabled: **72/72 Vulkan**, **11/11 OpenGL**.
- Existing coverage includes original bounded tutorial runs, 2D line width/HiDPI
  behavior, clipping-plane interaction, OBJ materials, model/face picking, camera
  paths and the deployed Python package. No new test-only tutorial abstractions
  were needed for this source cleanup.
- `git diff --check` passed. No Linux/Windows execution was performed in U5a;
  the pre-existing MoltenVK integer-attachment diagnostic remains unchanged.

Changes remain local on `Easy3D-Vulkan`; U5's remaining 11 tutorial branches and
U6/W10 work are still open.


### 2026-11-04 — U6a/U5b: shared tutorial tests and collision controller

The remaining U5 branches depend on real renderer/picker contracts. This batch
advances the independent U6 build cleanup without inventing a tutorial-only Viewer
API or replacing the tutorial selector with a differently named conditional.

Bounded tutorial targets and CTest registration have moved from
`tutorials/CMakeLists.txt` into the existing
`tests/native_tutorials/test_sources.cmake`, included by the root test condition.
No files or cache options were added. Generated copies and test output live under
`BUILD/tests/native_tutorials`; interactive tutorial sources still construct their
original visible windows, and only the generated entry point stops after three
frames. The driver uses shared `Viewer::validation_errors()`.

The same 29 supported scenes now run as `vulkan.tutorialNNN` or
`opengl.tutorialNNN`. Tests no longer depend on `Easy3D_BUILD_TUTORIALS`: the existing
CI matrix, which disables interactive tutorial targets, now also builds/runs those
scenes. `Easy3D_BUILD_RENDERER_TESTS` enables them for either backend;
`Easy3D_BUILD_VULKAN_TESTS` also enables them in a Vulkan build, as before. The
native-only capability gates for ImGui/effects are retained and no missing scene
is substituted by a no-op implementation.

The harness links the GUI component explicitly for the legacy picker scenes.
Because U3 builds this component in both configurations, the obsolete target-existence dependency guards are removed from Tutorials 401–403, 405 and 406.
Those five CMake files now match local `main` exactly.

CTest inventory comparison preserves every pre-existing Vulkan test name, command,
label and timeout (72 total). OpenGL retains all 11 previous tests and gains 29
bounded scenes (40 total). Fresh configurations with interactive tutorials OFF
produce those same inventories and contain smoke targets but no interactive
Tutorial 201 target. Separate test-disabled configurations check the negative gate.
The OFF configurations are configuration/inventory checks; full builds and runtime
checks use the existing two working build trees.

The current file inventory against the exact local main commit is recorded in
Current status above. U6's detailed responsibility audit and U5's 10 remaining
conditional tutorials are still open. Next, review renderer constructor/helper
placement and the remaining shared renderer/picker APIs; retain D3's explicit
ViewerBase/input/callback decisions.

The expanded OpenGL smoke suite exposed a crash in Tutorial 406's legacy path:
the detached `Timer` callback mutated mesh transforms/face colors concurrently with
rendering and could outlive scene teardown (`Timer::stop()` does not join it).
The existing Vulkan controller already uses backend-neutral Viewer animation,
50 ms throttling, shared mesh ownership checks and explicit collider/drag retirement.
That implementation now serves both builds; the timer branch and all Tutorial 406
backend conditionals are removed. No new controller helper or core Viewer API was
introduced. Collision detection, highlighting, pause/resume and Alt-drag behavior
remain in the tutorial's existing functions. This also makes model removal stop
animation safely in OpenGL. U5 remains open for 10 tutorials.

The first expanded OpenGL full run passed 39/40 and aborted in Tutorial 406. With
the shared frame-driven controller, that smoke test passes 10 consecutive startup,
three-frame and teardown runs. The existing Vulkan collision interaction/lifetime
regression continues to exercise the retained implementation.

Final validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Both complete builds passed; final suites: **72/72 Vulkan**, **40/40 OpenGL**
  with Python enabled. All 29 bounded tutorial scenes pass in both configurations.
- OpenGL Tutorial 406 passes ten repeated bounded startup/teardown runs after
  sharing the frame-driven controller. The first 39/40 run's crash is recorded
  above; the failing test was retained rather than gated out.
- Interactive-tutorials-OFF configurations retain the same test inventories and
  omit interactive targets. Test-disabled configurations register zero tests and
  contain no tutorial smoke targets (configuration/inventory checks only).
- Five picker-tutorial CMake files match local main byte-for-byte;
  `git diff --check` passes. No new files, public core APIs or backend selectors.
- Linux/Windows CI jobs were not executed here. The existing MoltenVK integer
  attachment blending diagnostic remains outside this batch.

U5/U6 are still in progress. Changes remain local and uncommitted on Easy3D-Vulkan.


### 2026-11-04 — U6b: drawable constructors in their counterpart files

`PointsDrawable`, `LinesDrawable`, `TrianglesDrawable` and `LinesDrawable2D` now
implement their constructors in `drawable_points.cpp`, `drawable_lines.cpp`,
`drawable_triangles.cpp` and `drawable_lines_2D.cpp`, respectively. Those original
class files compile in either backend build. The extra `drawable_types.cpp` and
its two source-list entries are removed; no file or public API was introduced.

Constructor bodies are byte-for-byte identical to their pre-move implementations:
point/line styles and sizes, flat triangle shading, opacity, two-sided lighting,
back colors and uniform colors retain the same defaults. The existing OpenGL draw
implementation bodies are likewise unchanged. OpenGL-only includes and draw bodies
are guarded in the original files; the current unsupported direct Vulkan draw calls
remain explicit in the existing backend shim. This is source responsibility cleanup,
not a new immediate drawing API or completion of the remaining U5 contracts.

The private `EASY3D_RENDERER_OPENGL` compile definition was also redundant with the
configured backend. Its five guards in drawable initialization, 2D resource cleanup
and texture upload/destruction now use `EASY3D_HAS_VULKAN`; its CMake definition is
removed. Legacy OpenGL header-guard spellings are not selectors and are unchanged.
The only backend choice remains `Easy3D_ENABLE_VULKAN` and its public C++ definition.

The four drawable sources pass a standalone C++11 Vulkan syntax check with only
source/build export-header include paths, without Vulkan SDK or OpenGL include
paths. Full builds and installed public consumers validate constructor symbol
resolution for both configured libraries. No new tests mirror these moved bodies;
existing renderer/viewer/material/texture/2D-line regressions exercise their behavior.

The Easy3D inventory drops from 90 to 89 branch-only files (11 to 10 outside tests
and backend directories), with no file missing from local main. U5's 10 remaining
conditional tutorials and the rest of the U6 responsibility audit stay open.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Both full builds passed, including original tutorial sources and Python bindings.
- Final complete suites: **72/72 Vulkan**, **40/40 OpenGL** with Python enabled.
- The first Vulkan full run passed 71/72: `vulkan.realcamera` reported
  `image/cross/MSAA changed scene depth`. It passed three consecutive isolated
  retries and the final complete run. Its cause is not established or claimed fixed
  by this source-layout cleanup.
- Both installed packages rebuilt and ran their public Viewer/MultiViewer and
  OffScreen consumers with Vulkan package discovery disabled; the additional native
  Vulkan consumer passed as well.
- Constructor bodies and existing OpenGL draw implementation bodies were checked
  byte-for-byte against their pre-move text. Standalone C++11 syntax checks passed
  for all four sources using only project/export-header paths and the Vulkan macro.
- `git diff --check` passed. Linux/Windows execution was not performed; the existing
  MoltenVK integer-attachment blending diagnostic remains unchanged.

No changes were committed. The branch remains Easy3D-Vulkan; U5/U6 and W10 remain open.


### 2026-11-04 — signed viewer constructors and override declarations

Per the latest user direction, Viewer constructor `width`, `height` and `samples`
are `int`, matching the original OpenGL API's parameter types. MultiViewer uses
`int` for these parameters and its original row/column counts; OffScreen dimensions
and the device-only Viewer constructor are also `int`. The common constructor order,
default one sample, backend options at the end and one-backend-per-build policy stay
as recorded in D1/D5. This supersedes the earlier unsigned constructor decision.

Both implementations reject nonpositive dimensions and negative sample counts
explicitly. The negative test precedes the power-of-two calculation, including for
INT_MIN, avoiding signed overflow. Zero still means no MSAA. Unsigned GPU sample
masks and other unrelated count APIs retain their existing types.

All seven `virtual ... override` declarations in Viewer now retain only `override`;
the Viewer destructor is marked `override`. Functions introducing virtual methods
retain `virtual`. No dispatch behavior changed. Constructor documentation no longer
lists the removed positional OpenGL context arguments.

The existing Python binding files construct the same signed C++ interfaces. Existing
C++ loop/offscreen regressions cover negative/zero dimensions and negative/INT_MIN
samples. The packaged Python test checks ValueError from signed invalid arguments
for all three classes, negative grid counts and zero-sample normalization. C++ users
and Python extensions built against the former unsigned signatures must be rebuilt:
this changes constructor symbol signatures, and no extra compatibility overload is
introduced.

This completes the requested API cleanup as part of U1/U4 follow-through. U5's ten
remaining conditional tutorials, the rest of U6's file responsibility audit and W10
feature parity remain open.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Complete builds, including Python extensions, passed in both configurations.
- Full suites: **72/72 Vulkan**, **40/40 OpenGL**. The signed negative/INT_MIN
  constructor cases and Python zero-sample check pass on both backends.
- Both installed packages' Viewer/MultiViewer and OffScreen consumers rebuilt and
  ran against the new signatures with Vulkan discovery disabled in their configs;
  the additional native Vulkan consumer passed.
- A scan of project headers/sources found no remaining `virtual ... override`
  combinations. `git diff --check` passed.
- Linux/Windows execution was not performed. The pre-existing MoltenVK integer
  attachment diagnostic remains outside this API cleanup.

Work stayed on Easy3D-Vulkan, preserving the checkout; no commit was made.


### 2026-11-04 — U5c: Tutorial 206 on the existing Viewer camera path

> Superseded by batch 104: Tutorial 206 owns its interpolator again, as on the main
> branch, and the Viewer no longer has a path.

Tutorial 206 now uses Viewer's existing protected `kfi_` and path-visibility state.
Its original key-recording and scene-bounds logic is retained; Space delegates to
the existing Ctrl-K controller. The separate interpolator owner, Vulkan renderer,
clock, pre-draw/draw overrides and all backend conditionals are removed from its
header/source. Viewer owns playback, guide rendering and destruction. The tutorial
retains K/Space/D controls and its usage hint. No new public Viewer API or helper
file was introduced.

The existing `advance_camera_path()` and deadline field are shared between both
Viewer implementations. OpenGL's Ctrl-K now starts manual interpolation, stepped
at the same frame boundary as Vulkan, rather than starting a detached timer that
changes the camera concurrently with rendering. Pause/resume retains sample position;
playback applies the first sample on the next frame and stops at its endpoint.
The generic renderer KeyframeInterpolator's explicit timer API is unchanged.

OpenGL file snapshots include visible, paused camera-path guides explicitly, without
calling HUD/frame callbacks. Window guide drawing stays in its existing post-draw
location, preserving MultiViewer/subclass behavior. This retains Tutorial 206's
saved-guide behavior after removing its custom draw override. Fresh scene-depth
queries still exclude the guides. Vulkan continues using its existing annotation
renderer and shared scene-resource caches.

The existing two-backend viewer-loop regression now checks frame-thread signal
execution, no advancement during idle waits or snapshots, pause/resume/endpoints,
guide visibility in saved images and unchanged surface queries. The Vulkan tutorial
camera-path regression uses the shared built-in path and still checks registered
K/Space/D events, guide/cache stability, MSAA depth/IDs and deletion/resize. Its
backend renderer probe includes its own implementation header explicitly rather
than relying on the tutorial to expose it.

Tutorial 206 has no backend conditionals; nine tutorials still use the selector.
U5/U6/W10 remain open. Next steps continue the remaining renderer/picker/capture
contracts and the source responsibility audit, preserving signed-int constructors,
override cleanup and the single configure-time backend choice.

Validation on this Mac (Apple M4 Pro, MoltenVK), 2026-11-04:

- Complete builds, including Python extensions, passed for both backends.
- Final full suites passed: **72/72 Vulkan**, **40/40 OpenGL**. Vulkan build
  libraries and test executables were unchanged throughout the final test run.
- Installed Viewer/MultiViewer and OffScreen consumers rebuilt and ran for both
  configurations with Vulkan discovery disabled; the native Vulkan consumer passed.
- Earlier runs exposed unstable visible-window tests: text restoration compared
  images after unrelated camera navigation, and depth comparisons could begin
  before framebuffer/camera resize completion. The existing test resize helper now
  waits for logical, physical and camera sizes together and reports timeout. The
  three affected tests consume navigation input while retaining visible windows,
  keyboard controls and hover handling. Text restoration also checks the camera
  matrix. No tutorial constructor or production interaction was changed for tests.
- One earlier run also aborted a picking executable because a shared library was
  unavailable; a build-library timestamp changed during that run. Its cause was not
  established. Build/install/test steps were serialized for final validation, and
  the final Vulkan run verified unchanged executable/library metadata.
- `git diff --check` passed. Linux/Windows execution was not performed. The existing
  MoltenVK integer-attachment diagnostic remains outside this change.

Work stayed on Easy3D-Vulkan; no commit was made.


### 2026-11-04 — Viewer-owned Vulkan options

`VulkanOptions` is now a concrete `easy3d` struct in `viewer.h`, alongside the
alternative `OpenGLOptions`. Its fields are `validation`, `sync_validation` and
`device_name`; `graphics::DeviceOptions` is removed. The offscreen and window
renderer factories accept `bool validation = false`, `bool sync_validation = false`
and `const std::string& device_name = {}` (following the surface argument for window
creation). Viewers forward those three fields, so renderer headers and implementation
do not depend on viewer headers or a duplicate options type. Synchronization
validation still implies validation; explicitly requested validation must be available.
Renderer-only tests use the factory parameters directly. Viewer tests and the native
application use the viewer options. Existing callers must rename the field and rebuild;
no compatibility alias or overload is added.

Validation: full Vulkan and OpenGL builds (including Python bindings) passed.
Desktop test suites on this Mac passed **72/72 with MoltenVK** and **40/40 with
OpenGL**. Initial sandboxed desktop runs stalled and were stopped; the successful
runs used desktop access and ran sequentially. Source scans found no remaining
`DeviceOptions` or `synchronization_validation` in project headers/sources.
`git diff --check` passed. Changes remain uncommitted on Easy3D-Vulkan.


### 2026-11-04 — Plain OpenGL options and ImGui constructor alignment

`OpenGLOptions` now uses default member initializers, like `VulkanOptions`, with no
custom constructor. Defaults remain OpenGL 3.3, 24 depth bits and 8 stencil bits.
(Superseded 2026-12-03: the context-version default is now 4.3 so linked-list
transparency, program introspection and debug messages are reachable; depth and
stencil bits are unchanged. See the 2026-12-03 entry.)
Viewer, MultiViewer and OffScreen default their options arguments to `{}`, which is
valid default construction in C++11. Callers configuring individual settings assign
fields rather than using positional construction.

Tutorial 202's `ViewerImGui` accepts title, width, height, samples, fullscreen,
visibility, resizability and `const OpenGLOptions&`, forwarding directly to Viewer.
Its parameter order and default sample count now follow Viewer. Its existing
main constructs with title only and needs no changes. The Vulkan ImGui counterpart
is still pending W10; it will use the same signature with `const VulkanOptions&`.
This change does not introduce a stub or claim Vulkan ImGui support.
*(The positional window settings above are the batch-143 `WindowOptions` struct:
the state at the time, not the current signature.)*

Validation: Tutorial 202 and the full OpenGL configuration (including Python
bindings) built under C++11; all **40/40 OpenGL tests** passed on this Mac.
`git diff --check` passed. The Vulkan options branch is unchanged; Vulkan tests
were not rerun for this OpenGL-only change. Work remains uncommitted.


### 2026-11-04 — U6c: One renderer class list for both backends

The renderer CMake file now lists shared class headers and implementations once,
including camera, drawables, renderer state, textures, transforms and shape geometry.
Only backend-specific implementations/headers and OpenGL shader resources remain
inside the backend branches. The sole selector remains `Easy3D_ENABLE_VULKAN`;
no new variable, file, API or feature gate is introduced.

Generated Ninja compile-source inventories match before/after for both backends
(40 Vulkan renderer translation units, 44 OpenGL units). Generated renderer install
header path sets also match, including the existing backend integration headers.
Source and install order can change; their membership is preserved. U5's nine conditional
tutorials and W10 feature parity remain open.

Validation on this Mac: both configurations regenerated and built completely,
including Python bindings. Full desktop suites passed **72/72 MoltenVK** and
**40/40 OpenGL**. `git diff --check` passed. No API or rendering behavior changed;
work remains uncommitted on Easy3D-Vulkan.


### 2026-11-04 — U6d: Configure-time texture creation

Removed `Texture::create_cpu()` and `TextureManager::request_cpu()`, along with
`request_impl(..., bool cpu)` and State's CPU-only flag. `Texture::create()` now
validates and retains image data directly, uploading through the existing OpenGL
backend only in OpenGL builds. Invalid inputs still return nullptr, matching the
existing public factory contract. Default checkerboards, scalar palettes and OBJ
materials all use `TextureManager::request()` without runtime backend routing.
Sampler-specific cache keys, immutable pixels, bottom-first input rows, borrowed
ownership, synchronization and per-device Vulkan image caches are unchanged.

Existing Vulkan texture/picking tests now use the original public factories. They
continue checking default textures, scalar palettes, file loading, cache identity,
concurrent requests, texture lifetime, sampling orientation and MSAA/depth/picking.
The OpenGL test checks the same factory's actual texture upload, retained pixels,
sampler/cache behavior and invalid-input rejection. This retires the migration-only
CPU factory APIs; external callers using them should use `create()`/`request()` and
rebuild. An OpenGL build still requires a current context for texture creation.
No tutorial or public viewer API was added; nine tutorials still need shared
renderer/picker/capture work, and U5/U6/W10 remain open.

Validation on this Mac (Apple M4 Pro): complete Vulkan/OpenGL builds including
Python bindings passed. Focused MoltenVK texture/material/picking tests passed
3/3; full suites passed **72/72 MoltenVK** and **40/40 OpenGL**. Project source
scans found no remaining CPU-factory routes or State CPU-only flags.
`git diff --check` passed. No Linux/Windows execution was performed. Changes remain
uncommitted on Easy3D-Vulkan.


### 2026-11-04 — U6e: Drawable buffer policy belongs to the build

`Renderer` again takes only `(Model*, bool create_drawables = true)`. The migration's
third `cpu_buffers` argument and renderer flag are removed, together with
`Drawable::enable_cpu_buffers()`. Vulkan Drawable constructors allocate their CPU
geometry snapshots directly; OpenGL constructors continue initializing native GL
buffers. Buffer policy is fixed for a build and cannot be switched per renderer or
by attaching a drawable to a viewer. The read-only `has_cpu_buffers()` diagnostic
and Vulkan resource snapshots/provenance remain available.

Removed repeated enable calls from Viewer, MultiViewer, Renderer and Tutorial 207's
screen marker. The marker remains outside the Vulkan scene's picking sources;
only OpenGL attaches it as a scene drawable, as before. The public constructor now
matches the original OpenGL API without an extra backend argument. Existing
geometry revisions, attribute invalidation, device sharing, uploads and selection
resource caches are unchanged. External users of the removed migration APIs should
use the original two-argument constructor and normal drawable construction, and
rebuild against the new constructor symbol.

Validation on this Mac: full builds including Python extensions passed in both
configurations. Full suites passed **72/72 MoltenVK** and **40/40 OpenGL**, covering
standalone/custom drawables, model buffer refresh, shared point resources and GPU
selection, materials, MultiViewer, Tutorial 207 and packaged Python rendering.
Source scans found no remaining `enable_cpu_buffers()` or Renderer buffer-mode
argument/flag. `git diff --check` passed. Changes remain uncommitted on Easy3D-Vulkan.


### 2026-11-04 — U6f: Remove the catch-all unavailable-OpenGL source

Deleted `renderer/backends/cpu/opengl_unavailable.cpp`. Public unsupported Vulkan
calls now have explicit implementations in their owning class files: point/line/
triangle/2D drawable draw methods, Drawable's `gl_draw`, ClippingPlane's OpenGL
shader/draw methods, and the legacy immediate shape drawing overloads in shape.cpp.
Their `logic_error` behavior is retained; this does not imply immediate drawing or
legacy shader API parity. Existing Vulkan command-based renderers are unchanged.

The private OpenGL upload/initialization/release helpers are declared only in
OpenGL builds, rather than exporting throw-only Vulkan definitions. Shared Drawable
upload methods choose their implementation at compile time, and clear/element
release skips OpenGL helpers in Vulkan builds. LinesDrawable2D's private OpenGL
helpers and handle storage are also excluded from Vulkan. Removed obsolete
OpenGL draw-time checks for the per-object CPU mode retired in U6e. There is no
new helper file, backend selector, public API or rendering capability gate. Vulkan
LinesDrawable2D has a smaller layout; clients must rebuild against these headers.

Buffer snapshots/revisions, triangle provenance, point-resource sharing and
selection stay intact. The remaining legacy shape/GUI/effects APIs still require
actual Vulkan implementations before their tutorial branches can be unified;
nine tutorials and W10 remain open.

The renderer export comparison retained every existing public Easy3D symbol; the
only nine removed Easy3D exports are private OpenGL helpers (eight on Drawable,
one on LinesDrawable2D). Public unsupported entry points retain `logic_error`.

Validation on this Mac: final complete builds including Python extensions passed
for both backends. Full desktop suites passed **72/72 MoltenVK** and **40/40
OpenGL**. Public export retention and removal of the nine private helpers were
checked against the pre-change renderer library. `git diff --check` passed.
Changes remain uncommitted on Easy3D-Vulkan; Linux/Windows were not exercised.


### 2026-11-04 — U5d/W10: Vulkan ImGui counterpart and Tutorial 202

Tutorial 202 is enabled in both builds, with its original main unchanged. ViewerImGui
now has the same constructor shape and default options as Viewer, selecting only
`VulkanOptions` versus `OpenGLOptions` at compile time. The public class remains in
its original tutorial files. Existing File/Open/Save/Quit, View/Snapshot and
Help/About widgets share one `draw_gui()` implementation. Subclasses can override
that hook to add widgets before calling the base implementation to finish the frame.

Vulkan uses ImGui's GLFW platform backend and the existing shared Viewer callbacks
for mouse/keyboard capture. The font atlas is retained as an immutable image. Draw
lists become textured/color triangle overlay commands, including index/vertex
offsets, draw callbacks and per-command clipping. Each clipped command uses an
existing viewport and a corresponding local screen projection; there is no new
render-device field, render pass or shader. The existing native `set_overlays()`
accepts an optional foreground flag: GUI menus draw after built-in HUD, while
ordinary image/annotation overlays retain their original order. No new Viewer
function is added. External clients must rebuild for this setter signature change. GUI overlays retain
MSAA color while leaving scene depth and picking IDs untouched. Viewer scales
recorded overlay clip viewports for file output while retaining their NDC transforms;
this also applies to other client overlays. Tests cover 0.5x, 1.5x and 2x snapshots
and unchanged live camera matrices. Font scale tracks
framebuffer ratio changes. Native menus use compact vertical padding so the default
Easy3D logo remains unobscured. OpenGL retains its renderer backend and logo placement.

Each ViewerImGui owns its context; destruction before the first frame is safe.
OpenGL input handlers also tolerate a window shown before ImGui initialization,
and teardown makes its GL context current and removes owned input callbacks.
Open menus capture keyboard input even when WantCaptureKeyboard is false, fixing
Escape leaking through to Viewer's close action on both backends. ImGui core/GLFW
now build in both configurations, while its OpenGL renderer source is compiled only
for OpenGL. The Vulkan tutorial executable has no OpenGL load-time dependency, and
the Vulkan ImGui archive contains no OpenGL renderer object.

The adapter intentionally supports the tutorial's font atlas, not arbitrary external
ImTextureID handles. Unknown texture IDs report an explicit error. It is a native
counterpart for this GLFW tutorial, not completion of Qt/wx/Mapple integration or a
general-purpose toolkit plugin. This keeps backend integration in the original
ViewerImGui implementation without adding generic tutorial-only viewer machinery.

A new shared desktop regression covers actual File-menu mouse events, Escape,
UTF-8 text entry, captured and uncaptured Viewer input, a partially clipped colored
primitive, a draw list crossing the 16-bit vertex-index boundary, foreground GUI
coverage over the logo, one-/four-sample scene depth/ID invariance, resize, saved UI
output and
repeated initialized/uninitialized context lifetimes. OpenGL GUI pixels are verified
from the window before swap; its original scene-only file snapshots remain unchanged.
Tutorial 202 is also added to
the existing bounded three-frame smoke harness for both backends. Five effect
tutorials (501–505) remain gated; nine other tutorials still use the selector.

Validation on this Mac (Apple M4 Pro/MoltenVK), 2026-11-04:

- Complete builds including Python extensions passed for both configured backends.
- Final full suites passed **74/74 Vulkan** and **42/42 OpenGL**, including the
  new three-frame Tutorial 202 smoke and shared interactive ImGui regression.
- Focused final GUI/smoke checks passed 2/2 per backend. During stabilization the
  GUI regression also passed three consecutive runs on each backend. Synthetic
  input uses explicit frame boundaries and synchronizes focus, cursor-enter and
  actual cursor position before clicks; the GL test explicitly shows its window,
  matching normal run() behavior. Earlier failures exposed the Escape and
  pre-initialization input bugs described above, as well as test cursor/focus timing.
- Inspected Vulkan and OpenGL GUI images. Pixel assertions check clipping and the
  large-list sentinel; Vulkan checks foreground coverage, scaled output, unchanged
  camera matrices, MSAA, scene depth and picking IDs. Vulkan validation error
  counters remain zero; the pre-existing MoltenVK integer-attachment diagnostic
  remains outside this batch.
- Checked the Vulkan tutorial's linked libraries and ImGui archive: no OpenGL
  load-time dependency or OpenGL renderer object was introduced.
- `git diff --check` passed. Qt/wx/Mapple, external ImGui texture registration,
  effect parity, and Linux/Windows execution remain outside this Mac batch.

Work remains uncommitted on Easy3D-Vulkan. U5/U6/W10 are still in progress.


### 2026-11-04 — U6g: One test switch and one root test tree

Removed the three renderer/Vulkan/validation test options. `Easy3D_BUILD_TESTS`
alone builds and registers all configured-backend suites; Vulkan validation-enabled
registrations always pass `--validation`. Old cache entries are removed without
compatibility aliases. OFF also removes stale root CTest registration in reused
build trees. No project test source or registration remains in renderer/viewer,
applications or the Python module: those now build only their production targets.

Moved renderer/viewer tests, installed consumers and Python rendering tests into
root `tests/`, with CMake registration there after applications and Python targets
exist. Updated CI, consumer paths and documentation. Each test has an isolated
artifact directory. Desktop cases are serial even under parallel CTest, preventing
focus races. The root README documents configuration, layout and duplicate mapping.

Retired the interactive aggregate and all visualization_* copies. Original tutorial
scenes are reused by bounded generated drivers; added OpenGL 501–505 drivers to
preserve the unique effect demonstrations while Vulkan effect parity remains open.
The old threading demo is replaced by the existing joined-worker regression and
Tutorial 312. Rewrote model/I/O, spline, solver, kd-tree, signal, timer and logging
demos as deterministic assertions and nonzero failure exits. Replaced the dormant
HRBF test's private data path with a synthetic float-precision interpolation case.
Retained each unique point-cloud/surface-mesh algorithm operation as an independent
CTest case, with result/finite-geometry/normal/triangulation invariants. CGAL cases
remain conditional on the actual algo_ext target. Removed the manual Python
interactive loop in favor of the deployed-package test and CTest.

Six tutorial main() guards have also been removed. Entry-point renaming is scoped
to test-target sources in tests/viewer/CMakeLists.txt; production tutorial files
no longer contain test macros, and their original main functions remain intact.

### 2026-11-04 — W5 batch 1: portable picking API and Tutorial 402 un-gating

Tutorial 402 (FacePicker) is now un-gated from `EASY3D_TUTORIAL_USES_VULKAN`. The
unified `Viewer` now owns the synchronous visible-surface pick for both backends:
`PickResult` and `Viewer::pick()` moved out of the Vulkan-only block of
`easy3d/viewer/viewer.h` into the shared public API, and the OpenGL counterpart is
implemented by the unified OpenGL host through the shared GUI pickers (face picking
via `SurfaceMeshPicker`; drawable lookup and original face provenance from the
renderer and mesh). The Vulkan counterpart is unchanged (device render with picking
IDs, source mapping and face provenance). `easy3d/viewer/CMakeLists.txt` adds
`easy3d::gui` as a private dependency in OpenGL builds only, because the OpenGL host
now uses the shared pickers.

Tutorial 402's backend conditional and its GUI-picker include are removed; the
single `mouse_press_event` implementation uses the unified `pick()` and the shared
renderer highlight API, retaining the face-highlight range from the mesh
`f:triangle_range` face property.

Validation on this Mac (Apple M4 Pro, MoltenVK): full Vulkan and OpenGL builds finish
clean, including the OpenGL host implementation of `pick()`; the picking-related
tutorial suites (401, 402, 403, 404, 405) and `vulkan.pickerviewer` pass (the latter
passed on an isolated re-run after a parallel-load flake).

Remaining W5 work: `EASY3D_TUTORIAL_USES_VULKAN` stays in `easy3d/viewer/viewer.h`
and in the remaining conditional tutorials (207, 306, 309, 401, 403, 404, 405, 506),
plus the two viewer tests; see the work order below.


### 2026-11-04 — W5 batch 2: visible-surface picking correctness and Tutorial 401

Building on batch 1's shared API, Tutorial 401 now uses `Viewer::pick()` with no
backend selector or GUI picker include. Tutorials 401/402 convert legacy camera
screen coordinates to framebuffer pixels, preserving clicks on Retina displays.

The OpenGL counterpart now tests actual drawable depth across all visible models
and standalone triangle, point and line drawables, excluding 2D HUD geometry. It
returns the nearest source, true surface depth and the world point at the queried
pixel center. Existing shared owners are retained; constructing an independent
shared owner from a renderer-owned raw pointer is eliminated. Actual drawable
shaders preserve clipping, manipulation and sphere-impostor depth. Context and
OpenGL state are restored after queries. The temporary dependency from viewer to
GUI is removed.

OpenGL currently performs one synchronous depth read per visible drawable. For a
winning triangle drawable it temporarily reads its existing vertex/index buffers
to recover triangle provenance; primary mesh faces map through `f:triangle_range`.
Point and line primitive IDs remain unavailable (`UINT32_MAX`) on OpenGL, although
source, depth and position are returned. This is a correctness step, not an
optimized integer-ID picking pass. Vulkan retains its existing GPU ID path. No
persistent geometry copy or point-position upload is added.

The shared regression in `tests/viewer/portable_pick_test.cpp` covers nearest
occlusion, hidden/clipped geometry, transformed meshes, source lifetime, standalone
spheres/lines, HUD exclusion, pixel-center reconstruction, 1x/4x MSAA, native-DPI
Tutorial 401/402 input and OpenGL state restoration. All tests remain under root
`tests/`, controlled solely by `Easy3D_BUILD_TESTS`.


Broader validation also exposed unintended virtual dispatch in the Python binding
and shared-query regressions: casting to `ViewerBase&` still called the legacy
native `point_under_pixel` override. They now explicitly call the shared
`ViewerBase::point_under_pixel` implementation for the documented fresh scene query
in logical coordinates. This fixes hidden-window/Retina queries without changing
native mouse-hook coordinate conventions; MultiViewer's virtual unprojection
continues to resolve the corresponding cell.


Validation on this Mac: both complete builds succeed, including Python packaging.
The final MoltenVK run passes 108/109 tests; the existing `vulkan.window` test times
out once, then passes in isolation in 2.6 seconds (it also passed the earlier full
run). Shared query, frame-loop, Python rendering, new portable picking and Tutorial
401/402 smoke tests pass with validation enabled where supported. The final OpenGL
suite passes 82/82 tests. `git diff --check` is clean. The intermittent native-window
timeout remains a validation caveat, not a resolved migration item.


### 2026-11-04 — W5 batch 3: inherited surface queries and shared manipulation input

`ViewerBase::point_under_pixel()` is now the sole implementation. `Viewer` and
`MultiViewer` inherit it; their native overrides and obsolete framebuffer-query
comments are removed. Calls on concrete objects, base references and Python
objects use logical window coordinates and a fresh scene-only depth pass, returning
the world position at the containing framebuffer pixel center. HUD/guides and
frame callbacks are excluded. Backend rendering stays in `read_scene_depth()` and
the existing scene/cell rendering hooks; MultiViewer retains virtual cell-aware
unprojection. Explicit base-qualified calls in Python and regressions are removed.

Tests that intentionally address exact framebuffer pixels now use `pick()`. Image,
text, model and RealCamera callers convert to logical window coordinates where
needed. This preserves native input hooks' existing camera-space coordinates and
keeps frame-independent queries available before the first draw. Custom geometry
submitted only through application frame/draw hooks is outside this scene-query
contract; it must be represented by registered scene drawables to participate.

Tutorial 405 now shares its constructor, selection, Alt-drag translation/rotation,
axis constraints, release handling and focus/resize cancellation across backends.
Both use shared picking with native-DPI conversion and weak source references;
deleting a selected model cannot leave a dangling pointer. Existing guide drawing
remains backend-specific (the tutorial selector is not yet removed). No new public
API or renderer helper is introduced. The shared picking regression now exercises
Tutorial 405 translation, camera isolation, focus/resize cancellation and deletion,
as well as direct/base query agreement at logical coordinates on both backends.


Validation on this Mac: both complete builds succeed, including Python packaging;
all 109 MoltenVK tests and all 82 OpenGL tests pass. The focused suites also pass
(8 Vulkan, 5 OpenGL), including inherited queries, multi-view cells, Python,
Tutorial 405 interaction, native input and window rendering. Vulkan/synchronization
validation is enabled by the existing test harness. The prior intermittent native
window timeout did not recur in this batch; it is not claimed resolved.
`git diff --check` is clean.


### 2026-11-04 — W5 batch 4: shared image, text and ImGui presentation

The existing `Viewer::set_overlays()` API now has an OpenGL counterpart. A
context-owned helper in `renderer/backends/opengl/overlay_renderer.h/.cpp` realizes
immutable triangle/image commands and caches their buffers, textures and shader
until commands change. OpenGL-specific calls stay in that backend. The shared CPU
geometry/image definitions and font layout now compile under either backend;
Vulkan device and loader sources remain exclusive to Vulkan builds.

Tutorials 306 and 309 now use their existing native triangle/image/font-layout
implementations on both backends. Their alternate OpenGL implementations, state
and tutorial selectors are removed. Tutorial 202 also uses one annotation draw-list
path and the shared input-capture callbacks: its OpenGL ImGui renderer calls,
duplicate event overrides and special post-draw implementation are removed. The
GLFW platform backend initializes in graphics-API-independent mode. Constructor
options retain the configured backend's type. Logos and usage hints remain enabled
by default.

OpenGL annotations support unlit flat and scene-depth-tested triangles, straight
alpha blending, vertex colors, texture sampling, viewport/scissor clipping and
foreground GUI ordering. They do not write scene depth or picking IDs. Independent
depth HUDs, lighting and scene-depth-texture commands still require Vulkan and are
explicitly rejected by the OpenGL counterpart. These remaining capabilities must
be implemented before their tutorial gates can be removed; no runtime backend
selection or OpenGL/Vulkan coexistence is introduced.

Viewer and MultiViewer include annotations in file snapshots. Enlarged OpenGL
snapshots use full-image annotation coordinates across their existing tiles;
foreground commands render without invoking application HUD callbacks. Transparent
OpenGL snapshots clear to transparent black and convert composited pixels to
straight alpha on export, matching the existing MultiViewer convention.

The new root `tests/viewer/overlay_viewer_test.cpp` checks both backends: 0.5x/1x/
1.5x/2x tiled output, alpha, transparent export, texture orientation/UVs, Unicode
font-atlas rendering, scene query/picking exclusion, MultiViewer ordinary and
foreground snapshots, image zoom/drop/resize and text controls. OpenGL checks
include active texture, unpack buffers/pixel-store settings, viewport, depth/color
state and sampler-binding restoration. Existing ImGui tests now verify large draw
lists and scaled/clipped file snapshots through the same API on both backends.

Remaining conditional tutorials: 207, 403, 404, 405 and 506. Tutorial 405's shared
interaction is retained; guide-rendering unification is still open. The original
TextRenderer/Texture APIs and GUI/effect migrations remain separate work items;
these shared annotation consumers do not mark those classes feature-complete.


Validation on this Mac: complete OpenGL and Vulkan builds succeed, including Python
packaging. All 83 OpenGL tests and all 110 MoltenVK tests pass; the new exact scaled
clip-edge check also passes on both backends. Native Vulkan tests use the existing
validation/synchronization-validation harness. OpenGL text and scaled ImGui output
were visually inspected. The prior intermittent window timeout did not recur.
`git diff --check` is clean. Changes remain on `Easy3D-Vulkan` without a commit.


### 2026-11-04 — W5 batch 5: shared shapes, calibrated camera, manipulation and depth preview

Three more tutorials now use the same code under either configured backend:

- **207 RealCamera:** one image-loading/annotation path, calibrated-view controls,
  image border, scene-to-image marker and image-to-scene ray. Image rectangles are
  in framebuffer pixels; legacy mouse-hook units convert once at the boundary and
  scene queries receive logical coordinates. The 2D cross is CPU annotation data,
  not an extra scene drawable or a second GPU vertex resource. Image/marker caches
  retain immutable commands until their inputs change.
- **405 ObjectManipulation:** one guide path in addition to its shared interaction.
  The cached depth-tested command counterpart is an overload of the owning
  `Manipulator::draw_frame(camera, width, height, line_width)` API. The original
  one-argument immediate OpenGL helper remains available. The extra Vulkan
  `ManipulatorRenderer` class and its two files are removed.
- **506 DepthMap:** one GPU depth-preview implementation. OpenGL renders registered
  scene drawables into a cached single-sample depth texture with their actual
  shaders, then samples that texture in the annotation pass. There is no scene
  depth readback or CPU image upload in this path. Thus clipping, transforms and
  analytic impostors follow the shared scene query, independent of window MSAA.
  Depth/IDs in the original scene target are untouched.

The CPU ribbon, box, quad and depth-quad builders moved from Vulkan's shape files
into the existing `renderer/shape.h/.cpp`, under `graphics::shape`. They retain
homogeneous clipping and the existing pixel-width/depth behavior. Both obsolete
Vulkan shape files are removed, and every renderer/viewer/tutorial/test consumer
uses the shared location. No new public Viewer API, backend selector or directory
is introduced. GPU-specific preview work stays in the OpenGL annotation backend;
its scene callback uses the existing virtual scene-depth hook for MultiViewer.

Scaled OpenGL snapshots reconstruct the full capture projection for the preview
pass before sampling it across color-output tiles. The single-sample depth texture
is sized to that capture and must fit the device's texture-size limit. The backend
now reuses buffers/textures when immutable geometry/image snapshots are unchanged,
while still redrawing source depth every frame. State isolation also restores
framebuffer sRGB enablement. Lit and independent-depth OpenGL HUDs remain pending.

The new root `annotation_tutorials_test.cpp` runs on both backends. It covers raw
preview depth against picking, 1x/4x MSAA, 1x/1.5x/2x snapshots, geometry changes,
hidden drawables, sphere depth, resize/clear, MultiViewer cell assignments, Retina
hover rays, calibrated-view switching, guide cache invalidation and finite/clipped
box geometry. Existing native Vulkan RealCamera, manipulation and depth-map tests
retain their deeper source-ID/occlusion checks. Synthetic hover is rendered before
polling native cursor input, keeping the desktop test deterministic.

Remaining W5 selectors are Tutorial 403 (point selection), Tutorial 404 (virtual
scanner), the compatibility macro in `viewer.h` and the remaining test uses. Their
selection/capture implementations still need consolidation; W10 GUI/effects and
the original TextRenderer/Texture API audit remain open.


Validation on this Mac: complete builds, Python packaging and all 84 OpenGL tests
pass. The final complete MoltenVK suite passes 111/111, including the existing
validation/synchronization-validation targets and new paired-backend functional
coverage. RealCamera initially exposed a test-only first-frame assumption: its
initial capture can already contain the inset while window callbacks settle. The
test now checks the source-image pixel oracle directly and retains scene depth/ID
invariants; it also passed three consecutive isolated runs before the clean full
run. OpenGL manipulation and MultiViewer depth-preview snapshots were visually
inspected. `git diff --check` is clean; changes remain uncommitted on Easy3D-Vulkan.


### 2026-11-04 — U6/W10 batch 6: independent HUD depth and material lighting parity

The shared annotation API now supports independently depth-tested 3D HUD triangles
on OpenGL as well as Vulkan. OpenGL uses a cached, viewport-sized private target
with the caller's sample count and its own cleared depth buffer. Color is copied
sample-for-sample into and out of this target, preserving scene/HUD coverage and
straight-alpha blending without resolving early. Scene depth and picking remain
untouched. Scene-depth annotations render first, independent HUDs second, and flat
HUDs last; foreground submission retains its existing position after built-in HUDs.
Scaled/tiled snapshots and MultiViewer use the same backend implementation.

Both backends now honor basic diffuse and material lighting for independent HUDs,
including normal/model transforms, ambient/specular terms, two-sided lighting and
distinct back-face colors. Vulkan previously used its unlit annotation fragment
shader for this pass, which skipped material shading; a dedicated color-only HUD
fragment shader now reuses the existing material definition and shading function.
Flat annotations and scene-depth previews retain their existing unlit behavior.
No new public viewer API, tutorial abstraction, backend selector or helper class
is introduced. GPU work stays in the existing backend files.

The root `tests/viewer/independent_hud_test.cpp` exercises both configurations:
HUD self-occlusion and submission ordering, scene picking/depth isolation,
transparent export, 1x/4x MSAA, coincident scene/HUD edge coverage (to catch early
resolve), 1x/1.5x/2x snapshots, transformed
normals, material terms and back-face orientation, metadata/cache updates,
resize, foreground output and MultiViewer. The existing OpenGL annotation state
regression now also exercises independent depth with a nonzero viewport origin
and restores the caller's front-face convention and multisample texture binding.
The private HUD uses color/depth renderbuffers, with no unused color texture.
Pixel oracles avoid built-in axes;
MSAA coverage counts are restricted to the test quad's edges.

Tutorials 403/404 and their selector remain open, along with GUI pickers, effect
classes and the remaining original TextRenderer/Texture API audit. This batch
closes the previously recorded lit/independent-depth OpenGL annotation gap, not
those separate migration items.

Validation on this Mac: complete OpenGL and Vulkan builds, including Python
packaging, succeed. The complete MoltenVK suite passes 112/112 with the existing
validation/synchronization-validation harness; the final added coincident-edge
MSAA assertion also passes in a focused MoltenVK run. The final complete OpenGL
suite passes 85/85 after the renderbuffer/state-isolation refinement. Snapshot
inspection confirmed the default axes caused the initial outside-viewport oracle
failure; that test samples clear background now. The existing MoltenVK integer
attachment blending diagnostic is unchanged; validation-error counters in the HUD
regressions remain zero. `git diff --check` is clean. Changes remain uncommitted
on Easy3D-Vulkan.


### 2026-11-04 — U5/U6 batch 7: shared GPU selection and Tutorial 403

`Viewer::point_resource()` and `select_points()` now have OpenGL counterparts in
addition to the existing Vulkan implementation. The OpenGL backend uses texture
buffer views of the drawable's existing position VBO: it neither reads positions
back to the CPU nor allocates/uploads a duplicate GPU position store. The views
retain their buffer storage across drawable updates/deletion. A context-owned
cache releases GPU objects before viewer teardown; retained CPU handles can be
safely destroyed afterwards. Attribute-only updates retain the position snapshot;
geometry/index replacement creates a new snapshot. Explicit buffer revisions
prevent stale reuse when OpenGL recycles a deleted buffer name.

The polygon test runs on the GPU in both builds. Vulkan retains its shared
vertex/storage resource and SSBO compute/atomic implementation. OpenGL 3.2 uses
transform feedback with one invocation per packed selection word, testing its
32 source slots and writing one word without atomics. Each operation uploads the
polygon and packed flags, then reads back only the packed result. An indexed
point resource caches a static source-membership mask; only index data is read
back when that resource is created. Positions are accessed directly from the VBO.
Even-odd crossings, boundary inclusion, clip-volume/local-plane checks,
select/deselect and preservation of unmatched/padding bits follow the Vulkan
contract. Transform-feedback objects/ranges, texture-buffer bindings, rasterizer state
and ordinary viewer query state are restored. Where transform-feedback objects
are supported, the selector owns one so the caller's captured primitive count
is preserved as well.

Portable calls use `point_resource()` from their owning viewer. OpenGL snapshots
are GPU-only: `source_count()` is available but their CPU position/source-ID
vectors are empty, and selection on another viewer is rejected. Vulkan continues
to accept CPU-created PointData and expose its CPU snapshots. OpenGL validates
its texture-buffer size limit (three scalar texels per source position) and
rejects calls inside active transform feedback where that state can be queried.
These are explicit native-resource restrictions, not a claim that the remaining
low-level renderer APIs are fully unified.

Tutorial 403 now has one constructor, lasso/rectangle select/deselect path,
framebuffer-coordinate guide, cancellation lifecycle and usage text. Its selector
and alternate OpenGL picker/overlay implementation are removed. The legacy mouse
hook coordinates convert once using the camera/framebuffer dimensions. Selection
recoloring uploads only the color buffer, preserving shared point positions on
both backends. The existing effective clipping-plane getter is available in both
builds; Vulkan's explicit per-host plane setter remains transitional/native-only.
No scanner abstraction or additional tutorial helper class is introduced.

Point-cloud rendering now excludes deleted source slots through indices under
both backends. Scalar point texture coordinates retain original slots as well,
so live indices remain aligned after deletion. The two old test files use the
single `EASY3D_HAS_VULKAN` build definition directly. Only Tutorial 404 and the
compatibility definition in viewer.h retain `EASY3D_TUTORIAL_USES_VULKAN`.

The new root `portable_selection_test.cpp` covers packed multiword flags, padding,
invalid inputs, clipping, nonfinite/outside points, attribute reuse, immutable
snapshots after VBO replacement/deletion and safe teardown, indexed/duplicate
sources, OpenGL binding/range restoration and the shared tutorial's native-DPI
lasso/rectangle selection, occluded/deleted points, color-resource reuse and
Escape/focus cancellation. Existing Vulkan compute and interaction tests retain
their deeper MSAA, depth/ID, transform and upload-count checks. Vulkan drawable
geometry rejects NaNs before drawing, so its direct compute test retains the
nonfinite-point oracle; the portable drawable test uses finite outside-frustum
points there and additionally exercises NaN VBO data on OpenGL.

Remaining work: Tutorial 404 capture consolidation, GUI picker counterparts,
effects, and the original TextRenderer/Texture API audit. No runtime backend
selection or new build option is introduced.

Validation on this Mac: both complete builds succeed, including Python packaging.
All 113 MoltenVK tests and all 86 OpenGL tests pass. Existing Vulkan compute and
interaction/resource tests pass with validation and synchronization validation;
the shared selection regression passes on both backends. The final OpenGL run
includes private transform-feedback object/range isolation. The existing MoltenVK
integer-attachment blending diagnostic is unchanged, and the selection validation
error counters remain zero. `git diff --check` is clean. Changes remain uncommitted
on Easy3D-Vulkan.


### 2026-11-04 — U6/W10 batch 8: geometric GUI mesh picking and shared GL query isolation

The original `Picker` and `SurfaceMeshPicker` classes are now available under
both configurations, in their original files with their existing camera-based
constructors and public methods. Vulkan uses geometric CPU picking; OpenGL keeps
its GPU face-ID path and uses the shared geometric fallback. Shared clipping-plane
queries take the geometric path in both builds. These camera-based tools operate
on the supplied mesh and Camera screen coordinates; they are not a replacement
for Viewer's pixel-center, registered-scene visible-surface query. No viewer
constructor, host association, device allocation or scanner abstraction is added.

The geometric implementation now intersects tessellated faces, including concave
and nonplanar polygons. Triangles use a direct intersection fast path. Near/far
bounds and the shared clipping plane/slab constrain hits; transforms apply to
rays and reported world points. Vertex/edge sensitivity uses projected transformed
geometry. Picked-face overloads validate the originating model as well as its
face slot. Deleted faces retain source indices, and misses clear the single-face
result. Two old private convex/plane helpers are replaced by one triangle/polygon
intersection helper in the owning class.

Rectangle and polygon mesh selection share the existing all-vertices policy,
using Camera::projectedCoordinatesOf coordinates, including region boundaries.
All original control vertices must lie in the region, camera frustum and shared
clip halfspaces. This remains geometric CPU through-selection on both backends;
it does not query occlusion or replace the point-cloud GPU lasso implementation.
Byte flags replace vector<bool> writes in the OpenMP loop. No acceleration cache
is introduced: geometric face queries are linear in mesh size and tessellate
non-triangular faces per query. Per-host native Vulkan clipping planes, custom
rasterization, renderer visibility and draw-hook geometry are outside this
camera-only contract; use the shared Viewer picking contract for registered
visible surfaces.

OpenGL picker framebuffers are now owned per picker rather than process-global,
so separate viewer contexts cannot reuse one another's framebuffer names. Pickers
are noncopyable in both builds. The camera remains borrowed; GPU query/destruction
requires the owning OpenGL context to be current. DPI conversion selects the
containing framebuffer pixel, including the top row; nonrepresentable integer
coordinates and invalid dimensions are rejected. The legacy GPU face-to-source
mapping iterates live faces instead of treating live face count as slot capacity.

The existing OpenGL QueryState implementation moved from viewer.cpp to the private
renderer backend header `backends/opengl/query_state.h`. GUI face queries reuse it
instead of introducing another state wrapper. It now also isolates clear color,
dithering and color logic operations. Native face selection prepares its own
viewport/depth/color/pixel-pack state and restores caller bindings and flags.
Viewer query, annotation and point-selection callers keep using the same guard.
No new public Viewer or renderer facade API is introduced.

Root `tests/gui` adds a display-free geometric regression on both builds and an
OpenGL desktop regression for sparse source IDs, alternating two-context queries
and caller state/PBO isolation. Geometry checks include nearest faces, deletion,
invalid/stale model results, translated/rotated meshes, perspective, concave
notches, nonplanar hit positions, region boundary/rectangle agreement, degenerate
and nonfinite regions, far clipping, shared plane/slab clipping, DPI conversion
and projected vertex/edge sensitivity.

The clean Vulkan build exposed two existing desktop test-driver failures. Picker
tests no longer warp the OS cursor before synthetic clicks: they drive tutorial
hooks directly and block unrelated navigation, retaining their depth/ID and
selection assertions. Native callback translation remains covered by vulkan.window.
The text test drives its saved key callback with external key delivery detached
and allows bounded presentation settling. Both tests subsequently pass three
consecutive focused runs; this is test isolation, not a claimed renderer fix.

The IDE's `cmake-build-debug` cache is now OpenGL-only and was preserved. Vulkan
validation uses the separate `build-migration/vulkan-macos` configuration with
Easy3D_ENABLE_VULKAN=ON and Easy3D_BUILD_TESTS=ON. OpenGL uses build-u1b-opengl.
Remaining work includes model/point-cloud GUI pickers, GPU/rasterization parity
for the camera-based mesh picker, Tutorial 404, effects, native GUI integration
and the original TextRenderer/Texture API audit.

Validation on this Mac: complete Vulkan-only and OpenGL-only builds succeed,
including Python packaging. The final complete suites pass 114/114 on MoltenVK
and 88/88 on OpenGL. The two revised native test drivers also pass three
consecutive focused runs each; the earlier 112/114 fresh-build result is recorded
above rather than treated as a renderer regression. New geometric checks run
without creating a window/device, and the OpenGL context/state regression passes.
Existing Vulkan validation/synchronization-validation coverage passes. The prior
MoltenVK integer-attachment blending diagnostic remains unchanged; no claim is
made that it or the historical intermittent window timeout is fixed.
`git diff --check` is clean. Changes remain uncommitted on Easy3D-Vulkan.


### 2026-11-05 — U2/U5/U6 batch 9: cell-aware source picking and shared OffScreen operations

OpenGL MultiViewer source picking now uses its cell-aware scene-depth hook,
rather than drawing every candidate across the full canvas. Model assignments,
explicit drawable assignments, hidden parents, cell scissors and original source
ownership/provenance are honored. An explicitly assigned drawable remains
pickable when its parent model is hidden, matching the Vulkan counterpart.
Triangles, sphere points and cylinder lines use their existing native shaders;
HUD/dividers/annotation commands never produce a scene pick.

The existing OpenGL protected depth hook now accepts an optional source filter:
`draw_scene_depth(const Camera&, const DrawSource* source = nullptr) const`.
`DrawSource` is the existing model/drawable ownership pair, now shared by both
class branches. Normal depth/preview queries render the complete assigned scene;
source queries render the matching candidate. Custom OpenGL subclasses overriding
this migration-era hook must update the signature and honor the filter for source
picking. No new public picking overload, host wrapper or viewer helper class is
introduced. Cell bounds are computed from the query target, supporting odd/DPI
sizes, pending resize and scaled depth previews.

`Viewer::unproject_pixel()` now has one shared implementation. It validates
framebuffer coordinates/depth and delegates the pixel center through the existing
virtual coordinate API. MultiViewer inherits it and resolves its cell through
`unproject_point()`; its redundant Vulkan pixel override is removed. OpenGL
triangle provenance recovery and returned world points use this same cell-aware
path. Custom camera matrices and the inherited logical point-under-pixel contract
remain intact.

OffScreen exposes the already shared Viewer operations under either backend:
picking/results, GPU point resource/selection, pixel and continuous coordinate
conversion, point-under-pixel, annotations and effective clipping planes. Protected
inheritance is unchanged. Its viewer size reports the requested canvas dimensions
and its DPI is always one, independently of the hidden OpenGL window's display
scale and native callbacks. OpenGL scene clearing now clears user annotations,
matching Vulkan, while retained point snapshots remain usable on their owning
host. Native capture/scan/device access and explicit per-host plane configuration
remain Vulkan extensions; no scanner abstraction or Tutorial 404-specific core
API is added. OpenGL OffScreen still requires its existing hidden GLFW context;
legacy file-render activation behavior is unchanged, while the shared query,
selection and annotation-setting operations restore the caller context.

The existing root multi-view regression now exercises source picking on both
backends, not only Vulkan: source model/drawable identity, triangle face indices,
pixel-center world reconstruction, custom matrices, hidden-parent explicit
assignments and oversized impostor scissoring. The new root
`offscreen_query_test.cpp` exercises two offscreen hosts interleaved with a window,
shared coordinate/query agreement and ownership, camera/pivot preservation,
1x/4x color MSAA with stable picking depth, 1.5x transparent annotations, native
callback/resize/DPI behavior, GPU selection and attribute-only point reuse, retained
selection snapshots after scene clearing, annotation clearing and invalid depth.
Existing query, primitive picking, annotation/depth-preview and file-output tests
remain enabled. All tests stay under root tests and use the sole build-tests option.

Remaining work includes Tutorial 404, original GUI model/point-cloud pickers,
mesh GPU/rasterization parity, effects/native GUI integration, shared capture and
the TextRenderer/Texture audit. Build configurations remain exclusive and the
IDE's OpenGL configuration is preserved.

Validation on this Mac: complete Vulkan-only and OpenGL-only builds succeed,
including Python packaging. All 115 MoltenVK tests and all 89 OpenGL tests pass.
Focused query/preview/picking suites also pass (six Vulkan and five OpenGL tests).
The MoltenVK run uses the existing validation/synchronization-validation harness;
new offscreen device counters remain zero. The existing integer-attachment driver
diagnostic and historical window-test caveat remain unchanged. The unrelated
CMake-generated release-date change is excluded from this batch.
`git diff --check` is clean; work remains uncommitted on Easy3D-Vulkan.


### 2026-11-05 — U2/U5/U6 batch 10: shared capture and selector-free virtual scanner

`Viewer::capture()` and `capture(samples)` now work in either exclusive backend
build and are exposed by OffScreen. Raw RGBA includes user annotations; depth and
object IDs come from an independent single-sample scene pass. Color MSAA, guides,
HUD, screen-space lines and annotations do not contaminate scene metadata. Object
IDs index models, followed by standalone drawables, including repeated MultiViewer
assignments. Vulkan retains primitive IDs; OpenGL explicitly reports UINT32_MAX
for unavailable primitive IDs, rather than inventing provenance. Existing source
picking continues to return drawable/face information independently.

OpenGL reuses its drawable shaders and source-aware scene hook for capture, with
per-source depth readback/merging. This synchronous implementation favors parity
and reuses existing code; full-frame per-source readback remains a performance
limitation for many drawables. The protected migration-era `draw_scene_depth`
hook becomes `draw_scene(snapshot, source, guides)` so capture and queries share
cell assignments, custom matrices and scissoring. MultiViewer includes its divider
in capture color and preserves scene-only metadata. OffScreen and MultiViewer
omit window HUD, while retaining user annotations. Query state now also isolates
multisampling and unpack buffers/layouts, including cold texture uploads.

Tutorial 404 uses shared capture and performs pixel-center world reconstruction
inside the tutorial. Its noise toggle, acquisition camera/pivot/scene bounds and
clipping-guide placement are preserved when attaching the result. No scanning
method is added to ViewerBase. The last EASY3D_TUTORIAL_USES_VULKAN use and its
viewer.h definition are removed; effect tutorials 501–505 remain separately gated
on missing Vulkan effects, rather than being claimed complete.

Root capture regressions cover both backends, scene color/object ownership,
1x/4x depth/ID stability, analytic sphere depth versus picking, annotation alpha,
clear-scene behavior, caller pixel-transfer state, camera preservation and the
actual Tutorial 404 scan. The existing multi-view capture regression now runs on
OpenGL too, checking model/standalone IDs, dividers and large-point scissors.
The existing MoltenVK scanner regression retains its exact point-cloud oracle.

Remaining priorities are the original model/point-cloud GUI picker counterparts,
mesh GPU/rasterization parity, TextRenderer/Texture audit, effects and native GUI
integration. One-backend build policy and the IDE OpenGL configuration are unchanged.

Validation on this Mac: full Vulkan-only and OpenGL-only builds succeed, including
Python packaging. All 116 MoltenVK tests and all 90 OpenGL tests pass. Focused
capture/scanner tests also pass; the MoltenVK suite uses the existing validation
and synchronization-validation harness and capture device error counters remain
zero. The longstanding MoltenVK integer-attachment diagnostic is unchanged.
`git diff --check` is clean. Work remains uncommitted on Easy3D-Vulkan, preserving
the release-date edit that was already present when this batch began.

### 2026-11-05 — U3/W10 batch 11: camera-based GUI pickers and OpenGL frame clearing

The existing camera-based ModelPicker and PointCloudPicker APIs now build on
both backends. Vulkan rasterizes visible candidates using the renderer's
existing offscreen device and drawable cache. Point picks preserve source
slots through indexing and deletion. Vulkan rectangle and lasso selection
use the existing GPU polygon test and reuse cached drawable positions within
the picker. Camera-only pickers own their offscreen device, so they have a
separate cache from a Viewer. Point clouds without a drawable build a point
snapshot for the query. OpenGL keeps its CPU region selection for these legacy
camera-only APIs, skipping deleted vertices. Tutorial 403 continues to use
shared GPU selection on both backends.

OpenGL model and point GPU queries now restore caller state. Point picking
passes the vertex slot explicitly to the shader and uses the drawable's
transform and clipping planes. The new paired scene picker test covers
visibility, overlapping points, deleted and indexed slots, manipulation,
clipping, and additive and subtractive region selection.

Tutorials 207, 306, 309, 403, 405 and 506 call the base pre-draw hook before
preparing annotations, restoring OpenGL's per-frame clear. The portable
selection regression seeds stale color and depth and verifies that Tutorial
403 clears both with and without an active lasso.

Mesh raster parity, Mapple, Qt/wx, effects and the Tutorial 207 Vulkan frame
rate investigation remain open.

Both exclusive builds completed on this Mac. All 91 OpenGL tests and all 117
MoltenVK tests passed. `git diff --check` is clean.

### 2026-11-05 — U6/W10 batch 12: single-pixel Vulkan scene queries

Vulkan Viewer and OffScreen picking, logical point-under-pixel queries, and
camera-based model and point-cloud pickers now use the renderer's ID/depth pass
for a single framebuffer pixel. The pass retains the original viewport and
draw order, scissors to the queried pixel, and copies only eight bytes of IDs
and four bytes of depth. It skips annotations and uses its own cached target,
so hover queries no longer replace the presentation target. The query still
processes scene vertices and retains framebuffer-sized GPU attachments.
Full capture and snapshots keep their existing readback contracts.

Ordinary multisampled presentation skips the separate center-sample ID pass.
Captures and on-screen depth previews still generate scene metadata as needed.
The picker regression compares full captures with pixel queries for triangles,
plain points, spheres, surfels, lines, cylinders and cones in offset
viewports. Existing multi-view, clipping, query and capture tests cover
ownership, custom matrices and interaction with annotations.

A warmed MoltenVK benchmark used Tutorial 207's 479,187-point cloud with
five-pixel points at 1600×1200. A full capture took 170–173 ms per query.
Single-pixel sampling took 2.3–2.8 ms, with the same depth checksum. This
measures depth acquisition in isolation from presentation.

The next refinement enables Vulkan's optional `largePoints` feature when a
device exposes it and uses the native point pipeline for plain points within
the reported size limit. That keeps the six-vertex portable expansion as the
fallback, including for sphere and surfel impostors. It eliminates the
expansion overhead for Tutorial 207 on capable devices while retaining the
same point size, depth and picking behavior everywhere else. The remaining
MoltenVK frame-rate work is therefore isolated to its portable fallback and
full 4× MSAA point rasterization rather than the hover readback.

Windowed Vulkan presentation requests `VK_PRESENT_MODE_FIFO_KHR`, the display-rate
choice; the OpenGL backend's counterpart is `glfwSwapInterval(1)`, and both call
sites carry a comment that explains the two behaviors and how to switch between
them. Revised 2026-12-09: the swapchain used to prefer mailbox mode when the
surface offered it and fall back to FIFO. Mailbox keeps only the newest finished
image, which trims present latency by up to one refresh interval, but it also lets
the loop run ahead of the display. Both modes are synchronized to display refresh;
mailbox only decides how many frames are built between two refreshes. After
Mapple's overlay uploads stopped recurring, the Vulkan build reported more than
1000 frames per second on a 60 Hz panel, while the same UI on OpenGL reported 60:
roughly 1400 frames per second were built, submitted and dropped unseen, at a cost
in power, heat and fan noise, and the viewer's frame-rate readout reported the
production rate instead of the displayed rate. FIFO removes that waste, holds both
backends at the display rate and makes their readouts comparable. The price is up
to one refresh interval of extra present latency (16.7 ms at 60 Hz), the same wait
the OpenGL backend already takes in every frame. FIFO is the one mode every Vulkan
implementation must support, so the present-mode query and the mailbox fallback are
gone.

On this Mac, where MoltenVK exposes `largePoints` and where the swapchain then took
mailbox presentation, the same warmed hover-and-draw benchmark reaches about 70 FPS
at 1600×1200 with 4× MSAA. The focused Vulkan render, scene, picking and Tutorial
207 regressions pass with that path.

### 2026-11-05 — W10 batch 13: depth-sorted scene transparency and Tutorial 504

`DrawCommand` has a scene `transparent` flag. Marked commands must be triangle
geometry, non-overlay and carry an alpha in [0,1]. After opaque scene geometry,
the color pass draws them with a dedicated pipeline that blends straight alpha
against the color attachment while the integer ID attachment still replaces its
value, so picking returns the nearest surface. Transparent commands are ordered
far to near by the clip-space depth of the geometry center and still test and
write depth. The ID-only picking pass ignores the flag and draws them normally.

The pipeline is created only when the device exposes `independentBlend`, which
MoltenVK does. The renderer then rejects the flag explicitly when the feature is
unavailable instead of silently compositing incorrectly. Pipelines are created
per color pass alongside the opaque variants.

The legacy `Transparency` class now exists in the Vulkan branch with the same
API. `AverageColorBlending` and `DualDepthPeeling` construct with a camera and
forward `draw()` to a camera-keyed callback installed by `Viewer`. Both the
windowed and offscreen `Viewer` constructors register the callback, and the
destructor unregisters it before releasing the device. `Viewer::draw_transparency()`
marks only the requested triangle drawables as transparent and presents the
combined frame, so the tutorial's existing `draw()` override works unchanged.

`Tutorial_504_Transparency` is enabled on both backends. On Vulkan the two
legacy methods currently produce the same depth-sorted, straight-alpha result;
true average-color accumulation and dual-depth peeling remain separate W10
work. Sorting is per command by geometry-center depth, not per triangle, and the
`TrianglesDrawable` color/opacity is used unchanged.

`vulkan.transparency` renders full-screen rectangles at one and four samples and
checks the composited color (0,64,128), far-to-near order independence, nearest
IDs/depth, opaque occlusion, blending over opaque geometry, alpha-one behavior,
single-pixel queries and rejection of lines, overlays and out-of-range alpha.
`vulkan.tutorial504` exercises the real tutorial through the viewer callback.

Both exclusive builds completed on this Mac. All 90 OpenGL tests and all 119
MoltenVK tests passed; `opengl.imgui` failed once in the full run and passed on
re-run. The transparency tests also pass with validation and synchronization
validation. `git diff --check` is clean.

### 2026-11-05 — W10 batch 14: eye-dome lighting and Tutorial 505

`DrawCommand` has an `eye_dome_lighting` overlay flag. Such a command must be a
flat overlay (no scene-depth testing, independent depth or image texture) and
travel with a full-screen quad using the depth-texture UV convention. Its color
carries `(near plane, far plane, scene size)`, because overlay shaders already
multiply the white vertex color by the command tint; `Push` is unchanged.

The renderer treats the flag as another user of this frame's scene depth, so the
color pass gains the same depth-texture variant used by the depth preview. When
enabled, a dedicated pipeline is created for the final subpass from the existing
overlay vertex shader and a new `edl.frag`. It samples the center-sample depth at
eight directions with 1- and 4-pixel taps and blends the result multiplicatively:
a black source with `SRC_ALPHA/ONE_MINUS_SRC_ALPHA` yields `dst * luminance`,
while the destination alpha is preserved. Background and flat surfaces have zero
neighbor depth difference and keep their color.

The EDL math follows the OpenGL implementation and VTK: perspective
unprojection, `obscurance = max(0, t - zj)/d`, factor `exp(-5*20*sum)` and a
0.3 mix of the fine and coarse resolutions. The two OpenGL offscreen resolutions
and the bilateral filter are approximated by the two tap radii in one pass; those
approximations are the remaining visual, not structural, difference.

The Vulkan `EyeDomeLighting` keeps the class API. `begin()` computes the near and
far planes (perspective camera values, or the OpenGL `2r`/`10r` approximation for
orthographic) and the scene size, then publishes them in a camera-keyed registry;
`end()` and the destructor clear the entry. `Viewer::draw()` reads the active
parameters and prepends the EDL command, so the legacy `begin(); draw(); end();`
pattern works unchanged. `graphics::shape::draw_eye_dome_lighting()` builds the
command. `Tutorial_505_EyeDomeLighting` now calls `Viewer::draw()` between
`begin()` and `end()` on both backends instead of issuing OpenGL-only point
draws, and is enabled in both tutorial builds and native smoke tests.

`vulkan.eyedomelighting` checks untouched background and flat surfaces, darkened
near silhouettes with untouched far sides, preserved alpha, one and four samples,
a frame combining EDL with a depth preview, preserved IDs/depth, and rejection of
invalid flags and non-positive parameters. `vulkan.tutorial505` exercises the real
tutorial. All 121 MoltenVK tests and all 90 OpenGL tests pass on this Mac
(2026-11-05); the new tests also pass with validation and synchronization
validation. The U3 table entry that lists `EyeDomeLighting` without a Vulkan
counterpart is superseded by this batch.

### 2026-11-05 — W10 batch 15: depth-based AO and Tutorial 501

`DrawCommand` has an `ambient_occlusion` overlay flag. Like EDL, such a command
must be a flat overlay (no scene-depth testing, independent depth or image
texture) and travel with a full-screen quad using the depth-texture UV
convention. Its color carries `(view-space radius, bias)` and `projection` is the
scene's OpenGL-convention camera projection; `Push` is unchanged.

The Vulkan effect is depth-only: the new `ao.frag` reconstructs view positions
from this frame's center-sample scene depth and derives view-space normals with
screen-space derivatives, so no second scene or G-buffer pass is needed. It
builds a tangent frame per pixel and probes a 16-sample cosine-weighted
hemisphere kernel scaled by the world-space radius, range-checking each probe
against the reconstructed blocker depth. The final subpass reuses the existing
depth-texture pass variant and multiplicative blend (`dst * (1-occlusion)`),
preserving scene alpha, depth and picking IDs. `material.inverse_projection` and
`projection` come from the already-bound overlay `ImpostorUniform`, avoiding a
push-constant stage change. Background pixels stay untouched because their depth
is one.

`graphics::shape::draw_ambient_occlusion()` builds the command and validates the
frame size, positive radius, non-negative bias and finite projection. The Vulkan
`AmbientOcclusion` keeps the class API: `begin()` computes
`radius = sceneRadius * radius_`, the bias and the camera projection and
publishes them in a camera-keyed registry; `end()` and the destructor clear the
entry. `Viewer::draw()` reads the active parameters and prepends the AO command
to the frame, so the legacy `begin(); draw(); end();` pattern works unchanged and
AO composes with EDL in one frame without shading ordinary overlays.

On OpenGL the original geometry/AO/blur algorithm is kept. `begin()` sizes the
existing offscreen targets from the current viewport, runs the geometry pass and
binds a projection target for `Viewer::draw()`; `end()` runs AO and the blur,
then composes the scene color with the blurred AO factor through the existing
`edl/edl_compose` multiply shader, restoring depth/blend state and the
previously bound framebuffer. The tutorial's AO debug preview is dropped, and
AO now also applies to annotations drawn inside `Viewer::draw()`.
`Tutorial_501_AmbientOcclusion` calls `Viewer::draw()` between `begin()` and
`end()` on both backends and is enabled in both tutorial builds and native smoke
tests; only Tutorials 502/503 remain gated.

`vulkan.ambientocclusion` checks untouched background and flat surfaces,
darkened near silhouettes with untouched far sides, preserved alpha, one and
four samples, a frame combining AO with EDL and a depth preview, preserved
IDs/depth, and rejection of invalid flags and parameters. All 123 MoltenVK
tests and all 90 OpenGL tests pass on this Mac (2026-11-05); the new test also
passes with validation and synchronization validation. The U3 table entry listing
`AmbientOcclusion` without a Vulkan counterpart is superseded by this batch.

### 2026-11-05 — W10 batch 16: hard/soft shadows and Tutorials 502/503

`DrawCommand` gained four shadow fields: `shadow_caster` marks scene triangles
that must also be rasterized into the light-space map, `shadow_background`
marks the unlit receiver plane appended behind the scene, and `shadow` marks the
full-screen comparison overlay carrying `shadow_matrix` (camera clip space to
shadow texture space) and `shadow_map_size`. In Vulkan the overlay is a flat
overlay without an image texture; its color carries `(darkness, softness,
light_near, light_far)`. Scene commands may still be transparent, textured or
clipped, since the shadow map has its own depth-only pipeline.

The Vulkan device renders the map before the scene into a sampled D32 image
(`ShadowMap`): depth-only `shadow.vert` + `shadow_depth.frag`, the shared vertex
buffer/topology layout, dynamic viewport/scissor, `LESS` depth test and write,
external dependencies for the map's initial/final layouts, and no color
attachments. `shadow.vert` writes `(2x-w, 2y-w, z, w)` because the caster MVP
(`shadow_matrix * drawable MVP`) already yields light texture coordinates, with
the z already in Vulkan's [0,1]. Casters are encoded first, then the scene, then
the overlay. The shadow map uses descriptor-set binding 1 (`set 0` binding 0 is
the image texture or scene depth); the pool now holds 2,052 combined-image
samplers and 1,032 sets, and bound views are refreshed when the map size
changes.

`shadow.frag` reconstructs the camera's OpenGL-convention clip position from
`(2u-1, 1-2v, 2d-1, 1)`, maps it with `material.shadow`, and compares
`coord.z-0.005`. `SoftShadow` reuses the same shader: a 16-tap golden-angle
blocker search estimates the average blocker depth and derives the penumbra
radius from `softness`, then a 16-tap PCF filters the result; `Shadow` passes
zero softness, yielding a single comparison. Darkening blends as
`visibility=(1-darkness)+visibility*darkness`, so darkness 0 is a no-op.

The Vulkan `Shadow` keeps the original API. `begin()` stores the camera-keyed
surface list and publishes `FrameData` (matrix, background corners/color, map
size, darkness, softness, near/far); `end()` and the destructor clear it, and a
new `Shadow::active(camera)` exposes it to `Viewer::draw()`. The viewer marks
the matching scene sources as casters, appends the virtual background as an
ordinary unlit scene command with object ID `UINT32_MAX`, and prepends the
shadow overlay, so picking IDs and depth remain the scene's. On OpenGL the
original two-pass algorithm is kept; `Viewer::draw()` now skips registered
surfaces in the model loop and invokes `Shadow::draw()` once, so the legacy
`begin(); draw(); end();` tutorial pattern works identically on both backends.
Tutorials 502/503 call that pattern and are enabled in both builds and native
smoke tests; their Vulkan gates are removed.

`vulkan.shadow` uses a synthetic identity-camera scene whose light matrix maps
the full screen: it checks darkening behind a caster, untouched lit regions and
caster pixels, background ID preservation, unchanged IDs/depth, one and four
samples, hard and soft filters, darkness 0 as a no-op, and rejection of invalid
flags, map sizes, colors, non-finite matrices, non-triangle casters and foreground
IDs. All 126 MoltenVK tests and all 91 OpenGL tests pass on this Mac
(2026-11-05; `vulkan.imgui`/`opengl.imgui` each failed once under full-suite load
and pass in isolation and on re-run). The U3 table entry listing `Shadow` and
`SoftShadow` without a Vulkan counterpart is superseded by this batch.

### 2026-11-05 — W10 batch 17: coplanar mesh-edge depth-bias parity

`DrawCommand` has a `depth_bias` hint. `Viewer::draw_commands()` sets it on a
model's triangle commands when that model also has at least one visible line
drawable, mirroring the OpenGL viewer's per-model check and its
`glPolygonOffset(0.5, -0.0001)` around the filled surface pass. The OpenGL
sources and their offscreen query paths are unchanged, so both backends now
keep coplanar edges visible without per-algorithm offsets.

The Vulkan scene pipelines enable `depthBiasEnable` and add
`VK_DYNAMIC_STATE_DEPTH_BIAS`; `vkCmdSetDepthBias(-0.0001, 0, 0.5)` expresses
the OpenGL unit and slope factors and is set per draw (zero for unbiased
draws, overlays and transparent commands). The ID/query pass deliberately
keeps unbiased surfaces, so picking matches the OpenGL picker, which never
applied the polygon offset while rendering IDs. `vkCmdSetDepthBias` joins the
required dispatch entry points.

`vulkan.scene` now renders the bunny with red faces and blue edges: it captures
the wireframe alone, then the filled frame, and requires at least 95% of more
than 200 edge pixels to remain blue. Without bias the check fails; with bias it
passes, also under validation. All 126 MoltenVK tests and all 91 OpenGL tests
pass on this Mac (2026-11-05).

### 2026-11-05 — W10 batch 18: per-triangle transparency ordering

Transparent scene triangles are now ordered far to near inside each drawable,
not only between drawables. `prepare()` sorts a triangle list by the clip-space
depth of its centroid (`0.5 * (z + w)`, the same metric used for drawable
ordering) and uploads the resulting source triangle order to a host-visible
index buffer. The blended pipeline draws it with `vkCmdDrawIndexed`, while the
ID/query pass keeps the original triangle order, so picking still reports the
same object, primitive and depth. The vertex stream is unchanged: each vertex
already carries its source primitive ID, so reordering indices does not alter
reported IDs. Transparent commands also keep the zero depth bias that the
OpenGL transparency passes use, even when the same model draws visible lines.

`vulkan.transparency` now renders one drawable whose near quad precedes its far
quad in the vertex buffer and requires the same far-to-near composite as two
separately sorted drawables. Without the per-triangle order the near surface
alone blends and the probe fails; with it the image matches, and IDs/depth stay
on the near surface, also under validation and synchronization validation.

All 126 MoltenVK tests (run at `-j2`) and all 91 OpenGL tests pass on this Mac
(2026-11-05). Under high parallel load the pre-existing `vulkan.callbacks` and
`vulkan.imgui` window tests can time out; both pass in isolation and at `-j2`.

### 2026-11-05 — W10 batch 19: GPU-only picking on both backends

Picking is now a single rasterized ID/depth query on both backends; the CPU
fallbacks and capability flags are gone. `Picker` no longer carries
`use_gpu_if_supported_`, `PointCloudPicker::resolution()`/`set_resolution()` and
its nearest-projected-vertex fallback are removed, and a missing selection
shader raises an error instead of silently switching implementations. The
picker classes remain camera-backed facades: `Viewer::pick()` owns the backend
device and the pickers operate on the supplied mesh, drawable and camera
coordinates.

`SurfaceMeshPicker` and OpenGL `Viewer::pick()` render the visible triangle
drawable with `selection/selection_single_primitive`, which encodes
`gl_PrimitiveID` into RGBA, then read one pixel from the shared ID/depth
framebuffer. White is the no-hit sentinel and ID 0 is valid, so background
pixels are distinguished from the first primitive. `f:triangle_range` maps the
rasterized primitive back to its `SurfaceMesh` face; Vulkan keeps its
`RenderDevice::sample_pixel()` contract and prefers the drawable's
`source_faces` mirror before falling back to the same range map. This uses the
native drawables, so indexed triangle lists, concave/nonplanar tessellation,
manipulation, renderer/drawable visibility and clipping all match rendering.

The selection shader now mirrors the scene clipping uniforms
(`clippingPlaneEnabled`, `crossSectionEnabled`, `clippingPlane0/1`,
`planeClippingDiscard`) and discards clipped fragments, so the depth winner and
the reported primitive agree when a clipping plane or cross-section is active.
OpenGL `MultiViewer` overrides the new `prepare_pick_view()` hook so the ID pass
is rendered with the queried cell's viewport and scissor rather than the cell
left active by the depth pass.

`picked_point()` returns the surface point sampled by the last successful pick
and validates the originating model, face and pixel; stale, detached or
out-of-bounds results return the zero vector instead of re-intersecting
occluded geometry. `Viewer::PickResult` keeps `primitive = UINT32_MAX` for
points/lines on OpenGL, where no rasterized primitive ID is produced.

`gui.meshpicker` is now backend-free contract coverage (DPI, invalid pixels,
region selection, transforms, clipping); `vulkan.meshpicker` and
`opengl.meshpicker` drive a real context and cover deleted front-most faces,
nonplanar/concave polygons, renderer/drawable visibility, buffer edits,
clipping/cross-section, perspective/rotation, vertex/edge snapping, stale
results and detached meshes. `vulkan.meshpicker` joins the validation-enabled
CTest set, and `vulkan/opengl.portablepick` checks that `Viewer::pick()` reports
`primitive`/`face_index` and preserves GL state and source ownership.

All 127 MoltenVK tests and all 91 OpenGL tests pass on this Mac at `-j2`
(2026-11-05). At `-j4`, one `vulkan.pointselectionviewer` guide-render check
missed once; it passes in isolation and at `-j2`. The focused picking suites
pass 13/13 (Vulkan) and 8/8 (OpenGL). `git diff --check` is clean. The batch-8
"Vulkan uses geometric CPU picking" and batch-10 "OpenGL explicitly reports
UINT32_MAX for unavailable primitive IDs" statements are superseded for mesh
triangles; OpenGL capture and point/line picks still report `UINT32_MAX`.

### 2026-11-05 — W10 batch 20: GPU point-cloud region selection and picking docs

`PointCloudPicker::pick_vertices()` (rectangle and lasso) is now GPU-only on
both backends, matching the existing single-pixel `pick_vertex()`. The previous
CPU implementations are kept under `#if 0` in `picker_point_cloud.cpp` only as
an archive of the reference semantics; no build takes that path. Result
semantics are unchanged: renderer/drawable visibility gates the query, the
model or drawable transform is applied, world-space clipping planes are
converted to the local frame, indexed drawables select through their source
slots, `v:select` is used as the input mask and written back, and the selection
count is logged.

On Vulkan the request is evaluated by `RenderDevice::select_points()`, which
fills the existing compute shader with the drawable's point storage buffers.
On OpenGL it uses `opengl::PointSelector`: a vertex shader runs under transform
feedback with one invocation per 32-bit result word. That invocation reads the
32 source positions from a texture-buffer view of the rendering VBO (no CPU
upload), projects and clips them, applies the even-odd polygon test in top-left
pixel coordinates, and writes the packed word; only the active-word mask is
read back with `glGetBufferSubData()`. Region selection therefore needs no
`Viewer`, only a current context, and the picker owns its selector. The picker
wraps the pass in `opengl::QueryState`, because the selector saves transform
feedback and texture state but deliberately not program/VAO/array-buffer
bindings.

A point cloud without rendering buffers (detached model) still supports region
selection. The picker builds a synthetic `graphics::PointData` with one
position per source slot (NaN for deleted slots), uploads it to a temporary GPU
buffer, and runs the same selection shader; both shaders reject non-finite clip
coordinates, so deleted slots can never be selected. Lazy buffer extraction is
triggered from `PointSelector::points(drawable)` and the drawable revision is
read after the refresh, so a new snapshot is created whenever the VBO changes;
`Drawable` grants the selector friendship for that access.

Naming cleanup: `SurfaceMeshPicker::pick_face_gpu` is now `pick_face_impl` and
the test entry `gpu_tests()` is now `rendered_tests()` (the `--gpu` CTest
argument is unchanged for CMake compatibility). The picking documentation now
explains the rasterized primitive-ID query and the parallel region projection
for readers without a graphics background, and describes the OpenGL
framebuffer/transform-feedback and Vulkan `RenderDevice` implementations in
`picker.h`, both picker headers and sources, `opengl/point_selection.cpp`, and
the two `Viewer::pick()` bodies. The division of work is stated explicitly:
pickers are scene-independent tools taking a borrowed camera and a
caller-supplied model, while `Viewer::pick()` answers a whole-scene query
because the viewer already owns every model, drawable and the device/context.

All 127 MoltenVK tests and all 91 OpenGL tests pass on this Mac at `-j2`
(2026-11-05). The focused picking/selection suites pass 11/11 (Vulkan) and 7/7
(OpenGL). `git diff --check` is clean.

### 2026-11-05 — W10 batch 21: hard/soft shadow quality parity

Hard shadows now share one footprint on both backends. The OpenGL shader
(`shadow/shadow_rendering.frag`) samples its `sampler2DShadow` at four offsets
of ±0.75 texel instead of once; each tap already filters a 2x2 depth quad, so
the combined edge softens over the same area the Vulkan pass covers. Vulkan
(`shadow.frag`) adds `compare_filtered()`: it fetches the 2x2 texels behind a
coordinate, compares each against the biased receiver depth, and bilinearly
blends the comparison results. That reproduces the "compare first, then
interpolate" behavior of `sampler2DShadow`, which a plain linear depth sampler
cannot express, and `hard_visibility()` applies it at the same ±0.75-texel
offsets. Blockers are still found with the raw, linearly sampled stored depth.

Soft shadows use PCSS on both backends with the same per-pixel kernel rotation.
A small interleaved-gradient-noise function rotates the sparse Poisson disk per
pixel, so a fixed pattern's static banding becomes low-level noise that the taps
average out. Both paths also clamp the search and filter radii to at least one
shadow-map texel, which removes the sub-texel blockiness that appeared in narrow
penumbrae. Vulkan raises the pass from 16/16 to 32 blocker-search and 64 filter
taps and filters with `compare_filtered()`; the OpenGL
`soft_shadow_rendering.frag` keeps its configurable 64/128 Poisson default and
gains the rotation and radius clamp. Vulkan still uses half of the OpenGL tap
count to keep one full-screen pass affordable, so very large penumbrae can
differ slightly in noise level, but the shadow shape and edge smoothness now
match.

Visual checks with Tutorials 502/503 on OpenGL confirm the previous floor moiré
and stair-stepped edges are gone. Vulkan snapshots cannot show tutorial-driven
effects because `Viewer::render()` builds commands directly instead of calling
the virtual `draw()` that brackets `Shadow::begin/end`; this pre-existing
snapshot limitation is recorded in ToDo.md and is not part of this batch.

All 127 MoltenVK tests and all 91 OpenGL tests pass on this Mac at `-j2`
(2026-11-05); the focused shadow suites pass 4/4 (Vulkan) and 3/3 (OpenGL).
`git diff --check` is clean.

### 2026-11-05 — W10 batch 23: one snapshot implementation

Vulkan file snapshots now live in `easy3d/viewer/snapshot.cpp`, next to the
OpenGL body, instead of in a separate `Viewer::render()` in `viewer.cpp`. The
implementation mirrors the OpenGL setup (camera copy, output size, expand/crop)
and then calls `RenderDevice::render()` with `frame_commands()`.
`Viewer::render()` and the capture-target machinery are gone, so `snapshot()`
is again the only implementation of a file snapshot, and `OffScreen::render()`
simply delegates to it on both backends.

`frame_commands()` is the single place that assembles a frame: scene commands
from `draw_commands()`, the annotations, and the HUD overlays, with overlay
viewports scaled to the output size. Live presentation, snapshots and
`draw_transparency()` all go through it, so a saved frame matches the window
content. `Viewer::draw()` returns to plain presentation.

Because a snapshot renders commands directly instead of calling the virtual
`draw()`, effects that a tutorial brackets inside `draw()`
(`AmbientOcclusion`, `Shadow`/`SoftShadow`, `EyeDomeLighting` and the
transparency pass) are not part of a Vulkan snapshot. This is the pre-existing
snapshot limitation, recorded in ToDo.md; `Viewer::capture()` is unchanged and
remains a raw scene capture on both backends.

The picker documentation now states the division explicitly: pickers are
scene-independent tools taking a borrowed camera and a caller-supplied model,
while `Viewer::pick()` answers the whole-scene query. A viewer could
instantiate the pickers in principle, but a scene-wide hit still needs one
depth-ordered submission across every model.

All 127 MoltenVK tests and all 91 OpenGL tests pass on this Mac at `-j2`
(2026-11-05). `git diff --check` is clean.

### 2026-11-06 — W10 batch 24: horizon-based ambient occlusion (GTAO) on both backends

Both backends now use ground-truth ambient occlusion instead of the sparse
hemisphere kernel and box blur. For each pixel, eight azimuthal slices march
eight steps along the screen-space projection of the sample radius and record
the sine of the highest elevation above the tangent plane on each side of the
pixel. A slice contributes `1 - 0.5 * (h_left^2 + h_right^2)` of cosine-weighted
visibility, and occluders behind the tangent plane are rejected by the bias.
The horizon term is independent of the slice angle, so the two half-slices need
no sign correction. Samples are confined to a spherical kernel: a depth sample
whose view-space distance from the center is at least the radius is rejected.
The earlier `clamp(radius/distance)` range weight never reached zero, so
geometry across a depth jump beyond the radius still contributed and showed up
as dark strips along silhouettes at small radii (e.g. 0.1). Inside the sphere
that weight was already one, so the hard cutoff loses nothing. The raw term is
denoised by a 5x5 bilateral filter whose plane weight falls off with the
distance from the center tangent plane.

On Vulkan the effect needs a center-sample depth image, so a single-sample
depth+ID prepass now runs whenever AO is active, even without multisampling;
the existing MSAA prepass is reused when samples are greater than one. Two new
compute shaders (`ao_gtao.comp`, `ao_blur.comp`) read the scene depth through a
common `AoParameters` uniform (projection, inverse projection, radius, bias,
size) and write R32F storage images; the view-space normal is reconstructed
from the closest surviving depth neighbor on each axis, which avoids the tilted
normals and AO bleeding across silhouettes that a plain `right - left` gradient
produces. The existing composite pass samples the denoised texture from
binding 2 of the depth descriptor set and writes black with alpha `1 - ao`
using straight-alpha blending. The blurred image returns to
`SHADER_READ_ONLY_OPTIMAL` for the composite, and the next frame transitions it
back to `GENERAL` before the compute dispatches; validation is clean with the
AO test.

On OpenGL `ao/ao.frag` performs the same slices from the depth texture of
the projection buffer and `ao/blur.frag` applies the same bilateral filter to
the same reconstructed positions and normals, so the two backends agree without
kernel or noise textures. The extra geometry pass and the two RGB32F
position/normal targets are gone: one depth fetch replaces the ~24 bytes of
G-buffer traffic per horizon step, which removes the second scene traversal that
made the OpenGL path about six times slower than Vulkan. In bounded render-loop
timing on this Mac, Tutorial 501 at 1600x1200 now completes 240 frames in about
1.1 s on OpenGL and 4.7 s on Vulkan. `AmbientOcclusion::generate()` still
renders the models into the projection buffer itself for callers that need a
standalone AO texture (e.g. Mapple), now drawing them with their regular
shaders since only the depth is consumed. The kernel and noise generation
(`generate_noise`, the random includes and the associated members) are gone;
the `AmbientOcclusion` API, `begin()/end()` contract and the
`edl/edl_compose` composite are unchanged.
Background pixels are returned as one and the OpenGL snapshot comparison shows
pixel-identical background around the model.

`vulkan.ambientocclusion` still checks untouched background and flat surfaces,
darkened near silhouettes with untouched far sides, preserved alpha, one and
four samples, AO with EDL and a depth preview, preserved IDs/depth, and
rejection of invalid flags and parameters. Its near/far quads now sit 0.15
apart so the occluder stays inside the default 0.2 spherical kernel while the
front-surface and flat-surface assertions keep their meaning. Tutorial 501
renders on both backends. All 127 MoltenVK tests and all 91 OpenGL tests pass
on this Mac at `-j2` (2026-11-06); the focused Vulkan AO test passes with
validation and synchronization validation. `git diff --check` is clean.

### 2026-11-06 — W10 batch 25: Python mesh drawable-state coverage

`tests/python/rendering.py` now exercises mesh rendering state through the
packaged module on both backends. A two-triangle OFF fixture places one
front-facing and one back-facing triangle side by side in the plane the default
camera faces; each triangle has its own vertices so normals and primitive
indices stay independent. Two interior probe points are projected with
`Viewer.project_point()`, verified with `point_under_pixel()` and then looked up
in the snapshot through the logical-to-framebuffer scale (2x on this Mac), so
the test does not assume that the two backends frame the model identically.
The probe points sit in the upper half of the viewport, clear of the lower-left
orientation-axes HUD that Vulkan file snapshots include by design (batch 23).

The sequence checks uniform unlit color; selection tinting without lighting;
that primitive-range highlighting is ignored without lighting; that two-sided
lighting with a distinct back color reaches exactly the back-facing side;
that inclusive ranges tint the rasterized primitive order (range 0 and range 1
each change one triangle); that clearing the highlight restores the exact
baseline image; that whole-drawable selection changes both probes; and that a
hidden drawable leaves the background and reports no pick. The exception is
the range-highlight rule: Vulkan previously baked the combined
selection/range strength into the face vertices regardless of lighting, so an
unlit drawable with an active range was tinted, while the OpenGL reference
applies ranges only in the lit branch of `surface.frag`. The Vulkan per-vertex
marking now includes the range strength only when lighting is enabled, and the
geometry cache keys on the lighting flag for selected/highlighted drawables.

The Python test passes against the OpenGL and Vulkan packaged modules on this
Mac; all 91 OpenGL tests and all 127 MoltenVK tests pass at `-j2`.
`git diff --check` is clean.

One cross-backend difference surfaced while choosing the probes and is left
for a follow-up decision: Vulkan file snapshots include the viewer 3D/2D HUD
(`viewer_3d_overlays`, `viewer_overlays`) when `snapshot_hud_` is true, while
the OpenGL file snapshot renders the scene, guides and camera-path annotations
without the `post_draw()` HUD. `Viewer::capture()` includes the HUD on both
backends. The Python test avoids the HUD region instead of encoding either
policy.

### 2026-11-06 — W10 batch 26: packaged-Python raster parity

Batch 25 covered drawable state through a `Viewer` window, where the logical
probe coordinates need a framebuffer scale and the HUD constrains where probes
may go. This batch adds `check_raster_states()` to `tests/python/rendering.py`,
which uses `OffScreen` at DPI 1 so the camera screen size equals the image size
on both backends, the snapshot contains only the scene, and
`Camera.projectedCoordinatesOf()` maps world points directly to image rows
(`projectedCoordinatesOf()` and `bitmap()` share top-down rows). The camera is
orthographic over the `[-1, 1]` box, with no model-derived bounding box, so
framing cannot differ between backends.

Three snapshots are compared through the packaged module:

- A triangle with per-vertex red/green/blue colors, rendered unlit. Probes sit
  80% toward each vertex and must be dominated by that vertex's channel, which
  exercises interpolation across the primitive rather than uniform state.
- A quad textured from a saved 4x1 image (red, green, blue, yellow). Probes at
  the four texel centers must keep their texel's dominant color, covering image
  upload orientation and the LINEAR file-texture filter.
- The same quad with `set_texture(path, repeat=True)` and
  `set_texture_repeat(3)`. Three probes one third of the quad apart must agree
  within 16/255 and stay green-dominant, covering the `texcoord * repeat`
  scale, the REPEAT wrap, and its periodicity; the first probe also differs
  from the clamp image at the same point, so the uniform is demonstrably
  applied.

Both packaged modules produced identical probe values on this Mac; no renderer
change was needed. The same run also verifies `delete_drawable()` releases the
standalone drawables. All 91 OpenGL tests and all 127 MoltenVK tests pass at
`-j2` (2026-11-06). `git diff --check` is clean.

### 2026-11-06 — one-place sampler2D fallback in `ShaderProgram::bind()`

Apple's driver logs `GLD_TEXTURE_INDEX_2D is unloadable ... using zero texture`
whenever a shader has an active `sampler2D` whose unit holds no complete
texture, even if the uniform's branch (`use_texture`, `aoEnabled`) is
disabled. Commit 4133d9f2 silenced this at the three affected call sites (the
surface-shader draw, the Mapple corner axes, the checker-sphere widget), which
meant every new use of such a shader needed the same boilerplate.

The fix now lives at the one place every OpenGL program passes through.
`ShaderProgram` records the texture unit of each active `GL_SAMPLER_2D` uniform
while enumerating uniforms (`set_uniform(name, unit)` keeps the record current,
so `bind_texture()`'s unit is tracked too). `bind()` then binds
`TextureManager::request_white()` — a cached 1x1 RGBA texture — to each recorded
unit before returning. Both the active unit and its previous 2D binding are
saved and restored around the operation, including the lazy first-use upload.

Real textures are unaffected because every path in Easy3D binds them *after*
`bind()`; the defaults only cover units that would otherwise stay empty. This is
also why the fallback is re-established on each `bind()` instead of once at
link time: `release_texture()` and `Texture::opengl_upload()` leave unit 0
bound to 0. `GL_SAMPLER_BUFFER` (2D point selection) and `GL_SAMPLER_2D_SHADOW`
(shadow maps) are deliberately skipped, since a color texture in those slots
would be a type mismatch.

The per-call-site fallbacks were removed from `drawable_triangles.cpp`,
`applications/Mapple/paint_canvas.cpp` and
`applications/Mapple/widgets/widget_checker_sphere.cpp`; `request_white()`'s
only caller is now `ShaderProgram::bind()`. The packaged Python run on OpenGL
prints no sampler warning, and all 91 OpenGL tests, the 90 tests of the
Qt-enabled OpenGL tree (with the `Mapple` target built), and all 127 MoltenVK
tests pass at `-j2` (2026-11-06). `git diff --check` is clean.

### 2026-11-06 — W10 batch 27: order-independent transparency on Vulkan

On OpenGL `AverageColorBlending` and `DualDepthPeeling` produce visibly
different images, but on Vulkan both legacy classes ended up in the same
depth-sorted straight-alpha pass of batch 18, so they rendered identically. This
batch gives the Vulkan device real accumulation and peeling.

The choice is made per frame rather than per drawable, because both methods need
their own targets for the whole scene. `RenderDevice::render()` and `present()`
take `graphics::TransparencyMethod { sorted, average, peeling }` plus a
`peel_layers` bound; both parameters are defaulted, so every existing caller is
unchanged. `Viewer::draw_transparency(surfaces, method, peels)` maps `method` 1
to `average` and 2 to `peeling`, and the legacy classes now call
`render_frame(camera_, surfaces, 1, 0)` and
`render_frame(camera_, surfaces, 2, max_peels_)`, so `DualDepthPeeling`'s layer
limit is honored instead of ignored.

Both methods render before the scene pass into single-sampled offscreen targets
(`R16G16B16A16_SFLOAT`, falling back to `R32G32B32A32_SFLOAT`), and the scene
pass then draws a full-screen composite over its opaque geometry in subpass 0
with premultiplied `ONE, ONE_MINUS_SRC_ALPHA`. Compositing inside the scene pass
avoids a framebuffer feedback loop and leaves the integer picking attachment
untouched.

- `average` runs one additive pass that sums premultiplied color and a fragment
  count (`R16_SFLOAT`). The composite evaluates `AvgColor = sum.rgb / sum.a`,
  `AvgAlpha = sum.a / n` and `T = pow(1 - AvgAlpha, n)`, which is the classic
  average-color formulation and needs no sorting.
- `peeling` iterates front to back with two passes per layer. The layer pass
  renders the transparent surfaces with depth test `LESS`, depth writes and
  *blending disabled* into a layer target, so only the nearest surviving
  fragment of each pixel is kept; a full-screen pass then **under**-blends that
  layer into the premultiplied accumulation (`dst = src * (1 - dst.a) + dst`,
  i.e. `ONE_MINUS_DST_ALPHA, ONE`). Layers are peeled front to back, so each new
  one lies *behind* everything already accumulated and has to go under it — the
  same under-blending the OpenGL `dual_depth_peeling_peel_rendering.frag` shader
  does. Over-blending here would invert the depth order. A depth-tested blended
  pass cannot do this in one step, because every fragment that passes the test
  would be
  blended. Two `D32_SFLOAT` targets alternate between layers, and a 1x1 image
  cleared to 0 is the "nothing peeled yet" sentinel; `oit_peel.frag` samples it
  with normalized coordinates so the first layer clamps to that texel instead of
  reading out of bounds. `peel_layers` bounds the iterations (0 means all, capped
  at 16). Unlike OpenGL's dual min-max peeling this peels one layer per
  iteration rather than two, so N layers cost N passes instead of N/2 + 1.

Order-independent methods do not write IDs or depth, so picking needed its own
path. Multisample frames already run the separate single-sample ID pass, which
draws transparent surfaces normally. Single-sample frames take their IDs from
the color pass, where the sorted path used the blended transparent pipeline;
that pass now uses a new `oit_id_pipeline` with the scene color write-masked off,
so the same depth test still records the nearest transparent ID and depth while
the composite supplies the visible color.

New shaders: `oit_quad.vert`, `oit_average.frag`, `oit_peel.frag`,
`oit_average_composite.frag` and `oit_peel_composite.frag`.
`tests/renderer/transparency_test.cpp` now pins exact pixel values for both
methods at 1x and 4x MSAA — two layers average to `(0, 96, 96)` and peel to
`(0, 64, 128)`, one peeled layer keeps only the near surface `(0, 0, 128)`,
three layers average to `(123, 184, 61)` — and requires the two methods to
differ from each other and from the sorted pass, both to be independent of draw
order, a two-layer peel to stop after the two nearest surfaces while an
unlimited peel reproduces the sorted blend of a third opaque-alpha surface, and
picking to keep object 31 at depth 0.25. All
127 MoltenVK tests, all 91 OpenGL tests and the 90 tests of the Qt-enabled
OpenGL tree pass at `-j4` (2026-11-06).

### 2026-11-06 — check and validation of AverageColorBlending and DualDepthPeeling

The order-independent transparency delivered by W10 batch 27 was checked against the
two legacy effect implementations and validated on both backends.

- **Check.** Vulkan: `AverageColorBlending::draw` forwards to the camera-keyed
  `Transparency::render_frame(camera_, surfaces, 1, 0)` and `DualDepthPeeling::draw` to
  `render_frame(camera_, surfaces, 2, max_peels_)`, so the frame renderer selected for the
  camera dispatches to the new device composites. OpenGL: both classes keep the original
  implementations (average-color accumulation and dual depth peeling); the migration diff
  against `main` for these files contains only additive Vulkan branches.
- **Validation.** Vulkan: `vulkan.transparency` passed (2.3 s), pinning the average and peel
  pixel values at 1x and 4x MSAA, draw-order independence, layer bounds and picking IDs/depth;
  the related renderer tests selected with it (`vulkan.render`, `vulkan.shadow`,
  `vulkan.texture`, `vulkan.text`, `vulkan.textviewer`) also passed; the complete Vulkan
  suite then passed **127/127**. OpenGL: `opengl.tutorial504` (transparency via AverageColorBlending
  and DualDepthPeeling) and `opengl.tutorial505` (eye-dome lighting) passed, and the complete
  OpenGL suite passed **90/90**. Both backends therefore have a validated counterpart for the two
  effects; the full-suite runs at HEAD were green (Vulkan 127/127, OpenGL 90/90).
- **Build.** The Vulkan tree (`cmake-build-debug`) was reconfigured back to
  `Easy3D_ENABLE_VULKAN=ON` and rebuilt; the OpenGL tree (`build-opengl`) is green.

No further work was pending for `AverageColorBlending` and `DualDepthPeeling` on either
backend; the remaining W10 items are Mapple, Qt/wx, Python coverage and GUI integration.
The Vulkan peel accumulation order reported afterwards is fixed in the next entry.

### 2026-11-06 — W10 batch 27 fix: depth-peel accumulation order

`DualDepthPeeling` on Vulkan now looks different from `AverageColorBlending`, but its
Vulkan image was wrong: rotating the model produced clear artifacts, while OpenGL was
stable. The peel loop itself was correct — layers were resolved front to back — but the
full-screen pass blended each newly peeled layer *over* the running accumulation instead
of *under* it. Because later iterations are farther away, the farthest resolved layer
ended up in front, and the visible result depended on which layers happened to be peeled
last; at an edge, where the layer count changes from pixel to pixel, that inversion reads
as flickering slivers.

`ensure_oit()` now uses `ONE_MINUS_DST_ALPHA, ONE` for color and alpha in
`accumulate_pipeline` (`dst = src * (1 - dst.a) + dst`), matching the under-blending of
the OpenGL `dual_depth_peeling_peel_rendering.frag` shader. The composite remains a
premultiplied over-blend onto the scene, so nothing else changed. Comments in
`oit_peel.frag` and `oit_peel_composite.frag` describe the two-pass front-to-back
structure instead of the old over-blend wording.

The previous test values had encoded the bug: a two-layer peel expected `(0, 128, 64)`
(blue in front of green) and a third opaque-alpha surface was expected to be ignored.
With the fix, peeling both layers gives `(0, 64, 128)` — identical to the sorted blend —
and an unlimited peel reproduces the sorted blend of the third surface, `(64, 128, 128)`.
`tests/renderer/transparency_test.cpp` now compares peel against sorted with a
`close_rgba()` helper (±2 per channel, because the methods accumulate at different
precisions) and adds an eight-layer stack: peeling all layers reproduces the sorted
blend, a peel truncated at four layers reproduces the sorted blend of only the four
nearest surfaces, the limit still changes the image, and reversing the draw order changes
nothing. Any re-inversion of the accumulation now fails immediately.

Visual check on the Tutorial 504 model (torus knot, 512 triangles, 480x480, lit, alpha
0.6): unlimited peeling and a 16-layer peel now match the sorted image at the center
pixel, `(128, 96, 33)`, with zero validation errors. The whole-image difference against
sorted has mean 0.09 with 680 pixels outside ±2, all of them thin silhouette slivers and
one small region where the per-triangle centroid ordering of the sorted pass is ambiguous
for interpenetrating shells. Cropping that region shows a pale sliver along the silhouette
in the sorted frame that the peeled frame does not have, i.e. peeling resolves the overlap
in depth order while centroid sorting occasionally does not; the residual differences
therefore belong to the sorted path, not to peeling.

Full suites after the fix: 127/127 MoltenVK tests, 91/91 OpenGL tests and 90/90 tests of
the Qt-enabled OpenGL tree at `-j4` (2026-11-06).

### 2026-11-06 — W10 batch 28: effects in Vulkan file snapshots

The OpenGL snapshot path binds a scaled framebuffer, temporarily overrides the
camera and calls the virtual `draw()`, so everything a tutorial brackets inside
that function -- ambient occlusion, hard/soft shadows, eye-dome lighting, a
transparency method or its own annotations -- is in the saved image. The Vulkan
path rendered `frame_commands()` straight through `RenderDevice::render()` and
never reached `draw()`, so those files were always the bare scene (the open ToDo
item about effects in snapshots).

A device has no framebuffer to bind, so the Vulkan `Viewer` now has an explicit
offscreen capture instead:

- `Capture capture_` (active flag, output size, sample count, background and the
  resulting `FrameImage`) plus two private helpers in the Vulkan branch of
  `viewer.h`: `frame_size()` reports the capture size while a capture is active
  and the window framebuffer otherwise, and `render_frame()` is the single place
  a finished command list is submitted -- `present()` to the window normally,
  `render()` into the capture while one is active.
- `Viewer::draw()` and `Viewer::draw_transparency()` are the only frame
  submitters and now both go through `render_frame()`, so the effect overlays
  they inject and the transparency method they select are part of the captured
  frame exactly as they are part of a presented one.
- `Viewer::snapshot()` keeps its validation and its OpenGL-compatible frustum
  math, then activates the capture, overrides the live camera with the output
  size and frustum, and calls the virtual `draw()`. `SnapshotRestore` puts the
  camera and the capture back on every path, including when a tutorial `draw()`
  throws.
- The HUD policy is unchanged: while capturing, `frame_commands()` receives
  `snapshot_hud_`, so `Viewer` files keep their HUD and `OffScreen` and
  `MultiViewer` files stay scene-only.
- `Viewer::capture()` deliberately still renders `frame_commands()` and stays a
  raw scene frame, because tests and picking compare geometry, depth and IDs
  through it.

`MultiViewer` and `OffScreen` needed no changes: the former overrides
`draw_commands()` and the latter has no `draw()` override, so both flow through
the same funnel, and `frame_commands()` still scales recorded overlay viewports
from the window to the output size.

New test `tests/viewer/snapshot_effects_test.cpp` (`vulkan.snapshoteffects`) uses
a `Viewer` subclass that brackets `AmbientOcclusion::begin/end()` and
`AverageColorBlending::draw()` inside its own `draw()`. It requires the snapshot
to have run that virtual function, the occluded and blended files to differ from
the plain one, a `2x` snapshot to have the requested size, the camera size,
projection and live frame to be restored afterwards, and `capture()` to contain
none of the effects. Visual check on `torusknot.obj`: the occluded file darkens
the crevices and the blended one shows the knot see-through, where the previous
Vulkan files showed neither.

Suites, all at `-j2` (2026-11-06): 128/128 MoltenVK tests (one more than
before), 91/91 OpenGL tests and 90/90 tests of the Qt-enabled OpenGL tree. The
longer MoltenVK suite is load sensitive: `vulkan.imgui` failed in two otherwise
clean `-j4` runs, while the same build passed 128/128 at `-j2` and the test
passed when run alone with only the pre-existing MoltenVK `R32G32_UINT` blending
message in its log — the behaviour already noted in `ToDo.md`, not a change from
this batch.

### 2026-11-06 — W10 batch 29: a simpler draw/snapshot/capture flow

Batch 28 made Vulkan file snapshots run the virtual `draw()`, but it did so by
adding a `Capture` struct, a `SnapshotRestore` guard and two private helpers
(`frame_size()`, `render_frame()`) to the Vulkan branch of `viewer.h`, on top of an
already dense class. Reviewing the flow showed the extra surface was unnecessary
and that two real divergences from OpenGL remained: a Vulkan file snapshot still
carried the Viewer HUD (logo, usage hint, frame rate, corner axes), which the
OpenGL snapshot excludes, and the public `snapshot()`/`render()` background
defaulted to white (1). The white default is what made Tutorial 502's snapshot
show the pale-blue shadow receiver as a visible rectangle against a white clear,
while the live window clears to the viewer color and the receiver blends into it;
the receiver artifact itself is shared upstream semantics, present on both
backends whenever `background=1` is requested.

The frame path is now a single funnel owned by the private implementation:

- `Viewer::Impl` (defined only in `viewer.cpp`) holds the offscreen snapshot frame
  (`SnapshotFrame`: active flag, output size, sample count, background and the
  resulting `FrameImage`) plus `frame_size()` and `submit()`. `submit()` is the one
  place a finished command list goes: `present()` to the window normally,
  `render()` into the snapshot frame while one is active. `Viewer::draw()` and
  `Viewer::draw_transparency()` both submit through it.
- `viewer.h` exposes only one new private hook, `Viewer::snapshot_frame(width,
  height, projection, background, samples, image)`, defined in `viewer.cpp`. It
  installs the output size and frustum, runs the virtual `draw()` into the
  offscreen frame, and restores the camera through a local RAII guard on every
  path, including when a tutorial `draw()` throws. The `Capture`, `SnapshotRestore`,
  `frame_size` and `render_frame` declarations are gone from the header.
- `snapshot.cpp` keeps only the validation, the OpenGL-compatible frustum math and
  the image save (plus the transparent-background un-premultiply); it calls
  `snapshot_frame()` instead of manipulating viewer state.
- While a snapshot frame is active, `frame_commands()` receives `include_hud =
  false`, so file snapshots carry the scene, effects, annotations and application
  overlays but never the Viewer HUD — exactly the OpenGL policy. `snapshot_hud_`
  now governs `capture()` alone (still raw scene geometry/depth/IDs for tests and
  picking, with the HUD for windowed viewers and scene-only for
  `OffScreen`/`MultiViewer`).
- The public background default changed from 1 (white) to 0 (current viewer color)
  on both backends: `ViewerBase::snapshot()`, `Viewer::snapshot()`,
  `MultiViewer::snapshot()`, `OffScreen::render()`, the MultiViewer file-dialog
  overload and the Python `back_ground` defaults. The `Viewer` file-dialog overload
  already used the default. Mapple's separate Qt `saveSnapshot()` keeps its own
  default (its dialog already selects the current color).

`tests/viewer/snapshot_effects_test.cpp` (`vulkan.snapshoteffects`) now also sets a
blue usage hint and requires the live `capture()` to contain more pure-blue pixels
than the file (the HUD is live-only), the HUD-free file to be pixel-identical to the
plain snapshot, a default-background snapshot's corner to equal the viewer color,
and an explicit `background=1` corner to stay white. A two-backend Tutorial 502
repro (`room.obj`, `Shadow::set_virtual_background_color(background_color())`)
confirms the default snapshot is pixel-identical to `background=0` on both Vulkan
and OpenGL (corner 229,229,255, the receiver blending into the background), while
`background=1` still shows the pale rectangle on white; the default Vulkan file
carries no logo.

Suites (2026-11-06): 128/128 MoltenVK, 91/91 OpenGL and 90/90 Qt-enabled OpenGL,
all at `-j2`. Running the three suites concurrently overloaded the GPU and reproduced
the known load flakes (`vulkan.imgui`, `opengl.imgui` and a `vulkan.viewerloop`
timeout); each passes alone, and the idle `-j2` MoltenVK re-run was 128/128 in 136 s
versus 281 s under the concurrent load. No new flake or regression from this batch.

### 2026-11-06 — W10 batch 30: seamless OpenGL effect snapshots

Batch 29 left one OpenGL-only snapshot artifact: a scaled file snapshot of a scene
with a screen-space effect (Tutorial 501 ambient occlusion at 2x, 4x MSAA) showed
four tiled parts with visible horizontal and vertical seams through the middle,
while the Vulkan snapshot of the same scene was continuous. The cause was the
OpenGL snapshot's tiling: an output larger than the window was rendered as a grid
of window-sized tiles, each with its own shifted sub-frustum and its own cropped
depth buffer. Ambient occlusion reconstructs positions and normals from that depth
and marches horizon slices across it; `ao.frag`'s `horizon_sine()` returns zero
for samples outside `[0,1]`, so a pixel near a tile border cannot see the geometry
in the neighboring tile and its occlusion drops, drawing a seam along every tile
edge. Vulkan never had the artifact because it renders the whole image in one
offscreen pass.

The OpenGL branch of `snapshot.cpp` now renders the whole image in a single
offscreen FBO whenever the output fits the GL limits, matching Vulkan:

- After the existing frustum math (which still uses the window aspect ratio), the
  code queries `GL_MAX_TEXTURE_SIZE` and `GL_MAX_RENDERBUFFER_SIZE`. If both output
  dimensions are within the smaller limit, the tile size is set to the full output
  (`sub_w = w`, `sub_h = h`), so the existing tile loop runs exactly once over a
  full-size FBO with the full frustum and a complete depth buffer. Window-sized
  tiling remains only as the fallback for images beyond the GL limits.
- Neither `FramebufferObject::bind()` nor `Viewer::draw()` sets the viewport (only
  `init()` does), and tiling previously worked only because the tile FBO equaled the
  window size. The whole-image path therefore saves the current `GL_VIEWPORT`,
  sets `glViewport(0, 0, sub_w, sub_h)` after binding the tile, and restores the
  saved viewport in cleanup. The AO FBOs size themselves from the viewport, so they
  now match the full image and the effect is continuous. `ao.frag` derives its
  texel size from `textureSize(scene_depth, 0)`, so it is self-consistent at any FBO
  size and needed no shader change.

`tests/viewer/opengl_snapshot_seam_test.cpp` (`opengl.snapshotseam`, OpenGL-only)
loads the torus knot, brackets `AmbientOcclusion` inside a `draw()` override that
counts invocations, and requires a 2x in-limit snapshot to call `draw()` exactly
once for both the plain and the occluded frame — a tiled 2x2 render would call it
four times and fail. It also requires the occluded image to differ from the plain
one (the effect is present), the output to be `2*fw x 2*fh`, and the camera screen
size and projection to be restored. The generated 2x AO image shows the knot with
continuous occlusion and no middle seams.

Suites (2026-11-06): 128/128 MoltenVK, 92/92 OpenGL and 91/91 Qt-enabled OpenGL,
all idle at `-j2` (the OpenGL and Qt counts each include the new `opengl.snapshotseam`).
No new flake or regression from this batch.

### 2026-11-07 — W10 batch 31: transparency seam fix (#219), coordinate/DPI docs, README sync

With the Qt host integration paused, this batch closes three open non-Qt ToDo items.

**Transparency issue #219 (OpenGL dual depth peeling).** The reported artifact — wide
black seams along the edges and intersections of transparent cubes under
`DualDepthPeeling` — came from undefined GLSL derivative behavior, not from the
peeling math. `dual_depth_peeling_peel_rendering.frag` computed the flat (face)
normal as `normalize(cross(dFdx(DataIn.position), dFdy(DataIn.position)))` inside
`ShadeFragment()`, which `main()` only calls *after* the peel-classification early
`return`s. Fragments of a quad take different peel paths, so those derivatives ran
in non-uniform control flow: helper invocations supplied garbage, the normal went
NaN, and the lit color collapsed to black bands. The old `#ifdef __APPLE__ /
NO_PRECOLOR_EARLY_RETURN` guard was dead code (`__APPLE__` is not a GLSL-defined
macro and the loader does not inject it), so it never actually disabled the returns.

The fix evaluates the derivative once at the top of `main()`, before any
`discard`/`return`, in uniform flow across the quad, and passes it into
`ShadeFragment(vec3 flat_normal)`. The dead Apple workaround and the `#if 0` Adreno
variant were removed and the peel early-returns restored (they are safe now that no
derivative lives behind them). The Vulkan peel (`oit_peel.frag`) shades from provided
vertex normals and never used derivatives, so it was unaffected and needed no change.

`tests/viewer/opengl_ddp_seam_test.cpp` (`opengl.ddpseam`, OpenGL-only) builds two
intersecting transparent cubes (the #219 scene), brackets `DualDepthPeeling` in a
`draw()` override as Tutorial 504 does, and snapshots with flat shading
(`set_smooth_shading(false)`) on a white background. It requires the peel to run the
virtual `draw()`, to light a substantial part of the frame, to contain no black seam
pixels, and to keep coverage comparable to the smooth-shaded reference (which uses
provided normals). The artifact is driver-dependent and did not reproduce on this
Mac's OpenGL driver (the test passes with and without the hoist there), but the
undefined behavior is removed and the test guards the correct output on drivers
where the NaN seams do appear.

**Coordinate/DPI documentation.** The handling was already unified in `ViewerBase`;
the contract is now written at the top of `project_point`, `unproject_point` and
`point_under_pixel` in `viewer_base.cpp`: world space; window logical coordinates
(top-left origin, x right, y down, `[0,width) x [0,height)` from `viewer_size()`, used
by mouse events and the public projection helpers so client code is DPI-independent);
framebuffer pixels (`[0,fw) x [0,fh)`, `fw = width * dpi_scaling()`, used only by the
internal depth read); and depth normalized to `[0,1]` in the public APIs on both
backends (OpenGL's native `[-1,1]` clip depth is remapped). Identical on OpenGL and
Vulkan; comment-only change.

**README sync.** Corrected the constructor note (sizes and `samples` are `int`, not
`unsigned int`, per the revised D1 signature) and the backend-coverage sentence: the
Python bindings and multi-view features now build and pass on Vulkan (verified:
`Easy3D_BUILD_PYTHON_BINDINGS=ON` produces `lib/python/easy3d`, and `vulkan.multiview`
is registered), so only the Qt applications (e.g. Mapple) still require
`-DEasy3D_ENABLE_VULKAN=OFF`.

Suites (2026-11-07): 128/128 MoltenVK, 93/93 OpenGL and 92/92 Qt-enabled OpenGL, all
idle at `-j2` (the OpenGL and Qt counts each include the new `opengl.ddpseam`; the Qt
run also passes `opengl.tutorial504`, confirming the peel shader change does not
regress the transparency tutorial). No new flake or regression from this batch.

### 2026-11-07 — W10 batch 32: PerPixelLinkedListsOIT (OpenGL backend)

**PerPixelLinkedListsOIT.** New order-independent transparency method using per-pixel
linked lists (Yang et al., NVIDIA 2010). Provides perfect transparency quality
regardless of surface intersections or complex overlapping geometry, addressing the
limitation of dual depth peeling at intersections identified in batch 31. Intended for
offline rendering and scientific figure generation where quality is paramount.

The algorithm operates in two passes:

1. **Build pass:** All transparent fragments are rendered with depth testing disabled.
   Each fragment atomically appends itself to a per-pixel linked list stored in GPU
   buffers (SSBOs). An atomic counter allocates unique node indices, and
   `atomicCompSwap` inserts nodes at the head of each pixel's list.

2. **Resolve pass:** A fullscreen quad is rendered. For each pixel, the linked list is
   traversed, fragments are sorted by depth (insertion sort, efficient for small N),
   and blended front-to-back using premultiplied alpha compositing over the background.

Files added:
- `easy3d/renderer/per_pixel_linked_lists_oit.h` — class declaration with thorough
  documentation (algorithm overview, memory layout, performance characteristics,
  backend support, usage, limitations). Both Vulkan and OpenGL class declarations
  share the same public API.
- `easy3d/renderer/per_pixel_linked_lists_oit.cpp` — OpenGL implementation (requires
  GL 4.3+ for SSBOs and atomic operations). Vulkan backend is a placeholder that logs
  a warning. Implementation comments document the algorithm in detail.
- `resources/shaders/transparency/per_pixel_linked_lists_oit_build.vert` — build pass
  vertex shader (transforms vertices, passes data to fragment shader).
- `resources/shaders/transparency/per_pixel_linked_lists_oit_build.frag` — build pass
  fragment shader (SSBO writes, atomic linked list insertion, same lighting model as
  dual depth peeling). Uses `#version 430` for SSBO support.
- `resources/shaders/transparency/per_pixel_linked_lists_oit_resolve.vert` — resolve
  pass vertex shader (fullscreen quad pass-through).
- `resources/shaders/transparency/per_pixel_linked_lists_oit_resolve.frag` — resolve
  pass fragment shader (traverse linked list, insertion sort by depth, premultiplied
  alpha blending). Uses `#version 430`.

Memory layout: head buffer (int32 per pixel), node buffer (FragmentNode struct: vec4
color + float depth + int next = 24 bytes payload, 32 bytes stride with std430
padding), atomic counter (uint32). For a 1920×1080 viewport at 8 fragments/pixel:
~513 MB total.

The OpenGL implementation uses `glClearBufferData` for efficient head buffer clearing
(each frame), disables color writes during the build pass (fragment data goes to
SSBOs), and reads back the atomic counter to detect pool overflow. The resolve pass
currently uses a white background; integration with the viewer's opaque scene is a
TODO.

`CMakeLists.txt` updated to register the new source files and shaders.

Suites (2026-11-07): 128/128 MoltenVK, 94/94 OpenGL, all idle at `-j2`. No new flake
or regression from this batch. The Vulkan placeholder logs a warning when instantiated
but does not affect existing Vulkan transparency (DualDepthPeeling, AverageColorBlending).

### 2026-11-07 — W10 batch 33: PerPixelLinkedListsOIT (Vulkan backend) and the macOS path

**Motivation.** The batch-32 OpenGL implementation needs GL 4.3+ (SSBOs + fragment
atomics). macOS caps OpenGL at 4.1, so that path cannot run there. A like-for-like
OpenGL replacement is impractical: image load/store needs 4.2 and the atomic
linked-list build needs 4.3, neither available on macOS, and emulating them with
transform feedback or CPU readback would be far more effort than it is worth. The
practical macOS replacement is the Vulkan backend via MoltenVK, which exposes storage
buffers and fragment-stage atomics natively. This batch completes that backend, so
`PerPixelLinkedListsOIT` now works on macOS through Vulkan; the OpenGL draw() also
prints a macOS-specific fallback message pointing at Vulkan/MoltenVK or
`DualDepthPeeling` when the GL version is below 4.3.

**Design.** The Vulkan effect reuses the existing order-independent transparency
infrastructure in `backends/vulkan/render_device.cpp` rather than inventing a parallel
path. A new `TransparencyMethod::linked_lists` enumerator joins `average`/`peeling`;
the viewer's frame renderer maps effect method `3` to it and passes the per-pixel
fragment capacity as the layer argument. `PerPixelLinkedListsOIT`'s Vulkan class is now
a header-only bridge (mirroring `DualDepthPeeling`): `draw()` calls
`Transparency::render_frame(camera_, surfaces, 3, max_fragments_)`.

The render device gains a `LinkedLists` resource struct (sibling of `Oit`) holding three
storage buffers — head (int32/pixel), nodes (32-byte stride `FragmentNode`), counter
(uint32) — plus a small uniform buffer carrying `{max_nodes, width, height}`. Two new
GLSL 450 shaders compile through the existing `glslangValidator` → embedded-SPIR-V CMake
rule:
- `resources/shaders/vulkan/oit_linked_lists_build.frag` shades a fragment exactly like
  the average/peel passes, then `atomicAdd` reserves a node and `atomicCompSwap` pushes
  it onto the pixel's head list. It runs in an attachmentless render pass (no color or
  depth target), so every fragment survives regardless of order.
- `resources/shaders/vulkan/oit_linked_lists_resolve.frag` is a fullscreen triangle that
  walks each pixel's list, insertion-sorts by depth, and composites front-to-back into a
  premultiplied accumulation written to the shared `Oit` color image. The scene pass then
  over-blends that image with the existing peel composite, so an empty pixel leaves the
  opaque scene untouched and picking keeps the nearest transparent surface.

Per frame the head buffer is filled with `-1` and the counter with `0` via
`vkCmdFillBuffer`; memory barriers order transfer/host writes → build shader writes →
resolve shader reads → composite. `fragmentStoresAndAtomics` is now enabled at device
creation (required for fragment-stage storage-buffer writes/atomics), and
`vkCmdFillBuffer` was added to the dispatch table. The descriptor pool gained
storage-buffer capacity. Resources are recreated only when the viewport or fragment
capacity changes.

Files changed: `render_device.h` (enumerator), `backends/vulkan/render_device.cpp`
(`LinkedLists`, `ensure_linked_lists`, `encode_oit` branch, descriptors/layouts, device
feature), `backends/vulkan/dispatch_functions.h` (`vkCmdFillBuffer`),
`backends/vulkan/CMakeLists.txt` (two shaders), `viewer/viewer.cpp` (method-3 mapping),
`transparency.h` (bridge doc), `per_pixel_linked_lists_oit.h/.cpp` (header-only Vulkan
bridge + macOS fallback message), and the two new shaders. `tests/renderer/transparency_test.cpp`
gains linked-lists checks: exact match to the depth-sorted blend, order independence,
nearest picking ID/depth, compositing over an opaque surface, and an eight-layer stack —
all under validation layers.

Suites (2026-11-07): 128/128 MoltenVK (validation clean, including the new linked-lists
probes), 94/94 OpenGL, 93/93 OpenGL+Qt. Note: the IDE `cmake-build-debug` tree carried
stale OpenGL-linked GUI/test binaries that dyld- or link-failed against the relinked
Vulkan library; recompiling/relinking those targets (mesh/scene picker, overlay viewer)
restored a clean 128/128. This was pre-existing tree staleness, not a regression from this
batch. No changes were committed.

### 2026-11-07 — W10 batch 34: Viewer::draw() signature alignment with original OpenGL API

**Motivation.** The original Easy3D OpenGL implementation declares `Viewer::draw()` as
`virtual void draw() const`, matching the const-correct design pattern where rendering
does not modify viewer state. The Vulkan migration had drifted to `virtual bool draw()`
(non-const, returning a success flag), which broke API compatibility with client code
written against the original Easy3D. This batch realigns the signature to
`virtual void draw() const` on both backends, restoring source-level compatibility so
that existing tutorials and user code compile unchanged.

**Design.** The change is mechanical but touches every override and caller:

- **Base class** (`easy3d/viewer/viewer.h`): `virtual bool draw()` → `virtual void draw() const`.
  The doc comment is updated to drop the "bool reports whether the frame was rendered"
  language, since the method now always succeeds (errors are reported through the
  existing `window_host_->error` exception path).

- **Base implementation** (`easy3d/viewer/viewer.cpp`): The Vulkan-path `draw()` at line
  427 and the OpenGL-path `draw()` at line 3074 (inside `#else`) both change signature
  and drop their `return true;` statements. The Vulkan path already funneled rendering
  through `impl_->submit()`, which returns void; the OpenGL path performed direct GL
  calls and returned true unconditionally, so the return carried no information.

- **Callers that checked the return value**: `Viewer::draw_frame()` (Vulkan path, line
  827; OpenGL path, line 2472) and `Viewer::snapshot_frame()` (line 524) previously
  tested `if (!draw())` and threw or skipped post-draw steps. These now call `draw()`
  unconditionally and proceed to `update_frame_rate()`, `post_draw()`, and
  `notify_post_draw()`. The `draw_frame()` return value (bool) is preserved — it reports
  whether the frame loop completed, not whether `draw()` succeeded.

- **const_cast removal** (`easy3d/viewer/snapshot.cpp`): Two call sites at lines 123 and
  274 used `const_cast<Viewer*>(this)->draw()` because `snapshot()` is a const method
  but `draw()` was non-const. With `draw()` now const, the casts are removed and the
  calls become plain `draw()`.

- **Subclasses**: `MultiViewer::draw()` (OpenGL-only, `#ifndef EASY3D_HAS_VULKAN`),
  tutorials 201/501/502/503/504/505, and four test viewers
  (`PeelViewer` in `opengl_ddp_intersection_test.cpp` and `opengl_ddp_seam_test.cpp`,
  `AOViewer` in `opengl_snapshot_seam_test.cpp`, `EffectViewer` in
  `snapshot_effects_test.cpp`) all update their override signatures. Test viewers that
  count draw calls for assertions (`mutable int draws`) mark the counter `mutable` so
  the const override can increment it.

- **Python bindings** (`python/bindings/easy3d/viewer/viewer.cpp`,
  `multi_viewer.cpp`): The `PYBIND11_OVERRIDE` macros change from
  `PYBIND11_OVERRIDE(bool, easy3d::Viewer, draw)` to
  `PYBIND11_OVERRIDE(void, easy3d::Viewer, draw)`, and the trampoline methods change
  signature to `void draw() const override`.

Files changed: `easy3d/viewer/viewer.h`, `easy3d/viewer/viewer.cpp`,
`easy3d/viewer/multi_viewer.h`, `easy3d/viewer/multi_viewer.cpp`,
`easy3d/viewer/snapshot.cpp`, `tutorials/Tutorial_201_Viewer_default/main.cpp`,
`tutorials/Tutorial_501_AmbientOcclusion/viewer.h` and `.cpp`,
`tutorials/Tutorial_502_HardShadow/viewer.h` and `.cpp`,
`tutorials/Tutorial_503_SoftShadow/viewer.h` and `.cpp`,
`tutorials/Tutorial_504_Transparency/viewer.h` and `.cpp`,
`tutorials/Tutorial_505_EyeDomeLighting/viewer.h` and `.cpp`,
`tests/viewer/opengl_ddp_intersection_test.cpp`,
`tests/viewer/opengl_ddp_seam_test.cpp`,
`tests/viewer/opengl_snapshot_seam_test.cpp`,
`tests/viewer/snapshot_effects_test.cpp`,
`python/bindings/easy3d/viewer/viewer.cpp`,
`python/bindings/easy3d/viewer/multi_viewer.cpp`.

Suites (2026-11-07): 128/128 MoltenVK, 94/94 OpenGL, all idle at `-j2`. No regressions;
the signature change is source-compatible for client code that already treated `draw()` as
a void method (the common case in tutorials; rebuild required) and needs only removal of
the check for code that tested the bool return (the return was always true in practice, so
removing the check does not alter behavior). No changes were committed.

### 2026-11-07 — W10 batch 35: Picker coordinate system documentation

**Motivation.** The picker classes (`Picker`, `ModelPicker`, `SurfaceMeshPicker`,
`PointCloudPicker`) accept screen coordinates but the documentation was inconsistent
about the coordinate system, DPI scaling, and backend differences. Some methods mentioned
"screen coordinate system with an origin in the upper left corner" while others just said
"cursor position". The ViewerBase class already had clear documentation (batch 31) of the
coordinate contract; the pickers needed the same level of clarity.

**Design.** All picker methods now document that they accept **logical window coordinates**
(top-left origin, x right, y down), matching the coordinate system used by
`ViewerBase::project_point()`, `unproject_point()`, and mouse event callbacks. The
documentation clarifies:

- **Logical vs physical:** The coordinate is in logical window units
  (`camera()->screenWidth()`/`Height()`), not framebuffer pixels. On HiDPI displays the
  logical extent is smaller than the framebuffer by the DPI scaling factor.

- **Backend consistency:** Both OpenGL and Vulkan backends present the same coordinate
  contract to callers. Internally, OpenGL pickers convert logical coordinates to
  framebuffer pixels via `screen_to_opengl()` before calling `glReadPixels()`; Vulkan
  pickers sample the logical coordinate directly through `RenderDevice::sample_pixel()`.
  Client code is backend-independent.

- **Region selection:** Rectangle and polygon region selections are evaluated in logical
  window coordinates, not framebuffer pixels.

Files changed: `easy3d/gui/picker.h` (class documentation and method docs),
`easy3d/gui/picker_model.h` (pick method docs), `easy3d/gui/picker_surface_mesh.h`
(all pick method docs), `easy3d/gui/picker_point_cloud.h` (all pick method docs).

Suites (2026-11-07): 128/128 MoltenVK, 94/94 OpenGL (one load-sensitive timeout on
`opengl.annotationtutorials` passes when rerun individually, matching the known flaky
behavior documented in W6). Documentation-only changes; no behavioral differences.
No changes were committed.

### 2026-11-07 — W10 batch 36: Coordinate system style guide

**Motivation.** The codebase uses three distinct coordinate systems (logical window,
framebuffer, mouse/event) but the documentation was scattered and incomplete. Camera,
viewer, and picker classes mentioned coordinates in various places without a unified
explanation. Users needed clear guidance on which coordinate system to use in which
context and how the different size methods relate to each other.

**Design.** Added comprehensive coordinate system documentation to:

- **camera.h**: Added a "Coordinate Systems" section to the class documentation explaining
  the three systems and when to use camera methods. Updated `screenWidth()`, `screenHeight()`,
  and `setScreenWidthAndHeight()` documentation to clarify they return/accept logical window
  coordinates (points), not physical pixels.

- **viewer_base.h**: Added a "Coordinate Systems" section explaining the three systems and
  their relationships. Updated `width()`, `height()`, `viewer_size()`, `framebuffer_width()`,
  `framebuffer_height()`, and `framebuffer_size()` documentation to clarify which coordinate
  system each uses and when to use them.

- **viewer.h**: Added class documentation referencing the coordinate system conventions from
  ViewerBase.

- **docs/vulkan.md**: Added a comprehensive "Coordinate System Conventions" style guide section
  explaining the three coordinate systems, when to use each, implementation rules, examples,
  and common pitfalls.

All documentation emphasizes:
- **Logical window coordinates** (points, DPI-independent): `width()`, `height()`,
  `camera()->screenWidth()/Height()` — for UI, events, camera operations
- **Framebuffer coordinates** (physical pixels, DPI-dependent): `framebuffer_width()`,
  `framebuffer_height()` — for GPU operations, textures, viewports
- **Mouse/event coordinates**: always logical with top-left origin
- Key relationship: `Camera::screenWidth()/Height()` == `Viewer::width()/height()` (both logical)

Files changed: `easy3d/renderer/camera.h`, `easy3d/viewer/viewer_base.h`,
`easy3d/viewer/viewer.h`, `docs/vulkan.md`.

Suites (2026-11-07): 128/128 MoltenVK, 94/94 OpenGL, all idle at `-j2`. Documentation-only
changes; no behavioral differences. No changes were committed.

### 2026-11-07 — W10 batch 37: MVP matrix optimization

**Motivation.** Vertex shaders were computing `gl_Position = MVP * (MANIP * vertex)`, which
is two 4x4 matrix multiplications per vertex. Since MVP and MANIP are constant per draw call,
we can pre-compute `MVP_MANIP = MVP * MANIP` on the CPU and send it as a single uniform,
reducing the per-vertex work to one matrix multiplication.

**Design.** Added `MVP_MANIP` uniform to the OpenGL rendering shaders and removed the
now-unused `MVP` uniform declarations and their `set_uniform("MVP", ...)` calls (no API
compatibility constraints):
- `surface/surface.vert` (triangles)
- `lines/lines_plain_color.vert`, `lines/lines_plain_texture.vert` (lines)
- `points/points_plain_color.vert`, `points/points_plain_texture.vert` (points)
- `shadow/shadow_generate.vert`, `shadow/soft_shadow_generate.vert`,
  `shadow/shadow_rendering.vert`, `shadow/soft_shadow_rendering.vert` (shadows)
- `transparency/average_color_init.vert`, `transparency/dual_depth_peeling_init.vert`,
  `transparency/dual_depth_peeling_peel_rendering.vert`,
  `transparency/per_pixel_linked_lists_oit_build.vert` (transparency)
- `selection/selection_single_primitive.vert`, `selection/selection_pointcloud_rect.vert`,
  `selection/selection_pointcloud_lasso.vert` (picking/selection)

These shaders now use `gl_Position = MVP_MANIP * vertex` instead of `MVP * (MANIP * vertex)`.
The `MANIP` uniform is retained where it is still needed for clipping plane calculations
(evaluated in model space before projection) or for passing model-space positions to later
stages; it was removed from the rect/lasso selection shaders, which no longer reference it.
The `MVP` uniform survives only in the surfel geometry shaders
(`points_surfel_color.geom`, `points_surfel_texture.geom`), which transform world-space
quad corners emitted by the vertex stage; the surfel vertex shaders keep `MANIP` and the
C++ side keeps sending both `MVP` and `MANIP` for that pipeline.

Updated C++ callers to compute and send the pre-multiplied matrix:
- `drawable_triangles.cpp`, `drawable_lines.cpp`, `drawable_points.cpp` (plain paths)
- `shadow.cpp`, `soft_shadow.cpp` (both passes; the render pass seeds `MVP_MANIP = MVP`
  before the drawable loop so the background plane keeps the identity-MANIP behavior,
  then overrides it per drawable)
- `average_color_blending.cpp`, `dual_depth_peeling.cpp` (both stages),
  `per_pixel_linked_lists_oit.cpp` (OpenGL build pass)
- `picker_surface_mesh.cpp`, `viewer.cpp` (primitive picking and corner axes)
- `backends/opengl/shape_draw.cpp` (wire box/sphere helpers)

All compute `MVP * MANIP` on the CPU and send it via `set_uniform("MVP_MANIP", ...)`.
Where `MANIP` varies per drawable inside a loop, the product is computed per drawable.
The Vulkan backend is unaffected: it uses its own push-constant shaders under
`resources/shaders/vulkan/`.

**Performance impact.** Saves one 4x4 matrix multiplication per vertex in the most common
rendering paths (surface, lines, points). The optimization is most beneficial for large meshes
with many vertices. The CPU-side matrix multiplication is negligible (one 4x4 multiply per
draw call vs. thousands of vertex transforms).

Files changed: the 16 shader files listed above,
`easy3d/renderer/drawable_triangles.cpp`, `easy3d/renderer/drawable_lines.cpp`,
`easy3d/renderer/drawable_points.cpp`, `easy3d/renderer/shadow.cpp`,
`easy3d/renderer/soft_shadow.cpp`, `easy3d/renderer/average_color_blending.cpp`,
`easy3d/renderer/dual_depth_peeling.cpp`, `easy3d/renderer/per_pixel_linked_lists_oit.cpp`,
`easy3d/gui/picker_surface_mesh.cpp`, `easy3d/viewer/viewer.cpp`,
`easy3d/renderer/backends/opengl/shape_draw.cpp`.

Suites (2026-11-07): 128/128 MoltenVK, 94/94 OpenGL, all idle at `-j2`. No regressions;
rendering output is identical (same matrices, just pre-multiplied on CPU). No changes were committed.

### 2026-11-07 — W10 batch 38: Pivot cross and HUD text parity (OpenGL corrected to match Vulkan)

**Motivation.** Two visual discrepancies were reported between the backends: the pivot cross
appeared larger on OpenGL than on Vulkan, and the Easy3D logo (and the framerate/hint lines)
sat at a different vertical position in the ImGui viewer. Investigation showed that the OpenGL
reference was the incorrect side in both cases, so OpenGL was corrected to match Vulkan's clean
semantics rather than making Vulkan replicate the OpenGL bugs.

**Design.**

*Pivot cross.* The OpenGL pivot used `size = 10 * dpi_scaling()` as a *logical* arm length fed
to `LinesDrawable2D::update_vertex_buffer(points, width(), height(), ...)` (logical window
dimensions), so the physical arm grew as `10 * dpi^2` — quadratically with DPI. The Vulkan
overlay uses `graphics::shape::draw_lines_2d(..., framebuffer_width(), framebuffer_height(), dpi)`
with a `10 * dpi` physical arm (= 10 logical) and `dpi` physical line thickness. Corrected OpenGL
to a DPI-independent arm `size = 10.0f` logical (= `10 * dpi` physical) and added
`drawable_pivot_->set_line_width(dpi_scaling())` so the physical line thickness equals Vulkan's
`dpi`. The Vulkan pivot *position* needed no change: the Vulkan `mouse_press_event` receives
physical framebuffer pixels (`WindowHost::position` scales the GLFW logical cursor by `fw/ww`),
so `pivot_pixel_` is already in the physical space that `screen_space_projection(framebuffer_width(),
framebuffer_height())` expects. Both backends now draw a 10-logical-pixel arm, `dpi` physical pixels
thick, centered on the pivot.

*HUD text.* `TextRenderer`'s upper-left conversion subtracted a *logical* `font_height(font_size)`
(== `font_size`, the full em, not DPI-scaled) from a *physical* y, plus a `-1` fudge:
`y = h - y - 1 - font_height(font_size)`. Vulkan's `TextLayoutEngine` anchors the baseline at
`o.y + f.ascent * scale` (font-box top origin), where `f.ascent * scale = A * options.size` and
`A = ascent/(ascent-descent)` is the normalized ascender. Corrected both `TextRenderer::draw`
overloads to anchor the baseline `ascent * dpi` below the font-box top: single-line
`y = h - y - asc * dpiScale`, multi-line `h - ys[i] - ascent - y0`, where `asc = sth_vmetrics(...)`
returns `A * font_size` and `ascent = asc * dpiScale`. The OpenGL logo passes `y = 22.5 * dpi`
physical and `font_size = 15`, so its baseline-from-top is now `22.5*dpi + A*15*dpi`, identical to
Vulkan's `options.y + ascent` with `options.y = 22.5*dpi`, `options.size = 15*dpi`. Glyph physical
size already matched (OpenGL rasterizes at `dpiScale * ScaleForPixelHeight(15)`, Vulkan at
`ScaleForPixelHeight(15*dpi)`; both linear in pixels). This also aligns the framerate and hint, and
any other upper-left text. A temporary `TextLayoutEngine::ascent()` accessor added during the
investigation was removed; `text_layout.h/.cpp` are unchanged from the reference.

Files changed: `easy3d/renderer/text_renderer.cpp`, `easy3d/viewer/viewer.cpp`.

Suites (2026-11-07): 128/128 MoltenVK, 94/94 OpenGL, all idle at `-j2`. No regressions;
the pivot cross and HUD text now match across backends. The code fix was committed (`e349e59c`);
these documentation updates were left uncommitted.

### 2026-11-07 — U6 batch 39: core-file responsibility audit

**Motivation.** The divergence audit listed 10 non-test, non-backend `easy3d/` additions
that still required the U6 file-by-file responsibility audit: `obj_materials.h/.cpp`,
`render_device.h/.cpp`, `text_layout.h/.cpp`, `viewer_base.h/.cpp`, `viewer_callbacks.h`
and `viewer_input.h`. The question for each was whether it holds code that properly belongs
in an original `main` class/file (and so should be moved or deleted), or is a justified new
shared abstraction. This batch completes that audit. It also reviews the batch-8 shared
OpenGL query-state guard, which the U6 work item named explicitly.

**Findings.** No move or deletion is warranted; every file is correctly placed.

- The four viewer API files (`viewer_base.h/.cpp`, `viewer_callbacks.h`, `viewer_input.h`)
  are retained by decision **D3** as the shared viewer API consumed by both backends.
- `render_device.h/.cpp` is the backend-neutral `easy3d::graphics` annotation/type layer
  (`PointData`, `Vertex`, `Geometry`, `Sampler`, `Image`, `DrawCommand`, `FrameImage`,
  `ScenePixel`, `TransparencyMethod`, `PointSelectionRequest`, `screen_space_projection`,
  `normalize_clipping_planes`) plus the abstract `RenderDevice` interface and the
  `create_vulkan_device` factory declaration. It contains no backend handles and is built in
  **both** configurations (shared lists in `renderer/CMakeLists.txt`). The concrete Vulkan
  implementation is cleanly separated in `backends/vulkan/render_device.cpp` (Vulkan-only),
  so the two `render_device.cpp` files are a deliberate shared-interface / backend-impl
  split, not duplication. This is a new shared abstraction permitted by P4, not code
  displaced from an original class.
- `text_layout.h/.cpp` is the shared CPU TrueType rasterization/layout engine
  (`graphics::TextLayoutEngine`) used by the annotation system on both backends (Viewer HUD
  text, Tutorial 309, renderer/viewer tests). It requires no graphics context and is distinct
  from the OpenGL-only `TextRenderer`; correctly placed in `renderer/`.
- `obj_materials.h/.cpp` is the renderer-side OBJ/MTL diffuse-material API. The single
  OBJ/MTL parser and CPU mesh/material-part builder live in `fileio/surface_mesh_io_obj.cpp`
  with the single `tinyobjloader` implementation; `fileio/surface_mesh_io.h` declares the
  CPU-only `io::obj` data interface between them. `renderer/obj_materials.cpp` keeps tessellation
  (`ObjMaterialMesh::tessellate_part`) and drawable creation (`load_obj_materials` wrapper,
  `ObjMaterialMesh::create_drawables`, `rebuild_part`), because these need `algo` and
  `renderer` types. `fileio` stays free of renderer includes and dependencies.
- The batch-8 guard `backends/opengl/query_state.h` (`opengl::QueryState`) is an OpenGL-only
  RAII save/restore helper around scene queries and annotation rendering, shared by Viewer and
  the GUI pickers (`picker_model`, `picker_surface_mesh`, `picker_point_cloud`). It is a
  correctly placed backend file (P4), not one of the 10 shared additions.

**U5 status.** The tutorial audit found U5 effectively complete: the only remaining tutorial
code conditionals are Tutorial 202's constructor options type (a necessary mirror of the base
`Viewer` constructor's `VulkanOptions`/`OpenGLOptions` parameter) and Tutorial 504's macOS
OpenGL capability warning. The remaining `tutorials/CMakeLists.txt` gates are the intentional
`EXAMPLE_TITLE` backend label and the off-limits Qt/wx gates. Other tutorial diffs vs `main`
are forced by shared core APIs or the native-tutorial test harness, or are deliberate
behavior/visual choices, not removable backend cruft.

Files changed: `docs/vulkan.md`, `ToDo.md` (documentation only; no source changes).

Suites: no source code changed, so the batch-38 results stand (128/128 MoltenVK, 94/94 OpenGL,
idle `-j2`). No changes were committed.



### 2026-11-07 — W10 batch 40: Python point/line state coverage and a uniform highlight contract

**Motivation.** With the Qt/wx applications off-limits, the actionable W10 remainder is
Python API coverage. Batches 25/26 covered mesh drawable states; points and lines had no
packaged-module coverage. This batch adds it and fixes the cross-backend discrepancies
the new probes exposed. Per the user's direction, parity is achieved by choosing the
correct, elegant semantics — not by encoding one backend's quirks into the other: either
backend may be wrong, and the better implementation wins.

**The contract.** Selection and primitive-range highlighting are orthogonal to drawable
style and lighting: they tint the *final shaded color*, always. Selection mixes the
highlight color at 0.6, a primitive range at 0.8; combined they compose to 0.92
(order-independent for the same target color). Lighting is independent: plain lines are
never lit (no normals exist for them), points plain/surfel need normals, sphere/cylinder/
cone impostors and triangles are lit. Vulkan already followed this contract uniformly
(every fragment shader applies `selection_tint` after lighting); OpenGL was internally
inconsistent — `surface.frag` applied ranges only in the lit branch, the width-control
and cylinder/cone shaders had no range support at all, cylinder/cone selection was
lit-only, and several lit branches mixed the tint *before* lighting. The OpenGL shaders
were corrected to the contract and the Vulkan adapter stays unconditional.

**Coverage.** `tests/python/rendering.py` gains `check_point_line_states()`, run against
both packaged modules (`build-u1b-opengl/lib/python`, `build-migration/vulkan-macos/lib/python`).
It renders scene-only DPI-1 frames (129×97, orthographic) and probes exact pixels:
plain/sphere points (uniform and per-vertex color, point-size coverage, selection,
primitive-range highlighting, visibility), plain lines (width-1 color interpolation,
range, selection, lighting invariance; width-9 coverage, per-segment range, lighting
invariance), cylinder and cone impostors (lit/unlit color, per-segment ranges and
selection in both lighting modes), and the model path (PointCloud "vertices" and
SurfaceMesh "edges" default drawables, Tutorial 204 API). The batch-25 mesh probes now
also assert unlit primitive ranges tint. Size-2 points and width-1 lines rasterize into
either adjacent pixel at half-pixel projection boundaries, so thin primitives use
strongest-neighbor 3×3 probes; large impostors keep exact probes with ≥2 px margins.
Base colors avoid red because the default highlight color is red.

**Fixes.**

- *OpenGL fragment shaders* (surface, points plain/sphere/surfel, lines width-control/
  cylinder/cone, color and texture variants): every shader now has a single tint site
  at the end of `main()` — range mix 0.8 then selection mix 0.6 on the final output
  color, lit or not. The width-control and cylinder/cone shaders gained the
  `highlight`/`highlight_id_min`/`highlight_id_max` uniforms (sent by all six
  `LinesDrawable` draw paths); cylinder/cone selection moved out of `shade()`/
  `ComputeLight()` so it also applies unlit. Pre-lighting tint mixes were removed
  everywhere, so a highlight no longer perturbs diffuse/specular response.
- *OpenGL line primitive IDs* (six geometry shaders: width-control, cylinder, cone ×
  color/texture): the line index travels as an explicit `flat int line_id` varying
  assigned once from `gl_PrimitiveIDIn`; the fragment range checks read it. All dead
  `gl_PrimitiveID = gl_PrimitiveIDIn` writes (and their boilerplate comments) were
  removed — macOS ignores GS-written `gl_PrimitiveID` anyway.
- *OpenGL sphere/surfel primitive ranges* (four geom/frag pairs:
  `points_spheres_geometry_color/texture`, `points_surfel_color/texture`): same macOS
  bug — the fragment shader saw emitted-triangle indices, so range `(0,0)` tinted only
  the first triangle of point 0. The point index now travels as an explicit
  `flat int point_id` varying. This extends the batch-38 precedent of correcting
  OpenGL where it is objectively wrong.
- *OpenGL wide-line width* (`lines_plain_color/texture_width_control.geom`): a stray
  extra `* 0.5` on the offset halved the requested width — the C++ caller already
  converts width to radius (`line_width * pixelGLRatio * 0.5`). Removed, so width 9 now
  covers 9 framebuffer pixels on both backends (it covered ~4.5 on OpenGL).
- *Vulkan plain-line lighting* (`backends/vulkan/drawable.cpp`): `DrawCommand::lighting`
  is forced off for plain lines. The default vertex normal `(0,0,1)` was shading them
  through both the native (`scene.vert`) and ribbon (`wide_lines.vert`) paths, while
  plain lines have no meaningful normals on either backend. Cylinder/cone impostors
  keep lighting; the low-level `DrawCommand` contract (and its renderer tests) still
  honor explicit lighting requests. The highlight bake itself needs no per-style
  policy: `selection_marked = selected`, `range_marked = highlighted && valid range`,
  matching the uniform contract directly.

**Validation.** `python3 tests/python/rendering.py <tree>/lib/python` passes on both
packaged modules (Python 3.15; the OpenGL package was reconfigured this batch from stale
3.12 bindings). A surfel range probe confirms the fixed surfel shaders compile and tint
exactly the selected point. Both backends rebuilt and full CTest suites green at idle
`-j2`: OpenGL 94/94, MoltenVK 128/128.


### 2026-11-07 — W10 batch 41: Qt/wx MVP uniform warnings (batch-37 follow-up)

**Motivation.** The user configured an OpenGL-only tree with Qt/CGAL/ffmpeg ON
(`cmake-build-debug`); Mapple, Tutorial_204_Viewer_Qt and Tutorial_203_Viewer_wxWidgets
all warned `uniform 'MVP' does not exist or is not active — 'surface/surface'`. Batch 37
renamed the vertex-transform uniform to `MVP_MANIP` and updated every caller in scope
then, but the Qt/wx apps were off-limits, so their manual corner-axes/pivot/checker-sphere
draw code kept sending `MVP`. The user explicitly asked to fix these and audit related
MVP/MANIP/MVP_MANIP warnings, opening the Qt/wx files for this follow-up.

**Audit.** Every `set_uniform("MVP"/"MANIP"/"MVP_MANIP")` call site was cross-checked
against the target shader's declarations: five stale `MVP` sends in four files;
everything else already consistent. The two remaining `MVP` sends
(`drawable_points.cpp` surfel paths) are legitimate — the surfel geometry shaders
declare `MVP` and transform world-space quad corners themselves. MANIP/MVP_MANIP sends
in the pickers, shared viewer, `shape_draw`, drawables and shadow/transparency passes
all match their shaders; the rect/lasso selection shaders have no C++ callers.

**Fixes.**

- *Corner axes* (Tutorial_204 `viewer.cpp`, Tutorial_203 `viewer.cpp`, Mapple
  `paint_canvas.cpp`): `MVP` → `MVP_MANIP` (= MVP, MANIP is identity), mirroring the
  shared viewer's batch-37 pattern.
- *Tutorial_204 pivot cross*: `MVP` → `MVP_MANIP` (= proj) plus an explicit identity
  `MANIP` — the cached `lines/lines_plain_color` program could otherwise carry a stale
  MANIP from a previously drawn manipulated drawable.
- *Mapple `widget_checker_sphere.cpp`*: the light sphere is drawn with
  `MANIP = translation(lightPos)`, so it now sends `MVP_MANIP = MVP * translation`;
  the checker sphere sends `MVP_MANIP = MVP` with identity MANIP. NORMAL stays identity
  (pure translation does not change normals).

**Validation.** All three apps run warning-free (6 s smoke run each; corner axes and
pivot draw on the first frame; Mapple/Tutorial_203 file logs and Tutorial_204 stderr
show zero "does not exist or is not active"). The checker-sphere widget is not shown at
startup; its fix is verified statically against `surface.vert`'s declarations. All three
trees rebuilt and full CTest suites green at idle `-j2`: OpenGL 94/94, MoltenVK 128/128,
Qt/CGAL/ffmpeg Debug tree 99/99.

### 2026-11-07 — W10 batch 42: remove the Qt and wxWidgets tutorials

**Decision.** The user decided to remove the Qt- and wxWidgets-based GUI tutorials
(`Tutorial_204_Viewer_Qt` and `Tutorial_203_Viewer_wxWidgets`) instead of migrating them to
Vulkan. They are heavy to port — each needs a toolkit-specific native surface, event loop
and DPI handling — and largely redundant now that the GLFW viewer (Tutorial 201) and the
ImGui viewer (Tutorial 202) already demonstrate interactive Vulkan rendering on every
platform. This supersedes the earlier self-contained wx-host exploration: the wx tutorial
is deleted, not ported. Only the two GUI *tutorials* are removed; the Qt *application*
Mapple is untouched and remains OpenGL-only, so the `Easy3D_ENABLE_QT` option stays.

**Changes.**

- Deleted `tutorials/Tutorial_203_Viewer_wxWidgets/` and `tutorials/Tutorial_204_Viewer_Qt/`
  (the user performed the deletion) and their gated `add_subdirectory()` calls in
  `tutorials/CMakeLists.txt`. The remaining viewer tutorials were renumbered to fill the
  gap: `Tutorial_205_MultiView` → `Tutorial_203_MultiView`, `Tutorial_208_Offscreen` →
  `Tutorial_204_Offscreen`, and `Tutorial_207_RealCamera` → `Tutorial_205_RealCamera`
  (Tutorial 206 CameraInterpolation keeps its number). Each tutorial CMake target derives
  its name from its directory (`get_filename_component(... NAME)`), so the binaries pick up
  the new numbers automatically.
- Updated the references that follow the renumbering: the native-tutorial smoke-test scene
  list (`tests/native_tutorials/test_sources.cmake`), the real-camera and annotation test
  targets (`tests/viewer/CMakeLists.txt`) and their includes (`real_camera_test.cpp`,
  `annotation_tutorials_test.cpp`). The Offscreen run command in *Build and run* now names
  `Tutorial_204_Offscreen`.

**Validation.** All four active build trees — Vulkan (`build-migration/vulkan-macos`),
OpenGL (`build-u1b-opengl`), OpenGL+Qt (`build-opengl`) and Vulkan+Qt (`cmake-build-debug`)
— reconfigure and build cleanly (exit 0) after the removal/renumbering; the smoke-test scene
list and the real-camera/annotation viewer tests compile against the new tutorial paths.

### 2026-11-08 — W10 batch 43: algorithm tutorials (2D + surface mesh) and the core fixes they exposed

**Scope.** Add the eight requested algorithm tutorials, organized into the existing groups,
and fix the latent core-library bugs the new scenes were the first to exercise. This batch is
tutorial/algorithm coverage rather than backend migration; the shared `Viewer`/`MultiViewer`
API and both configured backends carry the new scenes unchanged.

**Changes.**

- *2D / polygon group (6xx).* `Tutorial_604_Curves` keeps its content but was renumbered from
  603 to 604 to place CSG next to convex partition. Added `Tutorial_603_CSG` (2D constructive
  solid geometry via `csg::union_of/intersection_of/difference_of` in `algo/tessellator.h`) and
  `Tutorial_605_Delaunay2D` (2D Delaunay triangulation of a point set). `Tutorial_603_CSG` is a
  2×2 `MultiViewer`: top-left shows the two input polygons in distinct colors (A red, B blue,
  B lifted slightly toward the camera so the overlap does not z-fight), and the other three
  cells show union / intersection / difference (A − B), each filled by the tessellator with
  edges and borders drawn. The scene keeps a namespace-scope `create_csg_mesh()` (the union)
  so the geometry tutorial test can reuse it.
- *Surface-mesh group (8xx).* Added `Tutorial_801_Mesh_Curvature`, `Tutorial_802_Mesh_Smoothing`,
  `Tutorial_804_Mesh_HoleFilling`, `Tutorial_806_Mesh_Simplification`,
  `Tutorial_807_Mesh_Subdivision` and `Tutorial_808_Mesh_Parameterization`. Each loads a model,
  runs the algorithm, refreshes the GPU buffers with `Renderer::update()` and redraws;
  parameterization binds harmonic / LSCM and shows the `v:texcoord` texture. `803_Mesh_Fairing`
  and `805_Mesh_Remeshing` remain commented `#TODO` placeholders in `tutorials/CMakeLists.txt`.
- *Core fixes exposed by the new scenes.* `GenericPolygon`'s range constructor
  (`core/polygon.h`) did `std::copy(first, last, BaseClass::end())` into a default-constructed
  empty vector — a null-iterator write that segfaulted the first CSG `Polygon2 a(begin, end)`;
  it now delegates to the base `std::vector` range constructor (`: BaseClass(first, last)`).
  `csg::difference_of()` (`algo/tessellator.cpp`) had its contour-orientation tests inverted;
  the outer/inner orientations under `WINDING_POSITIVE` are corrected so the result is A − B.
  Surface-mesh smoothing no longer rescales the model to its original bounding box by default
  (`algo/surface_mesh_smoothing.h`).
- *Registration and tests.* `tutorials/CMakeLists.txt` registers the new subdirectories;
  `tests/native_tutorials/test_sources.cmake` adds all eight to the bounded smoke-test scene
  list (each runs `--frames 3` on the configured backend); `tests/viewer/CMakeLists.txt` and
  `geometry_tutorials_test.cpp` extend the shared 601/602/604 scene-builder test with a CSG
  kind (union) and inside/outside probes, snapshotting `vulkan-csg.png`.

**Validation.** All four active build trees reconfigure and build cleanly (exit 0) and their
full CTest suites are green at idle `-j2`: OpenGL 102/102 (`build-u1b-opengl`), MoltenVK
136/136 (`build-migration/vulkan-macos`), OpenGL+Qt 101/101 (`build-opengl`), and
Qt/CGAL/ffmpeg Vulkan Debug 141/141 (`cmake-build-debug`). In the concurrent `-j2` run the
Debug tree reported 139/141 with `vulkan.realcamera` and `vulkan.imgui` failing; both are the
previously documented load-sensitive tests and pass when run alone (2.72 s and 4.51 s). The
eight new tutorial smoke tests and the CSG geometry coverage pass on both backends.

### 2026-11-08 — W10 batch 44: the three remaining algorithm tutorials (704 / 803 / 805)

**Scope.** Implement the three tutorials that were still commented `#TODO` in
`tutorials/CMakeLists.txt`, completing the algorithm-tutorial set. Like batch 43 this is
tutorial coverage on the shared, backend-neutral `Viewer` API; no backend code changes.

**Changes.**

- *`Tutorial_704_Cloud_DownSampling`* (point cloud, `bunny.bin`): demonstrates
  `PointCloudSimplification` (`algo/point_cloud_simplification.h`). Ctrl+U uniformly
  downsamples to half the current point count; Ctrl+G grid-downsamples with a cell size of
  twice the average spacing. The functions return the vertices to remove, which are deleted
  followed by `collect_garbage()` and `renderer()->update()`.
- *`Tutorial_803_Mesh_Fairing`* (surface mesh, `bunny.ply`): demonstrates `SurfaceMeshFairing`
  (`algo/surface_mesh_fairing.h`, implicit fairing of Desbrun et al.). Gaussian noise is added
  first so the effect is visible; Ctrl+A minimizes surface area (`fair(1)`), Ctrl+C minimizes
  curvature (`fair(2)`), Ctrl+N re-adds noise. Boundaries stay locked; with no selection the
  whole interior is faired.
- *`Tutorial_805_Mesh_Remeshing`* (surface mesh, `bunny.ply`): demonstrates
  `SurfaceMeshRemeshing` (`algo/surface_mesh_remeshing.h`, incremental collapse/split/flip +
  tangential relaxation). Ctrl+U uniformly remeshes toward 1.5× the average edge length;
  Ctrl+A adaptively remeshes (min/max edge length and approximation error scaled from the
  bounding-box diagonal, as in Mapple). Edges are drawn so the new triangulation is visible;
  `renderer()->update()` re-extracts buffers after the connectivity changes.
- Each tutorial has the standard `CMakeLists.txt` (`easy3d::algo easy3d::viewer`);
  `tutorials/CMakeLists.txt` uncomments the three `add_subdirectory()` calls;
  `tests/native_tutorials/test_sources.cmake` adds all three to the bounded smoke-test scene
  list. The underlying algorithms are already exercised by `tests/algo` (point-cloud
  simplification; surface-mesh fairing `minimize_area`/`minimize_curvature`/`fair(3)` and
  uniform/adaptive remeshing), so the keypress actions are covered by the full suites.

**Validation.** All four active build trees reconfigure and build cleanly (exit 0) and their
full CTest suites are green at idle `-j2`: OpenGL 105/105 (`build-u1b-opengl`), MoltenVK
139/139 (`build-migration/vulkan-macos`), OpenGL+Qt 104/104 (`build-opengl`), and
Qt/CGAL/ffmpeg Vulkan Debug 144/144 (`cmake-build-debug`). The three new tutorial smoke tests
pass on both backends. Load-sensitive flakes under concurrent `-j2`: `opengl.imgui` (native
OpenGL tree) and `vulkan.window`/`vulkan.imgui` (Debug tree) each pass when run alone.

### 2026-11-09 — W10 batch 45: controlled point benchmark, shared interaction/DPI parity, linked-list OIT overflow diagnostics

**Scope.** Locally feasible items from `docs/vulkan-migration-assessment.md` on this
macOS/MoltenVK machine: a controlled OpenGL/Vulkan point-cloud benchmark including the
portable expanded-point fallback (Finding 4 baseline / remaining-work item 4), shared
deterministic interaction and DPI parity checks (Finding 1 subset), and a linked-list OIT
overflow diagnostic (Finding 4). No change to the agreed shared API surface beyond the new
diagnostic accessor.

**Benchmark.** `tests/viewer/point_benchmark_test.cpp` (shared, registered as
`viewer.pointbenchmark`, no validation args so layers do not skew throughput) renders the
fountain point cloud (479187 points at 5 px) at a 1600×917 logical window (3200×1834
framebuffer on this 2× DPI display), 4× MSAA, hidden, Release. It warms up 30 frames then
times 300 `draw_frame()` calls; OpenGL disables vsync for the timed run. On Vulkan it builds
two sequential viewers with `VulkanOptions::use_native_large_points` true then false.
Measured (figures vary run-to-run on this laptop): Vulkan native ≈ 10 ms/frame (~100 FPS);
Vulkan expanded-point fallback ≈ 65–70 ms/frame (~14–16 FPS, ~6.5–7× slower than native,
identical ID-pass coverage 670130 px); OpenGL ≈ 2.6–3.2 ms/frame (~310–390 FPS, ~3–4× faster
than Vulkan native). The test also asserts the DPI
contract on both backends: logical size equals the requested 1600×917, framebuffer ≥ logical,
and `dpi_scaling == framebuffer/logical`. Coverage caveat: OpenGL's capture ID pass
rasterizes points smaller than the timed color pass, so its ID-pass covered-pixel count
(141695) differs; the timed color pass renders 5 px on both backends, so the timing is fair.
The 6.5x figure did not survive: the 2026-11-14 entry remeasures both paths on Windows hardware
with the profile line confirming which path the device took, and the gap there is 5-8%.

**Shared parity tests.** `tests/viewer/input_test.cpp` was Vulkan-only and is now shared
(`vulkan.input` with validation args / `opengl.input` plain). It loads two distinct meshes
(via `SurfaceMeshIO::load`, because `add_model(file)` deduplicates by filename on OpenGL),
selects the covered pixel nearest the image center (an interior point, avoiding silhouette
quantization), and converts cursor coordinates through `camera()->screenWidth()/
framebuffer_width()` so the legacy mouse hooks target the same surface point on both
backends. It covers keyboard shortcuts, modifier bindings, clipboard camera roundtrip,
file-open/save/snapshot hooks, and Shift/Z-click pivot selection. Picking parity is covered
by the shared `portable_pick`; DPI by `viewer_query` plus the benchmark assertions.

**Linked-list OIT overflow diagnostic.** `RenderDevice::oit_dropped_fragments()` returns the
number of transparent fragments dropped when the linked-list node pool overflowed in the
most recent frame, and zero otherwise (including for non-linked-list frames). The build
shader's atomic counter already counts every append attempt, including dropped fragments;
the counter buffer gained `TRANSFER_SRC` usage and a 4-byte host-visible readback buffer,
and the build pass copies the counter to it (fragment-write → transfer-read barrier). The
copy is read back after the existing synchronous submission fence wait in both `render()`
and `present()`, so it adds no extra stall. `tests/renderer/transparency_test.cpp` asserts an
exact dropped count (16×16 target, capacity 1 → 256 nodes; four full-screen surfaces attempt
1024 appends → 768 dropped), zero for a sufficient pool (capacity 4 → 1024 nodes), and zero
after a sorted frame, under validation layers. This mirrors the OpenGL
`PerPixelLinkedListsOIT` overflow warning with a precise queryable count.

**Divergences recorded (parity decisions for the user, not silently aligned).**
- *Legacy mouse hook coordinates:* the new `set_callbacks` API delivers logical coordinates
  on both backends, but the legacy mouse virtuals differ — OpenGL delivers logical
  coordinates (`point_under_pixel`), Vulkan delivers framebuffer pixels (`pick`). The shared
  input test bridges them with the camera/framebuffer ratio. `Camera::screenWidth()/Height()`
  is logical on OpenGL and framebuffer on Vulkan; the batch-36 style-guide claim that camera
  and viewer logical sizes match on both backends overstates this and should be read with
  that caveat.
- *Clipboard paste:* Vulkan `paste_view` sets the camera immediately; OpenGL `paste_view`
  animates via `interpolateTo(&frame, 0.5f)`. The shared test tolerates the animation with a
  deadline loop. Whether to align these is a user-facing interaction decision.
- *`add_model(file)` dedup:* OpenGL deduplicates by filename; Vulkan loads a fresh model.
  `add_model(shared_ptr)` deduplicates by pointer identity on both.
- *Pre-existing validation warnings:* MoltenVK prints "Blending is enabled for
  VK_FORMAT_R32G32_UINT" advisories; these are not counted by `validation_errors()` and do
  not fail the suites.

**Validation.** Clean full build of the Vulkan Release tree (`cmake-build-release`,
`Easy3D_ENABLE_VULKAN=ON`, `Easy3D_BUILD_TESTS=ON`) and a serial full CTest run passed
140/140 (134 s), including the new overflow assertions and shared input/benchmark tests.
The OpenGL Release tree (`build-opengl`) passes `opengl.input` and `viewer.pointbenchmark`.
Linux/Mesa, Windows hardware, and the GitHub CI workflow remain separate, non-local gates.

### 2026-11-10 — W10 batch 46: unified coordinate API and backend parity (resolves batch-45 divergences)

**Scope.** Resolves the two coordinate issues raised after batch 45, together with the
point-imposter size divergence. The batch-45 "divergences recorded" note on legacy mouse hooks
and `Camera::screenWidth()/Height()` is superseded: those are now uniform. No framebuffer-size
members or functions were added to `Camera` (it remains purely camera/view manipulation).

**Issue 1 — backend parity (logical everywhere).**
- *Legacy mouse hooks* now deliver **logical window coordinates on both backends**. The Vulkan
  callbacks keep GLFW's logical cursor coordinates and dispatch the same
  logical values to both the portable `dispatch_*` hooks and the legacy `mouse_*_event` virtuals
  (previously Vulkan delivered framebuffer pixels to the legacy hooks). The shared
  `tests/viewer/input_test.cpp` no longer needs the `#ifdef` camera/framebuffer bridge:
  `pick(mx,my)` and the hook target use the same logical coordinates on both backends.
- *`Camera::screenWidth()/Height()`* are **logical on both backends**. Vulkan no longer resizes
  the camera to framebuffer dimensions; the logical camera plus a physical viewport is the
  single source of truth (matching the OpenGL normal-draw path). For a single-view `Viewer` the
  camera dimensions equal `width()/height()`; a `MultiViewer` camera describes one logical cell.
- *`Viewer::pick(x,y)`* takes **logical window coordinates** on both backends (was framebuffer on
  Vulkan). OpenGL maps logical→framebuffer internally (`floor(x*fw/w)`, clamped) and reads depth
  from a full-framebuffer FBO while keeping the snapshot camera logical (the previous fb resize
  was the bug). Vulkan maps through the same logical contract.
- The normative *Coordinate System Conventions* style guide above was corrected: the batch-36
  claim that camera/viewer logical sizes and mouse hooks already matched was aspirational; batch
  46 is what makes it true.

**Issue 2 — clean conversion rename (no deprecated aliases).**
`project_point`→`world_to_window`, `unproject_point`→`window_to_world`,
`unproject_pixel`→`pixel_to_world`, plus the new `world_to_pixel`. `point_under_pixel`
remains a convenience (logical input, reads fresh scene depth, delegates to `pixel_to_world`);
the duplicative `Viewer::unproject_pixel` was removed in favor of `ViewerBase::pixel_to_world`.
The new names state their coordinate systems explicitly: `*_to_window`/`window_to_*` are logical,
`*_to_pixel`/`pixel_to_*` are framebuffer. Updated across `ViewerBase`/`Viewer`/`MultiViewer`/
`OffScreen`, the picker docs, the Python bindings (`world_to_window`, `window_to_world`,
`world_to_pixel`, `pixel_to_world`), all viewer tests, `tests/python/rendering.py`, and the
installed-package test. A migration note is recorded here; client code must rename calls.

**Point-imposter / plain-size contract (OpenGL behavior adopted).**
`PointsDrawable::point_size()` and `LinesDrawable::line_width()` are **logical pixels**
(DPI-independent) on both backends — the OpenGL-imposter behavior won as the more user-friendly
contract (the OpenGL imposters previously looked ~2× the Vulkan ones because Vulkan sized in
framebuffer pixels). A shared `impostor_radius(camera, size)` helper in `renderer/drawable.cpp`
computes `size * camera.pixelGLRatio(pivot) * 0.5f` (world-space) and is used by both the OpenGL
drawables (`drawable_points.cpp`, `drawable_lines.cpp`) and the Vulkan backend
(`backends/vulkan/drawable.cpp`), removing the repeated `ratio * 0.5f` code. Plain points/lines
rasterize in framebuffer pixels and are scaled from logical size by the viewport-to-camera ratio:
`viewport_pixel_scale(camera)` (OpenGL, `GL_VIEWPORT/camera.screenWidth`) and the target/camera
ratio in Vulkan `draw_commands`. Because every Vulkan render path funnels through
`draw_commands`/`frame_commands`, the scaling is uniform across draw, transparency, pick,
snapshot and capture. `Camera::pixelGLRatio()` now returns world-units-per-logical-pixel on both
backends. `LinesDrawable` uses native GL lines only when the logical width maps to ≤1 physical
pixel; otherwise the geometry-shader impostor path keeps DPI-independent thickness.

**Snapshot sphere parity.** The supplied Tutorial 302 snapshots exposed a separate OpenGL
perspective-sphere error: the fragment shaders multiplied local ray coordinates by 1.5 while
the geometry shaders still emitted a unit quad, shrinking spheres to roughly two-thirds of
their intended diameter. Both color and texture paths now expand the proxy quad and its ray
coordinates together; the world radius is unchanged. Orthographic sizing is unchanged.
OpenGL capture and depth-preview rendering also retain the logical camera rather than resizing
it to the physical target. The shared `portablepick` regression checks snapshot silhouettes
against an independent ray/sphere oracle for perspective/orthographic cameras, color/textured
spheres, 1×/1.5× output scaling and 1×/4× MSAA, plus capture/pick depth agreement.
Direct image comparisons on macOS found identical single-sample perspective silhouettes;
MSAA and orthographic rasterization can differ at the one-pixel boundary.

**Validation (2026-11-10, macOS).** Both Release builds completed. Final serial CTest runs
passed OpenGL 106/106 (`build-opengl`, 28 s) and Vulkan 140/140 (`cmake-build-release`, 165 s).
Additional framebuffer-pixel-center and logical-window round-trip assertions passed on both
backends (included in the final OpenGL suite and rerun separately as `vulkan.query`). Earlier
runs encountered intermittent desktop-input failures in the ImGui menu/cross-section tests;
isolated reruns and the final full runs passed. The snapshot silhouette tests passed on both
backends, and their generated images were inspected and compared. Linux/Mesa, Windows hardware
and GitHub CI were not run; these remain separate validation gates.

### 2026-11-10 — W10 batch 47: post-unification cleanup — one checked projection, removed dead wrappers

**Scope.** Follow-up to batch 46: after the coordinate unification, several wrappers and parallel
implementations became redundant. This batch removes them and consolidates the surviving math into
one checked implementation. No public coordinate contract changed; the one observable correction is
the removal of the legacy one-unit y offset (see below). Net −240 lines across 17 files.

**Removed (dead or duplicative).**
- `Picker::project()`, `Picker::unproject()`, `Picker::picking_dir()` — thin forwarders to the camera;
  callers (picker internals, `mesh_picker_test`) now use `camera()->projectedCoordinatesOf()` /
  `unprojectedCoordinatesOf()` directly. `picking_line()` stays (it composes two unprojections).
- `Viewer::width()/height()/framebuffer_width()/framebuffer_height()` overrides in `Viewer` and
  `OffScreen` — `ViewerBase` now owns all four as inline accessors over `viewer_size()` /
  `framebuffer_size()`. `OffScreen` (protected inheritance) re-exposes the framebuffer pair with
  `using` declarations.
- The separate-matrix `transform::project/unproject(model, proj, …)` overloads — only the MVP form
  survives.
- `Viewer`'s Vulkan `interaction_origin_` member and the per-call-site subtractions, the OpenGL
  `MultiViewer` modulo-based drag/release rebasing, `view_width_/view_height_`, and the Vulkan-only
  `configure_cell` aspect hack (cell cameras now carry the exact logical cell bounds on both
  backends, so no projection-matrix correction is needed).
- The non-Apple DPI multiplication in OpenGL `Viewer::resize()` — `resize()` takes logical units on
  every platform (GLFW expects logical window sizes).
- The hand-written clip-space math in `ViewerBase`, `Camera`, `MultiViewer`, the Vulkan scan loop,
  and the surface-mesh region picker.

**Unified.** `renderer/transform.h` is the single checked home for projection math:
`project`, `unproject`, `unproject_inverse` (precomputed inverse for bulk scans), `checked_inverse`,
`scale_coordinate` (double, no rounding), `pixel_index` (floor + int-range check). All validate
finiteness, viewport positivity, and singularity, throwing `std::invalid_argument`. `Camera::convertClickToLine`
is now derived from the inverse MVP (near-plane + mid-depth unprojection), so it also works with
custom/calibrated projection matrices. `ViewerBase::window_pixel()` is the one logical→framebuffer
pixel mapping shared by `point_under_pixel()` and both `pick()` implementations.

**One-unit y correction.** The old `transform::project/unproject` used `height − 1 − y` for top-left
viewports while the viewer used continuous `height − y`; `Camera` had its own variant. All now use
the continuous mapping `y = vp.y + (0.5 − ndc.y·0.5)·vp.h`. Pixel centers are `(x+0.5, y+0.5)`;
the GL picker maps sampled texel centers back to logical coordinates through `scale_coordinate`.
The remaining `height − 1 − i` expressions (e.g. `Picker::screen_to_opengl`, `glReadPixels` rows)
flip **discrete pixel indices** between top- and bottom-origin addressing, which is consistent with
the continuous rule: `height − (i+0.5) = (height−1−i) + 0.5`. They are not the old point convention.
Camera and viewer projections now agree exactly (new regression in `viewer_query_test.cpp`, together
with a `convertClickToLine` ray-consistency check, both camera types, both backends).

**MultiViewer interaction.** Cell hit-testing, `prepare_pick_view`, and coordinate rebasing are
logical and shared across backends. Mouse state stays in whole-window coordinates; a new
`Viewer::interaction_origin()` hook (default `(0,0)`, overridden by `MultiViewer`) rebases only the
camera frame actions and region-zoom fit, so overlays remain aligned. Pressing a cell sets the
camera to that cell's exact logical bounds; because perspective pan scales with `1/cellHeight`,
odd-size cells pan proportionally to their size — the multiview regression now checks strict pan
parity between equal-sized cells, height-scaled parity for the taller cell, and a cross-cell drag
that must keep the pressed cell's origin. The OpenGL primitive-ID pass fix: `prepare_pick_view`
takes framebuffer pixels (its documented contract), not logical coordinates.

**Retained deliberately.** Camera projection capabilities (manipulation and pickers need them),
`set_position()` (native window placement), and the depth-query vs rich-pick distinction.

**Validation (2026-11-10, macOS Release).** Final serial CTest runs passed OpenGL 106/106
(`build-opengl`, 48 s) and Vulkan 140/140 (`cmake-build-release`, 149 s), including the new
camera/viewer agreement, click-ray, equal-size pan parity, height-scaled pan, and cross-cell drag
regressions on both backends. An intermediate full run initially reported mass desktop aborts;
the cause was stale executables still linked against the removed `Viewer::framebuffer_height()`
symbol — a full relink cleared it, not a code defect. Linux/Mesa, Windows hardware and GitHub CI
were not run; these remain separate validation gates.

### 2026-11-10 — W10 batch 48: deduplicate the `#ifdef EASY3D_HAS_VULKAN` split — shared functions first

**Scope.** With the migration nearly complete, many `.cpp` files still carried the same function
twice — once under `#ifdef EASY3D_HAS_VULKAN`, once under `#else` — even when the logic was identical
or differed only in backend detail. This batch restructures those files so the backend-independent
functions live in one shared section and only genuinely backend-specific code stays gated. The target
layout is: shared functions, then `#ifdef EASY3D_HAS_VULKAN` (Vulkan-only) `#else` (OpenGL-only)
`#endif`. Guiding rule: maximize shared functions and minimize the per-backend count, without adding
unnecessary members or helpers. Original explanatory comments were preserved or improved, never
stripped. The same rule was applied to `#include` blocks: headers needed by both backends sit in a
shared block before the `#ifdef`, leaving only backend-specific headers gated. Net −962 lines across
8 files. No public contract changed.

**`viewer/viewer.cpp` (−827).** Restructured into a single shared `namespace easy3d` block (the frame
loop `draw_frame`/`run`/`run_frames`, all mouse/key/char/scroll/drag/free-move event handlers, HUD and
model management, clipboard view copy/paste, camera-path playback) followed by one `#ifdef`/`#else`
split holding only what truly differs: the Vulkan command-submission path (`draw_commands`, the `Impl`
pimpl, window host, overlay builders) versus the OpenGL state-machine path (GL `init`/`draw`, FBO
snapshot tiling, GL object lifetime). Small backend differences inside an otherwise-shared function
are expressed as inline `#ifdef` rather than a second copy of the whole function. The keyboard-shortcut
and event-handler documentation comments from the old OpenGL branch were restored into the shared code.

**`viewer/viewer.h` (−9).** The members duplicated across the two backend blocks were hoisted into one
shared protected block: `animation_enabled_`, `visible_`, `zoom_region_`, `callback_error_`,
`framebuffer_width_/height_`, `frame_rate_start_` (now `steady_clock::time_point`), `frame_rate_frames_`,
`usage_printed_`, `framerate_` (now `std::string`), and the `update_frame_rate`/`print_usage`/
`restore_scene_bounds` declarations. The redundant OpenGL-only `is_animating_`, `should_exit_`,
`full_screen_`, `char framerate_[48]` and `double frame_rate_start_` were removed. The
`add_model(shared_ptr<Model>, …, fit_scene)` declaration moved out of the Vulkan-only block to shared
public (both backends implement it).

**`renderer/shadow.cpp` (−105).** `set_light_distance`, `set_darkness`, `compute_camera_frustum` and
`compute_light_frustum` are now defined once in a shared section. `compute_light_frustum` takes the
cleaner Vulkan logic and keeps the OpenGL branch's richer section comments (light view matrix, Z-range
precision note, X/Y range); a dead, broken `#if 0` block was dropped. `begin`/`end`/ctor/dtor stay
backend-specific because the two paradigms genuinely differ (Vulkan publishes frame params into a
per-camera registry; OpenGL renders into FBOs).

**`renderer/soft_shadow.cpp` (−11).** The shared constructor was hoisted to the top; since Vulkan adds
no dedicated functions, the `#ifdef`/`#else` collapsed to a single `#ifndef EASY3D_HAS_VULKAN` block
holding the OpenGL-only FBO passes.

**`viewer/offscreen.cpp` (−5).** `framebuffer_size` was identical in both branches (`width_`/`height_`);
it now lives once in the trailing shared section beside `viewer_size`. The shared `offscreen.h` and
`camera.h` includes were hoisted above the `#ifdef`.

**Shared includes.** Headers included by both backends were moved out of the `#ifdef` into a shared
block: in `viewer.cpp` the common core/renderer/fileio/util headers (plus `camera.h`,
`point_cloud_io_ptx.h` — needed by the now-shared PTX loading — and the GLFW include); in
`eye_dome_lighting.cpp` (`camera.h`, −1) and `ambient_occlusion.cpp` (`<algorithm>`, `model.h`,
`camera.h`, −3); and a redundant `logging.h` removed from `snapshot.cpp`'s OpenGL branch (−1). One
ordering constraint is documented in `viewer.cpp`: `vulkan.h` must precede `glfw3.h` (first pulled in by
`viewer_loop.h`), because GLFW declares `glfwCreateWindowSurface` only when `VK_VERSION_1_0` is defined.
The pickers, `multi_viewer.cpp`, `shadow.cpp` and `soft_shadow.cpp` already kept shared includes outside
the `#ifdef` and needed no include change.

**Deliberately left as-is (functions).** `eye_dome_lighting.cpp`, `ambient_occlusion.cpp` and
`snapshot.cpp` overlap only in embedded sub-expressions (the z-range formula, the radius clamp,
frustum/alpha math) inside otherwise-divergent bodies — merging the functions would require new helpers,
against the minimize-new-functions guideline (their shared includes were still hoisted, above). The
pickers (`picker_model/point_cloud/surface_mesh.cpp`) and `multi_viewer.cpp` were already consolidated in
earlier batches (one definition with inline `#ifdef` and shared anonymous-namespace helpers), so they
needed no change.

**Validation (2026-11-10, macOS Release).** Serial CTest runs passed OpenGL 106/106 (`build-opengl`)
and Vulkan 140/140 (`cmake-build-release`, tests temporarily enabled then restored to OFF). An
intermediate full OpenGL run flagged `opengl.counterparts` ("multi-view layout API changed"); the cause
was a stale test executable predating the relink — running the rebuilt test directly and re-running the
suite cleared it, not a code defect. Linux/Mesa, Windows hardware and GitHub CI were not run; these
remain separate validation gates.

### 2026-11-11 — W10 batch 49: reorganize and document the `#ifdef EASY3D_HAS_VULKAN` headers

**Scope.** Every library header that carries `#ifdef EASY3D_HAS_VULKAN` (renderer effects, viewer
classes, pickers) is now laid out in one predictable order so a reader can find things without
searching: **public functions grouped by purpose, then public data; protected functions, then
protected data; private functions, then private data.** Functions were reordered freely; data-member
order was preserved wherever possible, and the constructors' init lists were checked so that
declaration/initialization order stays consistent. Closely related declarations that were split
across the two backend branches (or across duplicate `protected:`/`private:` labels) were pulled
together under one label. Every public function and variable is documented; protected and private
functions gained a one-line note on what they do and how they are implemented; original comments were
kept or improved, never dropped. No behavior changed. One deliberate API relocation (below) moves the
impostor helpers into `Drawable`.

**Shared pointer vs. raw pointer (documentation corrected to match behavior).** The `add_model` and
`add_drawable` overload pairs are documented for readers who are not fluent in C++ ownership. The
`std::shared_ptr` form *shares* ownership (the viewer copies the handle; the object lives until both the
caller and the viewer release it; do not delete it manually). The raw-pointer form *transfers* ownership
and is now labelled **legacy**: it is exactly `add_model(std::shared_ptr<Model>(model), …)` /
`add_drawable(std::shared_ptr<Drawable>(drawable))` — the viewer wraps the pointer in its own
`shared_ptr` and becomes the sole owner, so the caller must not delete it or build a second `shared_ptr`
from it (which would free it twice); new code should prefer the `std::shared_ptr` overload. The earlier
draft described only ownership; the docs now also state the behavior users actually hit: every non-null
successful call returns a **non-owning observer** (never delete it); `add_model` installs a **new
Renderer**, discarding any renderer/drawables the model already had (custom drawables must be added after
adding); `add_model` takes `fit_scene` (default `true`); a null/empty model yields `nullptr`; and
re-adding the same model (by object identity, or by file name in the file form) returns the existing
entry unchanged — no second renderer, no re-fit — while `add_drawable` de-duplicates by object identity,
creates no renderer and does not fit.
Each form names the other in `\sa`. This is in `viewer.h` (the concrete overloads), `viewer_base.h` (the
abstract declarations external users read) and `offscreen.h` (the allowed public surface). Documentation
only; no signature or behavior changed.

**`viewer/viewer.h` (largest change).** Public API regrouped into Model management, Drawable
management, Animation, Overlays and clipping, Point selection, Image capture, Vulkan render device and
Public data groups. `animation_func_` (the public callback state) moved into the Public data group next
to `set_animation_callback()`, which installs/clears it; Vulkan-only `set_samples` and
`set_clipping_planes` moved into their logical public groups instead of sitting apart. Every
private/protected helper and cached field is annotated: frame-loop helpers (`update_frame_rate`,
`print_usage`, `restore_scene_bounds`), event handlers and GLFW trampolines, the Vulkan command
assembly (`draw_commands`, `frame_commands`, overlay-slot setters), the Vulkan overlay caches
(`window_host_`, `impl_`, the rendered-HUD state, `texter_`) and the OpenGL state (`runtime_`,
`overlay_renderer_`, `point_selector_`, `selection_planes_`, `overlay_tile_`). No member changed access.

**`viewer/viewer_base.h`.** The abstract `add_model`/`add_drawable` declarations carry the same
ownership explanation and cross-references as the concrete overrides, since this is the header most
external code reads first.

**`viewer/offscreen.h`.** The duplicated `// Keep this part of code minimum` note in both backend
branches was collapsed to one; `activate()` (make the hidden OpenGL context current) is documented;
the shared-pointer `add_model`/`add_drawable` docs now contrast the ownership-transferring forms
exposed via `using Viewer::...`.

**`viewer/multi_viewer.h`.** Protected grid hooks (`init`, `post_resize`, `mouse_press_event`,
`interaction_origin`, `update_division`) and the per-backend draw paths (`draw`/`draw_scene`/
`prepare_pick_view` on OpenGL, `draw_commands` on Vulkan) are grouped ahead of the cell state; the
Vulkan division-command cache moved down into the data group while keeping its declaration order.
Each hook and field is documented.

**`gui/picker.h`.** The two protected sections were merged (functions, then the borrowed `camera_`).
The Vulkan `render_device()` (lazy device, stale-drawable pruning) and `draw_command()` (packages the
drawable, camera and active clipping planes) are documented beside the OpenGL `setup_framebuffer()`.

**`renderer/shadow.h`, `renderer/soft_shadow.h`.** Each backend class now has a single protected
block: frustum/background/FBO/init/clear helpers first, then data, each with a purpose plus a short
implementation note. `SoftShadow::frame_softness()` documents that it publishes the penumbra softness
into the base class's Vulkan frame data.

**`renderer/ambient_occlusion.h`, `eye_dome_lighting.h`, `transparency.h`, `dual_depth_peeling.h`,
`per_pixel_linked_lists_oit.h`, `average_color_blending.h`.** Functions grouped before data in every
class; each pass (`ao_pass`/`blur_pass`/`compose`, EDL `shade_high`/`shade_low`/`blur_low`/`compose`,
DDP `init_depth_buffers`/`peel`/`blend_final_image`/occlusion-query helpers, PPLL `build_lists`/
`resolve`) gained a how-it-works note, and cached resources are labelled. In `dual_depth_peeling.h`
one pass had widened the peeling state from `private` to `protected`; that was restored to `private`
(original encapsulation), with the copy-block declarations kept first.

**`renderer/drawable.h` + `drawable.cpp` + `renderer/backends/vulkan/drawable.cpp`.** The namespace-scope
helpers `impostor_radius()` and `viewport_pixel_scale()` became `Drawable` static members
(`impostor_radius` public, under a new *Impostor sizing* group; `viewport_pixel_scale` protected, it is
an OpenGL-only detail). This is the one deliberate API relocation: the free `easy3d::impostor_radius`
symbol now lives as `Drawable::impostor_radius`. It was introduced in batch 46 as an internal shared
formula; all in-tree callers are updated (unqualified calls in the point/line drawables resolve to the
inherited static). Buffer access/management and `vao()` were regrouped, and the OpenGL `opengl_*`
buffer back ends are documented.

**`renderer/drawable_lines_2D.h`.** Type/draw, screen-space line width and buffer update grouped;
the OpenGL variable-width resources (`position_texture_`, `index_texture_`, `line_vao_`) documented.

**Minor.** `gui/picker_point_cloud.cpp` marks the archived CPU region-selection block `#if 0 // Do NOT
delete!!!`. `tutorials/Tutorial_202_Viewer_imgui/viewer.h` documents the two menu helpers.

**Validation (2026-11-11, macOS Release).** Both trees build with zero warnings
(`build-opengl` OpenGL, `cmake-build-release` Vulkan). Serial CTest passed OpenGL 106/106 and Vulkan
140/140 (Vulkan tests temporarily enabled then restored to `Easy3D_BUILD_TESTS=OFF`). Linux/Mesa,
Windows hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 50: `fit_scene` is a defaulted parameter on every `add_model` overload

**Scope.** `Viewer::add_model(std::shared_ptr<Model>, bool)` existed only to forward to
`add_model(shared_ptr, bool, bool)` with `fit_scene = true`; it is gone. `ViewerBase` now declares
exactly three pure-virtual overloads, and `fit_scene` is a defaulted trailing parameter on each:

```cpp
virtual Model* add_model(const std::string& file_name, bool create_drawables = true, bool fit_scene = true) = 0;
virtual Model* add_model(std::shared_ptr<Model> model, bool create_drawables = true, bool fit_scene = true) = 0;
virtual Model* add_model(Model* model, bool create_drawables = true, bool fit_scene = true) = 0;   // legacy transfer form
```

`Viewer` implements all three (the raw form still forwards to the shared form after its own null and
identity de-duplication; the file form threads `fit_scene` into both the PTX multi-scan loop and the
final attach). Existing call sites are source-compatible: any 1- or 2-argument call keeps its old
meaning, and a 3-argument call now means "do not fit" on every overload instead of selecting a separate
shared-pointer overload.

**Derived overrides updated to the new signature.** `OffScreen` (both backends; the Vulkan branch only
forwards, and the OpenGL branch lost its redundant second `fit_screen()` because `Viewer::add_model`
already fits when asked — same end state), `TexturedViewer` (Tutorial 308; its internal attaches pass
`fit_scene = false` and it fits once at the end, after the previous models are dropped, so the parameter
is honored with a single fit), `TutorialFacePicker` (Tutorial 402), `FigureMaker`, and the Python
`PyOffScreen` trampoline. `viewer.h`, `viewer_base.h` and `offscreen.h` document `fit_scene` on every
overload. The migration section no longer lists a "three-argument `add_model()` overload" as a
Vulkan-only extension (it became shared in batch 48 and is now just a default argument).

**Validation (2026-11-11, macOS Release).** Both trees build with zero warnings. Serial CTest passed
OpenGL 106/106 and Vulkan 140/140 (Vulkan tests temporarily enabled then restored to
`Easy3D_BUILD_TESTS=OFF`). One full Vulkan run first failed the desktop `vulkan.imageviewer` window
test, which passed both in isolation and in a full re-run (focus/desktop flake, not a regression).
Python bindings are disabled in both trees, so the `PyOffScreen` trampoline change was not compiled
here. Linux/Mesa, Windows hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 51: view-space light for point/line impostors

**Scope.** The Vulkan command builder fed every impostor a light direction of
`mat3(camera.modelViewMatrix()) * vec3(0.3f, 0.5f, 1)` — a fixed world direction rotated into view
space — although `graphics::DrawCommand::sphere_light` is documented as a *view-space* directional
light and `resources/shaders/vulkan/lines.frag` dots it against camera-space ray-traced normals
(`0.2 + 0.8*abs(dot(normal, normalize(shape.light.xyz)))`). The effective light therefore rotated
with the camera: viewing a lit cylinder/cone perpendicular to that world direction left the
camera-facing surface with `|dot| ≈ 0`, i.e. ambient only, which is the reported "front is not lit".
The OpenGL path passes the view-space `setting::light_position` straight through in
`DrawableLines::_draw_cylinders`/`_draw_cones`, so only Vulkan diverged. Point impostors looked
correct because they shade through `material.material_light`, which was already view-space; their
now-corrected value was simply unused.

**Fix.** Both impostor branches in `easy3d/renderer/backends/vulkan/drawable.cpp` set
`result.sphere_light = vec3(setting::light_position)`, matching the documented contract and the
OpenGL shaders. The impostor uniform layout, the shaders, and the public API are unchanged.

**Regression test.** `vulkan.scene` now renders a lit white cylinder in two orthographic views
perpendicular to its axis (front and top). In both views the silhouette-center normal is `(0,0,1)`
in view space, so a view-space light must give identical brightness (tolerance 2/255) and the
camera-facing surface must be bright (> 180). With the previous camera-rotated light the two views
measured 226 vs 138 and the test fails with "line impostor lighting depends on camera orientation";
with the fix both read 239.

**Validation (2026-11-11, macOS Release).** The Vulkan tree rebuilt warning-free and the full serial
suite passed 140/140 (`ctest --test-dir cmake-build-release -j 1`; tests temporarily enabled, then
restored to `Easy3D_BUILD_TESTS=OFF`). The OpenGL backend is untouched by the change. Linux/Mesa,
Windows hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 52: interaction tutorials 404/405 exchanged numbers

**Scope.** `Tutorial_404_VirtualScanner` and `Tutorial_405_ObjectManipulation` exchanged numbers:
the scanner is now `Tutorial_405_VirtualScanner` and object manipulation is now
`Tutorial_404_ObjectManipulation`. Git records the four files in each directory as renames, so file
history follows each tutorial. Every reference was updated:

- Build registration: `tutorials/CMakeLists.txt` and `tests/native_tutorials/test_sources.cmake`
  list the new directory names in numeric order (`403`, `404_ObjectManipulation`,
  `405_VirtualScanner`, `406`).
- Test harness: `tests/viewer/CMakeLists.txt` (`vulkan.scanviewer`, `vulkan.manipulation`,
  `vulkan.usage`, `vulkan.portablepick`, the annotation suites and `easy3d_capture_test`) and the
  includes in `scan_viewer_test.cpp`, `manipulation_test.cpp`, `portable_pick_test.cpp`,
  `annotation_tutorials_test.cpp`, `capture_test.cpp` and `usage_test.cpp`.
- Doxygen cross-references in the tutorial `main.cpp` files (`\example`, `\include`, `\see`),
  including Tutorial 401's "reused in ..." note and Tutorial 406's "as in ..." note.
- `docs/vulkan.md` current-state sections: "Visible-surface scanning and Tutorial 405" (including
  the `Tutorial_405_VirtualScanner_test` command) and "Tutorial 404: object manipulation". Dated
  batch entries and earlier batch-referenced status summaries keep the pre-swap numbers, matching
  how the batch-42 viewer tutorial renumbering is recorded; readers should map them through this
  entry.

No source behavior changes: only directory names, include paths, target registrations and
documentation were touched.

**Validation (2026-11-11, macOS Release).** Vulkan (`cmake-build-release`, tests temporarily
enabled then restored to `Easy3D_BUILD_TESTS=OFF`): full build succeeded and the serial suite passed
140/140. OpenGL (`build-opengl`, tests already enabled): full build succeeded and the serial suite
passed 106/106. The renamed scanner and manipulation targets rebuild and pass inside those runs
(`vulkan.scanviewer`, `vulkan.scan`, `vulkan.manipulation`, `vulkan.usage`, `vulkan.capture`,
`vulkan.portablepick`, the annotation suites, the native tutorial CTests, and their OpenGL
counterparts). Linux/Mesa, Windows hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 53: quantity names in the pixel-sizing API

**Scope.** The pixel-sizing API now states the measured quantity and its unit explicitly, with no
behavior, layout or numerical change:

- `Drawable::impostor_radius(camera, size)` → `impostor_radius(camera, diameter)`. The parameter is
  the full impostor diameter in logical pixels (the value of `point_size()`/`line_width()`), and the
  helper returns the world-space radius `diameter * camera.world_pixel_ratio(pivot) * 0.5`. This
  remains the single diameter-to-radius conversion point shared by both backends.
- `PointsDrawable::set_point_size(float s)` → `set_point_size(float diameter)` and
  `LinesDrawable::set_line_width(float w)` → `set_line_width(float width)`. Their Doxygen now carries
  the high-DPI note: on a 2× DPI display one logical pixel covers two physical framebuffer pixels.
- Python bindings keyword names follow the C++ parameters: `s` → `diameter`, `w` → `width`.
  Positional calls are unchanged; keyword calls using the old names (for example
  `set_point_size(s=5)`) no longer bind.
- `Camera::pixelGLRatio(position)` → `Camera::world_pixel_ratio(position)`. This is a clean rename
  without a deprecated alias, matching the batch-46 conversion renames. The name now states both
  coordinate systems — the return value is world units per **logical** screen pixel — and the legacy
  "GL" wording was misleading now that the Vulkan backend uses the same ratio. Semantics are
  unchanged: the perspective ratio grows with the view-space depth of the argument, the orthographic
  ratio is constant, and both derive from logical `screenHeight()`.
- Vulkan uniform comments corrected: `MaterialState`/`ImpostorUniform::dimensions` now document
  `z` as the plain pixel size and `w` as the world-space impostor radius. `lines.vert` previously
  described `dimensions.w` as a "view-space radius"; it is world-space, like every other impostor
  radius consumed by the shaders.

**References.** Updated call sites (`drawable.cpp`, `picker_point_cloud.cpp`, Mapple
`paint_canvas.cpp`), the Python binding registration and its `Camera::Type` doc string, the
`portable_pick` and `scan` tests, the Python rendering test comment, and this document's current-state
sections plus style-guide item 6. Dated batch entries keep the pre-rename `pixelGLRatio` spelling, as
with earlier renamed APIs.

**Validation (2026-11-11, macOS Release).** Vulkan (`cmake-build-release`, tests temporarily enabled
then restored to `Easy3D_BUILD_TESTS=OFF`): full build succeeded and the serial suite passed 140/140.
OpenGL (`build-opengl`, tests enabled): full build succeeded and the serial suite passed 106/106. No
rendering output changed: the renamed API is exercised by the impostor, pick, scan, snapshot and
interaction suites. The Python bindings source was updated but not rebuilt or run. Linux/Mesa, Windows
hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 54: one shared input router for both backends

**Scope.** Event handling no longer has a parallel implementation per backend. `ViewerBase` owns
one `InputState input_` (cursor and press position, held button and key, modifiers latched at press,
one double wheel remainder, and the button whose gesture a consumed press captured) plus the seven
routers the GLFW trampolines call: `handle_cursor_pos`, `handle_mouse_button`, `handle_scroll`,
`handle_key`, `handle_character`, `handle_drop` and `handle_focus`. Each router updates the shared
state, offers the event to the installed `ViewerCallbacks` (`dispatch_*`), and only then calls the
corresponding legacy hook; the public hook signatures are unchanged. Two new protected virtuals
express what the backends used to do privately: `end_gesture()` (stop the camera and clipping-plane
manipulation frames and leave zoom-region mode) and `cancel_interaction()` (reset the input state,
hide the pivot, then end the gesture). `Viewer` overrides both; `MultiViewer::set_layout` and focus
loss use `cancel_interaction()`.

Removed duplicated state and code:

- `Viewer`: `pressed_key_`, `pressed_button_`, `mouse_current_x_/y_`, `mouse_pressed_x_/y_`,
  `process_events_`, `modifiers_`, `drag_active_`, `callback_mouse_x_/y_` and
  `scroll_remainder_x_/y_`. Subclasses that read the old protected members use `input_` instead
  (e.g. Tutorial 404's axis constraint reads `input_.key`); the built-in hooks keep working when a
  subclass calls them directly, because they read and write `input_`.
- `Viewer`: all six OpenGL `callback_event_cursor_pos/mouse_button/keyboard/character/drop/scroll`
  handlers (and their declarations and the Python trampoline overrides). Only
  `callback_event_resize` remains backend-specific, since it updates the framebuffer-size cache and
  calls `glViewport`. The Vulkan host's `Window` no longer keeps its own `button`,
  `last_logical_x/y` or `wheel_x/y`. Both `setup_callbacks` implementations are now thin forwarders
  of raw GLFW events into the shared routers.
- The `ViewerBase` no-op hook definitions and `notify_*`/`dispatch_*` API are unchanged.

Divergences unified onto one behavior (previously each backend picked one):

- Drag modifiers are latched at press on both backends, so pressing a modifier mid-drag cannot
  switch the interaction mode.
- Cursor positions outside the window reach the free-move/drag hooks on both backends, so hover
  highlights can clear there; an unconsumed drag outside the window then pins the cursor to the
  window edge. (This keeps the Tutorial 205 real-camera inset behavior, which the first
  suppression attempt broke and `vulkan.realcamera` caught.)
- One shared `double` wheel accumulator serves both hosts.
- Focus loss performs a full reset (button, key, latched modifiers, wheel remainder) and cancels
  the in-flight gesture on both hosts.
- Only the GLFW trampoline guards input exceptions; the per-event try/catch blocks in the OpenGL
  input handlers are gone (`callback_event_resize` keeps its own guarded body and log message). An
  escaping exception still requests close and is rethrown at the frame boundary.

`dpi_scaling_` consolidation was deliberately deferred to a later batch. No rendering, navigation
or callback-ordering behavior changed; the current-state input section in this document was
updated to describe the router.

**Validation (2026-11-11, macOS Release).** Vulkan (`cmake-build-release`, tests temporarily enabled
then restored to `Easy3D_BUILD_TESTS=OFF`): full build succeeded and the serial suite passed 140/140,
including `vulkan.input`, the real-camera suite and the callback/window tests. OpenGL
(`build-opengl`, tests enabled): full build succeeded and the serial suite passed 106/106, including
`opengl.input`. The Python bindings sources were updated (removed now-nonexistent overrides) but not
rebuilt. Linux/Mesa, Windows hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 55: event hooks are the single customization surface

**Scope.** `ViewerCallbacks` duplicated the virtual event hooks while the viewer factory that
motivated it is gone, and a callback slot cannot chain to the base behaviour the way `Base::hook()`
can. The callback struct is removed; subclasses are again the only event extension surface.

- Deleted `easy3d/viewer/viewer_callbacks.h`, `ViewerBase::set_callbacks()` and the ten
  `dispatch_*` helpers, together with `notify_pre_draw()`/`notify_post_draw()` and the
  `ViewerBase` resize-notification cache. `draw_frame()` calls `pre_draw()`/`post_draw()` directly,
  and the routers call the virtual event hooks directly.
- The routers still record the input state first, so a consumed press keeps its button held: a
  subclass that consumes a press must also consume its drags, and consuming the held-button release
  calls `end_gesture()` so the built-in action (for example a region zoom) is not applied. This
  replaces the old `capture_button` dispatch state.
- Added model-free shortcut overloads: `Viewer::Action` (`std::function<bool(Viewer*)>`) and
  `bind(action, key, modifier)` on Viewer, stored with a null model and checked before the built-in
  shortcuts. The Python binding exposes the new overload.
- `Viewer::notify_resize()` now owns resize notification: it queries the logical and framebuffer
  sizes, caches the tuple, and calls `post_resize(w, h)` once per change. The Vulkan framebuffer
  callback, the Vulkan in-frame resize path and the OpenGL `callback_event_resize()` (which keeps
  its guarded body) are its only callers.
- Migration: Tutorial 202 overrides the eight input hooks instead of installing callbacks;
  `tests/viewer/test_window.h` blocks navigation with window-level no-op mouse-button/scroll
  callbacks; the query and installed-viewer tests count frames with subclass overrides; the
  real-camera annotation test filters hover in a subclass; the callback regression became
  `tests/viewer/viewer_events_test.cpp` and the CTests `vulkan.events`/`opengl.events`.

`pre_draw()`, `post_draw()` and `post_resize()` keep their signatures and order. `dpi_scaling_`
consolidation remains deferred.

**Validation (2026-11-11, macOS Release).** Vulkan (`cmake-build-release`, tests temporarily enabled
then restored to `Easy3D_BUILD_TESTS=OFF`): full build succeeded and the serial suite passed 140/140,
including `vulkan.events`, `vulkan.query`, `vulkan.imgui`, `vulkan.pickerviewer`, `vulkan.depthmap`,
`vulkan.textviewer`, `vulkan.realcamera` and `vulkan.annotationtutorials`. OpenGL (`build-opengl`,
tests enabled): full build succeeded and the serial suite passed 106/106, including `opengl.events`.
The Python binding source was updated but not rebuilt or run. Linux/Mesa, Windows hardware and
GitHub CI were not run.

### 2026-11-11 — W10 batch 56: unbinding shortcuts and pruning deleted models

**Scope.** `Viewer::commands_` stored each shortcut's model as a borrowed pointer, so deleting a
model left bindings that could call into it. The shortcuts now have a matching removal API and are
pruned when their model leaves the scene. The previously added `bind()`/`unbind()` names became
`bind_shortcut()`/`unbind_shortcut()`, so the large `Viewer` API names the key+modifier concept
explicitly; `Viewer` is the only owner of shortcut storage and dispatch.

- Renamed `Viewer::bind(...)` to `Viewer::bind_shortcut(...)` (both overloads) and updated the
  tutorials, tests, Python binding and current-state docs.
- Added `Viewer::unbind_shortcut(Key, Modifier)` (default `MODIF_NONE`): removes the binding at that
  exact shortcut and lets the key fall through to the viewer's built-in handling again.
- Added `Viewer::unbind_shortcut(Model*)`: removes every shortcut bound with that model pointer while
  keeping model-free actions and bindings to other models. Bindings that capture a model inside a
  lambda are not tracked, matching the borrowed-pointer contract documented on `bind_shortcut()`.
- `delete_model()` calls `unbind_shortcut(model)` before erasing it, and `clear_scene()` unbinds
  every model in the scene before clearing the list; model-free actions survive both operations.
- `key_press_event()` copies the bound callable before invoking it, so a function that deletes its
  model or unbinds its own shortcut stays alive for the duration of the call.
- Tutorial 202 now tolerates window events that arrive before its lazy `init()` created the ImGui
  context (or after the destructor destroyed it): the hooks delegate to the base viewer while
  `context_` is null, and the destructor clears the pointer after `ImGui::DestroyContext()`. This
  removes the intermittent crash in ImGui tests when `set_size()` pumped events before the first
  `draw_frame()`.
- The Python binding exposes the renamed calls (`bind_shortcut(...)`, `unbind_shortcut(key,
  modifier=MODIF_NONE)` and `unbind_shortcut(model)`).
- `tests/viewer/input_test.cpp` covers shortcut removal and fall-through, model-scoped removal with a
  surviving model-free action, self-unbinding, deletion pruning and `clear_scene()` pruning.
- Current-state docs describe the ownership contract and the automatic pruning.

**Validation (2026-11-11, macOS Release).** Vulkan (`cmake-build-release`, tests temporarily enabled
then restored to `Easy3D_BUILD_TESTS=OFF`): full build succeeded and two consecutive serial runs
passed 140/140, including `vulkan.events`, `vulkan.input`, `vulkan.imgui` and `vulkan.tutorial202`.
OpenGL (`build-opengl`, tests enabled): full build succeeded and the serial suite passed 106/106.
The Python binding source and tutorials were updated but not rebuilt or run. Linux/Mesa, Windows
hardware and GitHub CI were not run.

### 2026-11-11 — W10 batch 57: Linux-only CI failures (GLU headers, MSAA visual)

**Scope.** GitHub Actions run `43074459422` executed the restored workflow for the first time and both
matrix jobs failed on Ubuntu 24.04 for reasons that do not reproduce on macOS.

- Vulkan job build failure: `PyEasy3D` compiles `python/bindings/easy3d/renderer/drawables.cpp`,
  which includes shared renderer headers such as `vertex_array_object.h` and therefore
  `easy3d/renderer/opengl.h` and the bundled `3rd_party/glew/include/GL/glew.h`. GLEW includes
  `<GL/glu.h>` unless `GLEW_NO_GLU` is defined, and Ubuntu's default graphics packages ship GL but
  not GLU. `easy3d/renderer/CMakeLists.txt` defined `GLEW_NO_GLU` only in the OpenGL branch, so the
  Vulkan configuration exposed the Vulkan backend to a GLU header it never uses. The Vulkan branch
  now adds `GLEW_NO_GLU` to the PUBLIC `easy3d_renderer` definitions alongside `EASY3D_HAS_VULKAN`,
  which reaches PyEasy3D and every installed Vulkan consumer. No GLU dependency was added to the
  workflow; all GLU mentions in the tree are comments.
- OpenGL job `python.rendering` failure: the test asserted `viewer.samples() == 4` for a viewer
  created with `samples=4`. GLFW under Xvfb with llvmpipe gets no multisample window visual, so
  `glGetIntegerv(GL_SAMPLES, ...)` returns 0 and `Viewer::samples()` correctly reports the single
  sample the default framebuffer actually has (the viewer logs the "MSAA is not available"
  warning). The assertion now accepts 1 or 4 and still requires two successful frames; snapshot
  calls in the same test request 4 samples explicitly and remain strict because they render into
  multisample renderbuffers bounded by `GL_MAX_SAMPLES`, not the window visual.

**Validation (2026-11-11, macOS Release).** Both local trees were rebuilt after the change: Vulkan
`cmake-build-release` full build and OpenGL `build-opengl` full build succeeded, and
`GLEW_NO_GLU` was confirmed in the `flags.make` files of `easy3d_renderer` and `PyEasy3D`. macOS
behaviour is unchanged (GLU was available before and is still not used). The Linux fixes were not
executed locally; the workflow rerun is the remaining gate, and the later Vulkan steps (lavapipe
headless suite, xvfb desktop suite, installed package consumer) have still not completed on CI.

### 2026-11-11 — W10 batch 58: Viewer input identifiers everywhere outside GLFW plumbing

**Scope.** All Key, Modifier and Button identifiers now come from
`easy3d/viewer/viewer_input.h` instead of GLFW. The rule is mechanical replacement, with no
translation layer, helper function or new variable:

- Code outside the `easy3d::viewer` module uses the public names: headers such as
  `manipulated_camera_frame.h` and every `tests/viewer/*.cpp` file now spell
  `ViewerInput::KEY_*` or `Viewer::KEY_*` (same for `MODIF_*` and `BUTTON_*`) instead of
  `GLFW_KEY_*`, `GLFW_MOD_*` and `GLFW_MOUSE_BUTTON_*`.
- C++ sources inside the module use the unqualified names when `viewer_input.h` is already
  included: `viewer.cpp` (through `viewer.h` → `viewer_base.h`) now compares `input_.key` and
  `key_release_event()` keys against `KEY_*`, matching its existing `MODIF_*`/`BUTTON_*` usage.
- Backend plumbing stays on GLFW: `backends/glfw_runtime.cpp` keeps `glfwGetKey(window,
  GLFW_KEY_*)` and the `GLFW_MOD_*` mask, since those calls are native window-system queries
  and `viewer_input.h` is not needed there.

`ViewerInput::Key` gained the eight physical modifier keys (`KEY_LEFT_SHIFT` … `KEY_RIGHT_SUPER`,
values 340–347) so `key_press_event()`/`key_release_event()` can report and the viewer can match
modifier key presses without using GLFW names. They are exported to Python as well. Event actions
(`GLFW_PRESS`, `GLFW_RELEASE`, `GLFW_REPEAT`) and `GLFW_TRUE`/`GLFW_FALSE` are not input
identifiers and remain native; the shared router still compares them directly.

**Validation (2026-11-11, macOS Release).** Vulkan `cmake-build-release` full build and serial
CTest 140/140; OpenGL `build-opengl` full build and serial CTest 106/106. A repository-wide grep
outside `3rd_party/` finds `GLFW_KEY_*`/`GLFW_MOD_*`/`GLFW_MOUSE_BUTTON_*` only in
`easy3d/viewer/backends/glfw_runtime.cpp`. Python bindings and tutorials were rebuilt but not run.

### 2026-11-11 — W10 batch 59: Linux-only resize, HUD MSAA and depth-store hazards

**Scope.** The second CI run reported two OpenGL failures under Xvfb/llvmpipe and five Vulkan
headless failures with sync-validation errors. All three causes reproduce only on the Linux
drivers, but each fix is portable and keeps macOS behavior unchanged.

- `opengl.events` ("logical resize notification missing"): the OpenGL `draw_frame()` path relied
  entirely on GLFW size callbacks, but X11 never sends `ConfigureNotify` for an unmapped (hidden)
  window, so an Xvfb viewer that is resized while hidden never learned its new size. The OpenGL
  branch now polls the logical and framebuffer sizes at frame start, exactly like the Vulkan
  branch already did, and calls the existing `callback_event_resize()` when either differs from
  the cached values. No callback or state path was added.
- `opengl.independenthud` ("HUD MSAA silhouette coverage was lost during composition"): the
  independent-HUD target is allocated with the destination framebuffer's sample count, which the
  overlay renderer read with `glGetIntegerv(GL_SAMPLES, ...)`. Mesa (llvmpipe) reports the
  *window visual's* samples there even when a multisample FBO is bound, so a 4x window-less
  snapshot got a single-sample HUD target and its edges lost coverage. When a framebuffer object
  is bound, the sample count now comes from its color attachment: query the attachment object
  and its `GL_RENDERBUFFER_SAMPLES` (snapshot and MultiViewer FBOs are renderbuffer-backed). The
  default framebuffer keeps the `GL_SAMPLES` query.
- Vulkan `SYNC-HAZARD-WRITE-AFTER-READ` in `vulkan.depthtexture`, `vulkan.eyedomelighting`,
  `vulkan.ambientocclusion`, `vulkan.transparency` and `vulkan.shadow`: when a command samples
  scene depth (EDL, AO, shadows, depth textures), the flat overlay subpass also referenced that
  depth image as a read-only depth attachment. The implicit attachment store at the end of the
  subpass is a depth write, and the subpass had no ordering between its sampled reads and that
  store. The subpass no longer references scene depth at all: the read-only layout established
  by the annotation subpass is kept, the attachment is listed in `pPreserveAttachments`, and the
  store now happens at the end of the annotation subpass, where the existing
  source-to-flat dependency already orders it before the fragment-shader samples. A self
  dependency was rejected by `VUID-VkSubpassDependency-srcSubpass-02243` (both scopes are
  framebuffer-space, so `VK_DEPENDENCY_BY_REGION_BIT` would be mandatory), but a per-region
  barrier cannot order samples taken at arbitrary texture coordinates.

**Validation (2026-11-11, macOS Release).** OpenGL `build-opengl` full build and serial CTest
106/106; Vulkan `cmake-build-release` full build and serial CTest 140/140 (tests temporarily
enabled, then restored to `Easy3D_BUILD_TESTS=OFF`). The five previously failing Vulkan tests
pass with sync validation enabled. Linux/Mesa behavior is inferred from the drivers' documented
and observed queries; the CI rerun is the remaining gate.

### 2026-11-11 — W10 batch 60: portable HUD coverage and transparent picking probes

**Scope.** The next CI run reported one remaining OpenGL failure and one new Vulkan failure. Both
were test assumptions that only hold on some drivers; neither needed a renderer change.

- `opengl.independenthud` ("HUD MSAA silhouette coverage was lost during composition", logged
  alongside `MSAA is not available (4 samples requested)`): CI provides no 4x visual, so the
  independent HUD target is single-sample and the axis-aligned quad's edges fall exactly on
  pixel boundaries. Which edge pixels are partially covered then depends on the rasterizer's
  fill rule, and with no MSAA there are no partial samples at all, so the coverage comparison
  was resolution and driver dependent. The HUD quad in `tests/viewer/independent_hud_test.cpp`
  is now a rotated square (radius 0.75, angle 0.35 rad): its edges stay diagonal at every
  framebuffer size, so partially covered pixels exist regardless of the sample count and the
  existing coverage assertions no longer depend on edge placement. The radius keeps the
  horizontal reach near the quad center close to the old 0.8 while its corners remain inside
  the viewport.
- `vulkan.transparency` ("linked lists changed picking IDs"): the target is 65x65 and the test
  quads are split along a diagonal through pixel (32,32), so that pixel's center lies exactly
  on the shared edge of two coplanar triangles at equal depth. The specification does not say
  which triangle owns a sample on a shared edge, and lavapipe attributes it differently from
  MoltenVK. The test now checks the object ID at the center (identical over the whole quad)
  and probes each triangle's primitive ID well inside its interior: (56,56) reports primitive 0
  and (8,8) primitive 1. The helpers report the pixel and the actual/expected pair on failure,
  and the linked-list path additionally checks both primitives (previously only primitive 0 was
  checked). The pixel query also moved to the interior pixel. This strengthens coverage rather
  than relaxing it, and removes the only portable-contract violation.

**Validation (2026-11-11, macOS Release).** OpenGL `build-opengl` full build and serial CTest
106/106; Vulkan `cmake-build-release` full build and serial CTest 140/140 (tests temporarily
enabled, then restored to `Easy3D_BUILD_TESTS=OFF`); `vulkan.transparency` also passed ten
repeated runs with sync validation. The Linux/Mesa CI rerun remains the gate. (That rerun showed
the shared-edge ownership was not the only lavapipe cause: linked-list frames also lost their
transparent picking IDs to an unrelated renderer bug, fixed in batch 61.)

### 2026-11-11 — W10 batch 61: give the linked-list build pass a real attachment

**Scope.** The CI rerun after batch 60 passed OpenGL but still failed
`vulkan.transparency` ("linked lists changed picking IDs") on lavapipe. The failure was not a
test assumption: a frame that used per-pixel linked lists returned `UINT32_MAX` (the picking
clear value) for every transparent surface's object ID while the depth attachment held the
correct nearest-surface depth, the color attachment held the correct blended result, and the
other OIT methods in the same process returned correct IDs. Reproduced locally with Homebrew
Mesa lavapipe and bisected inside the renderer: the same `oit_id_pipeline` produces correct IDs
when the earlier OIT work is average accumulation or depth peeling, but loses its
color-attachment-1 writes when the earlier command in the frame is a draw inside the
attachmentless linked-list build render pass. Skipping only those build draws (keeping the fills,
the pass instance and the resolve pass) restored the IDs, so the trigger was the attachmentless
pass itself rather than the storage-buffer clears or the resolve.

The build pass now carries one dummy `R8G8B8A8_UNORM` color attachment (load/store
`DONT_CARE`, final layout `COLOR_ATTACHMENT_OPTIMAL`) and the build pipeline declares that
attachment with a full write mask; `oit_linked_lists_build.frag` writes a discarded
`out_color = vec4(0.0)` before appending its node. This mirrors the OpenGL build FBO, which
already allocates a color buffer because "the build shader writes fragment data to SSBOs; the
color attachment receives a dummy output to keep the FBO complete". The render-pass dependencies
now also cover `COLOR_ATTACHMENT_OUTPUT` so the dummy write and the layout transition sit inside
the pass's external dependencies. No other behavior changes: the build shader still appends one
node per fragment with `atomicAdd`/`atomicCompSwap`, the resolve pass, composite and overflow
counter are untouched, and the picking pipeline still masks attachment 0 so the scene color
stays unblended.

**Validation (2026-11-11, macOS Release).** Vulkan `cmake-build-release` full build and serial
CTest 140/140 on MoltenVK, plus the CI-matching headless subset (`ctest -LE desktop`) 53/53 under
lavapipe, which includes `vulkan.transparency`; that test also passed five repeated lavapipe runs
and a run with validation plus sync validation enabled. OpenGL `build-opengl` full build and
serial CTest 106/106 (tests temporarily enabled, then restored to `Easy3D_BUILD_TESTS=OFF` in both
trees). The CI rerun remains the Linux gate.

### 2026-11-12 — W10 batch 62: Tutorial 205 inset-margin regression assertions

**Scope.** The latest full Vulkan Debug CTest run reported four failures; the follow-up
diagnosis and fix closed all of them without further code changes beyond the regression test.

- `vulkan.realcamera` ("inset margins ignored DPI") failed deterministically when run in
  isolation, and was the only failure that reproduced without load. Root cause: commit
  `4f256482` ("better viewer layout for Tutorial_205_RealCamera") moved the source-photo overlay
  from left/top-anchored insets (`x = 20 * dpi_scaling()`, `y = 120 * dpi_scaling()`) to a
  right-anchored rect (`xmax = framebuffer_width() - 20 * dpi_scaling()`, `ymin = 22.5 * dpi_scaling()`,
  the top inset aligned with the Easy3D logo). The regression still asserted the old insets
  (`rect.x_min() == 20 * dpi_scaling()`, `rect.y_min() == 120 * dpi_scaling()`), so it failed
  against the intentional new layout. The assertions now check the new contract: the right inset
  (`20 * dpi_scaling()` from the framebuffer right edge) and the top inset (`22.5 * dpi_scaling()`).
  The overlay, ray and crosshair consumers already read the rect dynamically, so no viewer or
  renderer change was required.
- `vulkan.tutorial704`, `vulkan.interactionoverlay` and `viewer.pointbenchmark` also failed in
  the same full run, but each passed in isolation or in the follow-up full run, so they were
  recorded as load-sensitive rather than as code regressions in this batch.

**Validation (2026-11-12, macOS Debug).** Vulkan `cmake-build-debug` full serial CTest 146/146
passed, including the fixed `vulkan.realcamera` and the previously reported
`vulkan.tutorial704`, `vulkan.interactionoverlay` and `viewer.pointbenchmark`. The OpenGL tree is
unaffected by the batch (the real-camera regression lives in the Vulkan-only test target).

The remaining migration gates (Linux/Mesa CI rerun, Windows hardware, cross-platform validation)
are unchanged.

### 2026-11-12 — W10 batch 66: plain-line expansion keeps both camera-space and screen-space, behind one switch

**Scope.** Tutorial 301_Drawables showed the OpenGL backend's blue bounding-box wireframe wider
than the Vulkan backend's. The refined symptom: in a perspective camera the OpenGL stroke widens
towards the camera and narrows away from it (99 px at the near end down to 35 px at the far end of
a 50 px stroke), while the Vulkan stroke keeps one width along its whole length; in an
orthographic camera the two backends agree. The change that removed the OpenGL difference was
reconsidered and not taken; instead **both expansions are kept and selected by a client-settable
switch**.

- *New setting* `setting::lines_drawable_screen_space_width` (`easy3d/util/setting.h`,
  `easy3d/util/setting.cpp`, also encoded/decoded with the other settings). It is `false` by
  default, which keeps the current OpenGL behavior (camera-space expansion). Setting it to `true`
  expands plain lines in screen space, so the stroke keeps the requested number of framebuffer
  pixels along its whole length and the two backends draw the same stroke.
- *OpenGL geometry shaders* (`resources/shaders/lines/lines_plain_color_width_control.geom` and
  `lines_plain_texture_width_control.geom`): both expansions live in the shader, selected by the
  new `screen_space_width` uniform. The camera-space branch is the previous code (a world-space
  radius, so the projected width follows the perspective foreshortening). The screen-space branch
  clips the centerline against the eye plane in homogeneous space, takes the screen-space
  direction from the projected endpoints and offsets each end by half the requested framebuffer
  width. The vertex emission and the clipping-plane distances are shared by both branches.
- *OpenGL caller* (`easy3d/renderer/drawable_lines.cpp`): the two plain-line paths pass
  `screen_space_width` from the setting, plus the viewport size and the requested width in
  framebuffer pixels (`line_width() * viewport_pixel_scale(camera)`) for the screen-space branch.
  The `radius` and `perspective` uniforms remain for the camera-space branch; the cylinder and
  cone impostors keep their world-space radius.
- *Unchanged*: the native Vulkan backend (its ribbon is always screen-space, and reproducing the
  camera-space expansion would need the world-space perpendicular, so the setting has no effect
  there), native one-pixel lines, the cylinder/cone impostors and the screen-space lines.

- *New shared check* `tests/viewer/plain_line_parity_test.cpp`, registered as
  `vulkan.plainlineparity` and `opengl.plainlineparity`. The same source, scene and expectations
  run in both trees; each backend captures through its own path (OpenGL: `glReadPixels` behind
  `Viewer::capture()`, Vulkan: the OffScreen device readback). The scene is a plain world-space
  `LinesDrawable` of width 50 whose ends sit at view depths 1.5 and 4.5; the perpendicular stroke
  thickness is sampled in 20 bins along the line. With the screen-space expansion the check
  requires a constant thickness equal to the requested width; in the OpenGL tree it also checks
  that the camera-space expansion still changes the width with the distance.

**Measured result (2026-11-12, macOS).**

| Backend | Screen space (perspective / orthographic) | Camera space (perspective) |
|---|---|---|
| Vulkan | constant 49 px / 49 px (7750 / 5800 px covered) | n/a (always screen space) |
| OpenGL | constant 49 px / 49 px (7750 / 5800 px covered) | 99 px down to 35 px (10328 px covered) |

**Validation.** OpenGL `build-opengl` full serial CTest 107/107 and Vulkan `cmake-build-debug`
full serial CTest 147/147, both green, including the two parity tests.

The remaining migration gates (Linux/Mesa CI rerun, Windows hardware, cross-platform validation)
are unchanged.

### 2026-11-12 — W10 batch 67: the native Vulkan backend supports both plain-line expansions

**Scope.** Batch 66 kept the camera-space and the screen-space plain-line expansions in the OpenGL
backend, selected by `setting::lines_drawable_screen_space_width`. The native Vulkan backend now
honors the same switch, so one setting controls both backends.

- *Draw command* (`easy3d/renderer/render_device.h`): new field `line_screen_space_width`, which
  selects how a plain line is expanded. It defaults to screen space, so the low-level render
  device keeps its current behavior (and the renderer tests that assert constant pixel widths
  stay valid).
- *Scene adapter* (`easy3d/renderer/backends/vulkan/drawable.cpp`): the field is filled from
  `setting::lines_drawable_screen_space_width`, exactly like the OpenGL path, so the two backends
  follow the same client setting.
- *Render device* (`easy3d/renderer/backends/vulkan/render_device.cpp`): the mode reaches the
  shader through a dedicated flag, `ImpostorUniform::line_options[0]`, which the shaders read as
  the boolean `line_screen_space_width` (1: screen space, 0: camera space). The flag follows
  `clip_info` in the shared uniform buffer, so the shaders that read only the prefix of that
  buffer (the `Impostor` block) see it at the same offset as the ones that read all of it (the
  `MaterialState` block); the buffer grew from 512 to 528 bytes and the layout assertion was
  updated. A plain line expanded in camera space also needs the camera-space endpoints and the
  camera projection, which the device previously left as identity for plain lines (the screen-space
  ribbon works in clip space only), so `model_view` and `projection` are now supplied for that
  mode.
- *Ribbon shader* (`resources/shaders/vulkan/wide_lines.vert`): the screen-space branch is the
  previous code (a constant framebuffer-pixel width). The camera-space branch offsets the
  camera-space endpoints by the world-space half-width (`dimensions.w`, the same
  `impostor_radius(camera, line_width)` the OpenGL geometry shader uses) with the same
  perpendicular rule (the camera-to-midpoint ray for a perspective camera, the view axis for an
  orthographic one; the perspective case is detected from the projection's w term), so the width
  on screen follows the distance to the camera exactly as on OpenGL.

**Measured result (2026-11-12, macOS).** The shared check reports identical numbers on both
backends, in both modes:

| Mode | OpenGL | Vulkan |
|---|---|---|
| Screen space, perspective | constant 49 px, 7750 px covered | constant 49 px, 7750 px covered |
| Screen space, orthographic | constant 49 px, 5800 px covered | constant 49 px, 5800 px covered |
| Camera space, perspective | 99 px down to 35 px, 10328 px covered | 99 px down to 35 px, 10328 px covered |

**Validation.** OpenGL `build-opengl` full serial CTest 107/107 and Vulkan `cmake-build-debug`
full serial CTest 147/147, both green, including `opengl.plainlineparity` and
`vulkan.plainlineparity`, which now check both expansions on both backends.

With the default setting (`false`, camera space) both backends now draw plain lines the same way;
setting `setting::lines_drawable_screen_space_width = true` switches both to the constant-width
screen-space expansion.

The remaining migration gates (Linux/Mesa CI rerun, Windows hardware, cross-platform validation)
are unchanged.

### 2026-11-12 — W10 batch 68: Camera follows the core library naming convention

**Scope.** `Camera` was the last public class still carrying libQGLViewer's camelCase spelling,
which made the same call read differently depending on where it came from (`camera->viewDirection()`
next to `camera->scene_center()`). Its own API now uses the core library convention (all lower case,
words connected by `_`): 56 functions and 13 member variables renamed, as a clean rename with no
deprecated aliases.

- *Accessors*: `viewDirection()`, `upVector()`, `rightVector()`, `fieldOfView()`,
  `horizontalFieldOfView()`, `aspectRatio()`, `screenWidth()`, `screenHeight()`, `zNear()`,
  `zFar()`, `zNearCoefficient()`, `zClippingCoefficient()`, `sceneRadius()`, `sceneCenter()`,
  `distanceToSceneCenter()`, `pivotPoint()`, `getOrthoWidthHeight()`,
  `getFrustumPlanesCoefficients()` and `...Coefficients2()` become `view_direction()` and so on
  (`frame()` was already snake_case; only its setter `setFrame()` changed).
- *Manipulators*: `setViewDirection()`, `setUpVector()`, `setPosition()`, `setOrientation()`,
  `lookAt()`, `showEntireScene()`, `fitSphere()`, `fitBoundingBox()`, `fitScreenRegion()`,
  `centerScene()`, `setType()`, `setFieldOfView()`, `setHorizontalFieldOfView()`,
  `setFOVToFitScene()`, `setAspectRatio()`, `setScreenWidthAndHeight()`, `setZNearCoefficient()`,
  `setZClippingCoefficient()`, `setSceneRadius()`, `setSceneCenter()`, `setSceneBoundingBox()`,
  `setPivotPoint()`, `setFrame()`, `setModelViewMatrix()` become their snake_case spellings
  (`set_model_view_matrix()`, not `set_modelview_matrix()`).
- *Matrices and conversions*: `computeProjectionMatrix()`, `computeModelViewMatrix()`,
  `projectionMatrix()`, `modelViewMatrix()`, `modelViewProjectionMatrix()`, `cameraCoordinatesOf()`,
  `worldCoordinatesOf()`, `projectedCoordinatesOf()`, `unprojectedCoordinatesOf()`,
  `convertClickToLine()`, `interpolateTo()`, `interpolateToLookAt()`, `interpolateToFitScene()`
  follow the same rule.
- *Members*: the 13 camelCase fields become `screen_width_`, `screen_height_`, `field_of_view_`,
  `scene_center_`, `scene_radius_`, `z_near_coef_`, `z_clipping_coef_`, `ortho_coef_`,
  `model_view_matrix_`, `model_view_matrix_is_up_to_date_`, `projection_matrix_`,
  `projection_matrix_is_up_to_date_` and `interpolation_kfi_`; `frame_` and `type_` were already
  snake_case.
- *Deliberately unchanged*: the `Frame` family (`Frame`, `ManipulatedFrame`,
  `ManipulatedCameraFrame`, `KeyframeInterpolator`) keeps its inherited camelCase surface
  (`frame()->setPosition()`, `frame()->setOrientation()`, `setPivotPoint()`, `pivotPoint()`,
  `referenceFrame()`, `coordinatesOf()`, `transformOf()`) — renaming those classes is a separate
  task, and this batch only touches call sites where the receiver is a `Camera`. Qt's
  `setOrientation()` and the GLFW/`3rd_party` spellings are likewise untouched. The batch-46/47
  coordinate contract is preserved: `Camera` still holds only the logical window size and gains no
  framebuffer accessor.
- *Propagation*: 139 files — `easy3d/` (renderer, viewer, gui, effects, both backends, notably
  `backends/vulkan/drawable.cpp`, `backends/vulkan/clipping_plane.cpp` and
  `backends/vulkan/keyframe_interpolator.cpp`), `applications/Mapple/`, `tutorials/`,
  `python/tutorials/`, `tests/`,
  the pybind11 surface (`python/bindings/easy3d/renderer/camera.cpp`, bound names and docstrings)
  and comment-only references elsewhere. `tests/viewer/plain_line_parity_test.cpp` (added by
  batch 66 upstream) was the one file the compiler caught still using the old spellings.
- *Resolved conflict*: `easy3d/renderer/backends/vulkan/drawable.cpp` carried unresolved stash
  markers from the batch 66/67 merge (`<<<<<<< Updated upstream` / `>>>>>>> Stashed changes`).
  It now keeps both the plain-line expansion switch (`setting::lines_drawable_screen_space_width`)
  and the renamed matrix accessors.

**Documentation.** `camera.h` and `camera.cpp` still documented behavior inherited from
libQGLViewer that does not exist here. The stale text was rewritten against the actual code, not
deleted: the dead external links and references to `Viewer::setCamera()`, `Viewer::preDraw()`,
`Viewer::startScreenCoordinatesSystem()`, `Viewer::saveSnapshot()`,
`Viewer::MOVE_FORWARD/MOVE_BACKWARD`, `ManipulatedFrame::sceneUpVector()`, `focusDistance()`,
`addKeyFrameToPath()/playPath()` and "OpenGL units" are gone, replaced by the Easy3D equivalents
(`keyframe_interpolator()`, `add_keyframe()`, `start_interpolation()`, `Viewer::capture()`,
`ManipulatedCameraFrame::action_rotate()`, `world units`). The matrix getters now state that they
recompute lazily when the parameters changed, and that `set_projection_matrix()` and
`set_model_view_matrix()` install a matrix without marking it up to date, so the next parameter or
pose change discards it. The window-origin/pixel-size contract now points at
`Viewer::world_to_window()/window_to_world()` and `transform::project()/unproject()` instead of
`glGetDoublev`-based helpers.

`get_frustum_planes_coefficients()` and `get_frustum_planes_coefficients2()` documented the same
convention for two different outputs, and both statements were wrong. The real conventions were
measured with a probe program (camera at `(0,-10,0)`, `look_at(origin)`, `scene_radius` 3,
`z_near` 4.80385, `z_far` 15.1962) rather than derived:

| Variant | Form | Normal | Interior test | `glClipPlane()` |
|---|---|---|---|---|
| `..._coefficients()` | `a*x+b*y+c*z = d` (natural equation, 4th component is `-d`) | unit, points out | `a*x+b*y+c*z - d <= 0` | needs `{-a,-b,-c,+d}` |
| `..._coefficients2()` | `a*x+b*y+c*z+d = 0` (Gribb-Hartmann rows of the model view projection matrix) | points in | value `>= 0` | directly usable |

The head/tail sample in the header now matches variant 1's own convention, and the mixed
`double coef[6][4]` / `glClipPlane(GL_CLIP_PLANE0, coef[2])` snippet that would not compile was
replaced.

**Validation.** Both trees rebuilt cleanly and both suites then ran serially on macOS
(2026-11-12): OpenGL `build-opengl` 107/107 in 50.8 s and Vulkan `cmake-build-debug` 147/147 in
289.2 s. The rename is behavior-preserving — the Camera-sensitive checks pass on both backends
(`opengl.tutorial205`/`vulkan.realcamera`, `opengl.tutorial206` (interpolation),
`opengl.plainlineparity`/`vulkan.plainlineparity`, `viewer.pointbenchmark`,
`vulkan.interactionoverlay`).

The compiler, not grep, is the completeness check: `tests/viewer/plain_line_parity_test.cpp` still
used the old spellings and only failed at link/compile time, and the same build exposed the stash
markers in `backends/vulkan/drawable.cpp` (that file is excluded from OpenGL builds, so a source
grep was the only other way to see it). After the fix, a repo-wide grep outside `3rd_party/` finds
no camelCase `Camera` spelling left, and `camera.h` itself contains only `glClipPlane()` and the
inherited `referenceFrame()` name.

### 2026-11-12 — W10 batch 69: close the three Vulkan failures reported by the CI window-backend step

**Scope.** The `tests.yml` "Test configured window backend" step (ubuntu-24.04, Xvfb, lavapipe)
failed three desktop tests while the OpenGL job passed. Each had a distinct cause.

- *`vulkan.tutorial704` — `Viewer failed: point size and sphere radius must be finite and positive`.*
  The Vulkan scene adapter computed `sphere_radius = impostor_radius(camera, point_size)` for every
  points command, but only the sphere and surfel pipelines read that field; `points.vert` and
  `points.frag` early-out at `material.light.w == 0` for plain points and never touch
  `dimensions.w`. The conversion itself can be meaningless: Tutorial 704 calls
  `set_up_vector(vec3(0, 1, 0))` and `set_view_direction(vec3(0, 0, -1))` after the model fit, which
  on this scene leaves the pivot essentially in the eye plane. A probe build measured the first
  frame as `eye = (1.51593, 0.0761792, -0.793613)`, `pivot = (-0.0184425, 0.0761791, -0.793613)`:
  the camera-space depth of the pivot is a rounding residue (`|z| ≈ 1e-7`), so
  `world_pixel_ratio()` returned `1.06e-10` and a point size of 3 produced
  `radius = 1.59e-10`. That is positive, which is why macOS passed; on Linux the same rounding gave
  exactly zero and `render_device.cpp` rejected the command (it requires a finite, positive
  `sphere_radius` for every point draw). The adapter now computes the radius only for sphere and
  surfel points and leaves the declared default otherwise. The analogous line guard applies to
  cylinder/cone impostors and to camera-space plain lines; screen-space plain lines work in
  framebuffer pixels only, so they skip it too. `render_device.h` states which pipelines read each
  field.
- *`vulkan.interactionoverlay` — `pivot cross did not match the original black marker`.* `Viewer`'s
  OpenGL and Vulkan pivot overlays had diverged. OpenGL passed logical coordinates to
  `LinesDrawable2D::update_vertex_buffer(points, width(), height(), true)` and then set a
  framebuffer-pixel line width of `dpi_scaling()`, i.e. a buffer mixing logical positions with a
  framebuffer-pixel width; Vulkan multiplied the logical pixel by `dpi` before
  `graphics::shape::draw_lines_2d(..., framebuffer_width(), framebuffer_height(), dpi)`. Both now
  build the cross in framebuffer pixels: the marked pixel is centered at `(pixel + 0.5) * dpi` and
  each arm is `10 * dpi` long, with the ribbon centered on that texel's center. The mapping is
  corner-based (texel `(i, j)` spans `[i, i+1) x [j, j+1)`), so a one-pixel ribbon anchored at the
  texel *corner* straddles two texels; MoltenVK's fill rule covered the probed texel while
  lavapipe's excluded it, which is what the test observed on CI. Both backends now also share the
  same comment stating the contract.
- *`viewer.pointbenchmark` — timeout after 120 s.* The test warmed up for 30 frames and then timed
  300 frames on the 479187-point fountain cloud at 1600x917 with 4x MSAA. That fits comfortably on
  hardware, but a software rasterizer multiplies the frame count by an expensive per-frame cost and
  cannot finish inside the CTest timeout. Both loops are now time-budget-aware: three warm-up
  frames, then at least three timed frames and ten seconds of wall clock, so a slow rasterizer stops
  early instead of rendering a fixed count. The DPI/coverage assertions and the reported
  ms/frame/FPS figures are unchanged; the run is marked `(budget-limited)` when the time budget,
  not the frame count, ended it.

**Documentation.** The mixed units that caused the overlay regression are now stated where they are
read and used. `graphics::shape::draw_quad_wire()`, `draw_lines_2d()` and `draw_lines_3d()`
(`easy3d/renderer/shape.h`) document that `width`/`height` define the pixel viewport the coordinates
are normalized against and that `line_width` is in that same pixel space, that a DPI-independent
overlay passes framebuffer dimensions with framebuffer-pixel coordinates and widths, and that a
width of one is a device-pixel hairline rather than one logical pixel. `draw_lines_2d()`'s
implementation says the same at the offset computation. `LinesDrawable2D::line_width()`,
`set_line_width()` and `update_vertex_buffer()` state that the width is relative to the actual
framebuffer, that the viewport and the vertices share one pixel space, and that logical coordinates
with a DPI-scaled width would mix two spaces. `graphics::DrawCommand` (`render_device.h`) states
the layer boundary: point and line sizes are framebuffer pixels at the device level — screen-space
overlay commands from `graphics::shape` already arrive that way, while drawable sizes are logical
and scaled by the host before submission. Both `Viewer` pivot call sites record why the width is
`dpi_scaling()` (one logical pixel, so the marker keeps its apparent size) and why the geometry is
shifted to the texel center. The two ribbon shaders name their uniforms' units: `line_width` and
`viewport` in `screen_space_lines.vert`, and the `dimensions` vector in `wide_lines.vert` (viewport
size, plain width in framebuffer pixels, world-space radius for the camera-space expansion only).

**Validation.** Vulkan Debug (`cmake-build-debug`) full serial CTest 147/147 and OpenGL Release
(`build-opengl`) full serial CTest 107/107 on macOS, including `vulkan.tutorial704`,
`vulkan.interactionoverlay` and `viewer.pointbenchmark`; in the Vulkan Debug tree the benchmark
finished in 23-24 s locally with both paths budget-limited, and in the OpenGL Release tree in 10.6 s.
The guard is not observable on macOS: removing it and re-running Tutorial 704 still passed, because
the measured radius stayed positive (`1.59e-10`), while the Linux rounding produced zero. The
Linux/Mesa rerun of `tests.yml` remains the gate for these three tests.

### 2026-11-12 — W10 batch 70: target-to-camera sizing is not the DPI scale; grid lines follow the target

**Scope.** `Viewer::draw_commands()` scales drawable point/line sizes by
`width / camera.screen_width()`. That ratio equals `dpi_scaling()` only when the target is the
window framebuffer (live frames, picking, depth reads). `snapshot_frame()` renders at the requested
output size while the camera keeps its logical size, so the ratio is output/logical and plain sizes
grow with the image; a `MultiViewer` cell combines the integer `cell_bounds` of the target with
those of the logical window, so its ratio is target-cell/logical-cell and only approximately the DPI
scale. The implementation comment, the `viewer.h` "Vulkan command assembly" section
(`draw_commands()` and `frame_commands()`), the `MultiViewer::draw_commands()` override and the
OpenGL analogue `Drawable::viewport_pixel_scale()` now state this and warn against substituting
`dpi_scaling()`.

The same audit found the grid division lines, the one overlay that used `dpi_scaling()` while its
endpoints were already in target pixels: Vulkan passed `dpi_scaling()` to
`graphics::shape::draw_lines_2d(points, ..., width, height, ...)`, and OpenGL left the
`LinesDrawable2D` at its default one-framebuffer-pixel width. Both backends now derive the width
from the actual target, `division_line_width(target_width, Viewer::width()) = target/logical`:
the DPI scale for a window and output/logical for a rescaled snapshot or capture. OpenGL sets it
from the current viewport in `MultiViewer::draw()` and from the offscreen target in
`MultiViewer::draw_scene()` (used by captures and depth queries); Vulkan uses it for the cached
division command. A grid line is now one logical pixel wide at every resolution in both backends;
before, OpenGL drew a device-pixel hairline on HiDPI and both backends thinned the grid in scaled
captures.

**Validation.** macOS, serial CTest: Vulkan Debug (`cmake-build-debug`) 147/147 and OpenGL Release
(`build-opengl`) 107/107, both green, including `vulkan.multiview` and `opengl.multiview`, which
toggle the division lines and compare the captures. `easy3d/util/version.h` is unchanged.
Linux/Mesa, Windows hardware and CI remain separate gates.

### 2026-11-12 — W10 batch 71: Vulkan line impostors use the drawable material (OpenGL specular parity)

**Scope.** Reported disparity: OpenGL cylinder/cone impostors look shiny, Vulkan's did not. The
OpenGL `lines_cylinders_color.frag` and `lines_cones_color.frag` shade with the drawable `Material`
block (`ambient`, `specular`, `shininess`), the shared view-space `eLightPos`, and a Phong term:
`df = max(|N·L|, 0)` for the cylinder (two-sided) and `max(N·L, 0)` for the cone (one-sided),
`sf = max(N·H, 0)^shininess` when `df > 0`, and `color·df + specular·sf + ambient`. Vulkan's
`lines.frag` only scaled the color by `0.2 + 0.8·|N·L|`, and `DrawableRenderer::command()` filled the
material fields only for point and triangle commands, so line commands kept the declared defaults
and could never produce the highlight.

`DrawableRenderer::command()` now sets `material_lighting`, `ambient`, `specular` and `shininess`
from `d.material()`, plus `eye = (0,0,0)` and `light = setting::light_position`, for cylinder/cone
commands; both are camera-space, matching the coordinate system the OpenGL shaders shade in.
`lines.frag` now includes the shared `material.glsl` layout instead of redeclaring the uniform
block prefix, and reproduces the OpenGL model exactly: `|N·L|` for the cylinder, `max(N·L, 0)` for
the cone, `max(N·H, 0)^shininess` specular, and the same final sum. Commands that do not enable
material lighting keep the previous `0.2 + 0.8|N·L|` fallback. Selection and primitive-range
tinting still apply after shading. The view direction is `normalize(-hit)` (the eye is the origin
in camera space), the same convention as the Vulkan sphere/surfel and mesh paths; OpenGL uses the
constant `(0,0,1)` in orthographic projection. Vulkan's single impostor pipeline also serves
textured lines, so textured cylinders get the color shader's two-sided term; the OpenGL *texture*
cylinder shader uses the one-sided term (the color and texture variants already differed there).

`tests/viewer/scene_test.cpp` previously checked only a brightness floor for a camera-facing
impostor, which the diffuse-only fallback satisfied. It now also renders a dark impostor with
ambient 0 and specular 1 and requires a pixel above 150; the fallback tops out around 25, so the
check fails without the material path.

**Validation.** macOS, serial CTest: Vulkan Debug (`cmake-build-debug`) 147/147 (including
`vulkan.scene`, which exercises the new material/specular check, and `vulkan.tutorial302`), and
OpenGL Release (`build-opengl`) 107/107, both green. The OpenGL tree is unchanged by this batch.
`easy3d/util/version.h` is unchanged. Linux/Mesa, Windows hardware and CI remain separate gates.

### 2026-11-12 — W10 batch 72: the region wire covers its boundary texel at every sample count

**Scope.** After batch 71, the `tests.yml` window-backend step still failed one test:
`vulkan.interactionoverlay` reported "region boundary is not solid blue within one pixel of its
edge". The zoom-region overlay records its rect in framebuffer pixels (`logical * dpi`) and draws a
one-logical-pixel wire centered on those coordinates
(`graphics::shape::draw_quad_wire(rect, ..., framebuffer_width(), framebuffer_height(), dpi)`). At
integer coordinates a one-pixel ribbon is centered on the boundary between texels, so it covers
half of each neighbour: the MSAA resolve then blends it with the fill and the background instead of
producing a solid texel, and when both ribbon edges coincide with pixel centers the fill rule can
exclude both neighbours (which is what lavapipe does). The pivot cross had the same problem, fixed
in batch 69 by centering the ribbon on the marked texel; the region rect now follows that
convention for all four edges, `(logical + 0.5) * dpi`, so the wire spans exactly one logical texel
at DPI 1 (two at DPI 2) and is fully covered at any sample count. The filled region shares the
same half-texel shift, so the wire stays centered on it; the center-fill color, the picking/depth
results and the camera are unchanged. The OpenGL viewer draws its region wire with native GL lines
in logical space and is untouched.

**Validation.** macOS, serial CTest: Vulkan Debug (`cmake-build-debug`) 147/147, including
`vulkan.interactionoverlay` (which captures the region at both 1 and 4 samples and checks the
boundary, fill blending, pivot cross, expiry and focus cancellation), and OpenGL Release
(`build-opengl`) 107/107, both green. The lavapipe/Xvfb CI rerun remains the Linux gate because
lavapipe cannot create a Cocoa surface locally. `easy3d/util/version.h` is unchanged.

### 2026-11-12 — W10 batch 73: the Frame family and the constraints follow the core library naming convention

**Scope.** The batch-68 audit found that the Camera rename only half met its goal: `Camera`'s own API
became snake_case, but the classes it collaborates with kept libQGLViewer's camelCase, so a client
still read `camera->set_position(p)` next to `camera->frame()->setPosition(p)`. The same audit found
that the generated Python binding carries its own copies of the Camera documentation, which had
drifted away from the header, and that two Camera names were still non-descriptive. This batch closes
those findings.

- **F3 — the `Frame` family and the constraint classes** (`easy3d/renderer/frame.h`,
  `manipulated_frame.h`, `manipulated_camera_frame.h`, `constraint.h`): 61 methods and 11 members
  renamed to the core library convention — `setPosition()` → `set_position()`,
  `coordinatesOf()` → `coordinates_of()`, `referenceFrame()` → `reference_frame()`,
  `translationConstraintType()` → `translation_constraint_type()`, `worldMatrix()` →
  `world_matrix()`, and so on — as a clean rename with no deprecated aliases. `Frame`,
  `ManipulatedFrame`, `ManipulatedCameraFrame`, `Constraint`, `AxisPlaneConstraint` and
  `LocalConstraint` now read like `Model`, `PointCloud` and `SurfaceMesh`, so the whole camera path
  (Camera, frame, constraints) is consistent. 29 files were touched: the library (renderer, viewer,
  gui), Mapple, three tutorials, six tests and the Python bindings.
- **F2 — the Python binding's documentation copies** (`python/bindings/easy3d/renderer/camera.cpp`):
  the generated file embeds copies of the header's documentation (the class docstring, 60 method
  docstrings and the `Type` enum docstring). Those copies had drifted: they still advertised
  libQGLViewer methods that do not exist in this library (`addKeyFrameToPath()`, `playPath()`,
  `loadProjectionMatrix()`), named the frame type `ManipulatedFrame` and its accessor
  `referenceFrame()`, and described the matrices as "OpenGL projection" in a cross-backend library.
  All of them are now regenerated from the current header, so the two copies cannot drift apart
  again. The file is produced by `python/helper/generation/generate_bindings.py`, whose `binder`
  tool is not available in this environment, so the copies were refreshed from the header with the
  same text transformation instead of by a full regeneration.
- **F4 — the remaining Camera wording**: the numeric suffix of `get_frustum_planes_coefficients2()`
  is kept (the name stays short and stable for client code), and the variant is now identified in the
  documentation instead: its header block states that it is the Gribb-Hartmann variant, which
  extracts the planes from the rows of the model view projection matrix instead of building them
  from the Camera vectors, and that it returns the same planes as
  `get_frustum_planes_coefficients()` with a different equation form and normal direction (the
  conventions are also tabulated in the batch-68 entry). The class documentation no longer says
  "OpenGL projection and modelview matrices", "without OpenGL" or "ManipulatedFrame"; it states
  "projection and model view matrices", "without a graphics backend" and "ManipulatedCameraFrame".
- **F5 — tree hygiene**: verified — no conflict markers anywhere in the tree and an empty stash list.

**Validation.** macOS, serial CTest: Vulkan Debug (`cmake-build-debug`) 147/147 and OpenGL
(`build-opengl`) 107/107, both green, including `python.rendering` (the refreshed binding
documentation) and the camera-sensitive checks (`vulkan.tutorial205`/`vulkan.realcamera`,
`vulkan.tutorial206` (interpolation), `vulkan.viewerloop`, `opengl.tutorial206`). The rename is
behavior-preserving: the token streams of `frame.h`, `frame.cpp`, `constraint.h`, `constraint.cpp`,
`manipulated_frame.h` and `manipulated_camera_frame.h` are identical before and after the change once
comments and identifiers are normalized. A repo-wide grep outside `3rd_party/` finds no camelCase
`Frame`, `ManipulatedFrame`, `ManipulatedCameraFrame` or constraint spelling left, and the Python
bindings expose no camelCase name.

### 2026-11-12 — W10 batch 73: the Vulkan plain-point path keeps early depth testing

**Scope.** Tutorial 201 with `resources/data/pump.ptx` ran at about 7 fps on Vulkan against about
120 fps on OpenGL (release builds, macOS). The scene holds about 2.9 million points in five scans,
so the point path dominated the frame. The OpenGL backend draws those points with
`points/points_plain_color`, which never writes `gl_FragDepth` and therefore keeps early depth
testing. The Vulkan backend drew plain points and impostor points with one fragment shader
(`vulkan/points.frag`) that wrote `gl_FragDepth` unconditionally, including for plain points. Any
depth write in a fragment shader disables early depth testing for that draw, so the dense cloud paid
for the fragments it could have rejected before shading.

- *New shader* `resources/shaders/vulkan/points_plain.frag`: the plain-point fragment shader. It
  keeps the color, texture, per-vertex color, material lighting and selection tint of the previous
  plain branch and writes no depth, so early depth testing stays enabled.
- *`resources/shaders/vulkan/points.frag`* is now the impostor shader only (spheres and surfels).
  It still writes `gl_FragDepth`, because the impostor surface depth differs from the proxy geometry
  depth, exactly like the OpenGL `points/points_spheres_sprite_color` shader.
- *Pipeline layout* (`backends/vulkan/render_device.cpp`): the point pipelines are now distinct per
  style. The native-point and expanded-plain-point pipelines use the plain shader; a new pipeline
  (index 6) serves the expanded impostor points with the impostor shader, and the scene pass selects
  it by `point_style`. The OpenGL backend already separates the two cases by program, so the two
  backends now have the same structure.
- *Unchanged*: the point vertex shader, the cylinder and cone impostor paths, the wide-line and
  line impostor shaders (they already had one pipeline per style), the CPU extraction and the
  geometry upload paths, which the profiling showed were executed once, not per frame.
- *Follow-up fix in the same batch*: the new impostor-point pipeline initially inherited the
  wide-line pipeline's vertex attribute count (10) while the point attribute array holds 6
  entries, so the driver read past the array and reported
  `VK_ERROR_FORMAT_NOT_SUPPORTED: VkFormat VK_FORMAT_R4G4_UNORM_PACK8 is not supported for
  vertex buffers on this device`. The pipeline now sets its own attribute count, and the warning is
  gone.

**Measured result (2026-11-12, macOS, release).** `resources/data/pump.ptx` in an 1600x900 window
with 4 samples:

| Backend | Before | After |
|---|---|---|
| Vulkan | 602 ms/frame (1.7 fps) | 8.3 ms/frame (120.7 fps) |
| OpenGL | 7.5 ms/frame (133.4 fps) | 7.5 ms/frame (133.4 fps) |

The offscreen path improved from 145 ms/frame to 5.7 ms/frame. The two backends now agree.

**Validation.** macOS, serial CTest: Vulkan Debug (`cmake-build-debug`) 147/147 and OpenGL Release
(`build-opengl`) 107/107, both green. `vulkan.crosssection` failed once during a loaded run and passes
in isolation; it is the known load-sensitive desktop test (it also failed in the pre-change run of the
same session), not a regression from this batch.

### 2026-11-12 — W10 batch 74: audit of the remaining depth writes in the Vulkan shaders

**Scope.** Batch 73 fixed the plain-point path, which wrote `gl_FragDepth` unconditionally and so
disabled early depth testing for every point. The question was whether any other Vulkan shader has
the same defect. Every fragment shader in `resources/shaders/vulkan/` was reviewed for a depth write
and for a `discard`.

**Result: no other shader has the defect.** The backend has exactly three depth writes, and each one
is required or deliberate:

| Shader | Write | Verdict |
|---|---|---|
| `points.frag` | `gl_FragDepth = depth` | Required. The impostor surface depth differs from the proxy geometry depth, so the impostor path must write it. The OpenGL counterpart `points/points_spheres_sprite_color` writes the same value. |
| `lines.frag` | `gl_FragDepth = depth` | Required, same reason: the cylinder and cone impostors write the depth of the ray/surface intersection. The OpenGL counterparts `lines/lines_cylinders_*` and `lines/lines_cones_*` write it too. |
| `oit_peel.frag` | `gl_FragDepth = gl_FragCoord.z` | Deliberate, kept. The value is a no-op (`gl_FragCoord.z` is the depth the rasterizer produced), but the write keeps the late depth test, so the shader's epsilon rejection runs before the depth write. See below. |

- *The peel pass needs the late depth test.* Each peel layer clears its depth attachment to 1.0 and
  renders the transparent surfaces with `VK_COMPARE_OP_LESS` and depth writes enabled; the resulting
  depth image is then sampled as the `previous_depth` of the next layer. The shader rejects the
  fragments at or in front of the previous layer with `discard`. Those rejected fragments are *nearer*
  than the fragments that belong to the current layer, so if the depth were written before the shader
  ran, a rejected fragment could write its depth first and then hide the layer's own fragment, and the
  peeled layer would depend on the fragment order. The write makes the ordering deterministic. The
  OpenGL counterpart `transparency/dual_depth_peeling_peel_rendering.frag` writes the same value, so
  the two backends stay in step. The reason is now recorded in the shader, so the write is not removed
  as a redundant assignment later.
- *The paths without a depth write keep early depth testing*: the plain points
  (`points_plain.frag`, batch 73), the plain wide lines (`wide_lines.frag`), the triangles
  (`scene.frag`) and the full-screen passes. None of them discards either, so their fragments are
  rejected before shading.
- *The `discard` statements are confined to the impostor shaders* (`points.frag`, `lines.frag`), where
  they are inherent to the ray/surface intersection, and to the transparency passes
  (`oit_peel.frag`, `oit_average_composite.frag`), whose pipelines have the depth test disabled.
- *The plain wide line differs in cost, not in appearance.* The OpenGL wide line writes
  `gl_FragDepth = 0.5 * (pos.z / pos.w) + 0.5` in its fragment shader, computed from the `gOutPoint`
  varying, so every fragment of the stroke pays a matrix-vector multiply and a divide, and the write
  also disables early depth testing in OpenGL (the same rule as Vulkan). The Vulkan ribbon takes the
  depth from the rasterizer and writes none, so it pays nothing and keeps early depth testing. The
  two backends agree on the depth value: in the camera-space expansion the OpenGL geometry shader
  passes the *expanded* corner as `gOutPoint`, the very point it projected, so the recomputed depth is
  the rasterized one; in the screen-space expansion it passes the centerline point, and the rasterized
  ribbon depth is constant across the stroke there as well. The only residual difference is the
  interpolation nuance (the OpenGL shader evaluates the depth of the perspective-correct centerline
  point, the rasterizer interpolates linearly in screen space). The OpenGL side was left as it is:
  changing it would be a behavior change in the other backend, not a fix.

**Validation.** macOS, serial CTest: Vulkan Debug (`cmake-build-debug`) 147/147 and OpenGL Release
(`build-opengl`) 107/107, both green. The only source change is a comment in `oit_peel.frag`; the
generated SPIR-V is unchanged.

### 2026-11-12 — W10 batch 75: the plain wide line takes its depth from the rasterizer in both backends

**Scope.** The batch-74 audit found that the OpenGL plain wide line wrote `gl_FragDepth` in its
fragment shader while the native Vulkan ribbon did not. The two backends therefore paid different
costs for the same stroke. The behavior is now unified on the Vulkan one, which is the cheaper and
the simpler of the two.

- *What changed* (OpenGL only): `resources/shaders/lines/lines_plain_color_width_control.frag` and
  `lines_plain_texture_width_control.frag` no longer compute the depth from the `gOutPoint` /
  `gPoint` varying, and their geometry shaders no longer pass that varying. The `PROJ` uniform
  stays in the geometry shaders, which still need it to place the ribbon.
- *What it saves*: a 4x4 matrix-vector multiply and a divide for every fragment of a stroke, the
  `gOutPoint` varying that had to be interpolated and delivered per fragment, and the early depth
  testing that the depth write used to disable in OpenGL.
- *The rendered depth does not change.* The rasterizer interpolates the post-divide depth linearly in
  screen space, and that value equals the depth of the perspective-correct interpolated camera-space
  point, which is what the shader computed. A numerical probe over a receding triangle (camera-space
  distances 1, 3 and 8) confirmed the two to a maximum difference of 0.0. The one case where the
  old shader was wrong rather than merely redundant is a stroke whose expanded corner falls behind
  the near plane: the old shader reported the depth of the unclipped corner, the rasterizer reports
  the depth of the clipped stroke.
- *The depth-write behavior is now the same in both backends for every geometry class*:

  | Geometry | OpenGL | Vulkan |
  |---|---|---|
  | plain points | no depth write | no depth write |
  | sphere and surfel impostors | writes the impostor surface depth | writes the impostor surface depth |
  | plain wide lines | no depth write | no depth write |
  | cylinder and cone impostors | writes the impostor surface depth | writes the impostor surface depth |
  | triangles | no depth write | no depth write |
  | depth-peeling pass | writes, deliberately | writes, deliberately |
  | eye-dome-lighting compose | restores the stored depth | leaves the depth buffer untouched |

  The last row is the same net effect reached differently: the OpenGL compose is a full-screen
  blended quad that would overwrite the depth buffer, so it puts the stored depth back, while the
  Vulkan compose renders with the depth test and the depth writes disabled.

**Measured result (2026-11-12, macOS, OpenGL Release).** A grid of 160,000 wide line segments in a
1600x900 window with 4 samples, measured before and after the change (the shaders are loaded at
runtime, so both variants run against the same build):

| Stroke width | Before | After | Change |
|---|---|---|---|
| 10 px | 2.31 ms/frame (433 fps) | 1.87 ms/frame (535 fps) | -19% |
| 30 px | 3.16 ms/frame (316 fps) | 2.13 ms/frame (470 fps) | -33% |
| 60 px | 4.30 ms/frame (233 fps) | 2.66 ms/frame (376 fps) | -38% |

The saving grows with the stroke width, because the removed work was per covered fragment: the
matrix multiplication ran for every fragment of every stroke, and the depth write kept the shader
running for the fragments that the depth test rejects.

**Validation.** macOS, serial CTest: OpenGL Release (`build-opengl`) 107/107 and Vulkan Debug
(`cmake-build-debug`) 147/147, both green. The OpenGL change touches four shader files only; the
Vulkan tree is unaffected by it.

### 2026-11-12 — W10 batch 76: the Vulkan backend no longer re-extracts the rendering buffers every frame

**Scope.** Tutorial 201 with `resources/data/huge_mesh.ply` (9,565,940 vertices, 19,131,876 faces)
ran at about 5 fps on Vulkan against about 50 fps on OpenGL in a debug build. The two release
builds agreed (both about 30 fps), so the defect was hidden behind the GPU cost in release and
only showed up in a debug build.

**Root cause.** `Drawable::cpu_buffers()` decided whether the rendering buffers still had to be
extracted with

```cpp
if (update_needed_ || (!num_vertices_ && (model_ || update_func_))) {
```

The vertex count was the proxy for "the buffers have been produced". The OpenGL backend does not
have that problem: it extracts in `Drawable::draw()`, whose guard is `vertex_buffer_ == 0`, and the
GPU buffer exists as soon as the extraction ran, even when it holds no vertex.

The `locks` drawable of a `SurfaceMesh` (the markers of the locked vertices) is the case that
breaks. `buffer::internal::update_mesh_locked_vertices()` collects the locked vertices, and when
the mesh has none the drawable legitimately ends up with zero vertices. The vertex count therefore
stays zero, the guard stays true, and the buffers were extracted again on every call. Every
extraction rescans the whole model (`for (auto v : model->vertices())`) to look for the locked
vertices, so with 9.5 million vertices that scan *was* the frame: the profile attributed the whole
debug frame to `Drawable::update_buffers_internal()` → `update_uniform_colors()` →
`SurfaceMesh::update_vertex_normals()`, and the vertex and index copies showed up as `__bzero` and
`memmove`.

**Fix** (`easy3d/renderer/drawable.{h,cpp}`). The state of the rendering buffers is tracked
explicitly now. `Drawable` carries a `buffers_ready_` flag, reset by `clear()` and set as soon as
the buffers exist — when the model extraction produced them and when the client uploaded them —
and the guard reads

```cpp
if (update_needed_ || (!buffers_ready_ && (model_ || update_func_))) {
```

This matches the OpenGL backend exactly: extract once, then only when an update is requested. The
update path is unchanged — `Drawable::update()` (and `Renderer::update()`, which client code calls
after changing a model) still forces a new extraction, so the lock markers still follow the model.
Setting the flag on a client upload matters too: the OpenGL backend never overwrites a draw-local
buffer with the model's, because the GPU buffer exists as soon as the client uploaded it, and the
picking test ("custom draw-local source was confused with default face provenance") covers exactly
that contract.

**Measured result (2026-11-12, macOS).** `resources/data/huge_mesh.ply` in a 1600x900 window with
4 samples:

| Build | OpenGL | Vulkan before | Vulkan after |
|---|---|---|---|
| Debug | 32.79 ms/frame (30.5 fps) | 210.61 ms/frame (4.75 fps) | **27.60 ms/frame (36.2 fps)** |
| Release | 32.78 ms/frame (30.5 fps) | 32.61 ms/frame (30.7 fps) | **27.76 ms/frame (36.0 fps)** |

The point cloud case is unchanged (`resources/data/pump.ptx`: Vulkan 8.36 ms/frame in debug and
8.39 ms in release, OpenGL 7.51 ms), because the point drawables do produce vertices and their
guard already cleared.

**Validation.** macOS, serial CTest, in the migration's own build trees: Vulkan Debug
(`build-vulkan-debug`) 141/141, Vulkan Release (`build-vulkan-release`) 141/141, OpenGL Debug
(`build-opengl-debug`) 107/107 and OpenGL Release (`build-opengl`) 107/107, all green. The Vulkan
trees hold fewer tests than the IDE-owned `cmake-build-debug` because they are configured without
the Qt, CGAL, FFmpeg and Python extras.

### 2026-11-12 — Cross-backend image parity and submission profiling

**Image-diff coverage.** `tests/cross_backend/image_diff.py` runs the same shared
snapshot/effects test under OpenGL and Vulkan and compares plain rendering,
ambient occlusion, soft shadows, average transparency (both uniform-color and
textured/material cases), and scaled 4x MSAA.
Images are 320x240 except the scaled-MSAA case at 640x480. RGB comparisons use
three complementary bounds: mean absolute channel error, p99 per-pixel maximum
channel error, and fraction of pixels whose maximum channel error exceeds 16.
The comparator reports all three and applies these workload-specific limits:

| Workload | Mean RGB max | p99 pixel max | Pixels over 16 max | Alpha mismatch max |
|---|---:|---:|---:|---:|
| Plain | 0.25 | 2 | 0.1% | 0% |
| Ambient occlusion | 1 | 16 | 2% | 0% |
| Soft shadows | 1.5 | 24 | 4% | 0% |
| Average transparency | 1.5 | 24 | 4% | 0% |
| Textured average transparency | 1.5 | 24 | 4% | 0% |
| Scaled 4x MSAA | 1.5 | 20 | 4% | 0% |

Batch 139 (2026-11-18) later made the OpenGL shadow receiver opaque, so alpha
now matches exactly on every workload, the fourth column is 0%, and `image_diff.py`
fails on any alpha mismatch. The measurement paragraphs below record the bounds and
results of the time, when soft shadows were still granted 4%.

These are regression bounds, not a claim of pixel identity for effects whose
sampling or compositing differs by backend. On the local macOS/MoltenVK Release
comparison, mean RGB errors were 0.000 (plain), 0.153 (AO), 0.396 (soft
shadows), 0.218 (uniform-color average transparency), 0.075 (textured/material
average transparency), and 0.272 (scaled MSAA), all below their limits.
Textured average transparency had p99 pixel error 0 and zero alpha mismatches.
Soft-shadow alpha differed on 2.1357% of pixels because the two backends
composited this effect differently; the explicit 4% bound of the time prevented
that known approximation from being mistaken for RGB failure while still detecting
a wider regression.

On the Linux/lavapipe Release comparison (2026-11-13, Vulkan validation
enabled), mean RGB errors were 0.005 (plain), 0.178 (AO), 0.498 (soft
shadows), 0.369 (uniform-color average transparency), 0.234
(textured/material average transparency), and 0.379 (scaled MSAA), all below
their limits. Soft-shadow alpha mismatched on 2.1354% of pixels, matching the
macOS result (before batch 139 made it exact). This confirms the tolerance table
on a second driver and platform.

The average-transparency comparison exposed a real implementation choice:
Vulkan's original pass used the same texture and material-lighting semantics as
its regular scene and depth-peeling passes, while OpenGL's legacy average pass
ignored textures and always used two-sided diffuse lighting. The more complete
Vulkan behavior was retained, and OpenGL's average pass now uses the drawable's
texture, texture repeat, opacity, material lighting, smooth/flat normals, and
backside-color settings. This also makes OpenGL average transparency consistent
with its other transparency methods. The general effect fixture still uses a
uniform color to isolate effect differences; an additional textured workload
uses partially transparent texels plus front- and back-facing surfaces to
exercise the material path. Both `opengl.snapshoteffects` and
`vulkan.snapshoteffects` pass locally. The Ubuntu workflow runs the paired image
comparison under Xvfb with lavapipe, and the hosted run `43315089551` passed
that step. Validation-enabled local runs on macOS print repeated
`VK_ERROR_FEATURE_NOT_PRESENT` messages about blending on
`VK_FORMAT_R32G32_UINT`, although the test's validation-error counter remains
zero. Treat this discrepancy as unresolved rather than as evidence of
warning-free validation. The 2026-11-13 Linux/lavapipe run with validation
enabled did not repeat those messages.

**Submission and staging decision.** Profiling can be enabled per viewer with
`VulkanOptions::profiling = true`, or process-wide with
`EASY3D_VULKAN_PROFILE=1`. It reports CPU/API wall timings around command
recording, `vkQueueSubmit()`, fence waits, and staging allocation/writes; it
does not provide GPU timestamps. The `vulkan.scene` test enables profiling and
checks that the report is emitted without asserting timing values. In a Release
`viewer.pointbenchmark` run on macOS at
3200x1834 with 4x MSAA, both native and expanded-point paths rendered 1201
frames in about 10 seconds. Command recording took about 10-12 ms total per
path, while synchronous `execute()` accounted for about 10 seconds; the
`vkQueueSubmit()` and fence-wait split varied between runs and must not be read
as pure CPU or GPU execution time. Each viewer made six staging allocations
totaling 35,732,012 bytes, with allocation plus host writes taking under 3 ms
during static setup.

The profile now reports whether the device enabled the native `largePoints`
feature. On this run it was enabled for the native case and disabled for the
expanded fallback; rerunning the benchmark without profiling produced the same
approximately 120 FPS for both. This conflicts with the earlier controlled
record in this document (about 100 FPS native and 14-16 FPS expanded). The
cause of the discrepancy is unresolved, so these runs do not establish equal
point-path performance and should not replace the earlier record as a
cross-path conclusion. The 2026-11-14 Windows remeasurement closes the question for the current
code: with `largePoints` reported per path and timings far above the display refresh, native and
expanded differ by 5-8%, not by the 6.5x the 2026-11-09 record showed.

The static-scene profile shows no demonstrated benefit from adding frames in
flight or staging suballocation: CPU command recording was a small portion of
the measured work, and staging allocation/writes occurred only during setup.
The data also cannot quantify a GPU-side benefit because there are no GPU
timestamps and synchronous `execute()` includes driver/GPU backpressure. Keep
synchronous submission and capture, which retain simple lifetime semantics
and deterministic snapshots; revisit multi-frame submission or staging reuse
with GPU timestamp or frame-preparation/dynamic-upload evidence. The OIT
overflow diagnostic is already implemented and tested.

### 2026-11-13 — Linux Debug/Release validation and resize settling

**Scope and environment.** The full suite ran on Linux for both backends in
dedicated trees (`build-vulkan-debug`, `build-vulkan-release`,
`build-opengl-debug`, `build-opengl-release`); the IDE-owned `cmake-build-*`
trees were neither configured nor built. The machine has Ubuntu 24.04, Vulkan
SDK 1.4.363.1 with the Khronos and synchronization validation layers, an NVIDIA
RTX 3090 on X11 (`DISPLAY=:1`) for windowed tests, and lavapipe
(`lvp_icd.json`) for Vulkan tests without a display. Builds were warning-free.

**Result.** Vulkan Debug 142/142 (54 headless, 88 desktop) and Vulkan Release
142/142 (54 + 88); OpenGL Debug 108/108 (35 + 73) and OpenGL Release 108/108
(35 + 73). All 28 SPIR-V shaders pass `spirv-val --target-env vulkan1.2`. The
Doxygen build reports no warnings. Release packages installed to
`/tmp/easy3d-install-{vulkan,opengl}` and the installed consumer projects
configure, build and run: the Vulkan headless consumers on lavapipe with the
validation layer enabled through the environment, the Vulkan Viewer/MultiViewer
consumer on X11/NVIDIA, and both OpenGL consumers on X11. `tests/cross_backend/image_diff.py` passes with
validation enabled on lavapipe (numbers in the cross-backend section above).

Both Python-binding configurations were also built from the bundled
`3rd_party/pybind11` (`build-vulkan-python` and `build-opengl-python`, Release).
The module imports from each tree, renders a `SurfaceMesh` through `OffScreen`
to PNG at 101x77 and again after resize, and a windowed `Viewer` runs two
frames and snapshots at 181x151. The Vulkan `OffScreen` check ran headless on
lavapipe with the validation layer enabled through the environment; the
windowed Vulkan and OpenGL checks ran on X11/NVIDIA. Both binding builds are
warning-free: the `Mat(const float*)` constructors, which pybind11 cannot
convert from Python because it has no raw-pointer converter, are no longer
bound. numpy is not installed on this machine, so the bindings' numpy-array
conversion paths were not exercised.

**Resize settling.** The first Vulkan Debug run failed eleven windowed tests
that assert resize notifications (`vulkan.multiview`, `vulkan.events`,
`vulkan.pointselectionviewer`, `vulkan.crosssection`, `vulkan.corneraxes`,
`vulkan.realcamera`, `vulkan.depthmap`, `vulkan.manipulation`,
`vulkan.interactionoverlay`, `vulkan.textviewer`, `vulkan.imageviewer`), and
the OpenGL event test failed for the same reason. X11 window managers apply
`glfwSetWindowSize()` asynchronously, and hidden or unmapped windows may never
receive `ConfigureNotify`. The Vulkan frame loop polled only the framebuffer
size, so it could adopt the new physical size while `width_`/`height_` and the
`post_resize()` notification stayed at the old logical size; a later frame saw
no further change and the notification was lost. The OpenGL loop already
polled the logical size but the event test asserted the request immediately
after one frame.

`Viewer::draw_frame()` now polls both `viewer_size()` and
`framebuffer_size()`, adopts the live logical size, and notifies when either
differs, so a temporarily stale logical size is corrected on the next frame.
`Viewer::resize()` waits up to 200 ms in 10 ms `glfwWaitEventsTimeout()`
steps for the platform to report the requested logical size, which makes the
common case deterministic without blocking indefinitely. The event test
permits one window-system round trip and stops as soon as the hook reports the
requested 193x157. These are platform-settling changes: the logical/DPI
contract and framebuffer-pixel callbacks are unchanged.

**Optional-Boost normal estimation.** `algo.point_cloud_normal_estimation`
failed on both backends in trees configured without Boost Graph because the
test required `PointCloudNormals::reorient()`, which has always required that
optional dependency. The test now always validates estimation and unit-length
normals, and runs and requires reorientation only when the algo target
propagates `HAS_BOOST` as `EASY3D_TEST_HAS_BOOST` (added in
`tests/algo/CMakeLists.txt`). Without Boost the test still calls `reorient()`
and expects its documented failure, so the dependency-error path stays
covered while normal estimation itself is tested in every configuration.

**IDE test runs and validation-layer discovery.** An IDE-driven "All CTest"
run failed 42 of 149 tests with `VK_LAYER_KHRONOS_validation was requested but
is unavailable`, although the same tests passed in shell-driven trees. On this
machine the Khronos layer is installed by the SDK, not under the system loader
directories, and an IDE test runner does not source the SDK setup script, so
the layer manifest was invisible. `tests/CMakeLists.txt` now locates
`VkLayer_khronos_validation.json` at configure time, considering
`VK_LAYER_PATH`, `$VULKAN_SDK/share/vulkan/explicit_layer.d` and
`$VULKAN_SDK/Bin`, the SDK root inferred from the `glslc` executable found by
`find_package(Vulkan)`, and the platform layer directories, with
`Easy3D_VALIDATION_LAYER_DIR` as an explicit cache override.
`tests/properties.cmake` then sets `VK_LAYER_PATH` on every registered test, so
each CTest entry carries the directory regardless of the environment it
inherits. A missing layer still fails the validation tests instead of silently
disabling validation.

**All-options Debug run and the NVIDIA linked-list OIT hang.** A fresh Debug
tree with every option enabled (shared libraries, tutorials, documentation,
tests, Python bindings, CGAL, Qt, FFmpeg and Vulkan) passed 148/148 with the
Vulkan environment removed from the test process. The IDE tree registers one
additional test, `algo.point_cloud_plane_extraction`, which already passed.

The only remaining failure was `vulkan.transparency`, which drives the headless
render device on the NVIDIA GPU rather than on lavapipe. The device was lost
during the first per-pixel linked-list render, and the kernel logged
`NVRM: Xid ... CTX SWITCH TIMEOUT`, i.e. a shader that never completed. The OIT
build shader pushed a node with
`do { old_head = head[pixel]; ... } while (atomicCompSwap(...) != old_head)`.
The non-atomic head load inside the retry loop can be hoisted by the shader
compiler, so an invocation that loses the race to another fragment at the same
pixel keeps comparing against a stale value forever. Both the Vulkan
(`resources/shaders/vulkan/oit_linked_lists_build.frag`) and the OpenGL
(`resources/shaders/transparency/per_pixel_linked_lists_oit_build.frag`) build
shaders now retry with the value returned by `atomicCompSwap` instead of
reloading the head. `vulkan.transparency` passes on the NVIDIA RTX 3090 with and
without validation, still passes on lavapipe, and the 28 SPIR-V modules pass
`spirv-val --target-env vulkan1.2`. The OpenGL shader compiles with
`glslangValidator` and the OpenGL Debug suite passes 108/108.

### 2026-11-13 — Windows Tutorial 307 clipping performance: always-false matrix equality

**Symptom.** `Tutorial_307_CrossSection` reported about 6 FPS on Vulkan and about
120 FPS on OpenGL on a Windows machine (NVIDIA GeForce RTX 2080 Ti); on macOS the
Vulkan build reached only about 36 FPS. Measured directly with a hidden 1024x768
`Viewer`, `resources/data/bunny.ply` (15447 vertices, 30779 faces), 30 timed
`draw_frame()` calls per scenario in Release: 1.6 ms/frame with clipping off and
22.7 ms/frame with the clipping plane enabled, i.e. the cut itself dominated the
frame.

**Root cause.** `Mat::operator==` accumulated
`result &= epsilon_equal(m_[i], rhs[i], T(0))`, and `epsilon_equal(x, y, eps)` is
`abs(x - y) < eps`, so no pair of matrices ever compared equal - not even two
identical ones. The defect dates back to 49a65eed (2024-12-22) and was harmless
until `ClippedGeometryCache` put `model_view` and `normal_matrix` in its key, which
then missed on every frame. Each miss re-ran the CPU clip, produced a brand-new
`graphics::Geometry`, allocated a new Vulkan buffer for it because `GpuResources`
keys geometry by pointer, and uploaded it synchronously.

**Fix.** `Mat::operator==` is now the exact component-wise comparison that
`Vec<N, T>` has always used, and `operator!=` negates it. A tolerance is the wrong
tool here: a cache key must imply bit-identical output, which is what equality on
this path is for; `Vec` documents the same convention, and `vec2`/`vec3`/`vec4` and
the matrix types share these operators. The only in-library consumers of the two
matrix operators are the clip-cache key clauses, so the change is confined to that
behavior. Both `mat.h` and `vec.h` document the exact component-wise semantics
(signed zeros compare equal, a NaN component compares unequal) and guard the
comparison lines against being softened into an epsilon test again.

**Camera-independent cache key.** The remaining 22.5 ms/frame when only the camera
moved came from keying on view-space planes: the adapter converts world planes with
`transpose(inverse(cam.model_view_matrix()))`, so an orbit changed the key although
the cut did not move. `graphics::DrawCommand` now also carries
`object_clipping_planes`, filled by the scene adapter as
`transpose(manipulated_matrix()) * plane_world`, and
`internal::object_clip_planes()` returns the halfspaces that `clip_draw()` actually
tests - those, or for low-level callers that set only view-space planes, the same
planes pulled back through the affine `model_view`. `clip_draw()` and the cache
share this one derivation, and the key no longer contains `model_view`. The two
derivations describe the same halfspace: with `MV = M_cam * M_model` and
`p_view = M_cam^-T * p_world`, the pullback is `MV^T * p_view = M_model^T * p_world`,
so the camera cancels exactly. Checked numerically over 256 random combinations of
rotated/non-uniformly-scaled/translated models, cameras and planes: the normalized
planes agreed within 2.0e-6 and 4096 point-side tests produced no sign flip.

**Result.** Same probe, same machine: clipping on with a static camera 22.7 to
1.6 ms/frame, cross-section slab 17.3 to 1.5 ms/frame, and orbiting the camera 22.5
to 1.46 ms/frame.

**Why dragging the plane still lagged, and the debug build.** With the plane
dragged, the cut genuinely changes every frame, so the cache misses by design.
Measured in Release the frame then cost 21.6 ms, but the reported ~6 FPS came from a
**Debug** build of the same code, where the identical scenario measures 175 ms/frame:
135 ms of it is `clip_draw()` alone, isolated by calling it directly on the model's
geometry (30,779 triangles, 34,872 cut vertices out). The loop allocated a polygon
vector per primitive - two `std::vector<Vertex>` allocations plus growth reallocations
for every triangle, about 185,000 allocations per frame - and recomputed
`normalize(vec3(.3f, .5f, 1))` for every vertex while baking lighting. `clip_draw()`
now keeps two reused scratch buffers (`polygon`/`clipped`, swapped instead of
re-allocated), reserves its output to the input vertex count, resolves the source
vertices and primitive IDs through references hoisted out of the loop, and normalizes
the light direction once. The arithmetic is unchanged, so the cut geometry is
bit-identical.

Release drag: 21.6 to 8.81 ms/frame (~113 FPS, matching the ~120 FPS reported on
macOS), with `clip_draw()` alone at 1.97 ms. Debug drag: 175 to 61.9 ms/frame, with
`clip_draw()` alone at 36.5 ms. The remaining ~23 ms per Debug frame is the geometry
rebuild itself: a new `graphics::Geometry` per miss means a new entry in
`GpuResources`, so the clipped vertices are re-packed and a new Vulkan buffer pair is
created, uploaded and retired every frame. Reusing one buffer across rebuilds is the
next step if debug-build interaction needs to improve; it is not required for release
performance.

**Validation.** Vulkan headless (`-LE desktop`) 54/55 and OpenGL headless 36/36 in
`build-vulkan-release` and `build-opengl-release`. The single failure, `vulkan.text`
("UTF-8 codepoints, including non-BMP, were split into bytes"), reproduces with the
pre-fix binary: no `/utf-8` flag is passed to MSVC and `tests/renderer/text_test.cpp`
carries no BOM, so the `u8"Aé中😀"` literal is mis-decoded under the local ANSI
codepage. The 24 `desktop`-label Vulkan tests abort with SIGSEGV in this session and
crash identically with the pre-fix Debug binary built at 16:35 the same day, so they
are environmental rather than a regression here; the Linux records above show the
same tests green in a real desktop session. The `ClippedGeometryCache` and
`clip_draw()` changes are covered headlessly by `vulkan.clipping`, which asserts the
cut vertex counts, retained primitive IDs and images, and by
`vulkan.clippingplane`; they pass in both Debug and Release. In Debug the
CPU-bound `algo.point_cloud_normal_estimation` test exceeds its timeout, unrelated to
clipping.

**A probe abort that did not reproduce.** Mid-session, the scratch probe died inside
the first `draw_frame()` after `ClippingPlane::set_enabled(false)` had followed camera
motion, with no diagnostic and no glog file. Once the library and the probe were
rebuilt consistently, twelve sequences covering that order and its variations -
clipping untouched, camera motion only, drag then static, drag then disabled, drag
then disabled plus orbit, enable/disable without dragging, orbit before clipping, the
two-plane slab, and dragging the plane far enough that the cut empties the model -
all finished cleanly. `clip_draw()` returning zero vertices is already handled: the
upload path skips buffer creation when `count` is zero, so an empty cut draws nothing
rather than mapping a zero-size buffer. The likely cause was the probe executable and
`easy3d.dll` built at different times across the `DrawCommand` change, which grows the
struct by one `std::vector<vec4>`; the two then disagree about the object layout. That
is a hazard for any partial rebuild after this commit, not a library defect, and it is
the same class of failure recorded above for a picking executable.

### 2026-11-14 — Windows full-suite validation: per-module GLFW and a leaking pick probe

**Symptom.** A full CTest run of this branch in the IDE-owned Windows Debug tree failed
27 of 149 tests. Most fell to `90a8524e`: the `/utf-8` compile flag for `vulkan.text`, the
two MSVC-Debug algorithm steps that no timeout can await
(`algo.point_cloud_normal_estimation`, `algo.surface_mesh_remove_overlapping_faces`), the
`Transparency` registry that each image had duplicated, and `ensure_test_glfw()` for the
Vulkan tests plus the fatal `glfwInit()` in `Tutorial_202_Viewer_imgui`. Split into
per-backend standalone trees, the run then came down to six OpenGL-only failures, identical
in Debug and Release on NVIDIA hardware - `opengl.events`, `opengl.input`,
`opengl.meshpicker`, `opengl.portablepick`, `opengl.query` and `opengl.viewerloop` - while
the Vulkan tree was already green. No library regression was implicated: all six are
input-driven or read-back tests that reach into GLFW themselves.

**Root cause: a test executable links its own, uninitialized GLFW.** The vendored
`3rd_glfw` is a private static dependency of `easy3d_viewer`, so a test that compiles
`GLFW/glfw3.h` into its own image gets a second copy of the library's global state. Linux
and macOS resolve GLFW to one instance; on Windows the test's copy is never initialized and
every public call returns through `_GLFW_REQUIRE_INIT_OR_RETURN` without touching the
window. `glfwSetKeyCallback()` then hands back a null host callback, so the synthetic input
driven from it faults, and `glfwMakeContextCurrent()` silently leaves the library's context
current. This is issue #178, the same defect that `90a8524e` made fatal in
`Tutorial_202_Viewer_imgui`.

**Fix (test side only).** `ensure_test_glfw()` in `tests/viewer/test_window.h` was a
Vulkan-only helper; it now sits outside the backend guard and both builds get it, together
with the `TestWindow`/`TestHost` helpers that stayed inside. Seven tests call it once
before touching GLFW: `viewer_events_test`, `viewer_loop_test`, `input_test`,
`mesh_picker_test`, `viewer_query_test`, `offscreen_query_test` and `point_benchmark_test`.
It initializes the module-local copy, which makes those calls act on the window the library
created; the two instances register
separate window classes, so this is safe and the library's own GLFW state is untouched.

**`opengl.query` needed a different assertion, not just initialization.** It proved the
context it saw was the one the library created by comparing `glfwGetCurrentContext()`
against the window handle. GLFW keeps that in a per-module TLS slot
(`_glfwPlatformGetTls(&_glfw.contextSlot)`), so across images the two values can never
agree and the assertion was not makeable from the test. It now establishes the same
property from inside the GL state machine: the test makes its own window current, plants a
context-local marker (a buffer bound to `GL_PIXEL_PACK_BUFFER`), runs the query and checks
that the marker is still bound. Passing means the query returned to this context, without
asserting anything about another module's bookkeeping.

**`opengl.portablepick`: the probe leaked, not the picking.** The failure looked like a
rendering defect. `exercise()` deliberately makes the surrounding GL state hostile -
`glViewport(3, 4, 31, 27)`, `glDepthFunc(GL_GREATER)` and
`glColorMask(GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE)` - and asserts that a pick did not
overwrite it, which `opengl::QueryState` guarantees by restoring the *caller's* viewport,
depth function and colour mask. That restoration is correct host behaviour and is the
point of the assertion; it also means the caller owns that state, and the probe only gave
back the copy buffer, the texture and the active unit. From then on the process drew with
the red and blue channels write-masked off, the next Viewer iteration inherited the mask
through the shared context, and every later snapshot came out with a green background and
black impostor spheres. The state-leak assertion had passed all along - precisely because
nothing was cleaned up - so the diagnostic pointed at the renderer while the bug was in the
test. The probe now saves and restores the three states it perturbs.

A second lesson from the same phase: a masked channel keeps whatever memory the allocator
handed back, so the frozen snapshots could look correct whenever they recycled the
previous iteration's image. Only the textured sphere, which the test deliberately moves to
another pixel region, exposed it. Confirming that meant decoding the PNGs and comparing
histograms and bounding boxes against the analytic silhouette rather than eyeballing them.

**Header-only `Transparency` is not reachable under the one-file constraint.** The
per-camera registry must be one object for the whole process. A function-local static in an
inline function is duplicated per image, and a C++17 `inline static` data member does not
help either: MSVC folds those COMDATs within one image only, so the viewer would still
register in the `easy3d_renderer` copy while a host translation unit looks up its private
one - the always-empty lookup that produced the original failure. Sharing the map needs the
library's export macro, i.e. an edit outside `transparency.h`, so
`renderers()`/`set_frame_renderer()`/`render_frame()` stay in `transparency.cpp` as
`90a8524e` committed them.

**Two more places where the same boundary made a check blind.** `offscreen_query_test`
asserted that offscreen queries leave the caller's context current by comparing
`glfwGetCurrentContext()` before and after - per module, so on Windows it compared one empty
slot against itself. It now plants a context-local buffer binding around the calls, the same
substitution as `opengl.query`, and passes in Debug and Release on both backends.

`point_benchmark_test` asks for uncapped presentation, and there the boundary is more than a
matter of reading state: `glfwSwapInterval` resolves the context through the *requesting*
module's TLS slot (`context.c`: `window = _glfwPlatformGetTls(&_glfw.contextSlot)`, then
`GLFW_NO_CURRENT_CONTEXT` when it is empty), and that slot is only ever written by
`window->context.makeCurrent`, a function compiled into the module that created the window.
So even after `ensure_test_glfw()`, the call from a test executable on Windows reports
"Cannot set swap interval without a current OpenGL or OpenGL ES context" and does nothing,
while the context really is current at the driver level. The benchmark therefore ran
vsync-locked on Windows and render-bound everywhere else. It now applies
`wglSwapIntervalEXT` to the current context on Windows and keeps `glfwSwapInterval(0)`
elsewhere, where one GLFW instance serves the whole process. Measured on the same fountain
workload at 1280x720 with 4x MSAA: 604 frames in 10 s (16.57 ms/frame) against 10433 frames
(0.959 ms/frame) uncapped, so the Windows OpenGL timings recorded before this change were
display-bound and are not comparable with the Linux or Vulkan numbers.

**A display-size dependency found in the re-run.** `viewer.pointbenchmark` requires a
1600x917 logical window and asserts it. On a 1600x900 desktop the window manager returns
1600x881 and the test fails with "logical window size differs from the requested size"
identically on both backends, so it is a machine setting rather than a backend difference.
It is the only test in the suite that needs a window near full-screen height; the next
largest is 241x181.

**Validation.** With those two changes, the four local configurations are green apart from
the window-size case above: `build-vulkan-release` 142/143 in Release (172.2 s) and 142/143
in Debug (347.3 s), `build-opengl-release` 108/109 in Release (91.3 s) and 108/109 in Debug
(230.3 s), with `viewer.pointbenchmark` the single failure in each and every other test
passing; the same trees recorded 143/143 and 109/109 earlier the same day, while the desktop
was still tall enough for its window. Every test registered through `tests/CMakeLists.txt`
gets `--validation`, which in these tests enables validation and synchronization validation
together, and the graphics tests assert zero validation errors. The fixes touch nine files,
all under `tests/`: `test_window.h`, `viewer_events_test.cpp`, `viewer_loop_test.cpp`,
`input_test.cpp`, `mesh_picker_test.cpp`, `viewer_query_test.cpp`, `offscreen_query_test.cpp`,
`portable_pick_test.cpp` and `point_benchmark_test.cpp`. No library source is involved, and
`opengl::QueryState` keeps its restore-the-caller's-state contract: the host is meant to hand
that state back, which is exactly what the probe had failed to account for.

### 2026-11-14 — `Graph` gains deletion and garbage collection; reorientation drops Boost

**Why this was in scope.** `Graph::delete_vertex()`, `Graph::delete_edge()` and
`Graph::collect_garbage()` were `/// todo: implement this function` stubs that only logged a
request to contact the author, so the class could be built, traversed and saved but never
edited. The one library user that needs editing, `PointCloudNormals::reorient()`, therefore
went outside it: it built a `boost::adjacency_list`, ran `boost::prim_minimum_spanning_tree()`
once per connected component, and was compiled only when `find_package(Boost COMPONENTS graph)`
succeeded (`HAS_BOOST`). That made a core algorithm depend on an optional third-party library
and, in an unoptimized MSVC build, it was slow enough that `algo.point_cloud_normal_estimation`
ran past half an hour against its 180 s timeout - which is why the test files carried
`EASY3D_TEST_SKIP_REORIENT` and `EASY3D_TEST_HAS_BOOST` gates.

**`Graph` (changes stay in `graph.h`/`graph.cpp`).**
- `delete_edge()` removes the edge from the adjacency lists of both endpoints before marking it.
  The circulators iterate over those lists and, unlike the mesh halfedges, do not skip deleted
  elements, so an edge left in a list would keep reaching callers after it was deleted.
- `delete_vertex()` deletes the incident edges and then marks the vertex. It copies the adjacency
  list first, because `delete_edge()` erases from exactly that list.
- `collect_garbage()` compacts towards the beginning with the two-pointer swap OpenMesh uses. A
  swap moves one live element back over one deleted one, so each index is transposed at most
  once and the mapping carried in the temporary `v:garbage-collection`/`e:garbage-collection`
  properties ends up holding, for every live element, the handle it gets in the compacted graph.
  The connectivity is then remapped with those two maps - the endpoints of the edges through the
  vertex map, the adjacency lists through the edge map - the arrays are resized and
  `shrink_to_fit()`, and the counters and the garbage flag are reset. All handles are
  invalidated, which the header now states.
- `add_edge()` rejects invalid or deleted endpoints and self-loops instead of asserting. In a
  Release build the `assert(start != end)` was gone and a self-loop corrupted the circulators and
  `find_edge()`, both of which assume an edge's two endpoints differ; a duplicate edge still
  returns the existing one.
- `find_edge()` returns an invalid edge for an invalid vertex rather than asserting.
- `property_stats()` printed the model properties twice.
- `EdgeAroundVertexCirculator::operator--` and `VertexAroundVertexCirculator::operator--` did not
  wrap: decrementing at the first element moved one past `begin()`, undefined behaviour, instead
  of stepping to the last element the way `++` does at the end.

**`GraphMinimumSpanningTree` (`easy3d/algo`).** Lazy Prim over `Graph` with a binary heap: no
decrease-key, `O((V + E) log V)`, and the cheapest edge reaching each vertex is recorded when it
is relaxed. It takes one root per connected component and returns the forest as a predecessor
array (`-1` for a root and for a vertex no root reaches), which is what a consumer such as
normal reorientation needs and avoids re-deriving the components. Ties are broken by vertex index,
so the tree depends on the weights and not on the relaxation order; a root is never given a
predecessor, so the forest keeps one tree per root even under negative weights. It refuses a null
graph, fewer weights than edges, a non-finite weight (a NaN would silently drop the edges carrying
it) and roots that are invalid, out of range or deleted.

**`PointCloudNormals::reorient()`** now builds that graph with `Graph` and orients it with the new
module. The algorithm is unchanged: the Riemannian weight `1 - |n1 . n2|`, the highest point of
each component roots its tree with its normal forced towards `+Z`, propagation stops being trusted
across an edge whose normals differ by more than `angle_max = PI/2`, and a point whose k nearest
neighbours could not be returned keeps the orientation `estimate()` gave it. Boost is gone from
every CMake file of the project, and with it the `HAS_BOOST` propagation into the tests:
reorientation is now compiled and checked in every configuration, and
`algo.point_cloud_plane_extraction` is registered everywhere instead of only where Boost was found.

**The second MSVC-Debug skip, `algo.surface_mesh_remove_overlapping_faces`.** It ran on
`data/house/house.obj`, and the skip it forced had recorded the figures: 0.17 s optimized against
over fifteen minutes unoptimized for the 11 262 triangles `OverlappingFaces` puts through CGAL's
box intersection and exact predicates - more than any test timeout allows. The test now builds six
triangles: a duplicate
pair (the same three positions twice, each face with its own vertices, so `do_overlap()` reports it
as geometrically identical) and a folding pair (coplanar, one shared edge, both apexes on the same
side of it) far away from each other, plus two faces nothing overlaps with. It asserts the
classification (one duplicate pair, one folding pair), that exactly one face per pair is removed,
that the four faces that must survive do, and that a second detection pass finds nothing. The
previous version only required that at least one face was removed on the shipped model and never
checked how many, which faces were left, or whether an overlap remained. Note while writing the
fixture: `OverlappingFaces::remove()` takes `delete_folding_faces` but never reads it, so folding
faces are removed whatever the caller asks for; the `f:deleted` array it uses as an
"already processed" guard is the mesh's own deleted-face marks, which `delete_face()` sets, so that
part behaves as intended. Left as recorded work, not changed by this commit.

**Validation (2026-11-14, Windows/MSVC).** `build-vulkan-release` 144/144 in Release (202.9 s) and
144/144 in Debug (426.3 s), `build-opengl-release` 110/110 in Release (109.6 s) and 110/110 in
Debug (302.4 s) - one case more than the 2026-11-14 Windows record in each tree, the new
`algo.graph_minimum_spanning_tree`. Measured without other load: `core.graph` 0.05 s Debug and
0.04 s Release, `algo.graph_minimum_spanning_tree` 0.05 s and 0.02 s,
`algo.point_cloud_normal_estimation` 55.1 s and 3.2 s inside its 180 s timeout, and
`algo.point_cloud_plane_extraction` 2.0 s and 0.28 s with the Boost condition dropped from its
registration. The
CGAL tree `build-vulkan-cgal` is green for every test this change touches in both configurations:
`algo.surface_mesh_remove_overlapping_faces` in 0.45 s Debug and 0.47 s Release against the
fifteen-minute run it replaces, all six `algo.point_cloud_*` cases, `core.graph` and the new MST
test; its remaining tests were not re-run. `viewer.pointbenchmark` passed in all four suites here,
which is a property of the desktop as much as of the build: it needs a 1600x917 logical window and
fails the size assertion on a shorter display. One intermediate Release run reported
`vulkan.tutorial601` as `BAD_COMMAND` because the test binary was still being replaced when the
suite reached it; it passed standalone and in the clean full run recorded above.

GitHub Actions validated the same commit the same day: run 12 of the `Test Easy3D` workflow, head SHA `4e3292f7`,
completed success at 2026-11-14T12:11:54Z across all six matrix jobs (Ubuntu, Windows and macOS, each with both
backends). Ubuntu and macOS now run `algo.point_cloud_normal_estimation` and `algo.point_cloud_plane_extraction` with
the Boost condition gone, and the two MSVC Debug skips no longer exist to hide anything. Files:
`easy3d/core/graph.{h,cpp}`, `easy3d/algo/graph_minimum_spanning_tree.{h,cpp}`,
`easy3d/algo/point_cloud_normals.cpp`, `easy3d/algo/CMakeLists.txt`,
`tests/core/graph_test.cpp`, `tests/algo/graph_minimum_spanning_tree_test.cpp`,
`tests/algo/{CMakeLists.txt,point_cloud_algorithms_test.cpp,surface_mesh_algorithms_test.cpp}`,
`tests/viewer/{CMakeLists.txt,cloud_tutorials_test.cpp}`, `tests/README.md`.

### 2026-11-14 — CI coverage: the workflow runs what the runner can run

Run 12 of the `Test Easy3D` workflow (`43591618065`, head `4e3292f7`) finished success at 12:11:54Z with all six matrix
jobs green - Ubuntu, Windows and macOS, each once with Vulkan and once with OpenGL. With that baseline, every exclusion in
`.github/workflows/tests.yml` was re-read against what the runners actually provide rather than against the comment that
introduced it, and only one of the three standing claims survived.

**No Vulkan device on the hosted Windows image: true.** The `windows-2022` image specification lists no Vulkan runtime, no
Mesa and no GPU or display adapter (only the Visual Studio `Graphics` components), and the LunarG SDK installer the job runs
brings loader, headers, glslang, SPIR-V tools and the validation layers - not a device driver. `VK_DRIVER_FILES` appears in the
workflow only for Linux (`lvp_icd*.json`, lavapipe) and macOS (`MoltenVK_icd.json`), so the Windows Vulkan job cannot render
anything and keeps `vulkan.*`, `viewer.offscreen` and the desktop label excluded. That is now visible rather than asserted: the
job runs `"$VULKAN_SDK/Bin/vulkaninfo.exe" --summary` as a non-blocking step, so an image that ever gains an ICD says so in the
log.

**Hosted runners cannot create desktop OpenGL contexts: only true of Windows.** The sentence covered both non-Linux platforms,
yet the adjacent macOS job runs windowed tests labelled `desktop` through MoltenVK and passes - the Cocoa side of the runner is
fine, and it is the GL driver that was assumed missing. The macOS OpenGL job now runs the full `-L desktop` suite
non-blocking; once the log shows it green, `continue-on-error` comes off and the step merges into the real one. Windows gets the
same measurement with one bounded case (`-R '^viewer\.offscreen$'`, a 120 s CTest timeout), so the answer costs a couple of
minutes instead of a suite and a hang cannot stall the job. Run 13 measured the macOS half, and the answer went the other way:
see the next entry.

**`algo.point_cloud_normal_estimation` taking twelve to eighteen minutes: obsolete.** That figure belonged to the reference it
used to run - Boost's graph over the kdtree - and not to the platform. Locally on 2026-11-14 the case measured 3.2 s in Release
and 55.1 s in Debug against its 180 s timeout, so it is back in the macOS Vulkan and Windows Vulkan suites. The only remaining
macOS exclusion was `vulkan.transparency`, on the inherited note that MoltenVK hangs on it; that half of the note had never been
measured on a runner, and the run 14 entry below re-measures it. Linux needed nothing: its two ctest invocations partition the
suite by the `desktop` label, so nothing is skipped there.

**The installed package is now exercised on all three systems.** `cmake --install` plus configuring and building
`tests/viewer/installed` against the tree used to run only on Linux; Windows and macOS now install and build the consumers too,
which is what catches export regressions (no `easy3d::vulkan` target, no retired `easy3d/graphics` headers, correct
`Easy3D_RESOURCE_DIR`). Running them stays where a device exists: unchanged on Linux, and added for the macOS Vulkan job, whose
consumers get MoltenVK and find the libraries through the absolute `CMAKE_INSTALL_RPATH` recorded at configure time. Windows
builds without running, for the reason above.

**The Windows consumers were verified locally first: 10/10.** `installed_vulkan_consumer`, `installed_offscreen_consumer` and
`installed_viewer_consumer` ran against a real ICD on an RTX 2080 Ti - Vulkan 3/3 in Release and 3/3 in Debug, OpenGL 2/2 in
each, since a Vulkan build is the only one that registers the Vulkan consumer. The trees were `build-installed-{vulkan,opengl}`
and `build-installed-{vulkan,opengl}-dbg`, configured with `-DCMAKE_INSTALL_PREFIX=<repo>/build-installed-*/pkg`, shared libs
on, CGAL and FFMPEG off, Qt 6.11 and wx 3.3 found under `D:\dev`; installed with `cmake --install --config Release|Debug`; the
consumers configured with `-DEasy3D_DIR=<pkg>/lib/CMake -DCMAKE_DISABLE_FIND_PACKAGE_Vulkan=TRUE`, built with the VS generator
and run with `pkg/bin` on `PATH`. Each reported `Found components (shared libraries): viewer;renderer;gui`, rendered and wrote
`installed_output.png`; OpenGL Debug's viewer printed the benign GLSL "recompiled based on GL state" performance notice.
That run also surfaced a packaging fact: `Easy3D_INSTALL_LIB_DIR` and its siblings are non-`FORCE` cache variables holding
absolute paths under `CMAKE_INSTALL_PREFIX` (`CMakeLists.txt:77-81`), so `cmake --install <tree> --prefix <other>` cannot move
an install - it tried to create `C:\Program Files\Easy3D\2.6.1/resources/fonts` and failed. A relocated package needs those
variables set at configure time, which is exactly what the CI job does with its own `${{ github.workspace }}/install` prefix.

Two coverage gaps were left open deliberately. CI builds Release only, while local validation now runs Debug as well; adding
Debug legs is a matter of build minutes, not of what the runners can do. And the Windows jobs still cannot render at all until
the image ships a driver - a software ICD would need a third-party Windows Mesa build, and even then only offscreen work would
run, since lavapipe has no Windows presentation backend.

### 2026-11-14 — run 13: the two probes answered, and the new steps found two workflow bugs

**The run.** CI run 13 (`43596232789`, head `917abf00`) was the first execution of the wider workflow. Four of six jobs
passed; the two that did not were the entry's own probes and new steps giving an answer, plus one failure that turned out to
belong to the runner rather than to Easy3D.

**Hosted macOS has no desktop OpenGL, after all.** The macOS desktop-GL probe reported `0% tests passed, 74 tests failed out
of 74`, every failure at context creation: `GLFW Error 65543 The requested client API version is not available: NSGL: Failed to
find a suitable pixel format` followed by `could not create an OpenGL 3.2 context!`. So the sentence the probe was written to
question was correct, and the probe is gone: the macOS OpenGL job keeps its `-LE desktop` partition and the claim in the step
comment now points at a logged measurement instead of an assumption. The Windows bounded probe is still in place, since its
answer was not in the log excerpt the failure came with.

**The Windows Vulkan device probe never measured anything.** It ran as `"$VULKAN_SDK/Bin/vulkaninfo.exe" --summary` under
`shell: bash -l {0}`, and `$VULKAN_SDK` is `C:\VulkanSDK\1.4.363.1`: Git Bash passes that mixed-separator string through
literally and exec fails with `No such file or directory`, exit 127. The step now converts the root with `cygpath -u`, prints
the summary, and lists the ICD manifests in the SDK and in `C:/Windows/System32/vulkan/icd.d`, with a 2-minute ceiling so a
loader that hangs on a missing driver cannot stall the job. Note what this means for the claim it was meant to support: the
"no Vulkan ICD on the hosted Windows image" statement still rests on the image specification and the SDK's contents, not on
`vulkaninfo`, which has never actually run there.

**Windows OpenGL failed in the step this audit added, for a reason that predates it.** `cmake --install build-vulkan --config
Release` ended with `Error copying file ".../lib/cmake/Easy3D-2.6.1-targets.cmake" to "C:/Program Files/Easy3D/2.6.1/..."`:
of the four configure steps, only the Windows OpenGL one passed no `-DCMAKE_INSTALL_PREFIX`, so the install went to the default
`C:\Program Files` and the runner's permissions refused it. The same failure mode had already been seen locally (the
non-`FORCE` `Easy3D_INSTALL_*` variables recorded above), and the fix is one line - that configure now sets the same
`${{ github.workspace }}/install` prefix as the other three.

**`vulkan.input` failed on the runner, not in the code.** The macOS Vulkan job finished at 148/149, the sole failure being
`vulkan.input` with `GLFW error 65545: Cocoa: Failed to retrieve string from pasteboard` and then
`FAIL: clipboard camera roundtrip failed`. The head commit that run tested changed only `.github/workflows/tests.yml`,
`.gitignore`, `ToDo.md` and `docs/vulkan.md` - no viewer, no test - so the roundtrip cannot have regressed between the green
run 12 and this one. The check needs an OS service: `Viewer` copies the camera with `glfwSetClipboardString` and pastes with
`glfwGetClipboardString` (`easy3d/viewer/viewer.cpp:999,1003`), and on that runner the pasteboard read returned nothing for
Easy3D to paste. The test now echoes a sentinel through the same two calls first: where the clipboard answers, the roundtrip
and the invalid-clipboard check stay required; where it does not, the test prints why and continues. Both executables were
rebuilt and run on Windows afterwards and still exercised the roundtrip - neither printed the skip notice - so the guard
loosens nothing that was measurable.

**What run 13 proved about the widened coverage.** `algo.point_cloud_normal_estimation` ran inside its 180 s on both the
Windows and the macOS Vulkan jobs - it was the re-added case, and the only failure in either of those suites was the clipboard
test - so the two-minute local Release measurement does transfer to hosted runners. `Run installed-package consumers (macOS)`
passed, making the three consumers a CI-checked thing rather than only a locally checked one. Both remain to be re-confirmed on
the next run, which also carries the install-prefix fix.

### 2026-11-14 — point paths remeasured on Windows hardware: the native-vs-fallback discrepancy resolves

**The question left open.** The 2026-11-09 record had the portable expanded-point fallback at
65-70 ms/frame against about 10 ms/frame for the native path, and a later macOS profile reported
roughly 120 FPS for both. Both figures stayed in this document because neither run verified which
path the device actually took while rendering, so no conclusion about relative throughput was
allowed (`docs/vulkan-migration-assessment.md` remaining-work item 4 asked for exactly that: the
matched workload, verified path selection, stable timing).

**Environment.** Windows, NVIDIA GeForce RTX 2080 Ti, display at 60 Hz, `build-vulkan-release`
Release, `easy3d_point_benchmark_test.exe` run directly with no validation arguments, fountain
point cloud (479 187 points at 5 px), 1600x917 logical and framebuffer (`dpi 1`), 4x MSAA.

| run | native | expanded | ID-pass coverage |
| --- | --- | --- | --- |
| plain A | - | 2129 frames / 10.00 s = 212.9 FPS | 176 556 px |
| plain B | 2184 / 10.0007 s = 218.4 FPS | 2085 / 10.0005 s = 208.5 FPS | 176 556 px both |
| profiled | 2231 / 10.0036 s = 223.0 FPS | 2108 / 10.0057 s = 210.7 FPS | 176 556 px both |

`EASY3D_VULKAN_PROFILE=1` settles the path question the earlier records could not: the native line
ends `largePoints=enabled` and the fallback line `largePoints=disabled`, on
`device=NVIDIA GeForce RTX 2080 Ti`. Both are far above the 60 Hz refresh rate, so presentation is
not clamping the numbers - the backend takes `VK_PRESENT_MODE_MAILBOX_KHR` when the platform offers
it ([render_device.cpp:2538](../easy3d/renderer/backends/vulkan/render_device.cpp)), which is the
condition the macOS figures were gathered under and could not be confirmed there.

**Where the time goes.** Native: 2241 submissions, 2626.1 ms `execute()` wall, of which 2414.0 ms
was fence waiting, with 85.0 ms command recording and 101.8 ms `vkQueueSubmit()` on the CPU.
Expanded: 2118 submissions, 2831.5 ms wall, 2614.1 ms fence, 87.8 ms record, 102.7 ms submit. CPU
work per path is therefore within 3% of itself and about 7% of the wall time; the whole difference
between the paths is fence time, i.e. GPU execution: about 8% more per frame at identical rasterized
coverage, not 6.5x. The expanded path's own cost sits in setup - staging create 72.5 ms against
1.96 ms native, because a point becomes four vertices and two triangles - charged once across the
six allocations that the whole 2108-frame run reports, which is what "staging uploads do not recur
in the timed loop" means in numbers.

**What is now established and what is not.** Current code costs roughly 5-8% of frame time to take
the portable path on this GPU at this resolution, and the fallback is the right default where
`largePoints` or the point-size range is unavailable. The 2026-11-09 65-70 ms reading is not
reproducible here and its cause remains unidentified; the two changes that would explain a
per-frame cost disappearing are the `DrawBufferCache` extraction (buffer growth, allocation,
descriptor updates and synchronous transfers) and the always-false matrix-equality clipping fix
recorded on 2026-11-13, both of which remove repeated work - a hypothesis this run does not test,
since checking it means building the 2026-11-09 revision. The machine and framebuffer also differ
from the macOS record (3200x1834 on Apple hardware). The earlier figure stays in this document as
what was measured on that date, with the note below it that the current code does not reproduce it.

### 2026-11-14 — `remove_overlapping_faces()` loses its unused knob; `buffer_stats()` is settled as unimplementable

**`delete_folding_faces` removed, not implemented.** `OverlappingFaces::remove()` declared the
parameter and never read it: folding pairs were deleted in an unconditional loop
([overlapping_faces.cpp:216](../easy3d/algo_ext/overlapping_faces.cpp)), so the argument documented
a choice the code did not offer. The semantics question resolves in favor of deletion - a folding
pair is two coplanar triangles sharing an edge and partially overlapping, which is precisely what
the caller asked to remove - so the parameter is gone from both
`OverlappingFaces::remove()` and `Surfacer::remove_overlapping_faces()`, leaving
`(mesh, dist_threshold = 1e-6)`.

The removal is a signature change in the middle of the parameter list, which is where silent
rebinding lives: a caller that still writes `remove_overlapping_faces(mesh, true)` now passes
`true` as the distance threshold, converts to `1.0`, and compiles. Both existing call sites were
updated in the same change (`applications/Mapple/main_window.cpp:1406` and
`tests/algo/surface_mesh_algorithms_test.cpp:663`), and a repo-wide search found no others - no
Python binding, tutorial, or documentation references the argument.
`algo.surface_mesh_remove_overlapping_faces` passes in 0.52 s in `build-vulkan-cgal` Release with
the same duplicate and folding counts removed as before, so the behavior change is exactly the
disappearance of a no-op.

**`Drawable::buffer_stats()` under Vulkan is not implementable as the open item asked.** The item
offered two options; the code rules out both. A Vulkan drawable holds no buffers: the backend's
`drawable.h` exposes only `DrawableRenderer` with an opaque `Impl`, allocation sizes are consumed
where `VkBufferCreateInfo::size` is set (`render_device.cpp:499-513`) and are not kept per drawable,
and the count is not even one - a point drawable binds two vertex buffers
(`render_device.cpp:3466-3471`) while the picking pass reuses the same geometry through other
descriptor sets. Option 1 would therefore add a device-wide accounting API and a widened
backend-neutral interface whose only consumer is a diagnostic print, and the number it prints would
describe the cache policy, not the drawable. Option 2 would print something false: today's
`buffer_stats()` multiplies CPU element counts by `sizeof` (`easy3d/renderer/drawable.cpp:109`), and
on the expanded-point path the GPU holds four vertices plus indices per point, so a Drawable-side
total understates exactly the case the fallback exists for - the same class of hazard as the legacy
positional `Viewer` constructor, an interface that compiles and reports a confident wrong number.
The OpenGL side is not more truthful either: it is the same formula, so both backends already agree
on the geometry bytes they can see, and nothing reachable is missing. The item is closed as
IMPOSSIBLE with that reasoning in `ToDo.md`; if a genuine memory report is ever wanted, build it as
a device-level diagnostic (`VulkanDevice` totals, `GL_BUFFER_SIZE` on OpenGL), not a per-drawable
statistic.

### 2026-11-14 — run 14 closes both failures, and the three open measurements are made readable

**The run.** CI run 14 (`43602568326`, head `25d3c604`) completed `success` with all six matrix jobs
green, so each of run 13's two failures is closed by its own fix rather than by the absence of a
repeat: `OPENGL (windows-2022)` got past the install step that had been refused by aiming at
`C:\Program Files`, and `VULKAN (macos-15)` finished the suite that had ended 148/149 on the
pasteboard. Two other run-13 claims were re-checked in the same job list rather than assumed: the
Windows Vulkan `Test non-graphics suite` step carries no `continue-on-error`, so its `success`
re-confirms that `algo.point_cloud_normal_estimation` holds inside its 180 s on a hosted Windows
runner without anyone opening a log, and `Report Vulkan devices (Windows)` completed instead of
exiting 127, which tells us the `cygpath` fix let `vulkaninfo` run - not yet what it printed.

**What a green step can and cannot mean.** The probe answers were the remaining business, and run 14
showed why they were unreadable: Actions job logs are 403 without a token, the public check-run
annotations only carry `Process completed with exit code N` for a failing step, and a
`continue-on-error` step reports conclusion `success` whether its command passed or failed - run 14's
`Probe desktop OpenGL contexts (Windows)` is exactly such a step, and the word tells nothing. So each
measurement step now states its own verdict as a workflow-command annotation, which appears in the
public annotation list and in the job and PR UI: `::notice::` names the exclusion the workflow should
drop, `::warning::` names the one that stays. All three bash blocks parse with `bash -n`, the file is
valid YAML at 33 steps, and the device extraction was tested offline against a captured summary both
with a device and without one:

- Windows desktop OpenGL: the bounded `viewer.offscreen` probe prints its verdict around the existing
  `ctest` call.
- Windows Vulkan devices: `vulkaninfo --summary` is teed to `$RUNNER_TEMP/vulkaninfo-summary.txt`, the
  `deviceName` fields are pulled out with `sed -n 's/.*deviceName *= *//p' | paste -sd, -`, and the
  annotation lists them or reports that the runner exposes none. The ICD manifest listing stays in the
  log for whoever can read it.
- macOS linked-list OIT: a new non-blocking step, described next.

**`vulkan.transparency` on MoltenVK: inherited claim, locally re-measured.** The macOS exclusion
comment had recorded that MoltenVK "hangs" this test - a note that arrived with the archived
workflow and was never measured on a runner. Locally on 2026-11-14 the test passes in well under a
second, repeatedly, with `--validation` (0.3 s running the binary, 0.8 s through CTest): the device
takes MoltenVK `driverInfo = 1.4.2` through loader 1.4.363 with `VK_LAYER_KHRONOS_validation`
1.4.363, the same loader-and-layer generation the CI job installs from LunarG SDK 1.4.363.1. A hang
was not reproduced here, so the sentence is no longer a reason for the exclusion; what is still open
is whether the SDK's own MoltenVK build behaves the same, and that is the environment the inherited
note described, so the workflow now asks it directly with `ctest -R '^vulkan\.transparency$'` under
`continue-on-error` and a 5-minute ceiling (the test's own CTest property is 120 s, and the ceiling
only keeps a hung loader from holding the job). Until that annotation says the test passed, the `-E`
stays; when it does, the `-E` and the probe are both deleted. The 2026-11-14 audit entry above, which
asserted the hang, now points here instead.

**The clipboard probe clobbered the developer's pasteboard.** `clipboard_usable()` asserts a
roundtrip of its own sentinel, so it writes and reads the system clipboard; `ClipboardRestore` puts
back what it found. In the first version of the guard the probe ran before the guard was
constructed, so on a runner whose pasteboard works the restore captured the sentinel and then pasted
the sentinel back - the user's clipboard ends the test holding `__easy3d_clipboard_probe__` instead
of what they copied. The scope now opens with the guard and the probe runs inside it. Verified on
macOS, where the roundtrip is measurable: `pbcopy` of a distinctive string, `vulkan.input` passes in
2.15 s (Debug, validation on, printing no skip notice, so the assertions really ran), and `pbpaste`
afterwards returns the original string.

**A wrong run id in the previous entry.** Run 13 was cited there as `43612147450`, which returns 404.
The API maps `run_number` 13 to `43596232789` (head `917abf00`, conclusion `failure`, four of six
jobs green), and that is the number the entry carries now.

### 2026-11-14 — local macOS validation: the suite, the parallelism ceiling, and what a staged install cannot do

**Why re-run locally.** Windows hardware and Linux have current local full-suite records; the newest
macOS one in this file is 2026-11-06, at 127 MoltenVK plus 91 OpenGL tests, and the suite is 150 now -
after the coordinate unification, the `Camera` rename, the `create_vulkan_device()` parameter
reordering and the three CI fixes. The `build-opengl*` and `build-vulkan-*` trees left in the repo have
no `CMakeCache.txt`, so configuring them again would be a rebuild rather than a validation; what
existed and was current was the Debug Vulkan tree (`cmake-build-debug`: Vulkan, shared libraries,
tutorials, tests, Python bindings, CGAL, Qt and FFmpeg all ON), and no source file is newer than the
dylibs it produced.

**Serial full suite: 150 tests, one intermittent failure.** Run A: 149/150 in 244.1 s (the `desktop`
label alone accounts for 189.75 sec*proc over 89 tests), the single failure `vulkan.crosssection`
reporting `cross-section fixture produced no scene pick`. Run B, same tree, nothing changed in
between: 150/150 in 212.1 s. In isolation it is rare rather than absent: of 40 single-test runs, one
failed - so the in-suite context (1 of the 2 serial full-suite runs) raises the rate without being
the trigger. The failure is intermittent (Debug with validation and
synchronization validation on), and has never appeared in the CI macOS job (Release). `check_planes()`
is reached from four places, and the log does not say which one reported it: the first
(`cross_section_test.cpp:117`)
shares its statement with `hits(initial)>100`, so on that path the capture was demonstrably covered;
the others follow a `KEY_X` slab toggle, a drag-rotate/translate, or a resize to 460x320, where a
blank or shrunken capture is itself a plausible cause. Which of the four it was is now in the report.

**What the failure could be, and the number that tells them apart.** `Viewer::pick()` has three quiet
exits: `window_pixel()` can reject the logical-to-framebuffer mapping
(`easy3d/viewer/viewer.cpp:1602`), `VulkanDevice::sample_pixel()` returns an empty `ScenePixel` when
`prepare()` yields no draws at all (`easy3d/renderer/backends/vulkan/render_device.cpp:5197`), and a
`depth >= 1` sample is also empty (`viewer.cpp:1618`). None of them prints anything, and the failing
window in the log is 60 lines of nothing else: the usage banner, the long-documented MoltenVK
integer-attachment-blending validation message, and the `FAIL:` line - no device lost, no allocation
failure. The test therefore now measures the distinction instead of asserting the symptom:
`tests/viewer/cross_section_test.cpp` prints coverage, both coordinate systems and one direct pick on
the covered texel nearest the center. No real failure had been seen with it in place when this was
written - the one that occurred while re-measuring the rate came from a `ctest` invoked through a
`tail -8`, which discarded the message - so the shape below comes from a healthy capture with the
branch forced temporarily, then reverted:

```
cross-section fixture produced no scene pick: 95728 of 403200 texels covered, window 360x280 against
framebuffer 720x560, capture 720x560, nearest covered texel (360,280) maps to logical (180,140),
where pick() returned a surface
```

The point is the reading, not the numbers. A framebuffer that disagrees with the capture implicates
the mapping; equal sizes with `nothing`
implicates the picking pass drawing no commands or clearing to the far plane; and `a surface` on the
single probe while the scan found none means the scan never sampled the texel the probe names. The
cause is still unidentified; what changed is that the next occurrence arrives with the evidence
attached, and a recurrence is worth reading in full.

**`-j4` is not a valid way to run this suite on this machine.** The first attempt was a parallel full
suite, and 46 of 150 failed: 32 of them `desktop`-labelled windowed tests, with CTest's whole symptom
vocabulary (`Bus error`, `SEGFAULT`, `Subprocess aborted`, `***Timeout`) and one test that never
started at all (`algo.graph_minimum_spanning_tree`, `***Not Run`). Nothing in the tree had changed,
the disk had 66 GiB free and the descriptor limit is 1048575, so the only difference from the passing
runs is concurrency itself: four Debug processes each holding a MoltenVK device with validation *and*
synchronization validation on a 24 GB host, all of them writing through the one shared test working
directory (`tests/properties.cmake:5`). Which of those actually produces the crashes was not
isolated; what survives is the measurement. `-L desktop -j2` gives 89/89 in 161.9 s - which is also
the `-j2` the 2026-11-05/06 records above were gathered at. A parallel count on this host says about
the host, not about the code, and local validation here is serial or `-j2`.

**The installed package is usable only at the prefix it was configured with, and the mechanism is now
named.** The three consumers had never been run from a local macOS install (Windows and Linux did; the
CI macOS job runs all three). This tree's configured prefix is `/usr/local/Cellar/easy3d/2.6.1`, which
is root-owned and does not exist, and the packaging fact recorded earlier still holds:
`cmake --install <tree> --prefix <other>` cannot relocate it because the install directories are
absolute cache variables by the time the install rules run. `DESTDIR=` staging does produce a complete
tree, and `find_package` then refuses it: the generated `Easy3DTargets.cmake` carries
`set(_IMPORT_PREFIX "/usr/local/Cellar/easy3d/2.6.1")` - a hardcoded prefix instead of the usual
`get_filename_component` chain - plus absolute `INTERFACE_INCLUDE_DIRECTORIES`, an absolute
`Easy3D_RESOURCE_DIR` and an absolute `IMPORTED_LOCATION_DEBUG` per library, so it looks for
`/usr/local/Cellar/easy3d/2.6.1/lib/libeasy3d_util.2.6.1.dylib` and reports the package faulty. The
reason is in `CMakeLists.txt:289-292`: `install(TARGETS ...)` is given `${Easy3D_INSTALL_BIN_DIR}` and
`${Easy3D_INSTALL_LIB_DIR}`, which are absolute, and an absolute destination is exactly what stops
CMake from emitting a relocatable export. Pointing those two generated files at the staged prefix
makes the package behave, and the consumer leg is then evidenced locally: `Found Easy3D (version
'2.6.1'). Found components (shared libraries): viewer;renderer;gui`, all three executables build, and
`installed_vulkan_consumer` reports `Installed OffScreen rendered 1301 pixels on Apple M4 Pro` while
`installed_offscreen_consumer` and `installed_viewer_consumer` each report their configured-backend
result. Two things follow. The rewrite is a stand-in for the configure-time prefix CI uses, so the
local result is evidence about the package contents and the runtime, not about a way to skip that
prefix. And one hardcoded spot survives it: `Easy3DConfig.cmake`'s `Easy3D_INCLUDE_DIRS` and
`Easy3D_LIBRARY_DIRS` still name the configure-time path, because they come from
`@CONF_Easy3D_INCLUDE_DIRS@` rather than from `_IMPORT_PREFIX`. Nothing that links through
`easy3d::viewer` notices, since the include directories arrive via the target interface - but a
consumer written against those variables instead of the targets would not compile. Making the export
genuinely relocatable is a packaging decision (relative destinations in `install(TARGETS)`, which
touches the install layout knobs on every platform) and nothing in the validation matrix needs it, so
it is recorded rather than done.

**What this leaves for the next local OpenGL run.** Nothing here covers a macOS OpenGL build: the
trees that had one lost their caches, the CI `macos-15` OpenGL job runs only the non-`desktop` subset
(hosted macOS has no desktop GL, measured above), and the newest local OpenGL macOS record is still
2026-11-06. That is a rebuild, not a validation, and it is the remaining gap on this machine.

### 2026-11-14 — runs 15 and 16: a macOS failure that did not repeat, and what the four probes said

**The two runs.** Run 15 (`43608472063`, head `ef544084`, created 15:07:38Z) ended `failure` on one
job: `VULKAN (macos-15)` failed at step 26, `Test Vulkan on macOS` (job 15:07:41 -> 15:26:52, the
suite step itself 15:22:15 -> 15:26:46), where ctest exited 8 - its test-failure bit - and the other
five jobs were green (Ubuntu Vulkan 17m21s, Ubuntu OpenGL 12m12s, Windows Vulkan 14m58s, Windows
OpenGL 19m38s, macOS OpenGL 14m02s). Run 16 (`43615841956`, head `3d51bdb3`, created 16:29:07Z) is
green in all six: Ubuntu Vulkan 11m01s, Ubuntu OpenGL 13m12s, macOS OpenGL 18m30s, macOS Vulkan
21m10s, Windows Vulkan 22m31s and Windows OpenGL 23m28s.

**What is known about the macOS failure, and what is not.** The public annotation carried nothing but
`Process completed with exit code 8`, and a job log is 403 without a token, so the test name comes
from the reader's own copy of the step log (`vulkan.input (Failed)`) and nothing more. The test at
run 15 differed from run 14's, which had passed the same job, by exactly one hunk: `70bf760d` moved
`ClipboardRestore` ahead of the `clipboard_usable()` echo in `tests/viewer/input_test.cpp`, which
changes what the guard puts back - the previous entry records that the old order left the sentinel on
the developer's pasteboard - not what the test reads, because the echo writes and reads the same
sentinel before the roundtrip either way and the assertions are unchanged. So the failure is either a
clipboard transient in the CI GUI session, whose pasteboard run 13's log had already shown failing
(`GLFW_FEATURE_UNAVAILABLE`, "Cocoa: Failed to retrieve string from pasteboard"), or a flake in
another assertion of the same test; a single occurrence does not separate them.

**`MODIF_CTRL` is not the cause.** On Apple it is `0x0008` (`easy3d/viewer/viewer_input.h:139`), which
is GLFW's `GLFW_MOD_SUPER`, and the suspicion was that the test's synthetic Ctrl+C/V disagrees with
what the runtime delivers. It cannot: the test's `press()` calls the window's own GLFW key callback
with `Viewer::MODIF_CTRL` (`tests/viewer/input_test.cpp:123`), and `Viewer::key_press_event()`
compares `modifiers == MODIF_CTRL` against that same enum (`easy3d/viewer/viewer.cpp:1293`), so one
constant sits on both sides of the comparison on every platform. The platform value matters only to a
physical keyboard, and GLFW reports the platform shortcut key as the same bit.

**The four probe verdicts.** Run 16 is the first run that carries all four annotations:

- macOS OIT: `vulkan.transparency does not pass on the SDK MoltenVK: the -E exclusion above stays`.
  The exclusion is now measured on the environment it names. `70bf760d` added the probe, and run 15
  skipped it because its `if:` inherited `success()` from the failed suite - hence `!cancelled()` in
  `3d51bdb3`. The local MoltenVK 1.4.2 result (0.3 s under validation, repeated) does not transfer
  to the SDK's own build.
- Windows Vulkan devices: the annotation says `no vulkaninfo executable found`, names
  `VULKAN_SDK=C:\VulkanSDK\1.4.363.1`, the directory it searched (`/c/VulkanSDK/1.4.363.1/Bin`) and
  the entries it saw there (`[vulkaninfoSDK.exe]`). Run 15's exit 127 was a filename, not a missing
  SDK: the tool ships as `vulkaninfoSDK.exe`.
- Windows device probe: the annotation says `vulkan.resourcelifetime does not pass on the Windows
  runner`. The probe ran the CTest registration, which passes
  `--validation`, and `create_vulkan_device()` throws when validation is requested and
  `VK_LAYER_KHRONOS_validation` is absent
  (`easy3d/renderer/backends/vulkan/render_device.cpp:239`); a runner without a device and a runner
  without the layer fail with the same annotation, and `ctest -R` prints the same warning whether
  the test ran and failed or matched nothing. The row answers neither question.
- Windows desktop OpenGL: the annotation says `desktop OpenGL unavailable on the Windows runner`:
  the same WGL 65542 that ended `viewer.offscreen` in 0.16 s in run 15.

**The round that follows is uncommitted.** The device probe executes
`easy3d_vulkan_resource_lifetime_test.exe` directly, located with `find`, without `--validation`, and
annotates the first `FAIL:` line, so its verdict is about the device and a missing binary is reported
as itself; `vulkaninfoSDK.exe` joins the candidate list, and a non-zero `vulkaninfo` exits with its
own warning; the macOS suite annotation carries the first five `FAIL:` lines, which is the line run
15 could not show; and the input test keeps its own copy of the pasteboard text, because GLFW frees
the buffer on the next get or set, and asserts the camera roundtrip only when what the app copied is
the current view, so a platform that cannot serve the write leg prints a note instead of losing the
test. Locally, on the Vulkan Debug tree `vulkan.input` passes in 3.37 s, and a new minimal Release
OpenGL tree (`build-opengl-check`, tests ON, tutorials/Python/CGAL/Qt/FFmpeg OFF) runs its full suite
serially 110/110 in 60.16 s. That tree is a different configuration from the IDE-owned ones, so its
count is not compared with theirs, but it does give this machine the macOS OpenGL suite record the
previous entry named as missing. `easy3d/util/version.h` is unchanged and the workflow parses as
YAML. What the next CI run adds: the device verdict without the layer ambiguity, the tool's actual
output, and the first `FAIL:` line should the macOS suite fail again - run 17 delivered the first
two and kept the suite green (next entry).

**This closes the migration checklist's cross-platform validation item.** The hardware evidence
already recorded stands as the validation: Windows NVIDIA suites in both configurations and both
backends, with the installed-package consumers 10/10; Linux Debug/Release trees with the Release
consumers on X11/NVIDIA and the Vulkan consumers headless on lavapipe under validation, plus the
cross-backend image comparison; the macOS Vulkan suite (150/150 at its best serial run) and the
minimal OpenGL tree above. The hosted runners add CI coverage wherever their drivers allow it and,
where they do not, the exclusions now rest on annotations rather than on a comment - which is a
statement about the runners, not about the platforms.

### 2026-11-14 — run 17: hosted Windows has no Vulkan ICD, measured through the library

**The run.** Run 17 (`43625335582`, head `10b088b8`, created 18:12:58Z) needed two attempts. The
first had `OPENGL (macos-15)` fail inside `Set up job` after three seconds, with
`Failed to load actions/checkout/v7/action.yml` and a manifest template parse error - the runner's
action download, not the code - while its other five jobs were green; the successful attempt's macOS
OpenGL job then queued until 18:57:29, 44 minutes behind the macOS arm64 backlog, and all six jobs
are green (Ubuntu Vulkan 10m45s, Ubuntu OpenGL 15m08s, macOS Vulkan 17m32s, macOS OpenGL 13m01s,
Windows OpenGL 21m57s, Windows Vulkan 22m15s). A re-run replaces the check runs, and the
workflow-command annotations stay attached to the first attempt's, so the verdicts below are quoted
from there; both attempts ran the same commit.

**The device question is answered.** Run 16's probe went through the CTest registration, which passes
`--validation`, so it could not tell a runner without a device from a runner without the validation
layer. `10b088b8` runs `easy3d_vulkan_resource_lifetime_test.exe` directly, and it fails with
`FAIL: create Vulkan 1.2 instance failed (VkResult -9)`, which is the test's own message and now
appears as the annotation. `-9` is `VK_ERROR_INCOMPATIBLE_DRIVER`: the loader reports that no ICD
supplies a driver for the instance request (`vkCreateInstance` at
`easy3d/renderer/backends/vulkan/render_device.cpp:282`, thrown through `check_initialization()` at
`:85`). With the layer out of the request, that is a statement about the device: hosted Windows has
the loader the SDK installs and no Vulkan driver behind it.

**The other three verdicts are unchanged.** `vulkaninfo` was found this time -
`/c/VulkanSDK/1.4.363.1/Bin/vulkaninfoSDK.exe`, the candidate `10b088b8` added - and exited 1 without
building a device summary, consistent with the library's finding. `vulkan.transparency` still does
not pass on the SDK MoltenVK, so the `-E` exclusion stays, now measured in two consecutive runs; and
Windows desktop OpenGL is still unavailable (`WGL 65542`), so `-LE desktop` stays. The hosted Windows
Vulkan job therefore runs no rendering test, and that now rests on an error code from the runner
rather than on the image specification.

**What this closes.** The cross-platform validation item's last open thread. Every exclusion the
workflow still applies is backed by a measurement made on the runner - three of them by an
annotation from the latest run, and the macOS OpenGL `-LE desktop` by run 13's 74/74, whose probe was
removed once it had answered. The measurement steps stay: they cost seconds, they are the only place
a verdict survives a log that needs a token, and they will report the day an image ships a driver.

**A workflow simplification after this run.** wxWidgets is no longer installed on either platform and
`wxWidgets_ROOT_DIR` is gone from both Windows configure steps: the wx GUI tutorial was removed in
batch 42, and nothing in `easy3d`, `tests`, `tutorials`, `python`, `mapple` or the top-level CMake
files references wxWidgets any more (only the stale `cmake-build-debug` tree still carries generated
files for the old target). Configure and build never consumed the package, so nothing should move;
the next run is the proof that the removal changed only what gets downloaded. The same round removed
`CMAKE_DISABLE_FIND_PACKAGE_Vulkan` from both consumer configure steps: nothing on that path calls
`find_package(Vulkan)` - the backend travels as `Easy3D_ENABLE_VULKAN` in the installed config
(`cmake/Easy3DConfig.cmake.in:59`), and the consumer branches on it - so the flag only produced
CMake's unused-variable warning in the OpenGL job's consumer build, which correctly has two targets.

### 2026-11-14 — batch 78: GTAO quality pass and a baked ambient occlusion

**Scope.** The horizon-based GTAO that batch 24 introduced was structurally right but its sampling
was too sparse for publication figures: eight slices of eight steps left an unsampled disc around
the center pixel (concentric rings on flat surfaces), a white-noise hash rotated the slices
per pixel (high-frequency grain that reads as hatching), the 5x5 box denoise could not remove
either, and the radius default (0.5 scene radii) was about an order of magnitude larger than
contact occlusion needs.
Both backends now use 12 slices x 12 steps with the screen-space step stride clamped to a
1.5-pixel minimum (`stride = max(1.5, distance / 12)`, stopping once the offset exceeds the
projected radius), interleaved gradient noise (Jimenez 2014) for the slice rotation, and a 4x4
depth/normal-aware bilateral denoise (16 taps at 1.5-pixel spacing, spatial sigma 2, a 0.05-radius
plane tolerance) in place of the box. `resources/shaders/ao/{ao,blur}.frag` and
`resources/shaders/vulkan/{ao_gtao,ao_blur}.comp` carry the same algorithm; the OpenGL pass now
also skips slices whose projected endpoint is behind the camera, matching the Vulkan guard.

**API.** The radius is exposed as a scene-radius fraction: `set_radius_ratio()`/`radius_ratio()`
(default 0.045, replacing the world-space `set_radius()`), so a fixed ratio keeps the same
visual size across scene scales. A new `set_intensity()` (0-1, default 1) scales darkening, not
the occluded fraction, in the blur output on both backends. `frame_params()` publishes the
radius ratio, bias, intensity and projection under the same names as the class API, and the
viewer resolves the ratio against the scene radius before the AO command carries
`(radius, bias, intensity, 1)` in its `color` slot (width/height are gone); `shape[3]` is now
unused, and `shape::draw_ambient_occlusion()` validates the intensity range. Mapple's GTAO
panel binds the radius and intensity sliders and hides the sharpness control, which GTAO does
not have (the setting remains for file compatibility).

The effect is now named `ao` throughout (the former `ssao` spelling): the public `State` API
(`enable_ao()`, `is_ao_enabled()`, `set_ao_texture()`) and its Python bindings, the
`AmbientOcclusion` internals (`ao_pass()`, `ao_texture()`, `ao_fbo_`), the shader directory
`resources/shaders/ao/` and the `aoEnabled`/`aoTexture`/`aoInput` uniforms, the Vulkan overlay
shader `ao.frag` and its pipeline, the `effect_ao_radius_ratio`/`effect_ao_intensity`/
`effect_ao_bias` settings (the radius setting also gained the `_ratio` suffix and documentation
in the class's terms), and Mapple's `enableAo()`/`ao()` and AO widget names. Existing `.ini`
files still carry the old keys, so the loader warns and those effects fall back to the defaults.

**Baked alternative.** `easy3d/algo/surface_mesh_ambient_occlusion.{h,cpp}` adds a view-independent
bake for figures: it builds an Opcode AABB tree (`RayCollider`, two-sided, closest hit, max
distance = the search radius), casts cosine-weighted hemisphere rays per vertex from a
Van der Corput sample set rotated by a per-vertex hash, and stores the escaping fraction in the
float vertex property "v:ao"; `colorize()` maps it to "v:color". The ray sequence of a vertex
depends only on its index, so the result is identical for any thread count; degenerate triangles
are skipped, and a non-triangle or empty mesh is rejected with `std::invalid_argument`. Tutorial
501 gains 'b' to toggle the bake against the screen-space effect, and its docs now describe both
implementations.

**AO texture handoff.** `State::ao_texture_` is now initialized, copied and assigned, so a
drawable never starts with an indeterminate texture id or loses it across state copies.
`TrianglesDrawable::draw()` consumes an AO term only when both the flag and a non-zero texture
are present (`use_ao = is_ao_enabled() && ao_texture_ != 0`); otherwise it reports
`aoEnabled = false` and `aoTexture = 0` and never binds unit 1. `State::enable_ao()` withdraws
the previously published term (`set_ao_texture(0)`), so toggling AO - as Mapple's `enableAo()`
does - cannot leave a stale id behind. This removes the macOS driver
message `POSSIBLE ISSUE: unit 1 GLD_TEXTURE_INDEX_2D is unloadable ...`, which an incomplete
unit-1 binding produced whenever Mapple enabled AO before a term existed; the surface shader
sampled that zero texture as black. `opengl.snapshoteffects` gains a handoff case: a flagged
drawable with a zero texture must render the plain frame and leave `glGetError()` clean, while
the generated term must reach both the plain and the re-created (scaled) frame. Reverting the
guard reproduces the driver message and fails the plain-frame equality check.

**Validation.** 2026-11-14, macOS. Vulkan `cmake-build-debug` 151/151 serial; two window tests
flaked once on the loaded machine (`vulkan.imgui` failed to open its File menu after 1.94 s and
`vulkan.portableselection` timed out) and both passed on an idle rerun (5.47 s and 0.56 s), so the
suite is green at the final source. OpenGL `build-opengl-check` 111/111 serial (63 s). The focused
checks: `vulkan.ambientocclusion` still verifies the frame-parameter contract, adds intensity 1.5
to the rejected values, and bounds the per-pixel step across a flat shaded surface to 0.08;
`algo.surface_mesh_ambient_occlusion` (new) checks a floor vertex one hundredth of a radius from
a wall against the analytic half-hemisphere value (AO ~0.5 within 0.03), a vertex beyond the
radius at 1.0, exact equality across 1- and 4-thread bakes, `colorize()` = albedo x AO, and the
non-triangle rejection; `vulkan.tutorial501`/`opengl.tutorial501` and both backends'
`snapshoteffects` pass. Visually, offscreen snapshots of a room-and-sphere scene were compared with
AO on and off and with the baked result: the corner and contact darkening is smooth and shows no
rings, hatching or spokes at the defaults, and the bake matches it without view dependence.
The `ao` rename was re-validated afterwards: both serial suites are green again (Vulkan 151/151,
OpenGL 111/111), and Mapple's release tree (`cmake-build-release`, Qt on, Vulkan off) builds,
which covers the renamed `.ui` widgets and slots. The AO texture handoff fix was validated
afterwards as well: OpenGL `build-opengl-check` 111/111 serial and a fresh Vulkan
`build-vulkan-check` (Release, Qt off, 145 tests) 145/145 serial, with the new handoff case
failing on the pre-fix code. `easy3d/util/version.h` is unchanged.

**What this leaves.** Mapple still builds on the OpenGL backend only, as decided in W10; the bake is
not exposed in the Python bindings or Mapple UI yet, and it is not wired into the tutorial's
offline figure export. Both are follow-ups, not regressions.

### 2026-11-15 — batch 79: polygonization of planar patches with holes, degenerate faces and non-manifold input

**Scope.** `MainWindow::surfaceMeshPolygonization()` crashed on `resources/data/bug/bug.obj`. The
enumerator documents that an isolated degenerate component keeps the id `-1`, but the polygonizer
indexed its per-patch arrays (`boundary_edges[id]`, `region_normals[id]`) with that id and walked
out of bounds. The fix honors the contract instead of hiding it in the enumerator: the enumerator
is unchanged except for its documentation (the face property, the `[0, num)` range, the `-1`
contract and the required `-1` initialization), and the polygonizer now owns the whole input
policy.

Degenerate faces (a zero-length edge, or a collinear polygon enclosing no area) are removed up
front, because the planar partition cannot merge them and reported them on every pass; they carry
no area, so no geometry is lost. A patch that cannot be merged (a degenerate boundary loop, a
failed partition) falls back to its original faces, so a patch is never silently dropped. The
convex partition and the collinear-edge merge can both produce zero-area slivers; partition parts
with a zero aspect ratio are filtered, and an edge merge that would collapse an incident face into
a sliver is refused, so the rebuilt mesh stays free of degenerate faces and the builder keeps it
manifold.

The patch classification was rewritten. The old code took the longest boundary loop as the outer
boundary and every other loop as a hole, which is wrong for a patch that touches itself at a
vertex (several positive loops) and for small holes. Loops are now classified by their signed
area against the patch normal: material-enclosing loops are outer boundaries (counter-clockwise)
and hole loops are clockwise; a zero or NaN area makes the patch unclassifiable and keeps its
faces. Convex partition remains the only representation for patches with holes, so the class's
`\todo Support faces with holes` still stands.

`PolygonPartition` requires every contour to be simple (no self-intersections) and contours must
not overlap (`apply_HM` and `apply_OPT` also take only one hole-free contour). A patch boundary can
touch itself and its contours may overlap, so every patch that needs convex partition (holes, or a
self-touching boundary even without holes) is first normalized with the CSG operators in
`tessellator.h`: `Tessellator` with `set_boundary_only(true)` and `WINDING_POSITIVE` turns the patch
material into simple counter-clockwise outer contours and clockwise hole contours. The polygonizer
maps the tessellator vertices back to the builder by their source index (deduplicating an input
vertex that appears in several contours) and adds the intersection vertices it creates; vertices
left unused by a fallback are removed by `end_surface()`. This also fixes the reported
`convex partition failed` cases and, on `bunny.ply`, a patch whose boundary loop visits a vertex
twice: it used to be handed to the builder as one polygon with a repeated vertex, which the
builder rejected and dropped; it is now normalized and split.

Supporting fixes: the builder's vertex map now stores handles instead of assuming that the new
vertex indices equal the old ones; `SurfaceMesh::is_degenerate()` advances `p0`/`p1`/`p2` when it
skips a zero-length edge or a collinear triple in a general polygon (it previously kept testing the
same triple, so merged polygons were falsely reported and re-split); the polygonizer's private
members lost the `planar_segments_` handle.

**Validation.** 2026-11-15, macOS, serial CTest. OpenGL `build-opengl-check` 111/111 and Vulkan
`build-vulkan-check` 145/145 (one `opengl.imgui` window test failed once under load and passed in
isolation in 2.37 s, then the clean rerun passed). The polygonizer was run on the requested models
and the output was checked for degenerate faces, zero-length edges, isolated vertices,
non-manifold vertices and multiple face fans at a vertex (polygonization only, Release, CGAL on):
`house.obj` 11262 -> 4561 faces, `bug.obj` 10098 -> 4109, `domik/domik.obj` 3456 -> 1918,
`bunny.ply` 30779 -> 23968; all four have zero degenerate faces, zero zero-length edges, zero
isolated vertices, zero non-manifold vertices and zero vertices with several face fans. The
algorithm itself logs no warning or error on these runs: on `house.obj` the only message is the
loader's report that the input was non-manifold and was fixed (1822 non-manifold vertices, 2094
non-manifold edges, 2302 isolated vertices), and on `domik.obj` the loader's two "diffuse texture
ignored" messages (the offline test does not use the texture pipeline). The same checks pass on
`fandisk.off`, `fandisk_quads.off`, `general_closed.obj`, `general_open.obj`, `room.obj`,
`sphere.obj`, `hemisphere.ply` and `building.off`; the open polygon soups inherit geometrically
coincident border edges from the input, which is why Mapple stitches borders before and after
polygonization (on `bug.obj` the pre/post stitch takes 4109 to 3670 faces and the duplicate
geometric border edges from 1674 to 128). Mapple's post-stitch can weld a thin sliver into a
zero-area face (`house.obj`: 18 zero-area faces after the stitch, none of them with a zero-length
edge); that is CGAL border stitching, not the polygonizer, whose output is clean.

Regression coverage: `algo.surface_mesh_enumerator` now asserts the `-1` contract on an isolated
degenerate component and that polygonization drops that face and keeps the regular one;
`algo.surface_mesh_polygonization` adds `house.obj` and `domik.obj` (manifold, single-fan,
degenerate-free output after merging), a synthetic 7x7 annulus with two holes (merged, area 33
preserved, exactly three boundary loops, no degenerate face), and `bunny.ply` (the self-touching
patch, area preserved within 1e-3 relative, so a dropped patch fails the test). `easy3d/util/version.h`
is unchanged.

### 2026-11-15 — batch 80: PolygonPartition input contract and Tutorial 602 documentation

**Scope.** Documentation-only pass over `easy3d/algo/polygon_partition.h` and
`tutorials/Tutorial_602_ConvexPartition/main.cpp`, prompted by the batch-79 polygonization work.
The three entry points now state their contract precisely. `apply_HM()` and `apply_OPT()` take one
hole-free contour; `apply()` takes non-hole contours plus holes as indices into a shared point
pool, with counter-clockwise outer and clockwise hole vertices, and its non-hole contours may be
disconnected from each other. Each hole is merged into the contour that encloses it
(`TPPLPartition::RemoveHoles`) before Hertel-Mehlhorn runs on the resulting hole-free polygons.
Every contour must be simple (no self-intersections) and contours must not overlap; this is a
precondition, not something the implementation checks, so irregular input must first go through
the CSG operators in `tessellator.h` (`Tessellator`, boundary only, `WINDING_POSITIVE`). The
class-level "simply polygons" typo was fixed, and the batch-79 sentence claiming that
`PolygonPartition` cannot handle holes was corrected: `apply()` does handle holes, and what the
partitioner requires is simple, non-overlapping contours (the single-polygon entries remain
hole-free). Tutorial 602's technique paragraph now uses the same wording, names
`PolygonPartition::apply()`, notes that `apply_OPT()` cannot replace it for the tutorial's holey
rectangle, and identifies simplicity as an unchecked precondition.

**Validation (2026-11-15, macOS).** The statements were checked with a scratch program linked
against the release library. A clockwise outer contour or counter-clockwise holes make `apply()`
return false with the library's `convex partition failed` warning; two disjoint squares return two
parts, confirming that disconnected non-hole contours are supported; a self-intersecting bow-tie
contour returns true with two parts, confirming that simplicity is a precondition rather than a
check. The orientation rules and the hole-merging order match `3rd_party/polypartition`, where
`ConvexPartition_HM(list*)` calls `RemoveHoles()` and then the single-polygon HM; the O(n²) time and
O(n) space figures are the library's own. The documentation change itself touches no executable;
the desktop suites were still re-run serially on the working tree (which also carries the
Tutorial 206 keyframe-editing work), OpenGL `build-opengl-check` 111/111 and Vulkan
`build-vulkan-check` 145/145 (one `vulkan.imgui` window test failed once under load and passed in
isolation, then the clean rerun passed), with the tutorial and its camera-path test rebuilt.
`easy3d/util/version.h` is unchanged.

### 2026-11-15 — batch 81: all merged faces are convex; polygonization documentation matches the implementation

**Scope.** The simple polygonization branch (a patch without holes whose boundary loops are simple)
used to emit one general polygon face per outer loop, so a concave patch boundary produced a concave
face. Each outer loop now goes through `PolygonPartition::apply_HM()` (Hertel-Mehlhorn), exactly like
the patches with holes: the partition returns an already convex loop unchanged, so a convex patch
still becomes a single face, and a concave loop is split into convex parts. Every face created by
merging is therefore a convex polygon; a patch whose partition fails still falls back to its original
faces, which need not be convex. Zero-area parts are filtered with the 3D positions: the 2D
projection can turn exactly collinear vertices into a tiny non-zero area and let a sliver through,
which the polygonization test caught as a degenerate face before the filter used the 3D points.

With this change the class's `\todo Support faces with holes (i.e., polygons with multiple contours)`
is retired: batch 79 already implemented it (holes are normalized with the `Tessellator` and the
patch is decomposed into convex polygons; the holes stay open and no result face has holes), so the
batch-79 entry's statement that the todo still stands was wrong. The documentation in
`surface_mesh_polygonization.h` was rewritten to describe the implementation
instead of the original plan: patches are formed by comparing the normals of neighboring faces only
(there is no global planarity test, so a large threshold gives faces that only approximate the
geometry); each patch is replaced by convex polygons whenever possible; patches with holes or a
self-touching boundary are first normalized by the CSG operators and the vertices created at
intersections are added to the mesh; a patch whose boundary cannot be extracted or classified, or
whose partition fails, keeps its original faces; degenerate faces are those reported by
`SurfaceMesh::is_degenerate()` (triangles with a zero-length edge or a zero angle, polygons without a
valid triple); the rebuild discards every property except the vertex positions, removes isolated
vertices, may duplicate vertices to resolve non-manifold configurations and does not recompute
normals; borders stay borders. `merge_colinear_edges()` now states that the threshold is the turn
angle (a straight vertex is 0 degrees), that the vertex is kept when the removal would collapse an
incident face to zero area or leave it with fewer than three vertices, and that properties survive.
The enumerator's two threshold parameters now say "nearly coplanar", measure the angle between the
face normals, and warn that the neighboring-normal comparison lets the normals inside a patch drift.
The Python binding docstrings are generated and will pick these texts up on the next binding run.

The polygonization test now asserts convexity: `require_manifold_and_clean()` checks every merged
polygon (valence 4 or more) in its best-fit plane, using the Newell normal computed relative to the
first vertex so that tiny faces far from the origin do not cancel, and ignores corners whose turn is
below 1e-3 of the largest corner turn (collinear vertices at float precision).

**Validation (2026-11-15, macOS, serial).** OpenGL `build-opengl-check` 111/111 and Vulkan
`build-vulkan-check` 145/145. `opengl.input` aborted in two consecutive full OpenGL runs and passed
in isolation (1.76 s) and in the clean full rerun, i.e. the same load/focus flake seen in earlier
batches, not a change-related failure. A Release probe (CGAL off) ran the polygonizer on the
reference models and checked the output for degenerate faces, zero-length edges, non-convex faces,
non-manifold vertices, multiple face fans per vertex and isolated vertices (polygonization only):
`house.obj` 11262 -> 5212, `domik/domik.obj` 3456 -> 2820, `bunny.ply` 30779 -> 24933,
`fandisk.off` 12946 -> 2510, `fandisk_quads.off` 764 -> 439, `general_closed.obj` 692 -> 190,
`general_open.obj` 692 -> 141, `room.obj` 2204 -> 1104, `sphere.obj` 80 -> 80,
`hemisphere.ply` 3600 -> 2392 and `building.off` 19021 -> 18191; every counter is zero on every
model. The face counts grow relative to batch 79 (`house.obj` 4561 -> 5212, `domik.obj` 1918 ->
2820, `bunny.ply` 23968 -> 24933) because concave simple patches are now split into convex faces.
The only messages are the loader's report for `house.obj`, the two `diffuse texture ignored`
messages for `domik.obj`, and, on `building.off`, the builder's report that it fixed 5 non-manifold
vertices by copying them (the documented repair in `end_surface()`); no partition or merge failure
is reported. `easy3d/util/version.h` is unchanged.

### 2026-11-15 — batch 82: GenericPolygon::is_simple(); Hertel-Mehlhorn gets only geometrically simple loops; is_clockwise corrected

**Scope.** Polygonizing `house.obj` printed `convex partition failed (method:
Hertel-Mehlhorn)` eleven times. Root cause was in batch 81's simple branch, not in
`extract_boundary_loop()`, `classify()` or `PolygonPartition`: the branch accepted a loop as "simple"
when it merely did not visit the same *vertex index* twice. After `Surfacer::stitch_borders()`, a
patch boundary can revisit the same *position* through different vertices (seam vertices at identical
coordinates) and can cross itself (e.g. `(-6.69286, 5.02083) (-6.70143, 5.02083) (-6.71, 5.02083)
(-6.70143, 5.02083) ...`), and Hertel-Mehlhorn fails its ear-clipping triangulation on such input.
The check now lives in `GenericPolygon::is_simple()` (`easy3d/core/polygon.h`, immediately before
`is_clockwise()`), and the polygonizer calls it on the loop projected into the patch plane; it
rejects repeated positions and any pair of non-adjacent edges that cross or touch (orientation test,
collinear overlap included), using a sweep ordered by minimum x, so only edges with overlapping
x-ranges are compared. A non-simple loop, or an HM failure, falls through to the existing CSG
normalization (`Tessellator`, boundary only, `WINDING_POSITIVE`) followed by
`PolygonPartition::apply()`, so the patch is still decomposed into convex faces. For unstitched
`house.obj` this changes the result from 5212 to 5140 faces: loops that HM used to "partition"
although their boundary touches itself are now normalized first, which removes small overlaps and
gives fewer, larger faces.

The CSG path had a second bug that the new routing exposed: a normalized patch can still touch itself
at a pinch vertex, and `PolygonPartition::apply()` then returned a part that repeats that vertex in
its contour (observed part size 9). The builder rejected those faces with `SurfaceMesh::add_face:
face contains duplicate vertex` (eight faces, `house.obj` 5132 instead of 5140). `split_complex_contour()`
now walks each part and, when a vertex repeats, emits the cycle between the two occurrences and
continues from the repeated vertex, so the part becomes simple cycles that share the pinch vertex and
cover the same area (zero-area cycles are still skipped). The class documentation now says "simple"
means that a loop does not revisit a position and does not cross or touch itself, and that a part
which still repeats a vertex is split into cycles sharing it; it also states that an HM failure falls
back to CSG normalization.

Proofreading the `GenericPolygon` documentation found a defect in `is_clockwise()`: the documented
contract said "negative signed area: clockwise, positive: counter-clockwise", but the trapezoid sum
omitted the closing edge (the loop stopped one edge early), so the answer depended on which vertex
was first (the counter-clockwise square (0,0),(2,0),(2,2),(0,2) returned true for starts 0-2 and
false for start 3, while `signed_area()` was always +4), and on closed input the sign was inverted
with respect to the documentation. `csg::difference_of()` had adapted to that inverted meaning,
so its two conditions are now swapped: `is_clockwise()` is `signed_area() < 0` (rotation-invariant,
positive area = counter-clockwise, consistent with the rest of Easy3D), the difference keeps
`polygon_a` counter-clockwise and reverses `polygon_b` to clockwise before `WINDING_POSITIVE`, and
the A-minus-B result is unchanged. Since this corrects a public API, the return value flips for every
polygon; code that compensated for the old inverted meaning has to invert its checks (the only
in-tree consumer is the tutorial that colors outer contours and holes differently). The rest of the
class documentation was aligned with the code: the polygon is implicitly closed and the first vertex
must not be repeated at the end; the orientation convention is stated once for the whole class; the
size constructor produces vertices at the origin (`Vec` zero-initializes); the point-containment test
classifies points exactly on an edge either way; `contains(polygon)` does not test edge crossings and
trivially accepts an empty polygon; `signed_area()` is the algebraic sum for a self-intersecting
polygon; and `bbox()` is invalid, not "empty", for an empty polygon.

**Validation (2026-11-15, macOS, serial).** OpenGL `build-opengl-check` 111/111 and Vulkan
`build-vulkan-check` 145/145, no flakes. A scratch probe linked against the release library
confirmed the corrected orientation: the counter-clockwise square returns false for all four
starting vertices, the clockwise square returns true for all four, the counter-clockwise triangle
returns false, and `csg::difference_of()` still yields the outer 100 and the hole -16 for a 10x10
square minus a centered 4x4 square. `is_simple()` returns true for the square and the triangle and
false for a bow-tie, a pinch, a repeated closing vertex, a repeated vertex and a vertex lying
exactly on an edge, matching the removed free function (the polygonization probes are unchanged).
Polygonization-only probe (Release, CGAL off): every output
has zero degenerate faces, zero-length edges, non-convex faces, non-manifold vertices, multi-fan
vertices and isolated vertices on `house.obj` (11262 -> 5140), `domik/domik.obj` (3456 -> 2820),
`bunny.ply` (30779 -> 24933), `fandisk.off` (12946 -> 2510), `fandisk_quads.off` (764 -> 439),
`general_closed.obj` (692 -> 190), `general_open.obj` (692 -> 141), `room.obj` (2204 -> 1104),
`sphere.obj` (80 -> 80), `hemisphere.ply` (3600 -> 2392) and `building.off` (19021 -> 18191); no HM
failure, builder rejection or dropped face is reported. Stitched probe (Release, CGAL on) for
`house`, `domik`, `bunny`, `fandisk` and `general_open`: areas are preserved (relative error
1.66e-3, 9.17e-6, 5.98e-6, 2.45e-5 and 5.83e-9), all convexity/manifold/fan/isolated counters are
zero, `house` stays at 4940 faces with zero HM and builder warnings, and re-stitching after
polygonization reproduces the known 19 zero-area CGAL border faces of batch 79 (also unchanged by
batch 80). `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-15 — batch 83: the progress cancel flag is atomic across threads

**Scope.** Mapple-imgui (docs/mapple.md) now runs its long commands on a worker thread, so the
main thread can cancel them from the progress window. The worker-visible half of that contract is
`ProgressLogger::is_canceled()`, which reads `internal::Progress::canceled_`, while the main
thread sets the same flag through `ProgressClient::cancel()`; the flag was a plain `bool`, so the
pair was a data race even though it only ever carries a one-way sticky signal. It is now
`std::atomic<bool>` (default sequentially consistent ordering; the racing accesses are a store and
a load, so no read-modify-write is involved). The rest of the singleton is unchanged and remains
single-threaded in practice: `push()`/`pop()` and `level_` are only touched by the thread running
the algorithm, and `client_` is set once by each `ProgressClient` constructor. The only in-tree
consumers of the signal are `surface_mesh_remeshing.cpp` and `surface_mesh_sampler.cpp`, which poll
it per iteration/per triangle; every other algorithm ignores cancellation and runs to completion,
which is what the Mapple progress window tells the user.

**Validation (2026-11-15, macOS, serial).** OpenGL `build-opengl-check` 116/116 and Vulkan
`build-vulkan-check` 150/150, no flakes. Both trees were fully rebuilt first (the change is in the
shared library only, and no class layout or virtual-function set changed). A scratch probe linked
against the release library exercised the threaded contract directly: the remesh canceled from
another thread after the first reported percent stopped at 67,330 faces where the uncanceled run
produced 169,608, and the sampler returned no cloud when canceled. `easy3d/util/version.h` is
unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-15 — batch 84: color-only capture skips the picking readback

**Scope.** `Viewer::capture()` always produced depth and object/primitive IDs next to the color
image, but callers that only display the image - file snapshots and the Mapple-imgui camera-path
recorder - never inspected either. On Vulkan, `RenderDevice::render()` copied color, IDs and depth
from the target three times per frame (20.7 + 41.5 + 20.7 MB at 2880x1800), allocated the three
host vectors, and staged all of it through an 83 MB temporary before the per-channel copies. On
OpenGL, `capture()` re-rendered the scene once per visible drawable into a depth framebuffer, read
the full depth buffer back, and scanned every pixel on the CPU to fill `depth`/`ids`. `capture()`
now takes a `graphics::FrameReadback` argument: `FrameReadback::color` skips the ID and depth
copies and the per-drawable passes and leaves both arrays empty; `FrameReadback::color_depth_ids`
is the default and keeps the previous contract. `RenderDevice::render()` takes the same argument
and the Vulkan capture shares one code path, with its host readback buffer sized from the request
and grown when a later full capture needs the larger layout. Vulkan file snapshots (which discard
the picking buffers) and the recorder now ask for color only; everything that uses depth or IDs
(selection, picking tests, the virtual scanner) still uses the default.

**Validation (2026-11-15, macOS, serial).** OpenGL `build-opengl-check` 116/116 and Vulkan
`build-vulkan-check` 150/150, both green, no flakes; both trees were fully rebuilt first. A
scratch probe linked against the release libraries rendered `bunny.ply` through the 213-frame
`bunny.kf` path at 2880x1800 with 4 samples and timed steady-state capture. OpenGL Release:
21.8-23.1 ms complete to 11.5-12.4 ms color. Vulkan Release: 5.3-6.1 ms complete to 1.9-3.2 ms
color. Vulkan Debug (validation enabled, `-O0`): 454-462 ms complete to 140-146 ms color, which
matches the 233 s the maintainer measured for a 438-frame (60 fps) recording in that build; the
remaining time is the debug render itself, not the readback. The encoder costs about 7-9 ms per
frame on the same frames either way, and the produced color image is byte-identical between the two
readback modes in the probe. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain
separate gates.

### 2026-11-15 — batch 85: points drawables use the distinct backside color by default

**Scope.** `PointsDrawable` took its distinct-backside-color default from
`setting::points_drawable_distinct_backside_color`, which was false, while triangles defaulted to
true; all three types share the same default backside color `(0.8, 0.4, 0.4)`. A point drawable
with the sphere impostor (surface-mesh vertices by default, or any point drawable after enabling
impostors) therefore shaded back faces with its front color, unlike a triangle drawable of the same
model. The setting now defaults to true, matching the triangles drawables; lines remain false. The
per-drawable `State` value still wins, a settings file can still override the key (its name is
unchanged), and Mapple's Rendering panel now starts with "Back color" checked for point drawables.

**Validation (2026-11-15, macOS, serial).** OpenGL `build-opengl-check` 116/116 and Vulkan
`build-vulkan-check` 150/150, both green, no flakes. A scratch probe linked against the release
libraries constructed one drawable of each type: points report distinct=1 with back color
(0.80, 0.40, 0.40), faces distinct=1, and lines distinct=0, which confirms the default reaches the
drawables and that only the points default changed. `easy3d/util/version.h` is unchanged.
Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 86: analytic impostor proxies are clipped to the near plane

**Symptom.** Reported by the user: on Vulkan, zooming into a point/line impostor scene runs at a
very low frame rate and collapses once some impostors fall behind the camera position, while the
same scene on OpenGL stays smooth. Reproduced with a scratch viewer linked against the release
libraries (1600x917 window, 4 samples, `use_native_large_points=false`, camera pulled back by k
scene radii): a 479,187-point sphere-impostor fountain and a 46,229-edge cylinder-impostor
`bunny.ply` wireframe. Below the eye-plane threshold the failure is not slowness but
`VkResult -4` (`VK_ERROR_DEVICE_LOST`) on the first frame containing such impostors - already at
k = +0.2R, where 9.3% of the point proxies and 18.6% of the line proxies touch the eye, and at
k = -0.5R, where it is 100%. A second, separate throw came from the same zoom-in
(`point size and sphere radius must be finite and positive` at k = 0).

**Root cause.** `points.vert` and `lines.vert` bound each impostor with a view-space cube/AABB,
project its eight corners and fill the resulting screen rectangle with a proxy that carries
`gl_Position.z/w = 0` and `w = 1` (the surface depth comes from `gl_FragDepth` in the fragment
shader). Because the proxy's `w` is a constant 1, hardware clipping can never reject it, so the
vertex shaders detected the eye-plane case with `p.w <= 0` on a corner and answered by making the
proxy *the whole viewport* (`lo = (-1,-1)`, `hi = (1,1)`). Every impostor whose bounding volume
reaches the eye then shades every pixel - times four under `sampleShadingEnable` with
`minSampleShading = 1`, with early depth testing off because both fragment shaders write
`gl_FragDepth` (batch 87 measured that multiplier, found the per-sample coverage it bought was
not worth it, and switched every pipeline back to per-pixel shading) - before discarding. A few hundred of those proxies are a tens-of-milliseconds
frame; a few tens of thousands are a GPU hang, which is what MoltenVK reported as device lost.
OpenGL does not have this shape of bug: `points/points_spheres_geometry_color.geom` offsets
`gl_Position.xy` in *view* space by the impostor radius and only then applies `PROJ`, so an
expanded quad behind the eye is clipped away homogeneously and never covers the screen.
The throw had a different cause: `Drawable::impostor_radius(camera, diameter)` sizes one world
radius for the whole drawable from `camera.world_pixel_ratio(camera.pivot_point())`, and that ratio
is `2*|view_z|*tan(fov/2)/screen_height`, i.e. exactly zero when zoom puts the pivot in the eye
plane. This is the sphere/cylinder sibling of the plain-point case recorded in batch 69, which only
routed plain points away from the field.

**Fix.** The proxies are now clipped to the near plane in view space before projection: `near_z` is
the unprojection of NDC `(0,0,-1)` through the same `inverse_projection` the fragment shaders use,
a cube wholly nearer than the near plane is culled (`gl_Position = vec4(2,2,2,1)`), and otherwise
`upper.z` is clamped to `near_z` and the eight *clipped* corners are projected. The whole-viewport
branch is gone. This cannot lose visible surface: `points.frag`/`lines.frag` start their ray on the
near plane (`a = inverse_projection*(ndc,-1,1)`) and discard `t < 0` and `clip.w <= 0`, so nothing
nearer than the near plane was ever drawable; and for a cube entirely beyond the near plane the
arithmetic is identical to before. The clip is applied only when the projection actually has an eye
plane (`projection[3][2] != 0`), so orthographic cameras and the low-level `RenderDevice` tests -
which drive the analytic pipelines with an identity projection whose rays legitimately march in
`+z` around a `z = 0` cube - keep the previous geometry exactly. `impostor_radius()` now floors the
ratio at that of a point on the near plane (`camera.position() + camera.view_direction() *
camera.z_near()`), keeping the world radius finite and positive on both backends without adding any
state to `Camera`.

**Result (Release, same probe, same window).** Pre-fix / post-fix frames per second:

| camera | lines cylinder | points sphere |
| --- | --- | --- |
| k = +3.0R | 44.7 / 43.4 | 4.44 / 4.31 |
| k = +1.0R | 28.3 / 28.1 | 8.47 / 9.47 |
| k = +0.2R | device lost / 57.8 | device lost / 86.1 |
| k = 0 | device lost / 118.1 | device lost / 84.4 |
| k = -0.5R | device lost / 119.9 | device lost / 119.9 |

The healthy zoomed-out rows are unchanged within noise, which is the point: no cost is added where
there was no pathology. The radius at k = 0 is now `2.297e-06`/`1.87294e-06` instead of zero. What
this batch does *not* change is the intrinsic cost of the expanded six-vertex impostor path itself:
479k sphere proxies still cost about 230 ms/frame when the whole cloud is on screen (the batch-73/74
early-depth history is about the same path), and that remains open.

**Validation (2026-11-16, macOS, serial).** OpenGL `build-opengl-check` 116/116 and Vulkan
`build-vulkan-check` 150/150, both green, no flakes, both trees fully rebuilt (the shaders are
compiled to SPIR-V at build time and `drawable.cpp` is shared by both backends). The first iteration
of the clip culled the three analytic-impostor device tests' identity-projection scenes
(`vulkan.render`: "orthographic sphere surface depth is wrong"; `vulkan.clipping`: "analytic
clipping did not retain a partial surface"; `vulkan.picking`: "no interior sample for primitive");
the perspective guard above is what makes those pass, and they are the tests to rerun if the guard
is ever revisited. The Debug tree (`cmake-build-debug`) reproduced the same device-lost failure
pre-fix and the same recovery post-fix; it was not re-run after the guard was added.
`easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 87: multisampled impostors shade per pixel, as OpenGL does

**Symptom.** Batch 86 fixed zooming *in*. The user reported the other direction: zooming out - or
just raising the point size to 15-20, which is what makes every point oversized - drops the Vulkan
frame rate hard while OpenGL stays smooth, and asked for the Vulkan/OpenGL differences in point and
line rendering, a judgement of which implementation is more logical for each, and that one adopted.
`applications/Mapple-imgui/mapple_viewer.h` (and `applications/VulkanViewer/main.cpp`) open their
viewer with `samples = 4`, so the interactive app is always in the multisampled path.

**The difference.** One bit per pipeline: `VkPipelineMultisampleStateCreateInfo::sampleShadingEnable`
with `minSampleShading = 1`, which batch 86 left enabled for the analytic point path (and, through
inheritance, for the line-impostor path) while the OpenGL backend only ever calls
`glEnable(GL_MULTISAMPLE)` and therefore shades every pipeline once per pixel. 479,187 sphere
proxies at point size 15 (median 15 framebuffer pixels), 1600x917, 4 samples, fps at
k = +3R / +1R / +0.2R:

| `sampleShadingEnable` | plain points | sphere impostors |
| --- | --- | --- |
| expanded plain points, line impostors and impostor points (batch-86 state, at best) | 9.3 / 9.1 / 41.0 | 1.6 / 2.1 / 21.6 |
| only the line-impostor pipeline | 12.6 / 11.2 / 41.5 | 16.8 / 26.6 / 111.3 |
| none, with `sampleRateShading` still enabled on the device | 96.7 / 64.0 / 119.9 | 13.0 / 21.7 / 106.3 |
| none, feature not enabled at all | 98.2 / 63.0 / 120.0 | 13.2 / 21.4 / 99.5 |
| OpenGL, per pixel, unpaced window | 127-135 | ~10.5 |

Re-measured on the finished tree, same scene and 4 samples, Vulkan against OpenGL (fps at
k = +3R / +1R / +0.2R): sphere impostors at point size 15 - the size the user reported - 13.0 / 22.5
/ 100.7 against 10.3 / 15.4 / 122.0, so 8-10x better than the enabled state and now ahead of OpenGL
except in the extreme near-eye row; at size 20, 8.6 / 14.5 / 83.2 against 7.2 / 9.6 / 89.6. Plain
points at size 15 went 99.4 / 63.9 / 120.0 from 9.3 / 9.1 / 41.0, and cylinder impostors
(bunny, 46,229 edges, width 15) 98.7 / 61.8 / 119.9. Both of those last two pairs still sit below
OpenGL's 128.4 / 116.6 / 297.8 and 126.1 / 116.2 / 278.2, and the Vulkan numbers are unchanged from
its 1-sample measurements (92.1 / 64.7 / 119.8), so what remains is not MSAA and not impostor
specific: it shows up identically on plain points, which share no shader with the impostors.

Three things fall out of the single-variable pairs. Enabling the optional device *feature* costs
nothing (rows 3 and 4 differ only in that). The impostor cost is local: the enabled pipeline
doubles-to-tenfolds its own draws. The plain-point cost is not: a plain-point scene binds neither of
the two pipelines that carry the flag, yet flipping the *line-impostor* one from on to off is what
takes it from 12.6 to 96.7 fps. Why a per-sample pipeline the draw never binds taxes the pass is not
attributed here - Metal represents sample-shading state in the render-command encoder, so a
plausible candidate is a MoltenVK render-pass-level fallback, but that was not measured. Two earlier
claims in this file are superseded by the table: the plain-point win did not come from the
expanded-plain-points pipeline (already per-pixel in the slow row), and batch 86's wording about
keeping the multiplier for the impostors predates the measurement.

**Decision: per-pixel everywhere, matching OpenGL.** The four non-triangle branches of the color pass
(expanded plain points, line impostors, wide lines, impostor points) now each state
`sampleShadingEnable = VK_FALSE` explicitly rather than inheriting it - `ms` is declared outside
the seven-pipeline loop, so a branch that does not write it silently takes the rasterization state of
the pipeline built before it, which is how the line-impostor pipeline ended up sharing the plain-point
one. With it go the submission-time `throw` for multisampled impostors on devices lacking the
feature, the `sample_shading` context field, and the feature enable; `supported_sample_counts`
becomes style-independent for both `PointStyle` and `LineStyle`, so no draw is refused and no
capability depends on an optional feature. `points_plain.frag` is the case where the choice is
provably free - it neither discards nor writes `gl_FragDepth`, so per-sample shading cannot change
one pixel of it and only multiplied a large point by the sample count.

**What the choice gives up, and how to get it back.** Per-sample shading was the only mechanism that
gave a `discard`-derived analytic silhouette, and an analytic clip-plane cut, any MSAA coverage.
After the switch the orthographic-sphere MSAA render still resolves 10 partially covered pixels, but
those are where the proxy quad itself is partially covered; the surfel and cylinder/cone renders show
none. `tests/renderer/render_test.cpp` therefore stops asserting rim coverage for the analytic cases:
`analytic_msaa_interior()` asserts the invariant that does hold (opaque pixels whose whole 3x3
neighbourhood is opaque are byte-identical to the single-sample render, plus the existing
ID/center-depth invariance), while the plain-point case keeps `edges > 0`.
`tests/viewer/clipping_test.cpp` now requires `partial == 0` across an analytic cut and says so in a
comment, so that check inverts the moment real coverage returns. The intended replacement is analytic
alpha-to-coverage: compute each boundary's coverage from `clamp(0.5 + d / fwidth(d), 0, 1)` in the
fragment shader and set `alphaToCoverageEnable`, which buys the same sample-correct rim at one shading
pass per pixel and keeps center-sample semantics for the single-sample and ID passes because
`cov > 0.5` is exactly "the sample point is inside". Not implemented in this batch.

**Still open, not explained by this batch.** At 1 sample - where none of these flags are involved -
Vulkan plain points reproducibly measure 92.1 / 64.7 / 119.8 fps against OpenGL's 126-139 / 119.5 /
238-272, i.e. a 1.5-1.9x deficit roughly the size of the extra 8-byte `R32G32_UINT` ID attachment the
Vulkan color pass always writes (16 bytes per fragment against OpenGL's 8). That is a quantity match,
not a measurement: the hypothesis needs its own experiment. Note also that Vulkan presents through
`VK_PRESENT_MODE_MAILBOX_KHR` while OpenGL sets `glfwSwapInterval(1)`, so rows that cluster near 120
are the display cap rather than throughput, and an unpaced offscreen OpenGL window is not directly
comparable there.

**Validation (2026-11-16, macOS, Apple M4 Pro, MoltenVK, Release, serial).** Vulkan
`build-vulkan-check` 150/150 and OpenGL `build-opengl-check` 116/116, both green with no flakes,
after rebuilding both trees (`render_device.h` and `render_test.cpp` are shared). A comment-only
correction to the impostor pipeline note was re-validated on the six tests that read that path
(`vulkan.render`, `vulkan.clipping`, `vulkan.picking`, `vulkan.pointselection`,
`vulkan.pointselectionviewer`, `vulkan.clippingplane`). Linux/Windows/CI remain separate gates, and
the feature's absence there is no longer a correctness question at all.

### 2026-11-16 — batch 88: baked AO colors live in "v:ao_color"

**Scope.** `SurfaceMeshAmbientOcclusion::colorize()` wrote `color * ao` into the generic vertex
color property `v:color`, which hid what the colors were. It now writes them into the vertex color
property `v:ao_color`; `bake()` keeps storing the scalar occlusion term in `v:ao`, so the two
results coexist and a mesh can be baked and colorized repeatedly. Tutorial 501's baked view and
Mapple's Compute Ambient Occlusion command display `v:ao_color`. Mapple's Rendering-panel
color-scheme combo recognizes `_color` names in addition to `:color`, so the baked colors can be
reselected after switching the drawable to uniform coloring. The algorithm test now checks the new
property name, that the scalar `v:ao` survives colorize, and that `v:color` is not written.

**Validation (2026-11-16, macOS, serial).** OpenGL `build-opengl-check` 116/116 and Vulkan
`build-vulkan-check` 150/150, both green, no flakes; every target was rebuilt in both check trees
and in `cmake-build-release`. `algo.surface_mesh_ambient_occlusion` also passed alone. Mapple was
launched in all three trees ("Mapple UI ready" in the log), and `easy3d/util/version.h` is
unchanged. The menu/dialog flow was not scripted. Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 89: logger outlives the viewer teardown

**Scope.** Closing Mapple on the OpenGL release build terminated with `libc++abi: terminating with
uncaught exception of type std::__1::system_error: mutex lock failed: Invalid argument`. The message
came from `Viewer::~Viewer()`, which calls `cleanup()` and then logs "viewer terminated. Bye!"; the
log dispatcher forwards that message to whatever `logging::Logger` is registered. `MappleViewer` is
both the registered logger and the viewer subclass, and C++ destroys a derived class's own members
(its `log_mutex_`) before destroying base subobjects. The base `Viewer` destructor therefore logged
through a `Logger` whose owner's mutex was already dead, and the `std::lock_guard` threw inside the
dispatcher's `noexcept` `handle()`, so `std::terminate` followed. The `Logger` base now has a
`virtual ~Logger()` that clears the global pointer if it still names `this`, so messages logged by a
logger's own base-class destructors are simply dropped (the file log still receives them - the error
log callback is separate). The trailing-line-break trim in `Dispatcher::handle` was also reading
`msg.back()` before checking `msg.empty()`, which is undefined for an empty message; the operands are
now ordered. No API changes for callers: `Logger` subclasses other than the two in-tree ones now
compile with a virtual destructor they did not declare, so all targets were rebuilt.

**Validation (2026-11-16, macOS, Release, serial).** Rebuilt every target in `build-opengl-check`,
`build-vulkan-check` and `cmake-build-release` (the `Logger` vtable changed). OpenGL
`build-opengl-check` 116/116 and Vulkan `build-vulkan-check` 150/150, both green with no flakes. The
crash was reproduced on a clean exit of the release OpenGL Mapple before the fix (exit 134, lldb
backtrace through `logging::Dispatcher::handle`) and the same path now exits 0 with "viewer
terminated. Bye!" still present in `Mapple-imgui.log`; the Vulkan tree exits 0 as well. Mapple was
launched in all three trees after the final rebuilds ("Mapple UI ready" in each log), and
`easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 90: rendering settings stream API and effect state in easy3d::setting

**Scope.** `easy3d::setting::save()` and `setting::load()` now take a caller-owned
`std::ostream&`/`std::istream&` instead of a file name: `save` returns `output.good()` and
`load` throws on invalid JSON, so a library caller decides where the JSON lives. The header
documentation was rewritten for the stream contract (the old text still described writing a
file), and the Python bindings kept their file-name conveniences by opening the file in the
lambda. Mapple's `AppSettings` no longer keeps its own copy of the effect switches and
parameters: `effect_ao_enabled` and `effect_shadow_pattern` were added to `easy3d::setting`
next to the existing `effect_*` globals, all four switches and the pattern are serialized in
the "effect" group, and Mapple now persists the whole rendering state through
`setting::save`/`setting::load` into `rendering.json` in the app config directory, leaving
`settings.ini` with UI state only. The Rendering panel, the effect setters and the startup
restore read and write those globals.

**Also fixed:** `MappleViewer::draw()` treated "transparency enabled but no visible triangle
surfaces" as "fall through to the next effect"; with neither AO nor shadow alive the chain
reached `edl_->begin()` with a null `edl_`. The first frame of a restored transparency
session with no model loaded therefore crashed inside `EyeDomeLighting::begin()` (crash
report from the CLion run, EXC_BAD_ACCESS at 0xcc, stack `MappleViewer::draw()` →
`EyeDomeLighting::begin()`). The transparency branch now draws the plain scene itself, and
the EDL branch is guarded by `edl_`.

**Validation (2026-11-16, macOS, serial).** Every target was rebuilt in `build-opengl-check`,
`build-vulkan-check` and `cmake-build-release`. OpenGL `build-opengl-check` 116/116 and
Vulkan `build-vulkan-check` 150/150, both green with no flakes. A scratch probe linked
against the release library round-tripped `setting::save`/`load` and confirmed
`effect_ao_enabled`, `effect_shadow_pattern` and `effect_ao_intensity` survive. Mapple
restored a seeded `rendering.json` at launch (log: "rendering settings loaded from ...",
"ambient occlusion enabled"), and a graceful Alt+F4 exit wrote it back ("rendering settings
saved to ..."), with `settings.ini` holding only UI state. The transparency-without-surfaces
case was run on both backends with the fixed build: the window stays up and Alt+F4 exits
cleanly. `easy3d/util/version.h` is unchanged. UI clicks were not scripted. Linux/Windows/CI
remain separate gates.

### 2026-11-16 — batch 91: Mapple promoted, Qt app renamed Mapple-Qt

**Scope.** The ImGui Mapple is now the app that carries the name: `applications/Mapple-imgui`
moved to `applications/Mapple` with CMake target and binary `Mapple` (window title "Mapple -
OpenGL"/"Mapple - Vulkan" from the existing `APP_TITLE` definition), and the Qt application
moved to `applications/Mapple-Qt` with target `Mapple-Qt` (still OpenGL only, still behind
`Easy3D_ENABLE_QT`; its `PROJECT_NAME` follows the directory name, and the macOS bundle
plist now lands under the target's own binary directory). Both moves use `git mv`. The
per-user configuration directory follows the name: `AppSettings` writes to
`.../Mapple` (`~/Library/Application Support/Mapple`, `%APPDATA%\Mapple`, or
`$XDG_CONFIG_HOME/Mapple`) and, on the first run, copies `settings.ini` and
`rendering.json` from the old `.../Mapple-imgui` directory when the new files do not exist,
so recent files, panel layout and rendering state survive the rename. The log file is now
`<build>/bin/Mapple.log`. README, `docs/mapple.md` (status, code structure, Phase 4 wording)
and the application CMake gate were updated for the new names; historical changelog and
batch entries keep the old paths as written. Retirement of `Mapple-Qt` is deferred until a
final capability pass over the Qt dialogs.

**Validation (2026-11-16, macOS, serial).** All three trees were reconfigured (new targets)
and fully rebuilt; the release tree, which has Qt enabled, produces `Mapple-Qt.app` next to
`Mapple`. OpenGL `build-opengl-check` 116/116 and Vulkan `build-vulkan-check` 150/150, both
green with no flakes. The Mapple binary launches on OpenGL and Vulkan with "Mapple UI ready",
writes `Mapple.log`, and reads `~/Library/Application Support/Mapple` (the Debug tree's
Vulkan run already used the renamed target). Stale pre-rename artifacts in the build trees
(`Mapple.app`, `Mapple.ini`, `Mapple-imgui.log`) were removed. `easy3d/util/version.h` is
unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 92: Mapple camera state files

**Scope.** `applications/Mapple` gains the last capability picked from the Qt pass:
Camera > Save View State... / Restore View State..., placed below Copy/Paste View.
A `.view` file now stores the window size and position, the background color, the
projection type, the camera's clipping/near coefficients, scene radius and center,
field of view, position, orientation and pivot point, and the manipulated-camera-frame
sensitivities (rotation, translation, wheel, zoom, zooms-on-pivot) plus
`zooms_on_pivot_point`. The file is JSON written/read with the vendored nlohmann
already used for `rendering.json`. Typed readers ignore a missing or mistyped key, so
an older or partially hand-edited file restores the parameters it contains; the
orientation is normalized and rejected when degenerate. Restoring resizes the window
first so the camera aspect follows, applies the saved window position only when it
lies within a connected monitor's work area (`glfwGetMonitorWorkarea` through the
app's GLFW copy), resets the background, then the camera, and stops camera-path
playback so it cannot overwrite the restored view on the next frame. Saving starts
from `<model>.view` and moves `AppSettings::data_directory` to the chosen file's
directory, as the Qt app did. The Qt text format (row-based `<camera>` section,
including the deprecated `.state` variant) is intentionally not read: the two apps
keep separate formats.

**Validation (2026-11-16, macOS).** Mapple was rebuilt in `build-opengl-check` and
`build-vulkan-check`; both binaries launch and log "Mapple UI ready" (OpenGL and
Vulkan), and the OpenGL smoke instance exited through Alt+F4. The change is confined
to the application, the library is untouched, so the 116/150 suites were not rerun
(Mapple-only scope), and the save/restore dialogs were not scripted. The release tree
was not rebuilt. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain
separate gates.

### 2026-11-16 — batch 93: Mapple Rendering panel redesign

**Scope.** `applications/Mapple`'s Rendering panel is restructured around a drawable
list and one editor instead of a repeated styling block per drawable. The scene-wide
controls stay at the top (background swatch, perspective/orthographic radios, and the
Effects and Clipping Plane sections each collapsed to one header whose title names the
running effect or "Clipping Plane (on)"; the headers carry a stable `###id` so the
changing title does not reset their expanded state). The notes those sections used to
print moved into tooltips. Below them, the active model's drawables appear one line
each: visibility checkbox, uniform color swatch, drawable name and the current color
scheme right-aligned. The line is a full-width `Selectable` drawn underneath the
checkbox and swatch, so clicking anywhere else selects the drawable and hidden
drawables render dimmed. A single editor below the list shows the selected drawable:
the unchanged color-scheme combo with its scalar-field controls (colormap,
discrete/stripes, clamp range) and the type-specific controls (smooth shading,
opacity, back color for triangles; width for lines; size, back color for points).
The selection is stored by drawable name, the key the scalar styles already use, so
it survives the `Renderer::update()` calls that recreate drawables. Picking a color
in a row's swatch is an explicit request for uniform coloring; previously the color
edit sat beside the scheme combo on every drawable and silently reset scalar
coloring. The library is untouched; `MappleViewer` gains one member,
`active_drawable_name_`.

**Validation (2026-11-16, macOS).** Mapple was rebuilt in `build-opengl-check` and
`build-vulkan-check`; both binaries launch and log "Mapple UI ready" (OpenGL and
Vulkan). The panel was checked on the OpenGL instance with a point cloud and a
surface mesh: all five drawables of the mesh listed their visibility, color, name and
scheme, and the selected row's editor appeared below. The Vulkan window opened behind
the running OpenGL instance and was not re-checked visually. The change is confined
to the application, so the 116/150 suites were not rerun (Mapple-only scope); no
clicks were scripted. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain
separate gates.

### 2026-11-16 — batch 94: Rendering editor controls (imposters, lighting, highlight range)

**Scope.** `applications/Mapple`'s drawable editor gains the first group of the missing
per-drawable controls, all mapped to existing library calls. A `Lighting` combo maps
`State::lighting()` and `State::lighting_two_sides()` onto the three modes the
half-open pair encodes: Unlit, Front, Front and back; the `Back color` checkbox
(and its swatch) is disabled unless the drawable is two-sided, since the back color
only applies then, and a tooltip says so. Line drawables get an `Imposter` combo
(Plain/Cylinder/Cone) over `LinesDrawable::set_impostor_type`; point drawables get
Plain/Sphere/Surfel over `PointsDrawable::set_impostor_type`. A `Highlight range`
block (checkbox plus `From`/`To` drag fields) calls `State::set_highlight_range` with
the two ends sorted and clamped to zero, and `State::set_highlight(true)`; unchecking
clears the range to `(-1, -1)` and turns the highlight off. Ranges are stored
`[model][drawable name]` like the scalar styles (they survive `Renderer::update()`),
erased in `forget_model`, and a new `MappleViewer::has_configured_highlight` makes the
CLICK-mode hover picking aid yield: it no longer overwrites the range of a drawable
the panel owns, and enabling a range on the currently hovered drawable clears the
hover bookkeeping. The library is untouched.

**Validation (2026-11-16, macOS).** Mapple was rebuilt in `build-opengl-check` and
`build-vulkan-check`; both binaries launch and log "Mapple UI ready (OpenGL/Vulkan)".
The panel was checked on OpenGL with `bunny.ply` (the faces editor showed the
Lighting combo reading "Front and back", the back-color checkbox and the highlight
From/To fields) and with a point cloud (`001.ply`: Imposter reading "Plain" plus the
size field). The Vulkan instance was checked the same way this time — its window was
captured by window id while CLion held focus, and the panel matched the OpenGL one.
The change is confined to the application, so the 116/150 suites were not rerun
(Mapple-only scope); no clicks were scripted. `easy3d/util/version.h` is unchanged.
Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 95: Rendering editor texture and vector-field controls

**Scope.** The last two controls from the Rendering panel list, both implemented in
`applications/Mapple` on top of existing library helpers. For a drawable colored by
texture coordinates the editor now shows a `Texture` block: the image currently in
use, a `Choose...` button opening the native dialog on `resources/textures/`
(shortening the name rather than drawing it under the button), a `Discrete` checkbox
with a `Stripes` slider over `TextureManager::request(file, num_stripes, REPEAT,
LINEAR)`, and `Repeat`/`Fraction` drag fields over `State::texture_repeat()` and
`texture_fractional_repeat()` (100 fractional repeats make one whole repeat). The
chosen file and stripe count live in a `TextureStyle` map keyed `[model][drawable
name]`; selecting a texture scheme re-applies that style instead of the renderer's
default checkerboard, and a drawable that already carries a file texture seeds the
file field from `Texture::name()`. Every drawable also gets a `Vector field` combo
listing the vec3 properties at the location its primitive type samples (vertices for
points, edges for lines, faces for triangles; positions and colors excluded; graph
models are excluded because `buffer::update` has no vector-field variant for them)
plus a `Scale` drag. Selecting a field creates a `vector - <field>` lines drawable
that every drawable showing that field shares; its update function calls
`buffer::update` for the model type and reads the scale from a per-field map at
update time, so scale edits only need `Drawable::update()` and survive
`Renderer::update()` recreations. `Disabled` hides the shared drawable, a field that
disappears after processing clears the selection and hides the arrows, and
`forget_model` erases the three new maps. The library is untouched.

**Validation (2026-11-16, macOS).** Mapple was rebuilt in `build-opengl-check` and
`build-vulkan-check`; both binaries launch and log "Mapple UI ready
(OpenGL/Vulkan)". Two temporary env-gated probes (removed afterwards; no probe code
remains) exercised both features on OpenGL with
`room.obj`: one selected `f:normal` at startup, which created the
"vector - f:normal" row, drew its arrows and filled the combo and scale; the other
quantized the texture (`Discrete` checked, 8 stripes). The final probe-free build
was checked on both backends with the same model: texture block reading
"checkerboard.png", Repeat 5, Fraction 0, Vector field "Disabled". The change is
confined to the application, so the 116/150 suites were not rerun (Mapple-only
scope); no clicks were scripted. `easy3d/util/version.h` is unchanged.
Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 96: Rendering panel shows only controls that apply

**Scope.** Two refinements of the Rendering panel, both in `applications/Mapple`.
First, the drawable editor now hides a control while its property cannot take effect
instead of showing it disabled: `Smooth shading` only while the drawable is lit;
`Back color` only for two-sided lighting and only with lighting (an unlit pass shades
neither side, though the flag survives); `Opacity` only while the Transparency effect
is on, because no other pass applies alpha and the Vulkan renderer rejects an opacity
other than 1 without it; the highlight From/To fields only while the range is
enabled; the AO radius/intensity/bias fields only while ambient occlusion is on and
the shadow pattern/light distance/softness/darkness fields only while the shadow is
on; and the clipping-plane guide, cross-section and thickness controls only while the
plane is enabled (thickness only with a cross section) with the guide color only
while the guide is visible. Second, the "vector - <field>" lines drawables that batch
95 creates to draw field arrows are rendering aids of the field selection, not
drawables of the model, so they are filtered out of the Rendering panel's drawable
list and of the Models tree (which list only the model's own drawables); the arrows
remain visible and are still controlled by the `Vector field` combo. Identification
uses the panel's own "vector - " name convention, so it holds even if the drawable was
created outside the combo path. The library is untouched.

**Validation (2026-11-16, macOS).** Mapple was rebuilt in `build-opengl-check` and
`build-vulkan-check`; both binaries launch and log "Mapple UI ready
(OpenGL/Vulkan)". The gated editor was checked on OpenGL with `room.obj` (no Back
color, Opacity or highlight fields where they do not apply) and on Vulkan with
`bunny.ply` (default two-sided faces show Back color while Opacity and the highlight
fields stay hidden). A temporary env-gated probe (removed afterwards, with its
`<cstdlib>` include) called `show_vector_field(model, "f:normal", State::FACE)` at
startup: the window-id capture showed the arrows drawn and no "vector - f:normal" row
in either the Rendering list or the Models tree. The probe-free builds on both
backends list faces, edges, borders, vertices and locks only. The change is confined
to the application, so the 116/150 suites were not rerun (Mapple-only scope); no
clicks were scripted. `easy3d/util/version.h` is unchanged.
Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 97: Snapshots save their view state

**Scope.** A successful snapshot in `applications/Mapple` now writes the viewer state
to `<image>.view` next to the image through `save_view_state(path)` (the Camera menu's
Save View State... shares that writer), so an existing camera can be restored and a
figure re-rendered after an algorithm change. The `.view` JSON gains a `snapshot`
object holding the Snapshot dialog's scale, samples, background choice and frustum
expansion; restoring applies them with the dialog's own limits, and a file without the
block or key keeps the current values. The state restore sets a flag so opening the
dialog afterwards does not re-seed the sample count from the window. The save block
calls `save_view_state` directly and relies on its success/error logging instead of
opening a throwaway ofstream, so a duplicate log line and a possible empty leftover
file are gone. The library is untouched.

**Validation (2026-11-16, macOS).** Mapple was rebuilt in `build-opengl-check` and
`build-vulkan-check`; both binaries launch and log "Mapple UI ready
(OpenGL/Vulkan)". Temporary probes (removed afterwards; the only `getenv` left in the
app is the pre-existing `XDG_CONFIG_HOME` one) exercised the round trip on OpenGL: the
save run resized the window to 1200x800, moved the camera to (3.7, -2.1, 84) and set
scale 2.5, samples 7, white background and no frustum expansion, then called
`save_view_state("/tmp/mapple-probe.view")`; the file contained the window, camera and
`snapshot` block. A fresh process restored the same file and logged window 1200x800,
the same camera position and 2.5 / 7 / 1 / false, with the window visibly resized. The
change is confined to the application, so the 116/150 suites were not rerun
(Mapple-only scope); no clicks were scripted. `easy3d/util/version.h` is unchanged.
Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 98: macOS open dialog filters and the `.view` header

**Scope.** Two fixes. First, the macOS backend of the vendored
`3rd_party/portable_file_dialogs/portable_file_dialogs.h` builds its open filter as
AppleScript `choose file ... of type {...}`, and `choose file` reads a four-character
string as a classic file type code rather than a filename extension. The view-state
dialog's only pattern, `*.view`, therefore became `of type {"view"}`, which matched
nothing and disabled every file in the panel (`.jpeg` failed the same way, while
three-letter extensions such as `ply` and five-character ones worked). Four-character
extensions are now left out of the `of type` list; when none remains the panel lists
all files and the caller validates the selection, matching what the "All Files" entry
already does on macOS. Three-character and five-or-more-character extensions filter
exactly as before. Second, `save_view_state` in `applications/Mapple/ui/menu.cpp`
writes the state through `nlohmann::ordered_json` with `saved` inserted first, so the
timestamp headers the file; the remaining fields keep the alphabetical order `dump`
gave them.

**Validation (2026-11-16, macOS).** Standalone probes first established the AppleScript
rule: `of type {"view"}` and `of type {"jpeg"}` disabled every file, `{"ply"}` enabled
the `.ply` test file and `{"viewx"}` enabled the 5-character one. Both check trees were
rebuilt in full and their suites run serially: OpenGL 116/116; Vulkan 149/150 with
`vulkan.viewerloop` timing out, which passed in isolation in 1.04 s; the one allowed
full rerun hit two other desktop flakes (`vulkan.realcamera` failed,
`vulkan.portableselection` timed out), both passing together in isolation in 1.45 s —
the known windowed-run focus flake. A `/tmp` probe linked against each tree's rebuilt
`libeasy3d_util` called `dialog::open` with the app's view-state filters on a folder
holding `.view`, `.jpeg`, `.ply` and `.txt` files: the window-id captures showed all
four enabled, and a type-select plus Return returned
`/private/tmp/aaa_dialogtest/testa.view` on both backends. A temporary probe in
`MappleViewer::init()` (removed afterwards) wrote `/tmp/ordered.view`, which starts
with `saved` followed by the alphabetical fields. Mapple was rebuilt in both trees
after the probe removal and launched on both backends ("Mapple UI ready
(Vulkan/OpenGL)"); menu clicks and the app's own restore dialog were not scripted.
`easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 99: Models panel keeps only the models and the clicked model's info

**Scope.** `applications/Mapple/ui/panels.cpp` only. The Models panel no longer repeats
every drawable with a visibility checkbox (the Rendering panel's drawable list owns
visibility); the per-model tree nodes became a flat list of selectable names, the
active row highlighted, with the same context menu (Fit to this model, Delete). Clicking
a name activates the model and draws its info - path, vertex/edge/face or point counts,
bounding box, and the collapsible property listing - directly below that name,
indented; clicking another name moves the block there. The separate "Model Info"
collapsing section above the list is gone, and the background-processing notice now
appears in the same place for the model being processed. The bottom Fit/Delete buttons
are unchanged. The library is untouched.

**Validation (2026-11-16, macOS).** The shared `build-opengl-check` and
`build-vulkan-check` trees could not relink at validation time: `easy3d/util/setting.cpp`
was mid-edit in the working tree (`nlohmann::ord settings;`, a half-typed identifier
from a concurrent edit), and that file belongs to `easy3d_util`. `ui/panels.cpp` was
compiled with each check tree's own Mapple compile flags and linked against that tree's
remaining objects and libraries into `/tmp/Mapple-vk-test` and `/tmp/Mapple-gl-test`.
Both launched with `bunny.ply` and `fountain/pointcloud.ply`: the Models panel lists
just the two names (active row highlighted) with the info block below it and no
drawable checkboxes or Model Info header; relaunching with the arguments reversed
moved the info under the other name, so it follows the active model. The Rendering
panel still lists the drawables with their visibility checkboxes. The change is
confined to the application, so the 116/150 suites were not rerun. No clicks were
scripted. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate
gates.

### 2026-11-16 — batch 100: settings file covers every setting and prints shortest floats

**Scope.** `easy3d/util/setting.cpp` only. `setting::save` and `setting::load` were
compared against the declarations in `easy3d/util/setting.h`: all 66 variables are
written and read, and the two lists are identical - nothing is missing in either
direction. Serialization now writes every float as the shortest decimal that converts
back to the same float (one to nine significant digits, verified with `strtof`), instead
of json's exact double expansion: `0.800000011920929` becomes `0.8` and
`0.045000001788` becomes `0.045`, while values such as one third keep `0.33333334`.
Colors go through the same helper in the vector `to_json`, and scalars/ints/bools
through a `json_value` overload set used by the `ENCODE` macro; `load` is unchanged and
reads both the old long and the new short numbers.

**Validation (2026-11-16, macOS).** Both check trees were fully rebuilt and the suites
run serially: Vulkan 150/150, OpenGL 116/116. A `/tmp` probe linked against
`build-vulkan-check/lib` (removed afterwards) saved to a stringstream, reset five
values, and reloaded: the output contains all 66 keys, and a 0.8 color, the 0.045 AO
radius, 64 shininess, 1/3, 1e-7 and 123456.789 compare bit-equal after the round trip;
the text shows `0.8`, `0.045`, `0.33333334`, `1e-07` and `123456.79`. Menu/UI not
scripted. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-16 — batch 101: analytic MSAA coverage for impostor silhouettes and clip cuts

**Scope.** `resources/shaders/vulkan/points.frag`, `resources/shaders/vulkan/lines.frag`,
the pipeline builder in `easy3d/renderer/backends/vulkan/render_device.cpp`, and the two
checks batch 87 left inverted (`tests/viewer/clipping_test.cpp`,
`tests/renderer/render_test.cpp`). This is the follow-up batch 87 named: per-sample
shading was removed because it cost 8x on a 479k sphere cloud, and the discarded
analytic silhouettes and clip cuts were left without MSAA coverage.

**Design.** On the multisampled color pass only, the impostor fragment shaders compute
analytic coverage and `alphaToCoverageEnable` turns the fragment's first color-output
alpha into a sample mask - one shading pass per pixel, no per-sample invocation. A
`layout(constant_id=0) const bool single_sample = true` specialization constant selects
the mode per pipeline: `VK_TRUE` on the single-sample color and picking pipelines keeps
the exact center-sample `discard` rule, so object IDs and depth never depend on
screen-space derivatives; `VK_FALSE` on the two multisampled impostor pipelines (line
impostors and sphere/surfel impostors - triangles, wide lines and plain points do not need
it) enables `clamp(0.5 + d/fwidth(d), 0, 1)` ramps on every boundary: the sphere and
surfel discriminants, the surfel disc radius, the line barrel quadric, the two cap
rims, and each clip plane. A coverage above 0.5 means the pixel-center sample is inside,
so the 1-sample rule and the 4-sample mask agree at pixel centers. The multisample state
is reset at the top of every pipeline iteration (and after the loop) because `ms` and
`stages[]` outlive the loop; a branch that did not reset them would silently leak
alpha-to-coverage into the triangles and lines built afterwards.

Two shader details follow from derivatives being undefined in non-uniform control flow.
The line shader hoists the barrel discriminant (still the cancellation-free
`positive - negative` cross-product form) and the cap-rim fields out of the per-fragment
cap tests into uniform control flow. The cap rims are conics in the pixel's ray
direction - the plane-space field `R^2 - |p-c|^2` runs to infinity for a nearly edge-on
cap, so its screen derivative is unbounded and the ramp aliases far from the rim -
while the ray-space field keeps the same zero set, stays quadratic, and is negative
inside the projected rim. A cap pixel that also lies on the barrel is covered by both
surfaces, so the cap ramp is unioned with the barrel's (`side_visible`) instead of
cutting a seam across a barrel the cap plane merely grazes.

A fragment whose center just misses an outline is shaded at the tangent point so the
mask has a surface to sample; the barrel's closest approach is `-b/a` because the
quadric is `a t^2 + 2 b t + c`. The first implementation wrote `-b/(2a)`, which halves
the parameter and lands inside the finite axial range: rays that graze the infinite
barrel behind the base plane were accepted and shaded, and the 4x width-100 perspective
cylinder painted about 32 px beyond each end as lens-shaped arcs. With the correction
the tangency is outside the axial range and the fragment discards. The cap candidates
also now require `t >= 0` (a cap plane behind the eye can no longer win a depth
comparison against nothing), which is a 1-sample fix as well.

**Validation (2026-11-16, macOS, Apple M4 Pro, MoltenVK, Release, serial).** Both check
trees were fully rebuilt and the suites run serially: Vulkan 150/150 in 144 s, OpenGL
116/116. The three touched Vulkan tests were also run from a scratch directory:
`easy3d_vulkan_clipping_test` now requires `partial > 0` across the analytic cut and
passes, `easy3d_vulkan_test` requires `edges > 0` for the analytic point silhouette and
still holds its 3x3-interior invariance, and `easy3d_portable_pick_test` reports
identical 1x/4x bounds for all four width-100 snapshots (sphere ortho 100x100, cylinder
ortho 136x100, sphere perspective 103x103, cylinder perspective 163x103), with the lens
arcs gone and the row spans matching within one antialiased pixel. Cost, measured with a
temporary sphere-impostor copy of `easy3d_point_benchmark_test` (fountain, 479k points,
point size 15, 1600x917, 4 samples; removed afterwards): 22.4-23.0 fps with
alpha-to-coverage off against 13.4-15.0 fps with it on (about 43.6 -> 66.5 ms/frame at
the least-contended pairs, roughly 1.5x), where per-sample shading measured 1.6 against
13.0 fps in batch 87. The host carried unrelated CPU load during some runs (outliers
down to 5.6 fps with A2C and 12.4 fps without), so only the best-behaved pairs are
quoted. The plain-point,
wide-line and ID-pass paths are untouched. `easy3d/util/version.h` is unchanged.
Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 102: plain-point deficit is a present-cap and point-size-clamp artifact (no code change)

**Scope.** A ToDo follow-up to batch 87: at a single sample the plain-point rows
(92.1/64.7/119.8 fps against OpenGL's 126-139/119.5/238-272) were 1.5-1.9x short on
Vulkan, and the always-written 8-byte `R32G32_UINT` ID attachment of the Vulkan color
pass was the leading hypothesis. The controlled experiment was a temporary probe in
`easy3d_point_benchmark_test` (window size, point size, camera distance and sample count
selected by environment variables, plus a hidden-cloud mode that measures the fixed
per-frame cost) and a probe in `render_device.cpp` that set `blend[1].colorWriteMask = 0`
for `PassKind::color_ids`; both attachments share blend state, so this needs no
`independentBlend` feature. Both probes were removed afterwards and no production code
changed. All rows below are the fountain cloud (479k points), 1600x917 unless stated,
single sample, measured with the Release binaries of `build-vulkan-check` and
`build-opengl-check`.

**ID writes.** Point size 60, 4800x2752 logical, camera at +3R, two runs each way:
vulkan-native 15.25/15.03 ms with the ID writes and 15.40/15.88 ms with them masked,
vulkan-expanded 20.13/20.06 against 20.36/20.69. Masking the 8 bytes per fragment neither
helps nor hurts beyond the ~5% run-to-run noise, so the ID write is not the cost.

**Present interval.** The Vulkan window path reports 119.7-120.1 fps (8.33 ms) whenever a
frame is cheaper than the 120 Hz refresh interval: every 1600x917 size-15 row at
k = +3R/+1R/+0.2R (4 samples), 4800x2752 at single sample with sizes 1 and 30, and the
empty hidden scene at 4800 and 6400 all returned 8.33-8.42 ms. A Vulkan row in that band
only says "cost <= 8.3 ms"; it cannot be compared with an uncapped OpenGL number. OpenGL reached
239-488 fps in the light rows, so its 8.32-8.46 ms heavy rows are not a shared cap.

**Point-size clamp.** `GL_POINT_SIZE_RANGE` is 1..64 physical pixels on this Mac and the
OpenGL backend passes `point_size * dpi`, so at DPI 2 any logical size above 32 is
clamped. The row that looked like a 2x plain-point deficit (vulkan-native 16.71 ms against
OpenGL 8.34 ms at 6400x3670, size 60) drew 120-px points on Vulkan and 64-px points on
OpenGL; it is not a like-for-like comparison.

**Like-for-like.** At logical size 30 (60 physical on both) and equal covered pixels
(13,683,271 Vulkan against 13,683,281 OpenGL, counted through the ID capture), both
configurations above the 8.33 ms present interval: 6400x3670 vulkan-native 9.59 ms against
OpenGL 9.86 ms (104.3 against 101.4 fps), 8000x4585 vulkan-native 13.49 against 13.25 ms
(74.1 against 75.5 fps). At 6400x3670 the six-vertex expanded path costs 14.01 ms, or
1.46x the native path, and at 8000x4585 17.63 ms, or 1.31x, which is its extra vertex
work rather than a backend overhead.

**Conclusion.** At a single sample and equal physical footprint the Vulkan plain-point
path is at parity with OpenGL, the ID attachment is not a performance factor, and the
recorded 1.5-1.9x band mixes the 120 Hz present interval with point-size-clamp
comparisons. The scratch viewer that produced the band no longer exists (the follow-up
re-measured on the current harness), and today the same nominal settings stay at the
120 fps floor, so no remaining difference can be attributed further; no code change is
made. The expanded six-vertex point path and the analytic impostor paths are unaffected.

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK, Release).** Both check trees were
rebuilt from the restored sources after the probes were removed; `viewer.pointbenchmark`
passes in both (Vulkan 21.6 s, OpenGL 10.3 s). No source or test changed, so the suites
were not re-run. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate
gates.

### 2026-11-17 — batch 103: Mapple switches between transparency methods

**Scope.** Mapple's Rendering panel hardcoded `DualDepthPeeling` for the Transparency
effect, while the renderer also offers `AverageColorBlending` (fast, order-free
approximation) and `PerPixelLinkedListsOIT` (exact order-independent result). The Effects
section now carries a Method combo, and the one parameter each method has is editable next
to it. The choice and the parameters persist with the other rendering settings.

**Design.** Three settings join `effect_transparency_enabled` in `easy3d::setting`:
`effect_transparency_method` (0 average color blending, 1 dual depth peeling - the
default, so existing sessions behave as before - and 2 per-pixel linked lists),
`effect_transparency_peels` (default 4; 0 means no explicit bound) and
`effect_transparency_fragments` (default 8, the per-pixel node-pool capacity). They are
encoded and decoded with every other effect key, so a rendering.json written before this
change keeps its behavior and takes the defaults for the three new keys.
`MappleViewer` keeps the effective method in `transparency_method_`; `create_transparency()`
builds the matching effect and applies the saved parameter, and `set_transparency_method()`
rebuilds the effect only when it is running and the method actually changed.
`apply_effect_parameters()` pushes later slider edits, calling `set_max_peels()` only when
the value differs because that setter logs each call. Availability is decided by
`transparency_method_supported()`: the linked lists need SSBOs and atomics, so Vulkan or
OpenGL 4.3+; macOS OpenGL is limited to 4.1, where the combo entry is disabled with a
tooltip and a method persisted as 2 falls back to peeling at startup with a warning. The
sliders write the setting on every change but reach the effect on release
(`IsItemDeactivatedAfterEdit`), so dragging does not flood the log. Peeling layers slide
from 0 to 16 and show "unbounded" at 0, matching `set_max_peels()`.

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK/OpenGL, Release, serial).** Both
check trees were fully rebuilt and the suites run serially: Vulkan 150/150 in 168 s,
OpenGL 116/116 in 60 s. Smoke launches confirm each backend starts: on Vulkan the running
app switched live from peeling to per-pixel linked lists and then to average color
blending with no errors in Mapple.log, and a session started with
`effect_transparency_peels = 0` reported "maximum number of peeling layers: 0"; on OpenGL
a persisted method 2 logged the fallback warning and constructed dual depth peeling.
`easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 103 follow-up: the Layers slider reaches the running effect

**Problem.** Changing the number of layers for dual depth peeling did nothing, observed
with `torusknot.obj`. The setting was stored - switching the method away and back
constructed the effect with the new value ("maximum number of peeling layers: 16" in
Mapple.log) - but the peeling object that was already running kept its old bound.

**Cause.** Both transparency sliders checked `IsItemDeactivatedAfterEdit()` inside the
`if (ImGui::SliderInt(...))` change branch. ImGui's slider clears its active id on the
release frame without computing a new value (`SliderBehaviorT`:
`if (!g.IO.MouseDown[0]) { ClearActiveID(); } else { ... set_new_value = true; }`), so the
change branch does not run on the very frame on which the item reports deactivation. A
headless replay of a drag/release on a slider (null backend, mouse-active state entered
directly) pins that frame: `changed=0, deactivated_after_edit=1`.

**Fix.** The deactivation check moved outside the change branch for both "Layers" and
"Fragments/pixel" in `panels.cpp`. The setting still updates on every change, and the
effect is pushed once on release, which keeps `set_max_peels()` from logging every drag
step. The layer count itself was never broken in the device: a Vulkan pixel probe of
`torusknot.obj` at opacity 0.6 (800x600, one sample) measures 18.07% differing pixels
between 1 and 4 layers (mean |d| 9.5), 4.93% between 2 and 4 (mean 1.3) and only 0.07%
between 4 and 16 (mean 0.00) - at 0.6 opacity the fifth and later layers each contribute
under 2%, so raising the bound above the knot's visible depth complexity is expected to
look identical.

**Validation (2026-11-17, macOS, Apple M4 Pro).** Mapple-only change: the app was rebuilt
in `build-vulkan-check`, `build-opengl-check` and `cmake-build-debug`, and smoke launches
with `torusknot.obj` start cleanly on both backends ("Mapple UI ready", mesh loaded, no
warnings). The two probes were scratch builds in /tmp, not part of the tree.
`easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 104: the Viewer no longer owns a KeyframeInterpolator

**Problem.** `Viewer` carried a `KeyframeInterpolator` that the base class never needed:
`kfi_`, `show_camera_path_`, host-stepped playback (`advance_camera_path()` and its
deadline), the Vulkan `camera_path_renderer_` plus `update_camera_path_overlays()`, four
Alt/Ctrl shortcuts and their manual lines. That made camera interpolation a Viewer
feature, although the library's own tutorial was the only direct consumer, and it ran
tutorial playback through timer-thread/server-manual gymnastics inside the frame loop.

**Change.** `easy3d/viewer/viewer.{h,cpp}` and `snapshot.cpp` drop the interpolator, its
state, overlay update, renderer, shortcut handlers and hints, and their includes. The
frame loop no longer has a camera-path step: `run_frames()` waits while
`!is_animating() && !show_frame_rate_` and nothing else. Interpolation is now a
subclass feature: whoever wants it owns a `KeyframeInterpolator` and decides how it is
driven.

**Tutorial 206 returns to its main-branch form.** `TutorialCameraInterpolation` owns
the interpolator bound to `camera()->frame()`, keeps K (record, grow the scene radius),
Space (`start_interpolation()`/`stop_interpolation()`), D (delete the path, rebuild
the scene bounds from the models) and the original usage hint, and draws the path and
keyframe cameras only while interpolation is stopped. Because the timer thread drives
the camera, the constructor connects `frame_interpolated` and `interpolation_stopped`
to `Viewer::update()`, which re-posts a frame; without that the backend would sit in
its event wait with nothing animating. On Vulkan the draw override renders the guides
with `vulkan::KeyframeInterpolatorRenderer` and registers them through the protected
annotation slot before `Viewer::draw()`; OpenGL draws them after `Viewer::draw()`.

**Mapple keeps its UX on the subclass side.** `MappleViewer` owns `kfi_`,
`show_camera_path_`, the playback deadline and the cached Vulkan renderer, handles
Alt+K/Alt+D/Ctrl+K/Ctrl+T in `key_press_event`, steps manual interpolation in
`pre_draw()` (so the app keeps its single UI-thread clock), registers the path
annotations at the top of `draw()`, and refreshes them before a video recording
captures a frame from inside `pre_draw()`. `WalkThrough` still borrows the same
interpolator.

**Tests.** `viewer_loop_test.cpp` loses its camera-path block (that state no longer
exists) and `viewer_camera_path_test.cpp` with its `vulkan.viewercamerapath` target is
deleted. `camera_path_test.cpp` now exercises the tutorial-owned path: the K/Space/D
keys through the window callback, a stable redraw, guides visible in `capture()` while
depth/IDs stay identical (the guides are hidden for that comparison through a test
subclass override, since the tutorial has no visibility toggle), Shift+K ignored, D
removing the path, timer playback moving and pausing the camera, and the Vulkan
renderer cache. Keyframes are recorded before the camera is backed off, otherwise the
last keyframe sits on the eye and the path falls behind the near plane.

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK/OpenGL, Release, serial).**
Both check trees rebuilt and the suites run serially: Vulkan 149/149 in 115 s (one
fewer than before: `vulkan.viewercamerapath` is deleted and the reworked tutorial
test runs as `vulkan.camerapath`) and OpenGL 116/116 in 62 s. Mapple builds in both
trees and launches with `sphere.obj` to "Mapple UI ready (Vulkan)" and "(OpenGL)";
the camera-path keys and the guide overlay were not exercised through scripted input.
`easy3d/util/version.h` is unchanged. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 105: lit keyframe camera markers on the camera path

**Problem.** The keyframe camera glyphs were red but flat. On OpenGL
`KeyframeInterpolator::draw_cameras()` builds a `TrianglesDrawable` whose default
state is `lighting = true`, and `surface.frag` derives flat facet normals from
`dFdx/dFdy` of the position, so the glyphs pick up the ambient and specular terms.
The Vulkan renderer emitted the same glyphs as scene-depth annotations, whose
pipeline (`overlay.vert`/`overlay.frag`) reads only position, color and texcoord and
ignores the lighting push constant, so nothing could shade them. The historical
tutorial was lit on OpenGL and flat on Vulkan; adding a second overlay shader pair
for this was unnecessary, because the backend already shades annotation triangles
without writing scene depth or IDs through the independent-depth HUD pair.

**Change.** No new shaders. `render_device.cpp` now creates `hud.frag` for every
color pass (it was only created when the pass had a 3D HUD) and builds a
`depth_overlay_lit_pipeline` in subpass 1 from the existing `scene.vert` + `hud.frag`
with the full vertex layout, scene-depth test (`LESS_OR_EQUAL`) and no depth write.
Depth-tested annotations that set `lighting` bind it; all others keep the flat
`overlay` pipeline. `render_device.h` documents the extended contract: scene-depth
annotations are unlit unless `lighting` is set, lighting uses the material state
below, and normals come from the geometry.

**Renderer.** `vulkan::KeyframeInterpolatorRenderer::draw_cameras()` emits one vertex
per facet corner carrying the facet normal (unit length, `(0,0,1)` fallback for
degenerate facets) so the markers shade like flat-shaded triangles, and fills the
command's material state the way the OpenGL drawable defaults do: `lighting` and
`material_lighting` on, two-sided lighting from `setting::triangles_drawable_two_side_lighting`,
distinct red back color, and ambient/specular/shininess from the material settings,
with the eye and the camera-space light transformed into world space.

**OpenGL.** `KeyframeInterpolator::draw_cameras()` no longer hard-codes the glyph
color: it reapplies the `color` argument before every draw (`set_uniform_coloring`),
so callers that pass a color get it. The drawable itself was already lit.

**Tests.** `vulkan.camerapath` gains a marker-lighting block: it draws the renderer's
camera command through a caller-supplied annotation set, checks `lighting`,
`material_lighting`, scene-depth occlusion and unit facet normals, and requires the
lit capture to differ from both the bare scene and the same geometry with lighting
cleared. The new OpenGL-only `opengl.cameraguides` test (480x360, black background,
corner axes hidden because they are red too) counts marker and lit pixels, requires
the camera markers and the yellow path to render without leaking into each other, and
requires deletion to clear both. Both assertions are mutation-checked: forcing the
flat Vulkan pipeline and clearing the OpenGL drawable's lighting each make their test
fail.

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK/OpenGL, Release, serial).**
Both check trees rebuilt and the suites run serially: Vulkan 149/149 and OpenGL
117/117 (one more than before: `opengl.cameraguides`). The Vulkan camera-path test
was also run with the flat pipeline forced and failed; OpenGL likewise with
`set_lighting(false)`. `easy3d/util/version.h` is unchanged. Linux/Windows/CI remain
separate gates.

### 2026-11-17 — batch 115: CameraPathBuilder moves into easy3d::renderer

**Problem.** The camera-path builders lived in `applications/Mapple/camera_path_builder.{h,cpp}`
and were therefore reachable only from Mapple, although they are pure camera geometry
(stroke resampling, terrain-following eye poses, turntable orbits, dual-track flight
tracks) that any app or viewer can use.

**Change.** New `easy3d/renderer/camera_path_builder.{h,cpp}` in namespace `easy3d`,
registered in `renderer_headers`/`renderer_sources` so it ships with the installed
library. The class drops the app-policy `Mode` enum: Mapple keeps its own
`enum class PathTool { Off, GroundWalk, Orbit }` member, so arming, gesture ownership
and the one-shot disarm stay app-side. The library API gains
`eye_height_in_world_units()` (the resolved eye height, previously a protected
`eye_height()`), and `generate_camera_path(axis)` becomes `generate_orbit(axis,
center)`, returning the number of poses appended. `set_scene()` now only measures the
visible bounds instead of also rewinding the camera's scene radius, and the orbit no
longer resets that radius; `add_keyframe()` still grows the radius so appended poses
stay inside the frustum, which is the documented convenience. The builders themselves
(arc-length resampling, camera-facing normal orientation, two-pass smoothing,
terrain-following ground poses, level headings, turntable orbit with pitch, look-at
flight poses) are unchanged, including the class documentation of those rules.

**Mapple.** Loads `<easy3d/renderer/camera_path_builder.h>`, deletes its copies and
their CMake entries, and uses `path_tool_` where it read the builder's mode. The orbit
call site passes `camera()->scene_center()` explicitly. The only behavior delta is
that arming a tool no longer rewinds the camera's scene radius to the visible box
(growing to fit the generated poses still happens).

**Test.** New `tests/renderer/camera_path_builder_test.cpp`, CPU-only and registered
in both builds as `vulkan.camerapathbuilder` / `opengl.camerapathbuilder`: visible-only
scene bounds (hidden models are ignored), the eye height in world units, a flat route's
count, eye height and heading, a 30-degree ramp with mixed face winding (every pose
stands along the camera-facing up, one eye height above its own foot, with a level
heading along the route), degenerate refusals (short stroke, unpaired directions, zero
eye height, single foot, degenerate direction, unpaired flight targets), the turntable
orbit (loop count, closure, constant radius, axis as up, looking at the axis),
`generate_orbit()` appending and growing the camera radius, and flight stations aiming
at their own targets.

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK/OpenGL, Release, serial).**
Both check trees rebuilt; suites run serially: Vulkan 150/150 (143 s) and OpenGL
118/118 (59 s), each one more than before (the new builder test). Mapple launches on
both backends ("Mapple UI ready (Vulkan)"/"(OpenGL)"); the path gestures were not
scripted. `easy3d/util/version.h` carries only the generated date bump. Linux/Windows/CI
remain separate gates.

### 2026-11-17 — batch 116: Flight recording in the camera-path tools

**Problem.** `CameraPathBuilder::flight_frames()` could build look-at poses from a
position track and per-station targets, but no app could produce those two tracks:
the flight poses were reachable only from code that already had both arrays, and the
Camera Path window offered the walking and orbit tools only.

**Change (library).** `easy3d/renderer/camera_path_builder.{h,cpp}` gains the
recording-side helpers the interactive tool needs, next to the existing builder:
`set_flight_height_in_scene_heights()`/`flight_height_in_scene_heights()` with
`flight_height_in_world_units()` (scene extent along the view's up times the ratio,
default 0.5); `flight_stations(stroke, surface_up_directions)`, which resamples the
traced stroke through the same arc-length plan as the walking route - at
`keyframe_spacing x flight height` - orients the surface normals to the camera-facing
side and lifts every resampled foot along its own normal by the flight height;
`aim_targets(stroke, count)` samples an aim stroke to one target per station by arc
length (a single point repeats for every station, the first and last targets are the
stroke's ends, empty input or count 0 yields nothing); and
`generate_flight(positions, targets)`, which appends `flight_frames()` poses whose
roll reference is `ground_up_direction()` and returns the count. The stroke validation
(short stroke, unpaired directions, zero spacing or height) is shared with the
walking route, and `scene_height_in_world_units()`/`resample_stroke()` moved to
protected members so the two track builders share one implementation.

**Change (Mapple).** `PathTool` gains `Flight`. `Flight...` arms it for two gestures:
a left-drag over the visible surface traces the camera track exactly like the walking
tool (the picked contact point and surface normal per sample, gaps where the drag
leaves the surface bridged by concatenation rather than becoming separate tracks), and
the release stores the `flight_stations()` in `flight_positions_` and shows them in the
scene overlay (a projected polyline with a small square per station). The tool then
waits for the aim gesture on the same press/drag machinery: a click picks one point
that every station aims at, a drag traces an aim stroke that `aim_targets()` maps to
one target per station, and the release feeds both arrays to `generate_flight()`,
disarms the tool and selects the last appended keyframe. The window shows the
phase-dependent hint, a `Flight height` slider and the shared keyframe spacing;
Esc/Cancel/clicking the armed button calls `cancel_camera_path_tool()`, which now also
clears a pending track, while arming starts from a clean slate. A too-short track or an
aim that never reaches the surface keeps the tool armed (and the pending track, for
the aim) instead of discarding the work.

**Test.** `tests/renderer/camera_path_builder_test.cpp` additionally checks the flight
height in world units, a flat track's station count and one-height lift, a 30-degree
track rising along each foot's normal, refusals (zero flight height, single-point
stroke, unpaired directions), `aim_targets()` (empty inputs, even arc-length spacing
between the stroke ends, a clicked point repeated for every station), and
`generate_flight()` (station count, keyframe positions and aims, the view's up as the
roll reference for a level flight, unpaired aims refused).

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK/OpenGL, Release, serial).**
Both check trees rebuilt; suites run serially: Vulkan 150/150 (151 s) and OpenGL
118/118 (60 s). `vulkan.camerapathbuilder`/`opengl.camerapathbuilder` pass in their
trees. Mapple launches on both backends ("Mapple UI ready (Vulkan)"/"(OpenGL)"); the
flight gestures were not scripted. `easy3d/util/version.h` carries only the generated
date bump. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 117: keyframe cameras as scene glyphs

**Problem.** Tutorial 206 showed the back side of a keyframe camera glyph through its
front side. On Vulkan the glyphs were `overlay_depth_test` annotations: they test the
scene depth but never write it, so a glyph's far-side triangles could paint over its
near-side ones depending on submission order, and the models could not occlude the
markers. On OpenGL `KeyframeInterpolator::draw_cameras()` drew its cached
`TrianglesDrawable` after the scene, which hides the glyph backs but keeps the same
after-the-scene placement: the markers stayed outside the pick pass and the two
backends implemented the same glyph separately (Mapple had a third copy).

**Change (library).** `KeyframeInterpolator::update_cameras_drawable(drawable, camera,
camera_width, color)` fills a caller-owned `TrianglesDrawable` with every keyframe's
camera glyph as solid, lit triangles, built by a shared `append_camera_glyphs()` that
`draw_cameras()` now uses as well, so the two cannot drift.
`camera_glyph_triangles()` publishes the per-glyph triangle count, which maps a picked
triangle `i` to keyframe `i / count`. Because the drawable is ordinary scene geometry,
the scene depth pass hides each glyph's back side behind its front side, the models
and the glyphs occlude each other, and the glyphs are pickable; nothing is drawn after
the scene. It refuses (leaving the drawable untouched) an empty path, a null camera,
and a non-positive width. The `draw_path()` default color is now the blue
`vec4(0.15, 0.45, 1.0)` on both backends (the Vulkan renderer already used it), since
the yellow line was hard to perceive.

**Change (Tutorial 206).** `pre_draw()` keeps one "keyframe cameras" scene drawable:
created on the first keyframe, filled only when the keyframe count, the glyph width
(5% of the scene radius), or the camera's field of view/screen aspect change, and
hidden while the path is empty or animating. `draw()` now registers only the path
annotation (Vulkan) or draws only the path line (OpenGL), and both backends share the
glyph geometry.

**Change (Mapple).** `update_camera_markers()` drops its private glyph builder and
calls `update_cameras_drawable()`, keeping its change detection, visibility, width
(3% of the model box diagonal) and picking map (now
`KeyframeInterpolator::camera_glyph_triangles()`); the marker color is the library
default (0.2, 0.7, 0.3). The after-scene `draw_cameras()` stays for OpenGL callers
(Mapple-Qt's walk-through and the camera-path tests); the Vulkan
`KeyframeInterpolatorRenderer` and the path annotation were retired in batch 118.

**Test.** `tests/viewer/camera_guides_test.cpp` additionally fills a shared
`TrianglesDrawable` through `update_cameras_drawable()`, requires a zero width to be
refused, adds it to the scene, checks the glyphs render lit, removes it and checks
they disappear; its path predicate expects the new blue default.

**Validation (2026-11-17, macOS, Apple M4 Pro, MoltenVK/OpenGL, Release, serial).**
Both check trees rebuilt; suites run serially: Vulkan 150/150 (146 s) and OpenGL
118/118 (59 s), including `opengl.cameraguides` and `vulkan.camerapath`. Mapple
launches on both backends ("Mapple UI ready (Vulkan)"/"(OpenGL)") with the settings
files restored afterwards. The glyph depth behavior is covered by the
scene-drawable registration test; it was not verified by scripted interaction.
`easy3d/util/version.h` carries only the generated date bump. Linux/Windows/CI remain
separate gates.

### 2026-11-17 — batch 118: the camera path as a scene drawable; Vulkan renderer retired

**Problem.** After batch 117 the keyframe glyphs were scene geometry, but the path
was still drawn after the scene: OpenGL through `KeyframeInterpolator::draw_path()`'s
lazily cached `LinesDrawable`, Vulkan through `vulkan::KeyframeInterpolatorRenderer`,
which turned the polyline into an `overlay_depth_test` annotation. Every caller
carried both routes: Tutorial 206 registered annotations on Vulkan and called
`draw_path()` on OpenGL, and Mapple kept `update_camera_path_annotations()` for the
annotation slot plus `draw_camera_path()` for the immediate draw. The path therefore
stayed outside the scene's pick/ID pass, never occluded models or was occluded by
them, and the backend split outlived the renderer's only remaining use.

**Change (library).** `KeyframeInterpolator::update_path_drawable(drawable, thickness,
color)` fills a caller-owned `LinesDrawable` with consecutive pairs of the interpolated
samples, using a cylinder impostor so `thickness` is the on-screen width in pixels, and
sets the uniform color. It returns `false` (leaving the drawable untouched) when the
path yields fewer than two samples. The sample pairing is shared with `draw_path()`
through one `path_segments()` helper, so the immediate and the scene routes cannot
drift. A private `drop_immediate_drawables()` replaces the copy-pasted cache
invalidation in `draw_path()`, `draw_cameras()` and `delete_path()`.

**Change (Tutorial 206).** `pre_draw()` now owns both guides: one "keyframe cameras"
`TrianglesDrawable` and one "camera path" `LinesDrawable`, created on demand, filled
through the two shared helpers, and hidden while the path is empty or animating. The
glyph drawable is refreshed only when the keyframe count, the 5%-scene-radius width or
the projection changes; the path is refreshed when the keyframe count changes and
shown only with at least two keyframes. The Vulkan include, the annotation
registration and the `draw()` override are gone.

**Change (Mapple).** `update_camera_markers()` became `update_camera_path_guides()`:
it keeps the glyph drawable and adds the path line, both rebuilt on the same pose/width
change, hidden while playback runs, the path is hidden, the width is 0 or the path is
empty, and removed together by `release_camera_path_guides()` (the callers that restore
the scene bounds use it unchanged). The annotation slot, the `draw()` override hooks,
the Vulkan include and the `camera_path_renderer_` member are removed; a video capture
now includes the guides like any other scene drawable.

**Change (backend).** `backends/vulkan/keyframe_interpolator.{h,cpp}`
(`vulkan::KeyframeInterpolatorRenderer`) and their `CMakeLists.txt` entry are deleted.
`draw_cameras()`/`draw_path()` remain as the immediate OpenGL route for Mapple-Qt's
walk-through and `tests/viewer/camera_guides_test.cpp`; their docs now point scene
users at the `update_*_drawable()` helpers.

**Test.** `tests/viewer/camera_path_test.cpp` adds `scene_guides()`: a non-positive
glyph width is refused, one keyframe yields no path, both drawables fill for two
keyframes, each renders and writes depth when added to the scene, and removing them
restores the bare capture. Its tutorial section now also requires the guides to write
depth and appear in the ID buffer. The fixture is derived from the fitted view (view
direction, up, field of view, scene-center depth) rather than a pinned camera: two
keyframes in the upper frustum clear the model at the scene center, and the glyphs are
filled after the last keyframe exists. `camera_path_builder_test.cpp` sets its keyframe
spacing explicitly, because its station counts are written against one character
height and must not follow the default.

**Validation.** Both check trees rebuilt; suites ran serially: Vulkan 150/150 (116 s)
and OpenGL 118/118 (38 s), including `vulkan.camerapath`, `opengl.cameraguides` and
both `camerapathbuilder` variants. Mapple launches on both backends ("Mapple UI ready
(Vulkan)"/"(OpenGL)") with the settings files restored afterwards.
`easy3d/util/version.h` carries only the generated date bump. Linux/Windows/CI remain
separate gates.

### 2026-11-17 — batch 119: mesh regions select only what is on screen

**Problem.** `SurfaceMeshPicker::pick_faces()` evaluated a rectangle or lasso geometrically:
a face qualified when every original vertex projected inside the region, so faces hidden
behind other geometry were selected and a face crossing the region boundary was dropped even
when most of it was visible. Mapple's Rect and Lasso modes inherited that through-selection,
while the point-cloud lasso already rasterizes on the GPU.

**Change (picker).** `pick_faces(model, rect|polygon)` is now the visible-face selection on
both backends: the face drawable is rasterized with primitive IDs (the same pass as a single
pixel pick, including the active clipping planes and the model transform), every pixel of the
region that belongs to the drawable is mapped back to its source face through
`f:triangle_range`, and the faces are returned in mesh order. Occluded, clipped-away and
deleted faces stay out, and a face crossing the region boundary is selected as soon as it
owns one pixel inside it. Only the polygon's bounding rectangle is read back, so a concave or
self-crossing lasso costs its bounds, and pixels outside the polygon are rejected on the CPU.
The geometric through-selection keeps its behavior under the new name
`pick_faces_CPU(model, rect|polygon)`, which needs no rendered drawable; both entry points
share the same region validation (finite points, non-zero area, fewer than three points
refused). The previous `bool visible_faces` parameter is gone.

**Change (device).** The Vulkan device gains
`sample_ids(width, height, commands, x, y, region_width, region_height)`: it renders the full
viewport through the picking pipeline exactly as `sample_pixel` does, copies only the
requested image region into a host-visible buffer (tightly packed rows, no row pitch), and
returns the `(object, primitive)` IDs row-major with the top row first and UINT32_MAX for
background, throwing `std::out_of_range` for an empty or out-of-bounds region. The OpenGL
picker renders its existing offscreen selection shader pass and reads the region's framebuffer
rows back with `glReadPixels`, so both backends answer the same contract without a shared
device abstraction.

**Change (apps).** Mapple's Rect and Lasso mesh modes call `pick_faces()` and therefore
select only visible faces; the `select_region` comment states the new rule. Mapple-Qt's
selection tool uses the same calls: its release handler makes the widget's OpenGL context
current before dispatching the tool, which is all the OpenGL visible path needs, so the
retiring app selects visible faces too.

**Test.** `tests/gui/mesh_picker_test.cpp` keeps the geometric assertions (region semantics,
frustum, clipping, model transform, empty/degenerate/non-finite regions, boundary vertices)
on `pick_faces_CPU` and adds rendered checks for both backends: the full-window region selects
only the front face (the occluded rear copy and the deleted front-most slot stay out), a 4x4
region centered on the face selects it although no vertex lies inside while `pick_faces_CPU`
returns nothing, hiding the face drawable empties the region, clipping the front surface
switches the region to the rear face and a cross-section empties it, and a detached mesh has
no visible region while `pick_faces_CPU` still works.

**Validation.** Both check trees rebuilt; suites ran serially: Vulkan 150/150 (160 s) and
OpenGL 118/118 (61 s), including `vulkan.meshpicker` and `opengl.meshpicker`. Mapple launches
on both backends ("Mapple UI ready (Vulkan)"/"(OpenGL)") with bunny.ply; the Rect and Lasso
gestures themselves were not scripted. Mapple-Qt (OpenGL release tree) also builds and
launches with bunny.ply; its drag gestures were not scripted either. `easy3d/util/version.h`
carries only the generated date bump. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 120: region picking reuses the Polygon2 API

**Problem.** Batch 119's picker helpers hand-rolled what `Polygon2` already provides: the
region bounds came from a min/max loop, the degeneracy test from a triangle-fan cross sum,
and the boundary tolerance from a manual point-to-edge projection.

**Change.** `polygon_bounds()` is gone; both backends clamp the readback rectangle from
`Polygon2::bbox().min_point()/max_point()`. Region validation keeps the size and finite
checks and uses `Polygon2::area()` for the non-degenerate test, and boundary membership uses
`Segment2::squared_distance()` next to `Polygon2::contains()` instead of the hand-written
closest-point loop. No behavior change is intended: the same regions are accepted and the
same boundary tolerance applies.

**Validation.** Both check trees rebuilt; `vulkan.meshpicker` and `opengl.meshpicker` pass;
suites ran serially: Vulkan 150/150 (149 s) and OpenGL 118/118 (59 s). Mapple launches on
both backends with bunny.ply; the drag/lasso gestures were not scripted. `easy3d/util/version.h`
carries only the generated date bump. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 121: polygon queries and region picking stop redoing work per pixel

**Problem.** Auditing `GenericPolygon` with region picking as its hot consumer found three
avoidable costs: `contains()` indexed through bounds-checked `at()` and computed the ray
intersection in `double`; `bbox()` grew the box vertex by vertex, each `grow()` re-checking
validity and looping the dimensions; and both rasterized region paths ray-cast every pixel
and then ran a distance-to-every-edge loop for every pixel outside the lasso. On a
200-vertex lasso with a 600x600 bounding box that per-pixel containment alone cost 166 ms.

**Change (polygon).** `contains()` indexes through `operator[]` and evaluates the crossing
in `FT`; `bbox()` is a single min/max pass over x and y followed by one box construction
(an empty polygon still yields an invalid box); `signed_area()` divides by `FT(2)` - a
`double` literal truncated the area for integral `FT` - and indexes with `size_t`;
`<cmath>` and `<utility>` are included directly instead of arriving transitively; and the
`is_simple()` documentation now says the edge test evaluates pairwise cross products in `FT`
rather than implying exact orientation predicates. No signature or behavior changed:
classification counts are identical to before on the audit fixture.

**Change (picker).** `pick_visible_faces()` (both backends) fills each scanline once with
`row_spans()` - the row's even-odd crossings sorted and paired into x-spans - and accepts a
pixel with `in_spans()`, replacing the per-pixel `inside_polygon()` ray cast and its
per-edge distance loop. Pixel centers never coincide with a lasso edge, so the boundary
tolerance stays only in `pick_faces_CPU()`, where the inputs are projected vertex
coordinates. Measured on the audit fixture (360k pixel queries): the region pass drops from
166 ms to 0.26 ms of span work, `contains()` from 52 ms to 38 ms and `bbox()` from 1.15 us
to 0.25 us per call at 200 vertices.

**Validation.** Both check trees rebuilt; `vulkan.meshpicker` and `opengl.meshpicker` pass;
suites ran serially: Vulkan 150/150 (149 s) and OpenGL 118/118 (67 s). Mapple launches on
both backends with bunny.ply; the drag/lasso gestures were not scripted.
`easy3d/util/version.h` carries only the generated date bump. Linux/Windows/CI remain
separate gates.

### 2026-11-17 — batch 122: selection is a highlight mask over the drawable's own coloring

**Problem.** As soon as anything was selected, Mapple replaced the drawable's coloring with
scalar coloring on `f:select`/`v:select`, so the user's chosen property (chart colors, a
texture, uniform color) disappeared for the duration of the selection. Every tool and
process that could invalidate a selection had to save and restore the previous style, and
Mapple-Qt's selection tools each rebuilt the same save/restore dance.

**Change (library).** A selection is now a tint on top of whatever the drawable already
shows. `State::set_highlight_property(location, name)` names a boolean property, and
`Drawable::update_highlight_mask(strengths, dynamic)` stores one strength per rendered
primitive, validating the count against triangles/lines/points and each value against
[0, 1]; an empty vector clears the mask. `buffer::update_highlight_mask(model, drawable)`
expands the property in draw order at strength 0.8 (faces through `f:triangle_range`, so
handles deleted by topology changes are skipped and ranges past the rendered triangle count
are ignored; vertices follow the live-vertex iteration order) and `buffer::update` applies
it automatically after a geometry upload, which drops stale masks after topology edits.
The mask resets on `clear()`, `update_vertex_buffer()`, element-buffer changes and
`reset_highlight_mask()`.

**Change (backends).** OpenGL uploads the strengths as a 4096-wide R32F 2D texture on
texture unit 2 (NEAREST, clamp to edge) and samples it with `texelFetch` at
`gl_PrimitiveID` - or at the point ID for the sphere/surfel impostors - in `surface.frag`
and the six points fragment shaders, between the primitive-range tint (0.8) and the
drawable-selection tint (0.6). Vulkan keeps the strengths in the per-vertex highlight
vector already used for selection and range marking and composes all three as
`mask + (1-mask)*strength`, which is algebraically the same as the shader's sequential
mixes; a revision bump invalidates cached geometry, and a size mismatch throws with the
same message as the OpenGL path. The first shader version declared the lookup coordinate
`const`, which GLSL rejects for a non-constant initializer; the tests caught it at the first
frame, and the coordinate is now a plain local.

**Change (apps).** Mapple's selection display is `refresh_selection_display(model)`: name
`f:select`/`v:select` on the drawable and rebuild the mask, leaving the coloring property
alone; an empty selection names the empty property and clears the tint. The per-model
`selection_styles_` map and its save/restore calls are gone from the process tools, model
removal, property removal and Apply to all (the latter re-refreshes the masks), and
`run_process_algorithm` no longer has to report whether it discarded properties because
finalizing a process always refreshes the display. Mapple-Qt's surface-mesh and point-cloud
selection tools and Invert Selection flip the property and call `set_highlight_property` +
`buffer::update_highlight_mask` directly.

**Validation.** `tests/viewer/capture_test.cpp` gains a mask section that runs on both
backends: with two triangles and two points, marking one face and one vertex tints only the
marked primitives (0.8 mix on the marked face); the mask composes with the drawable
selection to 0.92; capture object IDs, MSAA depth and the rest of the pixels are unchanged;
setting the empty property name or an out-of-range triangle range restores the baseline
capture byte for byte; and masks whose size or strength is invalid throw. Both check trees
rebuilt; suites ran serially: Vulkan 150/150 (153 s) and OpenGL 118/118 (64 s). Mapple
launches on both backends with torusknot.obj and no shader or validation errors; selection
clicks were not scripted. `easy3d/util/version.h` carries only the generated date bump.
Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 123: the range highlight is a one-interval highlight mask

**Problem.** The primitive-range highlight (`State::highlight()` +
`State::set_highlight_range`) and the selection mask were the same effect built twice:
the range was a pair of shader uniforms compared against `gl_PrimitiveID`, the mask a
per-primitive strength table, and lines and impostor sprites had only the range path.
Two mechanisms meant two ways to clear or compose, and the panel-owned range could
silently survive a pick pass that rebuilt the drawable's state.

**Change (library).** A range is a mask with one non-zero interval, so the range API is
gone: `State::highlight()`, `set_highlight()`, `set_highlight_range()` and
`highlight_range()` are removed, along with the `highlight`, `highlight_id_min` and
`highlight_id_max` uniforms in every shader (surface, points, lines, transparency). A
new builder, `buffer::update_highlight_mask(drawable, first, last, strength = 0.8f)`,
fills the same per-primitive mask the property-based `buffer::update_highlight_mask`
produces; it clears when `first < 0`, `last < first` or `first` is past the primitive
count, and clamps `last` to the last primitive. Lines now sample the mask too, so
hover and preview tints work on line drawables: the eight line draw paths bind the mask
around their draw calls (including the textured paths), the geometry-shader
fragments read it at the existing `line_id` varying (`gl_PrimitiveIDIn`, because
`gl_PrimitiveID` in a geometry-shader fragment counts the emitted primitive) and the
plain programs at `gl_PrimitiveID`. The sprite-sphere point path gained the same
bind/release around its draw; it had only the range uniforms. The model picker now
saves and restores the mask and the drawable state around its ID pass, so picking no
longer wipes a configured range.

**Change (apps).** Mapple's Rendering panel keeps its `HighlightRange` (enabled, two
ends) in memory and applies it through the interval builder; unchecking, clearing and
the hover aid all call the same builder with an empty interval, and a configured range
still makes hover yield. Mapple-Qt's triangle widgets keep the face range for the spin
boxes and cache its expanded triangle interval, its points and lines widgets apply the
stored primitive interval, and the hover, selection and placeholder tools call the
builder. Two stale `set_uniform("highlight", false)` calls
(Mapple-Qt's corner axes and checker sphere) are removed; they warned for the removed
uniform on every frame of that draw.

**Change (bindings and docs).** The Python bindings drop the four `State` range
definitions and expose `Drawable::update_highlight_mask(strengths, dynamic)` and
`highlight_mask()`. Tutorial 402 and its docs use the interval builder, and
`docs/mapple.md`'s selection notes describe the mask instead of the 2x1 colormap.

**Validation.** `tests/python/rendering.py` tints faces, points, sprites, lines,
cylinders and cones through masks (including line masks) and passes in the OpenGL
release tree (`python.rendering`); the C++ picking tests assert the masks produced by
tutorial clicks and by direct updates. Both check trees rebuilt; suites ran
serially: Vulkan 150/150 (143 s) and OpenGL 118/118 (65 s). Mapple launches on both
backends with torusknot.obj and shows texturing, selection and the mask path intact;
Mapple-Qt was rebuilt and launches in the OpenGL release tree with no stale-uniform
warnings. Interactive clicks and drags were not scripted. `easy3d/util/version.h` is
untouched. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 125: the Mapple-Qt hover cue is a tool-drawn face overlay

**Problem.** Since batch 122 a selection is a per-primitive highlight mask, but
Mapple-Qt's click-selection hover cue still drove that same mask:
`MultitoolSurfaceMeshFaceSelectionClick::prepare_hint()` installed a one-interval
tint over the hovered face, and `clear_hint()` reset every mesh's mask to empty - and
`ToolManager::press()`/`release()` call `clear_hint()` around every click. A click
selected the face (`f:select` set, mask built by `update_render_buffer()`), then the
release's `clear_hint()` wiped the tint, and the next mouse move re-tinted only the
face under the cursor: Shift+click selected faces but left them unhighlighted. (The
same collision existed in Mapple-Qt's point-cloud click tool, fixed in batch 126.)

**Change (application).** The click multitool no longer touches the highlight mask.
It remembers the hovered `SurfaceMesh` and face, and `draw_hint()` draws the cue
itself, after the scene: the face's corners are transformed by the model manipulator
and projected with `camera::projected_coordinates_of()`, and the resulting screen-space
`Polygon2` is filled with `shape::draw_polygon_filled()` in `setting::highlight_color`
at alpha 0.35 (depth -0.9, depth writes off so the persistent cue does not hide the
manipulator frame drawn later). `draw_polygon_filled()` tessellates the polygon, so
quads and pentagons fill as one face, not one triangle. The fill is skipped when a
corner lies at or behind the eye plane or when the hovered model has been removed.
Masks are now written only by `update_render_buffer()` (from the selection property),
so a selected face keeps its tint after the click and while other faces are hovered.

**Validation.** Mapple-Qt rebuilt in the OpenGL release tree (`cmake-build-release`,
`Easy3D_ENABLE_QT=ON`, Vulkan off); it launches with `girl_face.ply`, loads the mesh
and renders with a clean log. The hover and selection gestures were not scripted
(no synthetic input), and the suites were not rerun because only the Qt app changed.
`easy3d/util/version.h` is untouched. Linux/Windows/CI remain separate gates.

### 2026-11-17 — batch 126: the Mapple-Qt point-cloud hover cue is a tool-drawn marker

**Problem.** Batch 125 made Mapple-Qt's face hover cue a tool-drawn overlay but
left the point-cloud click tool on the shared mask: `prepare_hint()` installed a
one-vertex interval (`buffer::update_highlight_mask(drawable, idx, idx)`) and
`clear_hint()` reset every cloud's mask to empty - and `ToolManager::press()`/
`release()` call `clear_hint()` around every click. A click toggled `v:select` and
`update_render_buffer()` rebuilt the selection tint, then the release's
`clear_hint()` erased it, so selected vertices winked out the moment the mouse
button came up.

**Change (application).** `MultitoolPointCloudSelectionClick` no longer touches the
mask. `prepare_hint()` records the hovered `PointCloud` and vertex, `clear_hint()`
only resets them, and `draw_hint()` draws the cue itself after the scene: the vertex
is transformed by the model manipulator and projected with
`camera::projected_coordinates_of()`, and a small screen-space square around the
projected point (half-side = half the drawable's point size + 1.5 px, so it scales
with the glyph) is filled with `shape::draw_quad_filled()` in
`setting::highlight_color` at alpha 0.35 (depth -0.9, depth writes off so the
persistent cue does not hide the manipulator frame drawn later). The marker is
skipped when the vertex is at or behind the eye plane or when the hovered cloud has
been removed. Masks are again written only by `update_render_buffer()` from
`v:select`, so a selected vertex keeps its tint after the click and while other
vertices are hovered.

**Validation.** Mapple-Qt rebuilt in the OpenGL release tree (`cmake-build-release`,
`Easy3D_ENABLE_QT=ON`, Vulkan off); it launches with
`resources/data/fountain/pointcloud.ply`, loads 479,187 vertices and renders with a
clean log (the new `draw_hint`/`prepare_hint` symbols are in the binary). The hover
and click gestures were not scripted (no synthetic input), and the suites were not
rerun because only the Qt app changed. `easy3d/util/version.h` is untouched.
Linux/Windows/CI remain separate gates.

### 2026-11-18 — batch 139: the OpenGL shadow snapshots keep the shadow receiver opaque

**Problem.** Two Mapple snapshots of the same soft-shadowed scene differed in the
shadow. The RGB values of the two images were the same, but the OpenGL one stored
the shadowed background with alpha `1 - darkness` (0.4 at the default darkness 0.6)
while the Vulkan one stored it with alpha 1. A viewer that honours the alpha channel
- the macOS preview, a browser, any figure layout - then composited the OpenGL
shadow with the page (over white, `(82, 54, 54)` at 0.4 becomes `(186, 175, 175)`),
so the shadow looked washed out. The live window never showed it: the window system
ignores the framebuffer alpha, so only the saved image carried the defect.

Both OpenGL shadow passes draw the scene's surfaces and then the virtual background
receiver through one shader, and both scaled every shaded fragment by the shadow
factor - `FragColor = color * shadow` in `soft_shadow_rendering.frag`, `FragColor =
color * visibility` in `shadow_rendering.frag`. For the surfaces that was harmless
by accident: the next term adds `vec4(ambient, 1.0)`, so the alpha became
`color.a + 1.0` (1.4 inside the shadow, 2.0 in the lit areas) and saturated to 1 in
the framebuffer. The receiver has no such addition, so the shadow factor - exactly
`1 - darkness` inside the shadow - went into the alpha channel. Both shaders had the
defect, so both saved hard- and soft-shadow snapshots with a semi-transparent
shadow.

**Change (OpenGL shaders only).** `shadow_rendering.frag` (hard shadow) and
`soft_shadow_rendering.frag` (soft shadow) now scale the receiver's color only:

```glsl
if (is_background)
    FragColor = vec4(color.rgb * shadow_factor, 1.0);
else
    FragColor = vec4(color.rgb * shadow_factor + ambient, 1.0);
```

where `shadow_factor` is the shader's own variable (`shadow` in the soft shader,
`visibility` in the hard one). The receiver's alpha is written as the literal `1.0`
so the opaque contract does not depend on the background color staying a `vec3`.
The surface branch writes its alpha explicitly instead of relying on the `1.4`
saturation, and the soft shader's early-out branch does the same
(`vec4(color.rgb + ambient, 1.0)` instead of `color + vec4(ambient, 1.0)`). The RGB
values are bit-identical to the previous output, so the on-screen render and the
stored shadow color do not change. Vulkan needed no change: its shadow is a
full-screen overlay whose alpha is the shadow's complement over an opaque scene,
and the background receiver is an ordinary opaque scene draw.

**Validation.** A probe (a small Viewer that follows Mapple's `draw()`: `SoftShadow`
or `Shadow` begin/end with the virtual background color set to the background,
`bunny.ply`, an 800x600 window at the 2x display scale, so the saved images are
3200x2400 = 7,680,000 pixels, snapshot at scale 2 and 4 samples) counted the
non-opaque pixels of the saved images:

| Probe | Before | After |
| --- | --- | --- |
| OpenGL, soft shadow | 119,278 (alpha 102 throughout the shadow) | 0 |
| OpenGL, hard shadow | 96,236 | 0 |
| Vulkan, soft and hard shadow | 0 | 0 |

The OpenGL RGB before and after the fix is pixel-identical. The shared snapshot test
now guards the contract: `tests/viewer/snapshot_effects_test.cpp` gains
`all_opaque()`, a hard-shadow `EffectViewer` case, and requires every snapshot it
writes (plain, ambient occlusion, soft shadow, hard shadow, transparency, scaled) to
be opaque - temporarily reverting either shadow shader makes the corresponding
assertion fail. `tests/cross_backend/image_diff.py` no longer grants soft shadows a
4% alpha mismatch: the two backends must now agree on alpha exactly, so the
cross-backend gate catches the regression as well. `opengl.snapshoteffects` and
`vulkan.snapshoteffects` pass, and `opengl.tutorial502` (hard shadow) and
`opengl.tutorial503` (soft shadow) pass with the modified shaders. In the
transparent-background snapshot mode both backends still agree to 62 pixels
(4,775,978 non-opaque pixels of 7,680,000 on OpenGL against 4,776,040 on Vulkan):
the untouched background is the transparent part, so the receiver stays opaque
there as well.

### 2026-11-19 — batch 140: restore the OpenGL "one sample means no MSAA" semantics

**Problem.** Batch 139 bundled the shadow-receiver opacity fix with an MSAA
bookkeeping refactor that was collateral to it: the OpenGL `Viewer` constructor member
initializer switched from the disabled sentinel (`samples_(0)`) to the requested count,
`Viewer::create_window` dropped the `if (samples == 1) samples = 0;` coercion before the
`GLFW_SAMPLES` hint, the MSAA warning block was rewritten, and the advanced
`Viewer::snapshot()` dropped the same coercion. The unified OpenGL API contract is that
"one sample means no multisampling" - the public `samples()` reports 1 for the disabled
case and `FramebufferObject` maps a requested count `<= 1` to no multisampling - so the
batch-139 refactor made a default-requested viewer and every snapshot taken at the
default/sample-1 quality request a real multisample target (or a mismatched sample
count) again.

The consequence showed up only after a rebuild from the batch-139 tree: the Linux
CI (ubuntu-24.04, Mesa llvmpipe/Xvfb) and the local Linux build tree went red with
eight snapshot-family failures -

- `opengl.independenthud` - “HUD ordering/depth/alpha or tile composition differs”
  (the strict MSAA silhouette/coverage assertions lost their reference after the
  composition path changed);
- `opengl.snapshoteffects` - “the plain snapshot is not opaque”;
- `opengl.snapshotseam` - “flat-shaded DDP rendered no lit surface”;
- `opengl.ddpseam` - “ambient occlusion is missing from the scaled snapshot”;
- `opengl.imgui` - “GUI clip viewport did not scale with file output”;
- `opengl.annotations` / `opengl.annotationtutorials` - annotation tile composition and
  GPU depth preview mismatches;
- `python.rendering` - the shared mesh-state assertion in the Python rendering check.

The accompanying warning (`W ... viewer.cpp:2128] samples received: 0 (1 requested, max
support 4)` / `samples received: 2 (1 requested, max support 4)`) confirmed the request
no longer reached the coerced value.

**Change (OpenGL backend only).** Restore the unified-API semantics in the three places
the batch-139 refactor had altered:

- `easy3d/viewer/viewer.cpp` - the OpenGL `Viewer` constructor initializes `samples_` to
  the disabled sentinel (0) again, and `Viewer::create_window` coerces `samples == 1` to 0
  before the `GLFW_SAMPLES` hint and before the MSAA comparison;
- `easy3d/viewer/snapshot.cpp` - the advanced `Viewer::snapshot()` coerces `samples == 1` to 0
  before building the offscreen `FramebufferObject` (at this batch the framebuffer layer still
  allocated multisample storage for a request of 1; batch 141 moved that rule into
  `FramebufferObject` itself so the coercion is no longer needed).

The shadow-receiver opacity fix of batch 139 is unchanged and still required; this batch
only restores the sample-request semantics it had refactored.

**Validation.** Fresh rebuild of the migration's own OpenGL tree (`build-opengl-check`);
the previously failing set passes again, and the full OpenGL serial CTest passes
118/118 (the OpenGL/Vulkan backend suites were green before the batch-139 samples
refactor and stay green after the restore; the Vulkan backend is untouched).

### 2026-11-19 — batch 141: state the sample-count rule once and translate it once per backend

**Problem.** Batch 140 restored the OpenGL "one sample means no MSAA" semantics by putting the
same arithmetic back in three places - `Viewer::create_window()` and `Viewer::snapshot()` each
carried `if (samples == 1) samples = 0;`, `OffScreen::render()` carried
`samples == 1 ? 0 : samples` - and two more copies of the same idea were already committed, in the
`FramebufferObject(w, h, count <= 1 ? 0 : count)` of `Viewer::capture()` and
`MultiViewer::snapshot()`; the Vulkan `Window` constructor carried the mirror image
(`sample_count ? sample_count : 1`). Every future caller that receives a sample count had to
know to repeat the pattern, and the reason for it was written nowhere.

**What the two APIs actually require.**

- OpenGL: `GLFW_SAMPLES` is a *minimum*, and GLFW counts a zero-sample visual as missing for any
  positive request (`3rd_party/glfw/src/context.c:223`); its macOS pixel-format builder emits
  `NSOpenGLPFASampleBuffers, 0` only for a request of 0 and otherwise
  `NSOpenGLPFASampleBuffers, 1` plus `NSOpenGLPFASamples`
  (`3rd_party/glfw/src/nsgl_context.m:291-301`). A hint of 1 therefore asks the window system for
  a real multisample buffer, which this repository measured as a 2x context on an Apple M4 Pro
  (recorded in the batch at docs/vulkan.md:4279-4283). `GL_SAMPLES` reports 0 for a plain window.
  So in OpenGL "no MSAA" is 0, and 1 is not a way to spell it.
- Vulkan: `VkSampleCountFlagBits` has no zero enumerant, and `VK_SAMPLE_COUNT_1_BIT` *is* the
  single-sample value (the rasterization rules use the fragment center when
  `rasterizationSamples` is `VK_SAMPLE_COUNT_1_BIT`). The claim that a request of 0 "sets
  `rasterizationSamples` to `VK_SAMPLE_COUNT_1_BIT`" is not a spec rule: `VK_KHR_maintenance5`,
  promoted into Vulkan 1.4, was checked for it and its change list contains no sample-count
  relaxation, only permission to call *physical-device queries* with values outside the defined
  enumerants. Applications keep normalizing the 0 themselves, which is what the Vulkan `Window`
  constructor does.

**Change.** One translation per direction, and the layers below now agree with the rule:

- `easy3d/renderer/framebuffer_object.{h,cpp}` - `FramebufferObject` treats a request of 1 as
  "no multisampling" and allocates plain single-sample storage. It used to clamp
  `samples > 0`, so a request of 1 built a real one-sample multisample object whose resolve path
  differs from single-sample storage; the rule now lives in the OpenGL layer that has to honour
  it. The duplicated `if (samples > 0)` nesting in `init()` collapsed while doing this.
- `easy3d/viewer/snapshot.cpp`, `easy3d/viewer/offscreen.cpp` - the two `samples == 1 -> 0`
  coercions are deleted; both pass the count through and the Vulkan snapshot branch says why it
  rejects 0 instead of translating it.
- `easy3d/viewer/viewer.cpp`, `easy3d/viewer/multi_viewer.cpp` - the two remaining caller-side
  coercions of the same kind, `FramebufferObject(w, h, count <= 1 ? 0 : count)` in `Viewer::capture()`
  and `MultiViewer::snapshot()`, are gone as well. They were only needed while a request of 1
  allocated multisample storage; `FramebufferObject` now handles that, and both call sites had
  already rejected a count below 1.
- Argument checking is now the same on both backends. `Viewer::snapshot()` on OpenGL accepted any
  non-negative count - a 0 or a 3 rendered there while Vulkan failed the same call - while
  `OffScreen::render()`, `set_samples()` and `capture()` rejected them on both. The OpenGL
  snapshot now applies the same contract as the Vulkan one (`1/2/4/8/16/32/64`, with the device
  maximum checked afterwards) and returns false with a warning otherwise, so an invalid request
  has one answer in Easy3D instead of one per backend.
- `easy3d/viewer/viewer.cpp` - `Viewer::create_window()` keeps the one unavoidable translation,
  now named (`const int msaa_hint = samples > 1 ? samples : 0;`) and annotated, and its
  received-vs-requested comparison uses the hint so a request of 1 still never warns while the
  message reports the caller's request. The Vulkan `Window` constructor normalizes 0 and 1 to 1
  with the matching explanation, `set_samples()` says why unsupported counts are rejected rather
  than stepped down, and the step-down block notes that 1 never enters it.
- Documentation - `Viewer`'s constructor `\param samples` is the how-to, `Viewer::samples()`
  carries the rule itself (anchor `multisample_counts`) with both dialects and where each
  translation happens, and `set_samples()`, both `capture()` overloads, `snapshot()`,
  `OffScreen::render()`, the `samples_` member and
  `RenderDevice::supported_sample_counts()` reference it. In this file, D1's "`samples = 0` means
  no MSAA" and the "Multisampling and test diagnostics" claim that unsupported counts are "never
  silently reduced" are corrected (the constructor step-down has always reduced one), and
  batch 140's parenthetical about `FramebufferObject` mapping a count `<= 1` to no multisampling
  is marked as the batch-141 behaviour it became rather than the state at the time.

**Validation.** `portable_selection_test.cpp` now asserts the centralized rule directly
(`FramebufferObject(16,16,1).samples() == 0`). Reverting just the `samples > 1` test in
`FramebufferObject::init()` - the batch-139 state - turns `opengl.portableselection`,
`opengl.snapshoteffects` and `opengl.independenthud` red (3/3). The shared
`snapshot_effects_test.cpp` asserts the snapshot contract on both backends (`snapshot()` with a
count of 0 fails); relaxing only the `samples <= 0` term of the new OpenGL check turns
`opengl.snapshoteffects` red. With everything in place both trees are fully rebuilt and their
serial suites pass: OpenGL 118/118 and Vulkan 151/151, where the Vulkan numbers are unchanged by
the removals - that backend never coerced anything - and only the shared snapshot assertion is new.

### 2026-11-19 — batch 142: an unaffordable sample count steps down instead of failing

**Problem.** Batch 141 made the sample-count *grammar* identical on both backends and left the
second half of the question unanswered: what to do with a count that is well formed but beyond
what this device can render. Three answers were in use at once. `FramebufferObject` and the
`Viewer` constructors stepped down to the largest supported count with a warning, because the
window system and `GL_MAX_SAMPLES` make that the only feasible thing; `Viewer::snapshot()` on
Vulkan and `Viewer::capture()` on both backends *failed* the call outright (the OpenGL `capture()`
kept its `GL_MAX_SAMPLES` term inside the `throw`, the Vulkan snapshot handed `snapshot_frame()` a
count the device refuses); and the OpenGL `Viewer::snapshot()` stepped down only implicitly,
because the `FramebufferObject` below it did. Mapple's snapshot dialog exposes the count as a free
text field, so typing 8 on a machine whose maximum is 4 produced a picture on one backend and an
error line plus no file on the other - and the ToDo item recorded that the field still accepted
arbitrary integers.

**Change.** The rule has two cases, stated once at the `multisample_counts` anchor: a count that is
*not* a power of two from 1 to 64 says the caller does not know what it asked for and is rejected
identically on both backends; a count that *is* valid but beyond this device is a quality request,
so it steps down to the largest supported count with one warning naming both numbers.

- `easy3d/viewer/viewer.{h,cpp}` - `int supported_sample_count(int) const` is the public answer to
  the second case: the largest power of two at most the request that is supported here, never below
  1, warning whenever it changes the request. It is one implementation compiled for both backends
  over `unsigned supported_sample_mask() const`, which started as a protected helper and became
  public in the same batch because an interface that lists the choices cannot call the resolving
  function on every frame without filling the log: the device's color `supported_sample_counts()`
  on Vulkan, `GL_MAX_SAMPLES` on OpenGL - read with the caller's context if there is one, borrowing
  the viewer's window otherwise, and promising only 1 when neither exists - reported as flags
  holding the numeric counts (1, 2, 4, ...), silently. That flag shape is also why the ladder is
  walked from 64 down rather than the request tested against the mask: `mask & 3` is nonzero and
  would read as support for 3 samples.
- Applied wherever a count crosses into a render target: `Viewer::snapshot()` on both backends,
  both `Viewer::capture(unsigned[, readback])` legs, `set_samples()`, the
  Vulkan window constructor's default of 4, and `MultiViewer::snapshot()`'s OpenGL grid target
  (resolved before the tiling loop, since the grid renders into one target once). `OffScreen` and
  `MultiViewer` reach it through those. The malformed half of the check stays where it was:
  `throw std::invalid_argument` for the calls that already threw, `false` with the reason logged
  for the boolean-returning ones. `graphics::RenderDevice::render()/present()` keep taking an exact
  `VkSampleCountFlagBits` - they are the backend's own vocabulary, not a user request.
- The two dialogs that offer the number had to stop offering counts Easy3D rejects. Writing the
  resolved value back into Mapple's `ImGui::InputInt("Samples")` was the first attempt and is
  wrong: the `+` button steps by one, so a click from 2 lands on 3, the round-down puts it straight
  back on 2, and 4 can never be reached. `Samples` is now a combo built from
  `supported_sample_mask()` on every frame: only counts this viewer can render appear, the stored
  count is normalized to the largest offered value at most it (a figure's state file only checked
  it against `>= 1`), and nothing warns, because the dialog can no longer ask for a count that
  rendering would have to reduce. Mapple-Qt's snapshot dialog keeps its spin box - a `QSpinBox`
  cannot enumerate powers of two, and replacing it was judged not worth an unverifiable `.ui` edit
  in the retiring Qt app - so a number that is not a supported count still resolves at save time,
  to the largest supported power of two at most it, with the warning; its minimum moves from the
  old OpenGL `0` to `1`, since Easy3D counts samples the Vulkan way.
- Documentation - the anchor, `supported_sample_count()`, `supported_sample_mask()`,
  `set_samples()`, both `capture()` overloads, `snapshot()`, `ViewerBase::snapshot()` and
  `OffScreen::render()` state the two cases, and the Python bindings expose both new queries next
  to `samples()`.

**Validation.** The shared block of `tests/viewer/snapshot_effects_test.cpp` asserts the resolution
itself (`supported_sample_count()` of 0 and 1 is 1, of the device maximum is that maximum, of 3 is
what 2 is), the contract the dialog relies on (the mask always offers 1, and a count resolves to
itself exactly when the mask carries its flag), and, when the maximum is below 64, that a snapshot at
twice the maximum succeeds and is pixel-identical to the snapshot at the maximum, that `capture()` at
the two counts returns the same
image, and that `capture(3)` still throws. Both backends take that branch on this machine: OpenGL
resolves 64 to 4 through `GL_MAX_SAMPLES`, and Vulkan reports `1 2 4` (printed by `vulkan.render`),
so 8 is the stepped-down request in both runs. Replacing the ladder test with an exact-match-only
condition - so an unaffordable count is no longer resolved - turns `opengl.snapshoteffects` red at
"a count between two powers of two is not stepped down"; restoring the ladder turns it green.
Both check trees fully rebuilt: OpenGL 118/118, Vulkan 150/151 with the only failure the
intermittent `vulkan.crosssection` recorded below (`vulkan.snapshoteffects` is green in that run and
in three re-runs).
Mapple was rebuilt in both trees and the dialog was then measured, not assumed: a temporary probe
opened it on the first drawn frame with `samples` forced to 3, and both backends logged
`mask=7 listed=1,2,4 normalized_from_3_to=2` - the list holds only the counts this device renders,
and the restored 3 became 2. The probe is removed and both Mapple binaries rebuilt without it.
Mapple-Qt is not configured in either tree (Qt is on only in the Vulkan tree, where the app is
skipped as OpenGL-only, and the OpenGL check tree sets `Easy3D_ENABLE_QT=OFF`), so its snapshot
dialog change is left to CI, which builds it with `-DEasy3D_ENABLE_QT=ON` on the Vulkan-off jobs.

**A recurrence of the intermittent `vulkan.crosssection`, with a different number.** The 2026-11-14
entry left the cause open and said the next occurrence should arrive with the measurements attached;
it arrived during this batch's full suite, and the report says something new. Recorded then: 95728 of
403200 texels covered, so the picking pass demonstrably drew the scene and `pick()` still found
nothing. This time: `0 of 403200 texels covered` - the ID attachment was entirely background, which
rules out the coordinate mapping (nothing to map) and the scan missing the probe texel (there is no
probe texel; `nearest` degrades to `(0,0)` and the direct pick there proves nothing). A blank capture
is the third shape, and it is not the first check: `cross_section_test.cpp:117` shares its statement
with `hits(initial) > 100`, so a blank *initial* frame fails there with a different message and this
report came from a later leg - the slab toggle, the registered drag, or the resize, all of which the
11-14 entry already named as places where a blank capture is plausible.
That also exposes a gap in the earlier claim: the message never said *which* leg reported, so the
entry's "which of the four it was is now in the report" was wrong. Each `check_planes()` call now
passes a site string that the report prints (`produced no scene pick after the resize: ...`), verified
by forcing the branch, which printed `after the first frame` on a healthy 95728-covered capture before
being reverted. Rate on this host since: 15 isolated runs of the binary and 3 paired `ctest` runs with
`vulkan.snapshoteffects` - all green - against 2 failures in the runs above, so it stays intermittent
and cause-open, now with a leg name to go with the numbers.

### 2026-11-19 — batch 143: the window settings become a WindowOptions struct

**Problem.** `Viewer`'s main constructor took the window settings as six positional parameters
between the title and the backend's options struct. Three costs were already recorded against
that list.

- D1's own compatibility hazard was *silent*. `width`, `height` and `samples` are all `int`, so a
  `main`-era positional call — `Viewer(title, 4, 3, 2, false, false)`, meaning 4 samples on
  OpenGL 3.2 — compiled and produced a 4x3 window with 2 samples. The migration guide had to
  document the misreading because the signature could not prevent it.
- Asking for one setting meant spelling six. Tutorial 205 wanted nothing beyond the title and
  passed `Viewer(title, 800, 600, 1)`; a call ending `..., false, true, true` says nothing to the
  reader; and the same six-parameter list was repeated by `MappleViewer`, Tutorial 202's
  `ViewerImGui`, `applications/VulkanViewer`, `OffScreen`'s internal call, `MultiViewer` and the
  test helpers — seven copies of one signature to keep in step.
- A caller who wanted a non-default size had no way to say so that scales: adding a seventh
  window setting to `Viewer` would mean editing every one of those copies.

**Change.** `WindowOptions` is the third option struct in `easy3d/viewer/viewer.h`. It is named
*plural*, after the two structs it sits beside — a singular "option" would read as one choice
rather than a set of them — and it is defined **outside** their `#ifdef EASY3D_HAS_VULKAN`,
because unlike `VulkanOptions`/`OpenGLOptions` its fields mean the same thing on both backends.
It is filled the same way they are: default construction plus field assignment, since default
member initializers make a struct non-aggregate in C++11 and `WindowOptions{171, 129, 4}` does
not compile.

- `easy3d/viewer/viewer.{h,cpp}` — `Viewer(title, window, options)` on both backends; the six
  positional parameters are gone, so the D1 hazard is now a compile error at the call site rather
  than a reparsed window size. `MultiViewer(rows, cols, title, window, options)` matches it
  (`easy3d/viewer/multi_viewer.{h,cpp}`), and `OffScreen` keeps its own `(width, height, options)`
  — `samples`, `full_screen`, `visible` and `resizable` have no meaning for a window-less
  renderer — building the hidden, 4-sample struct in its mem-init list so its
  "offscreen width must be positive" throws still run before any window exists.
- `applications/Mapple/mapple_viewer.{h,cpp}` — `MappleViewer(title, window, options)`. The app's
  own defaults (1440x900, 4 samples) are now `MappleViewer::default_window_options()`, declared
  before the constructor so it can serve as its default argument; the values the old parameter
  list carried are unchanged, they are just no longer six separate parameters.
  `tutorials/Tutorial_202_Viewer_imgui` took the same treatment for the same reason.
- `applications/VulkanViewer/main.cpp` takes its sample count from the command line and leaves the
  rest default; `Tutorial_205_RealCamera/viewer.cpp` calls `Viewer(title)` where it used to repeat
  three defaults.
- `python/bindings/easy3d/viewer/{viewer,multi_viewer}.cpp` — the keyword arguments stay exactly as
  they were (`easy3d.Viewer(title=..., width=1600, samples=4)`), translated by a `py::init` lambda
  that fills the struct. `WindowOptions` is not bound, exactly as `VulkanOptions` and
  `OpenGLOptions` were never bound: the only Python code that asks for a window size at all is
  `tests/python/rendering.py`, which passes keywords including `samples=0` and `visible=False`,
  while the 21 scripts in `python/tutorials/` pass only a title plus, for `MultiViewer`, rows and
  cols. Neither group needed an edit.
  The lambda must return the *trampoline alias* (`PyCallBack_easy3d_Viewer`,
  `PyCallBack_easy3d_MultiViewer`) rather than `easy3d::Viewer*`: `py::init<Args...>` constructed
  `Alias<Class>` in place, whereas a factory returning a base pointer makes pybind11 build the
  alias by move-constructing it from `Class &&` (`3rd_party/pybind11/include/pybind11/detail/init.h`,
  the `construct(value_and_holder&, Cpp<Class>*, bool)` path), and `Viewer` is not movable. The
  first version returned `new easy3d::Viewer(...)` and `python.rendering` failed on the first
  Python-side subclass with `unable to convert returned instance to required alias class` — a
  failure the C++ tutorials could not have shown, because only a subclassed binding needs an alias.
- `tests/viewer/test_window.h` — two helpers, so that the 86 converted call sites in 30 files read
  as close to their old form as possible: `window_options(width, height, samples, full_screen,
  visible, resizable)` keeps the *old positional order* for the 33 literal sites, and the Vulkan
  `TestWindow` gained `window()`, which hands out the portable half for the 53 sites that were
  already reading fields off a `TestWindow`. `window_options()` is declared outside the file's
  `#ifdef EASY3D_HAS_VULKAN` guard because the OpenGL tree needs it too. `installed/viewer.cpp`,
  which is a public-API consumer rather than a test, writes the struct the way a user would:
  default-construct, then assign `width`, `height`, `visible`.
- `Viewer::create_window()`, the OpenGL backend's private window-and-context helper, took nine of
  the settings the old public constructor took (samples, context version, full-screen, resizable,
  depth/stencil bits, size) plus the title, and the constructor call unpacked all of them again. It
  now takes the same two structs the caller was handed: `create_window(title, window, gl_options)`.
  Its body keeps its own vocabulary (`samples`, `gl_major`, `msaa_hint`, `width`...) bound once at
  the top, and the local `GLFWwindow *window` became `glfw_window` because the parameter owns the
  shorter name. It is private and has exactly one caller, so no user code is affected.
- The `<= 16` "unusually small dimensions" advisory is removed from both constructors. It existed
  to catch positional context-version arguments reaching a viewer as a size; with the struct that
  misread cannot be compiled, and a warning about small windows would only second-guess a caller
  who sized one deliberately.
- Docs updated for the new signature: P2's layout example now shows the struct and the rule for
  filling it, D1 states the grouped/reordered constructor with the plural-naming choice and the
  Python decision, D5 covers `MultiViewer`/`OffScreen`, the "Viewer API boundary" section no longer
  promises the deleted advisory, `README.md`'s migration paragraph tells old positional callers
  their call no longer compiles, and the 2026-11-04 ImGui entry is annotated as the state at the
  time rather than the current signature.
- `viewer.h`'s new doc block fixed two doxygen defects found by the build log. `\ref` to one of the
  sibling option structs resolves only for the branch doxygen actually parses: `docs/Doxyfile.in`
  predefines `EASY3D_HAS_VULKAN`, so `\ref OpenGLOptions` warns `unable to resolve reference`, and
  with the define dropped the same happens to `\ref VulkanOptions` (both cases reproduced in a
  two-struct minimal project). Prose instead of `\ref` is what makes the comment independent of the
  configured backend. The second defect was `\ref multisample_counts:` swallowing the colon into the
  reference name, which doxygen reported as `multisample_counts:`; it now uses the file's
  established `(\ref multisample_counts)` form.

**Validation.** The old parameter list could not be enumerated by searching for it: `Grid`,
`EffectViewer`, `AnimationViewer`, `StreamViewer`, `RateViewer`, `ClipViewer`, `AxesViewer`,
`CloudViewer`, `GeometryViewer`, `HintViewer`, `RunViewer`, `InputViewer`, `AnnotationView`,
`HudView` and `ImGuiViewer` inherit the constructor through `using Viewer::Viewer;`, so they carry
no signature of their own and only the compiler knows they exist. The enumerator therefore was a
keep-going build of both trees (`cmake --build … -- -k`), whose first pass reported 17
`no matching constructor` errors; after those sites and `multi_viewer_test.cpp`'s missing
`test_window.h` include were fixed, both trees built with 0 errors.

- Fully rebuilt and run serially (never `-j4` on this host): **OpenGL 118/118 and Vulkan 151/151**,
  219 s and 35 s. `vulkan.crosssection`, the known intermittent, passed in this run. Rerun after the
  private `create_window()` took the same two structs, with the same result: OpenGL 118/118 (65 s)
  and Vulkan 151/151, both trees rebuilt keep-going with 0 errors.
- `python.rendering` passed, and it is the only test that could have caught the binding mistake:
  it is the only Python consumer that passes the window keywords and the only one that subclasses a
  binding. It is registered wherever `Easy3D_BUILD_PYTHON_BINDINGS` is ON rather than on one
  backend (corrected 2026-11-20, when the option was compared across the local trees): the OpenGL
  tree used for these runs, `build-opengl-check`, has it OFF, so `ctest -N -R python` there reports
  0 tests and the green OpenGL suite said nothing about `WindowOptions` reaching Python, while the
  other OpenGL tree, `cmake-build-relwithdebinfo`, has it ON and runs `python.rendering` as its
  119th test - where it also passes. Run by hand it prints
  `Packaged Python Viewer, MultiViewer and OffScreen passed`.
- `tests/viewer/installed/` is compiled only in CI (`cmake -S tests/viewer/installed` against the
  installed package), so the three consumers were checked locally by syntax-only compiles using each
  tree's own `flags.make`: `viewer.cpp` and `main.cpp` against the Vulkan tree, and `unified.cpp` in
  both legs (`-DEASY3D_EXPECT_VULKAN=1` with the Vulkan flags, `=0` with the OpenGL flags). All four
  compile clean. A staged install was not rebuilt, so this is evidence about the API call, not about
  the package.
- `Mapple` rebuilt in both trees; `VulkanViewer` only in the Vulkan one, which is where
  `applications/CMakeLists.txt` adds it (`if(Easy3D_ENABLE_VULKAN)`).
  Mapple-Qt is configured in neither (Qt is on only in the Vulkan tree, where the app is skipped as
  OpenGL-only, and the OpenGL check tree sets `Easy3D_ENABLE_QT=OFF`), as before.
- `doxygen Doxyfile` in the Vulkan tree now reports **0 warnings**; the 62 `error:` lines in the same
  output are the tutorial-directory copy step (`file '.../tutorials/Tutorial_101_PointCloud' not
  found`), which predates this batch and is unrelated to it.

### 2026-11-20 — batch 144: MultiViewer reads its own cell rects, and an unbuildable resolve framebuffer fails instead of recursing

**Problem.** Two `main`-branch issues were assessed against the branch and both were worth a test
rather than a guess.

- Issue #179 (HiDPI `MultiViewer`: "the windows are overlapping") reported on a 3840x2160 display
  with scaling 2, where `window()` reported the *scaled* 1920x1080 and `framebuffer_size()` the
  3840x2160, so the code that multiplied a `window()`-derived cell rect by `dpi_scaling()` placed
  the 2x2 grid's cells over a quarter of the screen four times. The branch already derives every
  cell rect from the framebuffer extent (`easy3d/viewer/multi_viewer.cpp:138-147`, the OpenGL
  convention flip at `:145`) and calibrates the shared camera with the *logical* cell extent
  (`:136-137`), so the defect is gone by construction - but the test proved none of it. HEAD's
  `Grid::bounds()` recomputed the ideal partition from the framebuffer extent and then *used* it to
  drive picks and captures; it never read what the library had stored, so a `* dpi_scaling()`
  reintroduced into `update_division()` showed up only as a symptom after rendering - and it does
  show up there, which is worth stating plainly: with `check_cells()` deleted the same mutation
  still fails, but downstream at `FAIL: portable query included an unassigned cell or missed
  assigned geometry`. What the new check adds is that the stored rects and the camera calibration
  are compared with the arithmetic before any frame is drawn, in the backend's own convention.
- Issue #215 (`*** stack smashing detected ***` on Ubuntu 24.04 with a Radeon 760M falling back to
  llvmpipe) has two different signatures in one thread. The offscreen one ends with
  `Framebuffer incomplete, missing attachment.` immediately before the stack message, and the only
  unbounded self-recursion in the OpenGL backend is
  `FramebufferObject::_prepare_resolve_fbo()`: on a color-attachment count mismatch it deleted its
  resolve target, nulled it and called *itself*, with no bound - and because the log comes from
  `check_status()` inside the rebuild it was printing once per level. (The file's other calls into
  itself are not recursion in this sense: `read_color`/`read_depth` delegate to `resolved_fbo_`,
  which is built with zero samples and therefore takes the non-multisample branch and returns.)
  `Viewer::snapshot()` then
  created its offscreen target and ignored the returns of both `add_color_buffer()` and
  `add_depth_buffer()`, so a refused attachment went straight into that path. The same file's
  readers answered `true` after a read the driver had simply not performed: `glReadPixels` on an
  incomplete framebuffer raises `GL_INVALID_FRAMEBUFFER_OPERATION` and leaves the destination
  alone, which hands untouched memory back as the pixel, the image, or a pick.

**Change.**

- `easy3d/renderer/framebuffer_object.{h,cpp}` - `_prepare_resolve_fbo()` returns `bool` and the
  recursion becomes a two-attempt loop. Rebuilding at all stays correct, because the resolve target
  mirrors the attachment set and that set legitimately grows after the first resolve; what is
  bounded is the *second* failure, since a driver that refuses an attachment will refuse it again
  and a rebuild cannot change that. When the counts still mismatch after the last attempt it logs
  `cannot build a resolve framebuffer for the N-sample framebuffer` and returns false. All eight
  callers propagate it - `color_texture()` and `depth_texture()` return 0, both `read_color` and
  both `read_depth` overloads return false, and the two `copy_*_to_texture` resolve paths fail
  instead of resolving into an absent target.
- The four pixel- and buffer-level readers gained an explicit `is_valid()` refusal with the reason
  in the comment: checking before `glReadPixels` is the difference between a caller being told the
  framebuffer cannot answer and being handed whatever bytes its buffer already held. The same four
  multisample legs also *return* their resolve read instead of running it and falling through to
  `return true`, because a failed resolve is the same lie one level down - and on a healthy driver
  the resolve target is complete and its attachment set mirrors this one's, so the value they now
  return is the `true` they returned before.
- `easy3d/viewer/snapshot.cpp` - the offscreen target is now built *before* anything renders into
  it, and both attachment calls are checked: on refusal the target is deleted, the size is logged
  and the snapshot returns false. The place matters as much as the check - it sits ahead of
  `disconnect_all(&camera_->frame_modified)`, of the viewport save and of the projection rewrite,
  so the early return cannot strand a viewer with its update signal disconnected or its projection
  matrix half-changed.
- `tests/viewer/multi_viewer_test.cpp` - `Grid` exposes what the library actually stored
  (`views_[r][c].viewport`, plus `active_row_`/`active_col_`) and the two oracles it must satisfy:
  `partition()` states the exact integer partition of the *framebuffer* extent, and
  `active_camera_extent()` the same partition of the *logical* extent the shared camera is supposed
  to be calibrated with. `check_cells()` asserts per cell that the size matches the partition, that
  the origin matches it in the backend's own storage convention (Vulkan top-left, OpenGL
  bottom-left), that the cell lies inside the framebuffer, then that the cells' areas sum to the
  framebuffer's exactly (no overlap and no gap), and finally that `camera()->screen_width()` and
  `screen_height()` equal the active cell's logical extent. It runs after the initial layout and
  after `set_layout(3, 2)`, both points where the tiling is synchronous rather than awaiting a
  framebuffer callback.
- `tests/viewer/offscreen_backend_test.cpp` - `exercise_framebuffer_object()` (OpenGL builds, since
  `backends/opengl/framebuffer_object.cpp` is compiled only when `Easy3D_ENABLE_VULKAN` is OFF) asserts the refusal
  contract on an attachment-less framebuffer: `read_color()` of a pixel and of a buffer,
  `read_depth()` of a pixel and of a buffer, and `snapshot_color()` all return false and leave the
  caller's bytes and `float` untouched. Then the multisample case asserts the bounded rebuild from
  the other side, because a bound that is *too* tight would break this: a 4-sample framebuffer
  resolves once, gains a second color attachment, and must resolve again into a target that has
  been rebuilt to the grown attachment set at full size.

**Validation.** Sensitivity was measured by mutation, on both backends, and reverted and verified
byte-identical to HEAD afterwards.

- Re-multiplying the cell rect by `dpi_scaling()` in `update_division()` - the exact `main` bug -
  fails the new assertion on this DPI-2 host with `FAIL: cell size is not the framebuffer
  partition`, in the OpenGL tree and in the Vulkan one alike. The same mutation with the two
  `check_cells()` calls deleted fails too, but only later and elsewhere:
  `FAIL: portable query included an unassigned cell or missed assigned geometry`. The new check's
  contribution is therefore the diagnosis and the ordering, not the existence of a failure - it
  names the tiling arithmetic before any rendering is involved, on both storage conventions, which
  a scene-query symptom does not.
- Cutting the resolve bound from two attempts to one fails `viewer.offscreen` with
  `FAIL: resolving after the attachment set grew failed`, preceded by
  `E ... backends/opengl/framebuffer_object.cpp:1040] cannot build a resolve framebuffer for the 4-sample
  framebuffer`. The bound is exactly wide enough for the legitimate rebuild and no wider.
- Both trees fully rebuilt (0 errors) and their serial suites run: OpenGL 119/119 in
  `cmake-build-relwithdebinfo` (60.2 s) and 118/118 in `build-opengl-check` (58.5 s; the difference
  is that the second tree configures `Easy3D_BUILD_PYTHON_BINDINGS=OFF`), Vulkan Debug 151/151
  (239.7 s) in `cmake-build-debug`, where `vulkan.multiview` and `viewer.offscreen` cover the new
  assertions on the Vulkan leg. The later resolve-leg propagation edits only
  `backends/opengl/framebuffer_object.cpp` and that file is compiled only when
  `Easy3D_ENABLE_VULKAN` is OFF (the OpenGL source list in `easy3d/renderer/CMakeLists.txt`),
  so the Vulkan tree's binaries and its 151/151 are
  unchanged by them; both OpenGL trees were rebuilt and re-run after the edits. `vulkan.crosssection`,
  the known intermittent, passed in this run.

**Scope, honestly.** Issue #179's defect class cannot be *reproduced* locally as a failure, only
proved detectable: this display is genuinely DPI-2 (a 400x300 logical window reports an 800x600
framebuffer) so the arithmetic is exercised at scale 2 on every run, while the hosted Linux and
Windows runners report scale 1 and cannot distinguish double-scaled viewport math at all. Issue
#215's own driver state is not reproducible here either - the reporter's Radeon 760M falls back to
llvmpipe on Ubuntu 24.04, the maintainer has no AMD hardware, and CI's Linux leg already renders
through software Mesa under Xvfb and is green, so software rasterisation alone is not the trigger.
What is fixed and tested here is the two contracts the thread exposed - an unbuildable resolve
target must not recurse, and a framebuffer that cannot answer must not report success - both of
which are defects independent of that driver. The four resolve-leg returns are the weakest evidence
of the batch: turning them red would need a driver that fails a read from a *complete* resolve
target, which nothing here does, so they are covered by the no-regression runs rather than by a
failing test. The thread's *other* signature, a crash from
`Viewer::run()` with no framebuffer log line at all, is untouched by this batch and remains open.

### 2026-11-25 — OpenGL adopts the shared offscreen RenderDevice increment

**Change.** `graphics::DrawableRenderer` moved out of the Vulkan-only backend and now encodes
`DrawCommand` for both backends. `Drawable::buffer_data()` gives it a cached snapshot of OpenGL
VBO/EBO contents without changing which backend owns the drawable; readback no longer calls the
OpenGL 4.2-only `glMemoryBarrier()` and restores the caller's buffer binding. The obsolete OpenGL
`PointSelector` and transform-feedback selection implementation are removed.

- A new OpenGL `RenderDevice` borrows the caller's current OpenGL 3.2+ context. It supports plain
  triangles, one-pixel lines and points, textures, basic/material lighting, stable far-to-near
  sorted transparency, flat/scene-depth-tested triangle overlays, RGBA/depth/object-ID/primitive-ID
  readback, single-pixel/rectangular picking, point selection, resource caching, exact MSAA
  capability checks, and caller GL-state preservation. Color may be multisampled; depth and integer
  picking IDs remain single-sample. It is headless, so `present()` rejects presentation.
- Supported `Viewer::pick()` and `read_scene_depth()` queries now submit the scene through the shared
  device. `Viewer::capture()` keeps its native color/overlay/HUD pass and obtains supported-scene
  depth/object-ID metadata through the device. Pick commands use unique internal command indices,
  then resolve the exact source drawable, so overlapping drawables from one model cannot be
  confused. OpenGL capture still reports `UINT32_MAX` primitive provenance.
- Point-cloud picking and region selection use shared commands on both backends. OpenGL point
  selection currently projects and tests CPU-backed point snapshots; Vulkan retains GPU selection.
  Detached clouds and unsupported point effects use a source-slot snapshot with identity IDs and
  NaN positions for deleted slots. Native OpenGL picking remains the fallback for impostors,
  clipping, translucency and AO.
- Capability checks retain exact native fallbacks for clipping, AO, non-opaque drawables, unavailable
  CPU texture data, analytic point/line impostors, wide lines, advanced transparency, independent
  HUD depth, EDL/shadow overlays, and `MultiViewer`'s assigned-cell query semantics. The live OpenGL
  scene-rendering path is intentionally unchanged in this increment.
- A read-only review found and fixed five edge cases before validation: ambiguous model-level pick
  IDs, missing identity IDs for deleted source slots, stale cached highlight strengths, unsupported
  point effects throwing instead of falling back, and failure to restore `GL_SCISSOR_BOX`. Focused
  regressions cover all five.

**Validation.** Both configured trees rebuilt successfully. The focused/broader OpenGL run passed
**20/20** tests (12.96 s), including the adapter contract, picking/capture, overlays, parity and
annotation tutorials. The shared Vulkan run passed **6/6** (7.21 s): query, portable pick/selection,
offscreen queries, capture and GUI scene picking. Interactive Mapple checks verified single-face
picking, the Snapshot dialog, and a 2500×1834 transparent PNG with its companion view-state file.
After renaming Windows-hostile `near`/`far` test locals, the focused OpenGL device, capture, and
scene-picking tests passed **3/3** (1.22 s).

### 2026-11-27 — OpenGL depth peeling matches Vulkan and antialiases silhouettes

**Problem.** Tutorial 504 showed dark artifacts where transparent torus-knot surfaces crossed on
OpenGL, while Vulkan did not. The two backends had diverged in the layer-generation rule: OpenGL's
legacy peel compared depth through an epsilon band and merged crossing fragments with `GL_MAX`,
so a pixel could combine fragments that Vulkan deliberately rejected. Its blend also did not use
Vulkan's premultiplied front-to-back composition. This was an implementation mismatch, not the
previously suspected fundamental limitation of depth peeling at intersections.

Replacing that rule removed the mesh-edge artifacts but left a one-sample rim at the outer
silhouette. The same rasterization existed in Vulkan's peel target; it was simply less conspicuous
there. The fix therefore shares the nearest-layer algorithm and a 2x peel resolve across both
backends rather than adding an OpenGL-only workaround.

**Change.** Commit `ad29f656` updates both public entry points: portable
`RenderSettings::transparency == graphics::TransparencyMethod::peeling` through the OpenGL
`RenderDevice`, and the deprecated `easy3d::DualDepthPeeling` used by Tutorial 504. Vulkan retains
the same portable semantics and gains the shared silhouette resolve.

- Each peel pass disables blending, enables depth writes and uses a strict less-than depth test.
  Fragments at or behind the previous layer's exact depth are discarded before shading; there is
  no epsilon band and no `GL_MAX` merge. A fragment-shader depth write deliberately retains late
  depth testing so a rejected nearer fragment cannot hide the nearest surviving fragment. This
  makes the layer independent of triangle and drawable submission order.
- Zero-alpha fragments are discarded before writing depth, so an invisible surface cannot consume
  a layer and occlude a farther visible one. Layer color is premultiplied
  (`rgb * alpha, alpha`), and every resolved layer is under-blended into accumulation with
  `dst = src * (1 - dst.a) + dst`. The final accumulation is composited over the opaque scene with
  `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)` / the matching Vulkan factors.
- Peel color and depth targets are 2x the output extent on both backends. A full-screen box resolve
  averages the four premultiplied texels into one normal-resolution accumulation pixel, preserving
  straight-alpha final composition while antialiasing the peel silhouette. Peel and accumulation
  color use RGBA16F; OpenGL `FramebufferObject` now accepts `GL_HALF_FLOAT` attachments.
- OpenGL enables `GL_DEPTH_WRITEMASK` before clearing depth. This matters because OpenGL masks
  depth clears by the current write mask; the previous disabled mask could leave the peel depth
  uncleared and produce a blank frame with smooth shading.
- The legacy OpenGL implementation keeps its lighting, smooth/flat normals, two-sided and distinct
  back-color behavior, material, texture repeat, clipping, selection and highlight state. It saves
  and restores the caller's framebuffer, viewport, depth/blend/scissor/mask and clear state, and
  disables scissor testing only while using its private targets.
- Portable peeling honors each command's mapped `depth_range()` and scales explicit command
  viewports into the 2x target, including `MultiViewer` cells. Capability fallback happens before
  viewport-limit validation, so a linked-list request that falls back to peeling receives the
  correct check.
- Vulkan maps rasterized depth into the command range before previous-depth rejection and writes
  that mapped value to `gl_FragDepth`. Push constants using the shared layout are visible to both
  vertex and fragment stages. The OIT resource cache includes the peel-supersampling mode so a
  method switch cannot reuse targets at the wrong extent.

**Compatibility.** Public method names, `RenderSettings` controls, `set_max_peels()` and the legacy
`DualDepthPeeling` API are unchanged. The class remains deprecated in the compatibility archive,
without compiler warning annotations. Its former private `FramebufferObject*` storage is replaced by an equally sized opaque
`Resources*`; the historical stage/target/counter/query members remain in their original order so
the 2.8 class layout is preserved while the implementation owns the new targets.

**Validation.** Tutorial 504 was the visual fixture for the edge and silhouette reports. Focused
regressions passed on both backends:

- `opengl.transparency`, `opengl.effectpresentation`, `opengl.ddpseam` and
  `opengl.ddpintersection`;
- `vulkan.transparency` and `vulkan.effectpresentation`.

The tests now pin zero-alpha depth behavior, distinct layers separated by only `0.000002`, mapped
depth ranges, reversed transparent submission order, diagonal silhouette coverage, one/two/all-layer
bounds, and explicit cell viewports. The legacy torus-knot fixture rejects black silhouette pixels
and requires partially covered antialiased pixels; the intersection fixture requires identical output
when drawable submission order is reversed.

Complete serial CTest after the implementation passed **OpenGL 130/130 in 142.44 s** and
**Vulkan 157/157 in 216.48 s**. An earlier complete Vulkan run passed 156/157 with only
`vulkan.realcamera` reporting `test window/framebuffer/camera resize did not settle`; it passed
immediately in isolation and in the clean full rerun. `git diff --check` was clean. This is local
macOS/MoltenVK evidence; Linux, Windows and hosted CI remain separate platform gates.

**Limits.** Peeling is still bounded (four layers by default; zero requests all layers capped at
16) and can omit farther layers in high-depth-complexity scenes. Per-pixel linked lists remain the
unbounded-depth alternative where supported. The 2x color/depth targets require four times the
peel-layer storage and additional rasterization/resolve work; OpenGL rejects peeling when twice the
output extent exceeds its viewport limits, and Vulkan checks the device image limits. No performance
parity claim is made for this quality fix.

### 2026-11-27 — Independent API-unification audit and installed-package repair

**Scope.** The full `api-unification` branch was checked against pre-unification
`main` (`2924ec3fa9b736785e26a23fafc751571c614981`), the unification plan, and the
change history. The documented `KeyframeInterpolator` naming and Mapple ownership of
`CameraPath`, `KeyframeEditor`, and `KeyframeGizmo` were preserved. The detailed
findings and compatibility rationale are in
[section 8.17 of the unification report](Vulkan-OpenGL-unification.md#817-independent-api-unification-audit-and-proofreading).

**Corrections.** The audit restored the `Drawable` and `Viewer` layout guarantees,
kept `DrawCommand` at 616 bytes with depth endpoints in tail padding, and retained
legacy option constructors with non-deprecated delegation. OpenGL now rejects unsupported hard device requirements. Temporary
queries and snapshots restore native CGL/WGL/GLX/EGL context state, including
separate GLFW copies, read/draw EGL surfaces, and Windows HDC changes. MultiViewer
raw capture retains stable IDs and original drawable alpha. Native transparency
fallback now matches portable capability checks, linked-list capacity changes
reallocate the node pool, highlight/cache/query edge cases are fixed, and keyframe
replacement plus Mapple generation/undo are atomic with explicit periodicity.

Fresh package installation exposed a header collision hidden by in-tree includes:
`renderer/backends/opengl/render_device.h` was flattened over the shared
`renderer/render_device.h`. The OpenGL compatibility adapter now installs in its
backend subdirectory. The installed consumers were also corrected to use only the
frozen public API.

**Validation.** Both all-target builds succeeded. Focused regressions passed 9/9 on
each backend. Complete serial CTest passed **Vulkan 157/157 in 251.98 s** and
**OpenGL 130/130 in 114.57 s**. Fresh isolated Vulkan and OpenGL Release packages
were built and installed; all five installed consumer executables (three Vulkan,
two OpenGL) compiled and passed their offscreen rendering, text/picking, public
viewer, snapshot, coordinate-query, animation, and MultiViewer checks.
`git diff --check` passed. One intermediate OpenGL run aborted in `opengl.input`
after its PASS line; the test passed in isolation and in the clean complete rerun,
matching the documented focus/load teardown flake. No source change was made for
that non-reproducing crash.

**Limits.** This is local macOS/MoltenVK evidence. The test workflow remains
inactive as `.github/workflows/tests.txt`; Linux, Windows, and hosted CI remain
separate gates. The Milestone 5 public-header audit item and Milestones 6 and 7
remain open. The package version remains 2.7.0
although the compatibility policy targets 2.8; no release version was changed and
no commit was created by this audit.

### 2026-11-28 — OpenGL HUD/application overlay routing

**Scope.** OpenGL `Viewer`, `MultiViewer`, OffScreen capture, the shared
`DrawCommand` presentation path, and the depth-preview shader. Vulkan's
`frame_commands()` ordering remains the reference. The compatibility API and
`OverlayRenderer` declaration were retained unchanged for 2.8; see
[section 8.23 of the unification report](Vulkan-OpenGL-unification.md#823-opengl-hudapplication-overlay-routing).

**Corrections.** `Viewer::set_overlays()` now retains application commands in
private `GraphicsResources` and sets `overlay = true` so the OpenGL device does
not filter them out. A private, nonvirtual `overlay_commands()` maps and clips
viewports for the active output or snapshot tile, orders background overlays,
built-in HUD, and foreground overlays, and is shared by live frames, file
snapshots, in-memory capture, and MultiViewer. A private presented flag prevents
the native `post_draw()`/`draw_overlays()` path from duplicating submitted
content. `clear_scene()` now clears both the legacy renderer and the retained
command copy. The OpenGL depth-preview composite shader replicates single-channel
depth into RGB instead of emitting red-only output.

**Validation.** Focused overlay, HUD, capture, annotation, MultiViewer, and
effect-presentation tests passed on both backends. The first complete OpenGL run
exposed the retained-command defect in `opengl.offscreenqueries`; it passed after
the fix. Both approved build trees rebuilt successfully, and the final complete
serial desktop suites passed **OpenGL 130/130 in 132.06 s** and **Vulkan 155/155
in 237.70 s**. `git diff --check` was clean. No public signature, class layout,
vtable, or CI configuration changed.

**Limits.** This is local macOS/MoltenVK evidence; the hosted CI rerun was not
started without approval, and Linux/Windows behavior remains a separate gate.
Exact native fallback frames still use `OverlayRenderer` for states outside
`DrawCommand`. Capture-framebuffer retirement was not bundled into this change.

### 2026-11-28 — Portable capture-framebuffer retirement

**Scope.** OpenGL `Viewer::capture()` portable/device-scene frames and the
`FrameReadback::color` contract. Vulkan's `Impl::capture()` remains the reference.
See [section 8.24 of the unification report](Vulkan-OpenGL-unification.md#824-portable-capture-framebuffer-retirement).

**Corrections.** Portable captures now call `RenderDevice::render()` with the
assembled scene/overlay commands and color-only readback instead of presenting
into a Viewer-owned MSAA framebuffer. Color comes from the device-owned resolve
target. Scene depth and IDs still come from a separate scene-only one-sample
pass, preserving model/standalone IDs, `UINT32_MAX` primitive provenance, and
overlay/effect isolation. The local framebuffer is retained only for exact
fallback frames that must call native `draw_scene()`.

**Validation.** A new color-only regression asserts RGBA parity with full capture
and empty depth/ID arrays. Focused capture, overlay, HUD, clipping, resize,
MultiViewer, OffScreen, and effect-presentation tests passed on both backends.
Both approved build trees rebuilt successfully, and complete serial desktop CTest
passed **OpenGL 130/130 in 138.24 s** and **Vulkan 155/155 in 237.52 s**.
`git diff --check` was clean. No public signature, class layout, vtable, or CI
configuration changed.

**Limits.** Full removal of every local capture target remains blocked by exact
native fallback states (custom drawables, AO textures, legacy effects, transparent
drawable colors, and custom native draws). File snapshot tiling is unchanged.
This is local macOS/MoltenVK evidence; hosted CI was not rerun without approval.

### 2026-11-28 — Deprecation archive and legacy effect overlay presentation

**Scope.** Compatibility markers/warnings and the overlay presentation state shared by
OpenGL `Viewer`, `MultiViewer`, snapshots, Mapple, and the legacy AO/EDL wrappers. Vulkan's
command-only overlay presentation remains the reference. See
[section 8.25 of the unification report](Vulkan-OpenGL-unification.md#825-deprecation-archive-and-legacy-effect-overlay-presentation).

**Corrections.** The `EASY3D_DEPRECATED` macro and all uses are removed, and the Python binding
emitters that produced first-party `DeprecationWarning`s are gone; APIs, classes, symbols, and
callables remain. `tests/python/rendering.py` now asserts a warning-free rendering pass. The
duplicate `3rd_glfw` link entry on `easy3d_vulkan_corner_axes_test` was removed with the other
warning cleanup.

Overlay presentation state now has one owner per frame. `Viewer::draw_frame()` and the snapshot
tile loop reset it before virtual `draw()`; only a successful device presentation marks overlays
presented; native compatibility presenters only read the protected query. Private
`reset_overlay_presentation()`, `mark_overlays_presented()`, and `draw_deferred_overlays()` replace
the previous writable setter. `EyeDomeLighting::frame_params()` and
`AmbientOcclusion::frame_params()` publish their frame parameters on OpenGL from `begin()` and
retire them in `end()`/destruction, so `Viewer::draw()` can detect a wrapper whose `end()` composite
overwrites the target and defer foreground/background overlays until `post_draw()` or the snapshot
tile tail. Mapple's `draw()` path needs no backend-conditional presentation-state workaround.

**Validation.** The pixel-level `opengl.legacyeffectoverlay` regression covers a portable frame,
a `draw()` override that replaces `Viewer::draw()`, EDL and AO composites, foreground/background
ordering, and a deferred depth-texture overlay. The native-fallback case in
`overlay_viewer_test` now drives a full frame. Both approved build trees rebuilt, focused tests
passed, and complete serial desktop suites passed **OpenGL 131/131** (`build-opengl`) and
**Vulkan 155/155** (`build`), including an explicit `vulkan.crosssection` check. `git diff --check`
was clean; no existing public signature, class layout, or vtable changed.

**Limits.** Exact native fallback frames still own their local color target and use
`OverlayRenderer`; overlays deferred around legacy AO/EDL composites also use it after the effect
has finished. The `frame_params()` functions are public static compatibility helpers intended
for internal Viewer/effect coordination, not a new public effect system. Hosted CI was not rerun
and no commit or push was made without approval.

### 2026-11-29 — Backend-neutral Viewer PIMPL and public layout

**Scope.** Close Milestone 5's final public-header gate without refactoring frame
assembly. `Viewer` now owns one opaque `std::unique_ptr<Impl>`; the complete
backend definitions, including OpenGL runtime/window/resources/snapshot state and
Vulkan device/window/overlay/interaction state, live only in `viewer.cpp`. The
OpenGL process-global per-viewer map is removed. Shared application-facing protected
state remains in `Viewer`; backend-specific protected members are now private.
Common protected resize and offscreen constructors and Python resize trampolines
work in both builds. OpenGL offscreen hosts use a hidden GLFW window; Vulkan
remains device-only.

No `EASY3D_HAS_VULKAN` remains under `easy3d/**/*.h`. Optional
`graphics::backends::vulkan::VulkanSurface` remains the explicit native-interop
exception and requires native Vulkan headers. Installed consumers no longer use
the macro to select API; they declare the expected configuration and verify
`device().backend()` at runtime.

**Validation.** Both approved all-target builds succeeded. Final complete serial
macOS/arm64 suites passed **OpenGL 126/126 in 142.59 s** (`build-opengl`) and
**Vulkan 155/155 in 248.64 s** (`build`, MoltenVK). Fresh isolated 3.0.0 installed
offscreen consumers passed on both backends, and the installed Vulkan native and
public Viewer consumers passed. Installed-header probes reported identical
`Viewer` layout: `sizeof = 560`, `alignof = 8` for both packages. The public-header
macro scan, focused Viewer/OffScreen/MultiViewer/capture tests, and
`git diff --check` passed. See
[section 8.32 of the unification report](Vulkan-OpenGL-unification.md#832-backend-neutral-viewer-pimpl-and-layout).

**Limits.** This is local macOS/MoltenVK evidence; hosted CI, Windows installed
consumers, and separate release gates remain open. Duplicated corner-axis/HUD
assembly remains a distinct consolidation task. No commit, push, or CI change
was made.

### 2026-12-01 — Coplanar edges use a shared viewport-depth gap

The batch-17 polygon-offset/depth-bias implementation left many wall edges
invisible in the reported Mapple repro (`textured_mesh_demo.obj` with its saved
camera): the live Vulkan frame matched the user snapshot pixel for pixel, but
only about 562k pixels were dark versus about 796k in the same Mapple build on
OpenGL. Sweeping bias parameters showed that a constant term had almost no
effect and that a large slope term exposed more edges at the cost of
slope-dependent overdraw.

Both backends now realize the existing `DrawCommand::depth_bias` hint by
mapping filled triangles into `[0.001, 1]` in color passes, the same separation
the retired Mapple-Qt canvas used. OpenGL replaces `glPolygonOffset` with this
range; Vulkan replaces `vkCmdSetDepthBias` with the viewport min-depth. ID and
depth-only passes keep `[0, 1]`, so `pick()` and click-defined pivots remain
unbiased.

Verification used live Mapple frame captures at the restored camera and at a
1.5-degree orbit, not just file snapshots. At the restored view, Vulkan now
draws about 902k dark pixels and restores about 34k projected edge pixels that
were missing in the user image; final Vulkan and OpenGL frames are within
2.94 mean absolute 8-bit levels of each other. Edge-off and edge-only captures
are byte-identical to baseline, confirming that only the coplanar edge overlay
changed. Pivot probes at five pixels returned bit-identical world points with
the previous rendering code. Desktop CTest was intentionally deferred until
the separate picking task is complete; no commit, push, or hosted CI rerun was
made.

## 2026-12-01 - Coplanar edge gap raised to 0.003

With `textured_mesh_demo.obj` and edges on, two nearly identical views (`a.view`,
`b.view`) showed very different edge sets on Vulkan: the building's wall edges
vanished in one view. The viewport-depth gap of 0.001 moves filled triangles back
by only `0.001*(1-z)` in window depth (about 2e-6 at the building, which is far
from the camera), which is marginal against Vulkan's rasterizer interpolation
differences between the triangle plane and the line ribbons. A tiny camera change
then flipped the result. The minimum is now 0.003 on both backends (still
~0.3% of the eye distance in view space, so hidden edges do not leak through).
Larger values (0.02) visibly leak occluded edges. Verified by capturing both views
on Vulkan and OpenGL: the full edge set appears in both views on both backends.

## 2026-12-01 - Hover face overlay projected on the GPU

In Mapple's Click mode on Vulkan, hovering some faces of `bug.obj` (coordinates
near 8000, camera at a grazing angle) highlighted only part of the triangle; showing
edges hid the problem. Cause: the hover fill was projected on the CPU and submitted
as NDC positions with a 4-epsilon depth offset, while the scene triangle is
projected by the vertex shader. Their float rounding differs, and at grazing angles
a sub-pixel position difference becomes a depth difference far larger than the
offset, so the overlay lost the depth test (z-fighting) on part of the face. With
edges on, the scene faces were already pushed back by the coplanar gap, hiding it.
The overlay now submits world-space positions with the camera's MVP (so the GPU
computes the same depth as the scene) plus a 0.3% relative depth gap. Verified by
capturing each face of `bug.obj` before and after on Vulkan, and after on OpenGL.

## 2026-12-01 Proofreading follow-ups

- Vulkan: devices with `maxPushConstantsSize` below the 136 bytes the pipeline
  pushes are skipped; the swapchain is rebuilt only on `VK_ERROR_OUT_OF_DATE_KHR`
  (not every `VK_SUBOPTIMAL_KHR`); `render()` rejects unknown readback modes like OpenGL.
- Point surfels without normals fall back to sphere impostors instead of throwing
  (this had broken picking on such clouds). `Drawable::has_cpu_buffers()` was removed
  (always true). `LinesDrawable::set_line_width` now validates eagerly.
- `TextureManager` caches load failures under the texture name; Python
  `DrawCommand.viewport` is a 4-tuple; degenerate OBJ faces log a rate-limited warning.
- OpenGL sorted transparency still sorts triangles globally back-to-front but now
  emits one geometry per run of same-command triangles (one per mesh in the common
  case) instead of one per triangle. `OverlayRenderer` instances are kept per batch
  slot (scene-depth, independent-depth, each flat run), so GL objects are reused
  every frame instead of rebuilt whenever batch sizes differ.
- Pickers share `Picker::world_clipping_planes()`; OpenGL `QueryState::prepare`
  resets `glLineWidth(1)`. The checkerboard default repeat of 1.0 is documented in
  the Migration guide.

- CloudExpert `cloudexpert.core` CI failure (libstdc++/MSVC `length_error`): the Potree fixture writer built a vector from `metadata.str().begin()`/`.end()` of two different temporaries (undefined behavior, silently benign on libc++). Fixed in the test; `read_range` now also validates the range against the real file size before allocating. Found with an ASan/UBSan build.

### 2026-12-01 OpenGL linked-list OIT counter readback

- **Issue:** after the linked-list build pass the OpenGL device read the atomic node counter with `glMemoryBarrier` + `glGetBufferSubData` to compute `dropped_fragments`. That blocked the CPU until the whole build pass finished on every linked-list frame, so the resolve pass could not be queued ahead and CPU/GPU overlap was lost. The value is diagnostic only (viewer overflow warning).
- **Change** (`backends/opengl/render_device.cpp`): the counter is now copied with `glCopyBufferSubData` into a staging buffer guarded by a `glFenceSync` (`EffectResources::queue_counter_copy` / `resolve_counter`, at most one copy in flight). Each `render()` polls the fence without waiting and stores the result once signaled. A frame that does not use linked lists discards the pending copy and clears the count.
- **Semantics:** for presenting frames `oit_dropped_fragments()` reports the latest frame whose GPU work has completed, so it can lag by a frame. Offscreen `RenderDevice::render()` drains the pending copy before and after rendering, so its count stays exact (readback already syncs). Vulkan is unchanged (exact, read after the submission fence). Documented in `render_device.h` and `backend-parity.md`.
- **Validation:** OpenGL CTest 128/128 on macOS. macOS only offers OpenGL 4.1, so the linked-list path itself (GL 4.3) was compiled but not executed here; the exact-count overflow test (768) remains Vulkan-only. Not done: profiling the stall beforehand, and the optional "skip readback unless the warning is wanted" step.

### 2026-12-01 Viewer cleanup and CloudExpert sign-off

- `viewer.cpp`: removed the stale OpenGL manual string (both backends use `default_manual`); factored the duplicated sample-count validation, debug window title and default camera orientation into shared helpers.
- `changes/ToDo.md`: CloudExpert and deep-cleaning items marked done.
- Validation: Vulkan CTest 155/156 under `-j4` (`vulkan.imgui` timed out under load, passes alone), OpenGL 128/128.

### 2026-12-01 Renderer/viewer deep cleaning

- A strict-warning build (`-Wall -Wextra -Wunused*`) of `easy3d/renderer` and `easy3d/viewer` drove the cleanup: removed the unused `ease_smoothstep` and `dwell1`, the unused `samples`/`limits` in the Vulkan `DrawCommandValidator::validate`, and fixed three by-value `shared_ptr` loop copies in `Viewer::print_info`-style listings.
- Deleted commented-out dead code (`shape.h` `create_image_plane`, GLEW blit check, stale asserts/printf, old GL version probe, superseded impostor/projection lines).
- Left as is: `backends/opengl/obsolete/` (maintainer-parked, unbuilt) and the third-party-derived `transform_decompose.cpp` notes.
- Validation: Vulkan CTest 156/156, OpenGL 128/128.

### 2026-12-01 Viewer backend-ifdef deduplication

- `viewer.cpp`: `pick`, `read_scene_depth`, `select_points`, `device()` and `query_presentation_device()` exist once. Each backend supplies only `query_device()` and `detail::QueryContext` (a no-op under Vulkan, `OpenGLContextScope` under OpenGL; declared in `backends/glfw_runtime.h`).
- `Impl::drawables()`/`clear_drawables()` hide the Vulkan value vs OpenGL lazily created `DrawableRenderer`; `make_current()` replaces five scattered `glfwMakeContextCurrent` ifdefs; `draw_frame()` null-window guard is unconditional; per-model drawable submission is expressed once with the backend order kept explicit.
- `offscreen.cpp`, `snapshot.cpp`, `multi_viewer.cpp`: shared bodies, ifdefs only for `activate`/destructor/`resize`.
- The renderer module has no source-level `EASY3D_HAS_VULKAN` branches (only the CMake definition), so nothing to merge there.
- Behavior note: OpenGL `delete_model`/`delete_drawable` now also drop the drawable cache, as Vulkan already did.
- Validation: Vulkan CTest 156/156, OpenGL 128/128.

## 2026-12-02 CloudExpert CI fix and camera zoom clamp

- `potree.cpp`: `nodes_[index].children[octant] = read(...)` relied on operand evaluation order (unspecified before C++17; `read()` grows `nodes_`), which broke child linkage on GCC/MSVC but not libc++. The child index is now computed first.
- `ManipulatedCameraFrame::action_zoom`: zooming in stops when the pivot is within max(z_near, 1e-3*scene_radius) of the eye plane, preventing the `invalid homogeneous coordinate` failure on pan/orbit; zoom-out is never blocked.

## 2026-12-02 Tutorial 309 text glitch: one shared Vulkan staging buffer

**Symptom.** `Tutorial_309_TextRendering` on Vulkan intermittently drew its text
wrongly: glyph triangles smeared diagonally from the top-left corner and the
spacing between characters and rows appeared to change. The tutorial rebuilds its
text on every `>`/`<` (character spacing) and up/down (line spacing) key, and only
some rebuilds were affected, so it looked like a layout or kerning bug.

**Reproduction.** Standalone probes built against the Release Vulkan tree rebuilt
the text many times per run: 2–6 of 12 rebuilds were corrupted, in both a text-only
scene and the full tutorial scene, at 1, 2 and 4 samples, so MSAA was not involved.

**Not the CPU layout.** A layout-only probe produced identical output on every
iteration (15 overlay commands, 2128 vertices, identical hashes for both spacing
settings). The corruption is in the uploaded vertex data, not in
`text_layout.cpp`/`TextLayoutEngine`.

**Root cause.** Every upload created its own host-visible staging buffer, wrote the
data, copied it and destroyed the buffer. Instrumented readback of the staging
buffer on the device side showed the source already contained zeros for stretches
of 5–22 consecutive vertices, always starting at the same offsets (such as 60, 61,
74, 120): the `vkCmdCopyBuffer` copied zeros it read from the source. Positions
sometimes survived while `texcoord` and `color` were zeroed, which is exactly what
produced the smeared triangles; the intro line's upload never failed. The memory
was coherent (memory type 3, `flags = 0x6`, `coherent = 1`) and every submission is
fence-waited, so this was not a lifetime, fence or flush-ordering bug — a fresh
staging allocation per upload was the trigger. A shared staging buffer gave 0/20,
writing vertex data straight into a host-visible vertex buffer gave 0/10, padding
each per-upload staging buffer to 64 KB still glitched (4/12), and forcing
`vkFlushMappedMemoryRanges` on coherent memory did not help (4/20).

**Fix** (`renderer/backends/vulkan/render_device.cpp`). `GpuResources` now owns one
persistent staging buffer (`staging_`, grown on demand by
`staging_buffer(bytes)` to at least 64 KiB) that the point, geometry and texture
upload paths reuse; it is released in `GpuResources::clear()`. Uploads remain
synchronous and fence-waited, so the buffer is never rewritten while a copy is in
flight. The per-upload `Buffer` construction and destruction is gone, and the
`profile_staging_*` counters now report only the real (rare) allocations. No public
API changed.

**Validation.** After the fix the probes reported 0/20 (text only) and 0/10 (full
scene) glitched rebuilds, against 2–6/12 before. `vulkan.text`, `vulkan.texture`,
`vulkan.tutorial309`, `vulkan.render`, `vulkan.meshpicker`,
`vulkan.pointfallback` and `vulkan.rendersettingseffects` pass (7/7), and
`Tutorial_309_TextRendering` itself runs cleanly. Measured on an NVIDIA RTX 3090
with driver 595.99.02; the behavior is driver-specific, so other drivers may not
show the original corruption. `vulkan.textviewer` ("text controls changed depth")
and `vulkan.imageviewer` ("resize did not recenter") fail identically at the same
commit without this change and are unrelated.

## 2026-12-03 - OpenGL context requests are honored, 4.3 by default

An OpenGL host used to create exactly the `easy3d::DeviceOptions` request, whose
default was 3.3. On a driver that could have provided 4.3 (shader storage
buffers, image load/store, atomic counters) that made per-pixel linked lists,
shader-program introspection and debug-message dispatch unreachable, so every
linked-list frame logged "OpenGL per-pixel linked lists require OpenGL 4.3;
falling back to depth peeling". Raising the requested version unconditionally
would instead override an application that deliberately targets the 3.3 baseline
(the Python rendering test asks for 3.3), so the request is now used verbatim and
only the default changed:

- `easy3d::DeviceOptions::major`/`minor` (default 4.3) are requested exactly; a
  driver may return a higher version.
- A driver that cannot honour the request either maps it to the best profile it
  has or fails. macOS maps it: the bundled GLFW NSGL backend turns any
  `major >= 4` request into `NSOpenGLProfileVersion4_1Core` (`nsgl_context.m`),
  so a 4.3 request returns a 4.1 context without failing and needs no rung. As on
  any other context below 4.3, linked lists, program introspection and
  debug-message dispatch are then reported unavailable.
- A failing request falls back to 4.1 and then to the 3.3 floor with one warning
  per process instead of failing. The 4.1 rung keeps program binaries and the
  rest of the 4.1 feature set on drivers capped below 4.3.
- A context below 3.3 remains an error: no Easy3D shader or device path works
  there. Feature-level fallbacks are unchanged - linked lists need 4.3,
  average-color blending needs floating-point blending, program introspection
  needs 4.3, program binaries need 4.1, and the debug-message callback needs 4.3
  or `KHR_debug`.

**Validation** (Windows, MSVC 19.42, NVIDIA; Debug/OpenGL and Release/Vulkan
trees). A context-version probe on `corneraxes` reported 4.3 with the default
options, 3.3 with `major = 3, minor = 3`, and 3.3 plus "OpenGL 3.5 context
unavailable; falling back to 3.3" with `minor = 5`. Both trees built cleanly. The
complete OpenGL suite passed 133/133 and contained no linked-list fallback
message, confirming the 4.3 context is in use; the Vulkan tree ignores the OpenGL
version fields and is unaffected. Documentation updated: the README build table,
the 3.0.0 release notes, the migration guide, and `backend-parity.md`.

## 2026-12-03 — viewer.pointbenchmark runs at 1024x768

`viewer.pointbenchmark` asserted a 1600x917 logical window, and that exact-size
contract failed on this Mac: the display is 1512x982 logical points (3024x1964
Retina, work area 1512x949), so Cocoa clamped the requested width once the window
was ordered on screen. A probe against the vendored GLFW reported 1600x917 only
before the window appeared and 1512x917 afterwards, and the test itself read
1512x917 with a 3024x1834 framebuffer at DPI 2, while the 917 height still fit
the work area. The OpenGL 4.3 to 4.1 fallback in the same log is macOS's context
cap and has nothing to do with the window geometry; the assertion is
backend-independent, so the Vulkan legs would have failed the same way. This is
the same machine-setting failure recorded for a 1600x900 desktop on 2026-11-14,
now triggered by width rather than height.

The benchmark now requests and asserts 1024x768 at all three construction sites
(`tests/viewer/point_benchmark_test.cpp`). That size fits the work areas in use
here and on the CI runners, keeps the 4:3 aspect and the point workload
unchanged, and makes the window-size check independent of the host display again.
It is not a universal fit: a 1366x768 laptop with a taskbar would still clamp the
768-pixel height once the title bar is added. Throughput figures recorded earlier
in this file were measured at 1600x917 (and a 3200x1834 framebuffer) and are not
directly comparable with later runs.

Validation: OpenGL RelWithDebInfo tree on macOS (`cmake-build-relwithdebinfo`),
`viewer.pointbenchmark` passes 1/1 in 10.86 s; the expected macOS 4.1 fallback
warning still appears.

## 2026-12-05 — OpenGL average transparency posts a real operation probe for float blending

`AverageColorBlending` in 2.6.1 accumulated premultiplied color and a fragment
count with `GL_ONE, GL_ONE` into `GL_RGBA32F` and `GL_R32F` targets and required
no capability check. The unified 3.0 device replaced that with an extension/version
gate: `GL_ARB_color_buffer_float`, `GL_EXT_color_buffer_float`, `GL_EXT_float_blend`,
or OpenGL 4.4. That gate under-reports on this Mac. A CGL probe against the actual
`4.1 Metal - 90.5` driver, using the same 1x1 `RGBA32F`/`R32F` targets and two
additive fullscreen draws of `(0.5, 0, 0, 0.5)`, accumulated to `(1, 0, 0, 1)` with
`glGetError() == 0`, although the context advertises none of the extensions (43
extensions total, 4.1 core predates the 4.4 float-blend guarantee). The device
therefore warned once and substituted sorted transparency for a method the driver
actually performs.

`OpenGLDevice::Impl::float_blending_supported()` now keeps the extension/version
fast path and, only when it says no, runs `probe_float_blending()` once and caches
the result per device. The probe uses `opengl::QueryState` to preserve the caller's
draw/read targets, viewport, blend, depth/color masks, program, VAO, and pixel-store
state; it creates a 1x1 FBO with `GL_RGBA32F` and `GL_R32F` attachments, links a
trivial `#version 150` program, clears both attachments, draws the fullscreen
triangle twice with `GL_FUNC_ADD`/`GL_ONE, GL_ONE`, and reads back attachment 0.
Success requires approximately `(1, 0, 0, 1)` and no GL error. A driver that genuinely
cannot blend float targets still fails the probe and keeps the existing one-time
warning plus sorted fallback; no vendor/backend special case was added. The
`opengl.renderdevice` comment now describes the probe and the empty-scene check
(identical output on either path), and the migration guide, backend-parity matrix,
3.0.0 release notes, and unification report were updated.

Validation (macOS, Apple M4 Pro, Release, serial): recreated the approved
`build-opengl` (OpenGL) and `build` (Vulkan) trees with tests enabled; temporary
instrumentation confirmed the probe returned supported on this Mac, then was
removed. `opengl.snapshoteffects` and `opengl.renderdevice` passed 2/2 (1.66-2.28 s
across reruns), and the recreated OpenGL snapshot run logged no average-color
fallback. The
cross-backend `tests/cross_backend/image_diff.py` passed all six workloads; the
previously failing uniform-color average transparency pair now reports mean RGB
error 0.011 (limit 1.5), p99 1 (limit 24), 0.0000% over 16 levels, and zero alpha
mismatches against Vulkan. No commit, push, or hosted CI rerun was made.

## 2026-12-05 — macOS clamps OpenGL requests above 4.1

On macOS any OpenGL 4.x request is satisfied by a 4.1 core context, but GLFW still
raised 65543 ("Requested OpenGL version 4.3, got version 4.1") for the failed
attempt. The requested version is now clamped to 4.1 on `__APPLE__` when it is
above 4.1, so GLFW creates the context on the first attempt without raising 65543.
The viewer still emits the existing one-time warning ("OpenGL 4.3 context
unavailable; falling back to 4.1"), now before the clamped request, so the
reduction stays visible; 3.3 and 4.1 requests are unchanged and the 4.1/3.3
fallback ladder remains for other drivers.

Validation (macOS, Apple M4 Pro, Release): `opengl.renderdevice` and
`opengl.snapshoteffects` passed 2/2, and a direct run of the render-device test
logged the fallback warning but not the GLFW 65543 error. No commit, push, or
hosted CI rerun was made.

## 2026-12-05 — CI publishes Mapple runtime bundles instead of Vulkan capture images

The GitHub Actions workflow no longer uploads the `vulkan-capture-*` screenshots.
Each OS/backend matrix job now packages and uploads a `Mapple-vk-<os>` (Vulkan)
or `Mapple-gl-<os>` (OpenGL) artifact containing the `Mapple` executable, the
Easy3D shared libraries it links against, the non-system runtime dependencies
found by the platform linker query (`ldd` on Linux, `otool` on macOS, plus the
Windows build/conda DLLs), the app's own `icons/` set, and the runtime `resources/` tree (`fonts`,
`colormaps`, `textures`; OpenGL builds also include `shaders`, which
the OpenGL backend loads from files). The Linux bundle rewrites rpaths to
`$ORIGIN`/`$ORIGIN/lib` with `patchelf`; the macOS bundle rewrites references to
`@rpath` and ad hoc re-signs after `install_name_tool` edits. System/driver
libraries (glibc/libstdc++/GL/X11/Wayland/Vulkan loader on Linux, system
frameworks on macOS, OS runtimes on Windows) are intentionally not bundled.

Packaging is implemented by `applications/Mapple/deploy/package_mapple.py`, which the
workflow calls after building Mapple. The same script can be used locally to
produce a runnable Mapple package on any of the three platforms (a `.dmg`
containing a `.app` bundle on macOS, a portable directory on Linux/Windows).

`python/helper/deploy.py` was also refreshed: its usage/header now matches the
actual filename, Linux dependency collection skips common OS/runtime libraries
and reports unresolved `not found` entries, missing-path fallback resolution runs
before giving up on all platforms, macOS install-name ids are only set for
shared libraries, tool failures no longer raise unexpectedly (`check=False`),
and empty/malformed dependency names are ignored (fixing a macOS
`IsADirectoryError` when an unresolved `@rpath` resolved to a directory).

Validation: `python3 -m py_compile python/helper/deploy.py applications/Mapple/deploy/package_mapple.py`
passes locally; the workflow change was not executed on GitHub Actions.

### 2026-12-09 GPU selection documented

The choice of physical device is now written down where it happens and where users look. The scoring loop in
`init()` (`easy3d/renderer/backends/vulkan/render_device.cpp`), `easy3d::DeviceOptions::device_name`
(`easy3d/viewer/viewer.h`), `graphics::RenderDeviceOptions::device_name` (`easy3d/renderer/render_device.h`) and the
OpenGL factory (`easy3d/renderer/backends/opengl/render_device.cpp`) state what happens on a machine with more
than one GPU: Vulkan keeps the first device with the best score, which can be a card that does not drive the
display; `device_name` narrows the set to matching names and is the only way to pin the card; and OpenGL rejects
a device name because the platform assigns the adapter to the context. A machine with two discrete GPUs ties on
score, so the order the driver lists them decides.

Validation: comments only in the code; one record in `changes/mapple.md`, one bullet in
`changes/backend-parity.md` and one in `README.md`. The release Vulkan tree was rebuilt to keep the binaries in
step and Mapple still starts on the 2080 Ti. The OpenGL tree was not rebuilt (comment-only change there).

### 2026-12-09 Library logs report native paths

A Windows log mixed both separators: `executable path` and `current working dir` came from the system with
backslashes, while `resource directory: G:/3_code/Easy3D/resources` repeated the build-time `EASY3D_RESOURCE_DIR`
spelling. `resource::initialize()` now converts the candidate before it validates, stores and logs it, so the
line reports `G:\3_code\Easy3D\resources`. The places the library itself joins a directory and an entry use
`file_system::append_path()`: the HUD font files and the default open directory in `viewer.cpp`, the default
texture and colormap in `renderer/state.cpp`, and the `dialog::open` doc examples. The four object loaders
(`SurfaceMeshIO`, `PointCloudIO`, `PolyMeshIO`, `GraphIO`) store and report the native spelling of the loaded
name, so a caller that joins with `'/'` no longer shows a mixed name in its failure message or in the viewer's
model panel; the path handed to the readers is unchanged.

Validation: the release Vulkan tree builds; `Tutorial_201_Viewer_default` logs `G:\3_code\Easy3D\resources` and
loads its mesh; Mapple opened `G:/3_code/Easy3D/resources/data/sphere.obj` (every piece joined with `/`) and its
model panel showed `G:\3_code\Easy3D\resources\data\sphere.obj`, so the stored name is native end to end;
`fileio.roundtrip_and_malformed_inputs` and `util.file_system` both pass. No test compares a model name with the
string it passed to the loader, so the name change breaks no expectation.

### 2026-12-09 Polygonization keeps a patch contour as one face and opens holes by cuts

Why: the convex partition split every planar patch and the parts were joined again; on `Fig4g(result).obj` that
join left 154 vertices with two edges that continue each other. The boundary contour of a patch is now used
directly, as in PlaneMerger of PolyFit:

- Simple outer contours and no hole: each outer contour becomes one face. That face follows the contour, so it
  can be non-convex.
- Holes: two cuts open each hole between its contour and the outer contour. The hole becomes an edge inside the
  patch plane and no vertex is created. A cut that would continue a boundary edge is rejected, because the two
  edges would meet in a straight corner; the limit is the `angle_threshold` of `apply()`, the same angle that
  decides coplanarity.
- A contour that touches itself, or a patch where no pair of cuts is found: the CSG operators normalize the
  contours, PolygonPartition splits them into convex parts, and the parts are joined again where the union is a
  simple contour. Only this case can add a vertex, namely where boundary segments cross.
- A patch that fails above keeps its input faces.

Straight edges: a vertex on the border of the model whose two border edges continue each other lies in the middle
of a straight border edge, so it leaves the patch contours (step 4 of PlaneMerger). This is done only when each of
its other edges is interior to the same patch: otherwise the vertex ends a fold, and leaving it out would cut the
corner of the other patch. `merge_colinear_edges()` still removes the remaining straight vertices of valence 2.

Code: the new code reuses `Polygon2` (`is_simple()`, `is_clockwise()`, `contains()`, `area()`) and
`geom::cos_angle()`, `geom::to_radians()`. The local copies of a 2D cross product, a signed area, a
point-in-polygon test, a simplicity test and a segment crossing test are gone, and with them the distance
tolerance they needed. `make_piece()` does not test for a repeated vertex, because a repeated position already
makes `is_simple()` fail. The recursion depth limit is gone too: every step opens one hole, so the depth cannot
exceed the number of holes.

Damage found and fixed after the first version:

- A debug build stopped on `house.obj` at `size_t(_idx) < data_.size()` in `property.h`. The join of the convex
  parts read the vertex positions from the input mesh `model`, but the polygons hold vertices of the mesh that is
  being built, and the CSG fallback adds vertices there, so the index went past the end of the property. A release
  build read a wrong position silently. The join now receives the mesh that is being built.
- Warnings: the pinch-point split of `split_complex_contour()` uses `std::size_t` indices, the polygonization test
  compares `n_faces()` with `std::size_t`, and the simplification test passes `0u` for the `unsigned int`
  argument `max_valence` of `SurfaceMeshSimplification::initialize()`.

Consequence: a face follows its patch contour and can be non-convex, so the polygonization test asserts only that
no face repeats a vertex; its manifold, one-face-fan, degenerate-face and zero-length-edge checks are unchanged.

Measured (`algo.surface_mesh_polygonization` passes in 1.2 s release and 29 s debug):

- `Fig4g(result).obj`: 692 -> 56 faces, 0 collinear corners inside a face (14 before), 0 vertices with a collinear
  edge pair (154 before), area 3.919418 -> 3.919418, 1107 -> 258 vertices, no isolated vertex, no non-manifold
  vertex, no multi-fan vertex, no degenerate face, no zero-length edge, 9 non-convex faces. Three runs gave the
  same result.
- `house.obj` 11262 -> 3757, `domik.obj` 3456 -> 1806, `building.off` 19021 -> 18063, `room.obj` 2204 -> 1103,
  `fandisk.off` 12946 -> 567.
- Area unchanged on all but `fandisk.off`, which grows by 0.22 percent, because a face spans a patch that is
  planar within the coplanarity angle only.
- Without the CSG and partition fallback the counts are `house.obj` 4601 and `domik.obj` 1878, so that fallback is
  still needed.

Earlier attempts that are gone: merging coplanar faces on the finished mesh raised the collinear corners of
`Fig4g` from 14 to 19, and a strictly convex merge kept 154 collinear edge pairs. The second rebuild, the caches
and the private `merge_coplanar_faces()` member are gone with them.

### 2026-12-09 Empty OBJ material drawables are removed after a mesh edit

Why: `ObjMaterialMesh::create_drawables()` creates one triangles drawable per material part, and `rebuild_part()`
draws the whole mesh in part 0 when the face property that records the part is gone. A command that rebuilds a
mesh in place, such as `SurfaceMeshPolygonization::apply()`, discards that property. Part 0 then held the whole
surface and the other part drawables drew nothing, but stayed in the renderer.

Code:

- `Renderer::remove_empty_triangles_drawables(bool keep_if_all_empty = true)` realizes every triangles drawable
  from the model and removes the ones with neither a vertex nor an index. With the default argument it removes
  nothing when every drawable is empty, so a model whose faces were all deleted keeps its drawable. It returns 0
  at once when the renderer has fewer than two triangles drawables, because a single one is never a leftover.
  When one drawable is left, it draws the whole surface, so it is renamed "faces", the name
  `create_default_drawables()` gives the surface drawable, and its uniform color is set to
  `setting::surface_mesh_faces_color`. Without that, the color of one material part (the first material of the
  MTL file) covered the whole surface.
- `ObjMaterialMesh::create_drawables()` names the drawable "faces" when the mesh has only one material part,
  because that part draws the whole surface. The duplicate-name check uses the same name. A single-part OBJ
  thus carries the standard name (`faces_0_untextured` before), and `remove_empty_triangles_drawables()` finds
  nothing to rename.
- `MappleViewer::finalize_process()` calls it before `Renderer::update()`, so every mesh command drops the
  drawables that its edit emptied.

Measured with `resources/data/house/house.obj` (14 material parts) and polygonization at the default angle:
14 drawables with geometry, then 1 with geometry and 13 empty, then 1 drawable that draws the whole surface
(8959 triangles) and 13 removed.

### 2026-12-10 The Vulkan backend builds with the Vulkan headers of Ubuntu 22.04

Why: the Linux CI jobs build on `ubuntu-22.04` now (glibc 2.35; see the 2026-12-10 entry in
`changes/mapple.md`), and that distribution ships Vulkan headers 1.3.204. `render_device.cpp` names
the instance extension `VK_KHR_portability_enumeration` and its flag
`VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR`. Both names entered `vulkan_core.h` in Vulkan
headers 1.3.208, and version 1.3.204 has them in no header at all, not even the provisional
`vulkan_beta.h`. Both hosted Linux jobs therefore stopped on both names, at `render_device.cpp:333`
and `:335`: `VULKAN (ubuntu-22.04)` and also `OPENGL (ubuntu-22.04)`, which configures the
`build-parity-vulkan` tree for the cross-backend image comparison and builds the whole Vulkan
renderer for it. One cause, one fix; no job needed anything of its own.

Code:

- `render_device.cpp` defines the two names after `#include <vulkan/vulkan.h>`, each one under
  `#ifndef`. Both are ratified and stable: the extension name is the string
  `"VK_KHR_portability_enumeration"` and the instance flag is `0x00000001`. Newer headers keep their
  own definitions, so this host and a current SDK are untouched, and the runtime check
  `named(available, ...)` still decides whether the extension is enabled.
- Nothing else moved: no newer header is required and no build flag is added. The file needed only
  these two stable values, so anyone who builds with the distribution's Vulkan 1.3.204 headers gets
  the same fix.

Checked: `c++ -std=gnu++11 -fsyntax-only` with the Vulkan-Headers 1.3.204 release
(`VK_HEADER_VERSION` 204; a preprocessing check proves the macro is absent there) passes for
`render_device.cpp`, `viewer/viewer.cpp`, `viewer/backends/glfw_runtime.cpp` and
`tests/viewer/api_smoke/vulkan_interop.cpp`, which are the four files that include a Vulkan header.
The same command with the host's 1.4.363 headers passes too. Not checked: no full Vulkan build and no
CI run yet, so the rest of `VULKAN (ubuntu-22.04)` is still unbuilt.

### 2026-12-10 Multisampled ambient occlusion leaves the depth in the layout its descriptors name

Why: `vulkan.ambientocclusion` failed on `ubuntu-22.04` with `VUID-VkDescriptorImageInfo-imageLayout-00344`
and `VUID-vkCmdDraw-None-02699`. At draw time the single-sample depth image was in
`SHADER_READ_ONLY_OPTIMAL`, while the scene depth descriptor set that the draw binds names
`DEPTH_STENCIL_READ_ONLY_OPTIMAL`. The ambient-occlusion pass moves that image to the compute layout for
its two dispatches and put it back only for a single-sample color pass, because that pass rewrites the same
image as its depth attachment. A multisampled color pass carries a depth attachment of its own and only
samples this image, so nothing restored it after the compute reads, and the next draw contradicted the
descriptor.

Code:

- `AmbientOcclusionPassEncoder::dispatch()` has an `else` branch for a multisampled target: it transitions
  the single-sample depth from `SHADER_READ_ONLY_OPTIMAL` to `DEPTH_STENCIL_READ_ONLY_OPTIMAL` (compute to
  fragment shader), which is the layout every descriptor of that image names.
- `FrameEncoder::encode()` no longer branches on `ao_active_` in the barrier that returns the single-sample
  depth to `TRANSFER_SRC_OPTIMAL` after a multisampled color pass: ambient occlusion now leaves the image in
  that same read-only layout, so the old layout is one value.

Checked: `c++ -std=gnu++11 -fsyntax-only` with the host's Vulkan 1.4.363 headers passes for
`render_device.cpp`. A Release Vulkan tree was then built on this host (`cmake-build-vulkan`) and
`easy3d_vulkan_ambient_occlusion_test --validation` passed on MoltenVK 1.4.2 (Apple M4 Pro) and on
lavapipe (Mesa 26.3), with no validation message; both devices report four samples for the color and
depth targets (`supported_sample_counts()` returns 7 and 13), so the multisampled width of the test ran.
The same test also passes here *without* this change, under both drivers: the 1.4.363 validation layer
stays silent on that mismatch, while the 1.3.204 layer of Ubuntu 22.04 reported it. The local run
therefore shows no regression, and it does not by itself prove the hosted test goes green - that still
needs the next `VULKAN (ubuntu-22.04)` run.

### 2026-12-10 `vulkan.input` trusted a pasteboard write that the runner dropped

Why: `vulkan.input` failed on `macos-15` with `GLFW error 65545: Cocoa: Failed to retrieve string from
pasteboard`, logged by `glfw_runtime.cpp`, and then `FAIL: Ctrl+V did not move the camera to the view the
pasteboard held ("3.876194 -1.03432727 3.51490736 ...", no GLFW error)`. The two lines disagree by design:
the error came from the convenience constructor's first read of the pasteboard, outside any capture, while
the paste itself raised none. `_glfwGetClipboardStringCocoa` sets an error on every read that yields no
string (65545 when the pasteboard holds no string, 65546 when the object cannot be read), so
`Viewer::paste_view()` could not have seen a NULL there - it read text, refused to parse it, and left the
camera alone. The text was not the view the test wrote: the sentinel echo in `clipboard_usable()` passes on
that runner, so the sentinel was what the app read, which means the later `glfwSetClipboardString(held)` did
not take effect. The guard measured the clipboard before the write it depended on, not the write itself.

Code (`tests/viewer/input_test.cpp`):

- `write_pasteboard()` writes the text and reads it back, retrying once after 200 ms, because that same
  runner has also served a second read. A refusal stays a skip for the caller; any other GLFW error still
  throws. `clipboard_usable()` and both writes in the copy/paste block now go through it, including the
  `"bad camera"` write the invalid-clipboard check depends on.
- `paste_from_pasteboard()` takes the window. A paste that does not arrive and raised no error now re-reads
  the pasteboard: if it no longer holds the written text, the app had nothing of ours to paste and the test
  prints why and continues; if it does hold that text, the app ignored it and the test still fails with the
  text named. The old single guard cannot tell those apart, which is how a platform drop became a red run.

Checked: a Release Vulkan tree (`cmake-build-vulkan`) and a Release OpenGL tree were rebuilt and both
`vulkan.input` (4.05 s, `--validation`) and `opengl.input` (`PASS: camera/model shortcuts, modifiers, axes,
region/middle zoom, focus, bindings and dialogs`) pass. The local pasteboard answers every read, so both
writes took effect on the first attempt and neither skip notice printed: the retry and the re-read were not
exercised here. Only `macos-15` on the next run can show that the runner's drop now skips instead of failing.
