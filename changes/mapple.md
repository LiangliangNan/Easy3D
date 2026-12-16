# Mapple on Dear ImGui

This document tracks the migration of Mapple from Qt Widgets to a Dear ImGui
application rendered through Easy3D's backend-neutral overlay path. The ImGui app is
now `applications/Mapple` (target `Mapple`); the Qt app it replaces was
`applications/Mapple-Qt` (target `Mapple-Qt`, OpenGL only). It was retired on
2026-11-23 and is kept in the tree for reference — source plus the Qt CMake helper it
carried (`applications/Mapple-Qt/cmake/UseQt.cmake`) — but it is no longer part of the
Easy3D build (the `Easy3D_ENABLE_QT` gate and its wiring are gone) and can only be
built as a standalone project against Easy3D with the OpenGL backend
(`Easy3D_ENABLE_VULKAN=OFF`).

Status: 2026-11-17 — Phases 0–3 complete: the app builds and runs on both OpenGL and
Vulkan and covers panels, menus, log capture, drawable styling, picking readout,
point/face selection, the clipping plane, processing commands, snapshots, the camera
path with video recording, settings/layout persistence, and the rendering effects
(ambient occlusion, eye-dome lighting, soft shadow, transparency). Phase 4 (retire
Qt): the ImGui app now carries the Mapple name; batch 127 completed the final
capability pass over the Qt dialogs and the interactive keyframe editing item, so
`Mapple-Qt` can be retired.

Status: 2026-11-20 — unchanged except for the two consequences of library work (batch 142's
Snapshot `Samples` combo, batch 143's `WindowOptions` constructor) and batch 145, which lets the
Camera Path window choose the video's sample count. `Mapple-Qt` is still in the tree and still
builds with `Easy3D_ENABLE_QT=ON` on the OpenGL backend; retiring it is still an open decision,
not something these batches changed.

Status: 2026-11-22 — unchanged except for the Camera Path window's key handling and its keyframe
timing: inside it `Alt` is the keyframes' modifier (it turns the handles on while it is held,
announces nothing instead of the model's box, and `Alt`+click aims the selected pose), `Dwell (s)`
moved under the timeline strip, removing a keyframe from a loaded path no longer ends the
session — the dwell field and the timeline strip now read the path's live state instead of a copy
taken at the top of the frame — and `Insert After`/`Delete Selected` keep the dwell pauses of the
keyframes that stay, so the strip's gray bars survive an edit. `Mapple-Qt` keeps its old keys and is
untouched.

Status: 2026-11-23 — the Qt retirement is done: the `Easy3D_ENABLE_QT` gate and its wiring are
removed from the top-level and application CMake files, the Qt install steps are dropped from the
CI workflow, the README no longer lists Qt as an optional backend, and the retired
`Mapple-Qt` is kept in the tree for reference (source plus the Qt CMake helper in
`applications/Mapple-Qt/cmake/UseQt.cmake`), buildable standalone with Easy3D on the OpenGL
backend only. The ImGui app `applications/Mapple` is the supported Mapple; no Easy3D tree is
configured with Qt any more.

Status: 2026-11-29 — the 3.0.0 removal preview keeps Mapple's rendering path on the
backend-neutral host API: renderer panels write `RenderSettings`,
Transparency/EDL/AO/shadow effects come from `RenderDevice` commands, and no
application-level rendering `#ifdef` or effect-facade ownership remains. A few
text/About/log-only conditionals still label the configured backend. The retired
Mapple-Qt reference source was migrated separately in section 8.26 of
`changes/Vulkan-OpenGL-unification.md`. Both approved trees rebuilt and their full serial suites
passed OpenGL 126/126 and Vulkan 155/155; see section 8.27 of that report.

Preview audit (2026-11-29): the retired Mapple-Qt source had ten `PaintCanvas` declarations
whose definitions had been removed, preventing standalone linkage. Those definitions are restored.
Its offscreen render/pick paths now release Qt contexts through an exception-safe guard, and picking
uses the sampled framebuffer pixel center. Standalone configuration was attempted against the
OpenGL build, but this host has no Qt development package; compile/link validation of the retired app
therefore remains unperformed. See section 8.28 of `changes/Vulkan-OpenGL-unification.md`.

OpenGL Mapple follow-up (2026-11-29): enabling transparency on `bunny.ply` no longer expands
the mesh into per-triangle GPU commands for average blending or depth peeling, and the OpenGL
overlay path reuses its per-command GL resources instead of reuploading the font atlas every
frame. Video recording now keeps the status bar visible, and the Rendering/Models panels disable
their controls without fading the panel backgrounds relative to the Log panel. See section 8.29
of `changes/Vulkan-OpenGL-unification.md`.

Vulkan frame rate (2026-12-09): the Vulkan build ran at about 20 fps where OpenGL ran at 60. The
cause was the ImGui layer's overlay geometry: `ImGuiLayer::render()` built a new `graphics::Geometry`
for every overlay draw command in every frame, and the Vulkan render device caches geometry by
snapshot identity, so all ~52 commands were misses that re-packed, re-allocated and re-uploaded their
vertex buffers in a blocking submission each (~0.65 ms each, ~48 ms per frame). The layer now keeps
the previous frame's snapshot per emitted command and reuses it while that command's vertices are
byte-identical: an overlay snapshot carries vertices only, and texture and viewport are set on the
command each frame, so equal vertices mean an equal draw. Measured on the RTX 2080 Ti at 1210x668
with `EASY3D_VULKAN_PROFILE=1`: 10 213 frames in 10.4 s with 56 geometry uploads for the whole run,
against 234 frames and 12 172 uploads before. A command that really changes still pays its own
upload (~0.7 ms): with the status text changed every frame the app held ~540 fps and one upload per
frame, and the frame-rate display costs about one upload per second because `update_frame_rate()`
rewrites its string only once a second. The worst case is a frame in which many commands change at
once, such as a window resize, which changes every clip viewport.

Presentation pacing (2026-12-09): the Vulkan swapchain now requests `VK_PRESENT_MODE_FIFO_KHR`
instead of preferring mailbox, so both backends hold their loops at the display rate and Mapple's
frame-rate readout shows 60 fps on a 60 Hz panel on either of them. With mailbox the Vulkan build
reported 1000+ fps because the readout counts frames the app produced, most of which the display
never showed. See the comments at both call sites and the 2026-11-05 record in `changes/vulkan.md`.

## Decision

Rebuild Mapple on ImGui instead of adding a Qt Vulkan widget.

- The renderer side is already solved: `Viewer` runs on OpenGL and Vulkan, and the
  `ImDrawData -> graphics::DrawCommand` translation used by `Tutorial_202_Viewer_imgui`
  is backend-neutral (`vulkan.imgui` test). A Mapple shell is a `Viewer` subclass.
- Qt Widgets has no Vulkan widget. Option (1) would require per-platform
  `VkSurfaceKHR` glue (HWND / xcb / wl_surface / NSView + CAMetalLayer), resolving the
  `QWindow::setVulkanInstance` vs. viewer-owned `VkInstance` conflict, and native-child
  window composition problems with docks, menus, tooltips and modal dialogs — all in
  Easy3D core, tested on every platform, forever.
- Two UI stacks (GLFW for Viewer/tutorials/tests, Qt for Mapple) double the surface,
  device, DPI and event-loop maintenance.
- ImGui keeps one UI stack, one backend integration, and one event path, and its
  immediate mode suits 3D overlays, annotations and direct-manipulation gizmos.

## Guiding principles

1. **Capability parity, not UI parity.** Do not port the 22 `.ui` forms and 112 actions
   one-to-one. Expose what exists, in the place that makes it easy to find; add
   capabilities as they are implemented. No menu full of disabled stub items.
2. **One rendering path.** All UI geometry goes through `ImDrawData -> DrawCommand`;
   no window-toolkit drawing calls and no GL/Vulkan-specific UI code.
3. **Panels for persistent state, modal windows only for short parameter forms.**
4. **Reuse Easy3D.** `Viewer::open/save/snapshot/copy_view/paste_view`, `dialog::*`
   (native file/message dialogs via portable_file_dialogs), `RenderDevice` offscreen
   capture, `KeyframeInterpolator`, `TextLayoutEngine`.
5. **The Qt app stayed shippable** until the new app passed the Phase 1 acceptance list.

## Layout

```
menu bar                          (Viewer-independent ImGui bar)
toolbar                           (Open, Save, Fit, Snapshot, Copy/Paste View)
+-------------------+-------------------------------+-------------------+
| Rendering         |                               | Models            |
| (global + active  |        3D viewport            | (tree, current    |
|  model drawables) |                               |  model, visibility)|
+-------------------+-------------------------------+-------------------+
| Log                                                               |
+-------------------------------------------------------------------+
status bar                        (active model, counts, hint)
```

The central region is the viewer framebuffer; panels are opaque ImGui windows laid out
from `GetMainViewport()->Pos/Size` plus the app's own `menu_height_` (the ImGui work
rect reflects the menu bar only on the following frame). The side panels and the log
panel are resized by 4 px splitters drawn between them. No docking branch in Phase 0;
fixed, resizable, toggleable panels.

## Code structure

```
applications/Mapple/
  main.cpp               initialize(), argv files, run()
  mapple_viewer.{h,cpp}  Viewer + logging::Logger; frame hooks, input routing,
                         layout, app state (panels, actions, log buffer)
  imgui_layer.{h,cpp}    ImGui context, font atlas, DPI, ImDrawData -> DrawCommand
  keyframe_timeline.{h,cpp}
                          Mapple-only Camera Path timeline strip and selection UI
  ui/menu.cpp            menu bar and shortcuts
  ui/panels.cpp          toolbar, Models, Rendering, Log, status bar, About
  ui/process.cpp         Process/Property commands: parameter windows and the
                         algorithms they run
```

Reuse inventory (verified):

| Need | Existing API |
|---|---|
| File open/save + native dialogs | `Viewer::open/save`, `easy3d/util/dialog.h` (pfd) |
| Snapshot / offscreen capture | `Viewer::snapshot`, `RenderDevice` synchronous capture |
| Camera clipboard | `Viewer::copy_view/paste_view` (GLFW clipboard) |
| Camera state files | `Camera`/`ManipulatedCameraFrame` accessors, native dialogs, nlohmann JSON |
| Active model selection | `Viewer::current_model()`; new `Viewer::set_current_model()` added for panels |
| HUD toggles | protected `show_corner_axes_`, `show_frame_rate_`, `show_easy3d_logo_` |
| Point/face selection | `PointCloudPicker`, `SurfaceMeshPicker` (`easy3d::gui`) |
| Hover primitive readout | `Viewer::pick` → `PickResult` |
| Log sink | `easy3d::logging::Logger` dispatch callback |
| ImGui build | `3rd_imgui` target (GLFW backend; OpenGL3 backend excluded under Vulkan) |
| Settings/layout | app-owned `AppSettings` (`settings.h`): panel visibility/sizes, view toggles, last directory and recent files in a per-user INI; `io.IniFilename` stays disabled because the panels are fixed windows |

## Phases

### Phase 0 — shell

- [x] CMake target `Mapple` (originally `Mapple-imgui`), linked `3rd_imgui`, `easy3d::core/renderer/util/viewer`
      (`easy3d::algo` joins when processing features land).
- [x] `MappleViewer : Viewer, logging::Logger`, ImGui frame hooks and input routing.
- [x] `ImGuiLayer`: context, Droid Sans atlas, DPI scaling, ImDrawData translation.
- [x] Menu bar (File, View, Camera, Help), toolbar, status bar.
- [x] Models panel: flat model list, active model selection with the selected model's
      info directly below its name, delete, fit.
- [x] Rendering panel: background color, projection; the active model's drawables as a
      compact list (visibility, uniform color, name, current scheme) with one editor
      for the selected drawable (color scheme, scalar-field styles, texture image with
      optional stripes and repeat, lighting modes, imposters, vector field with scale,
      highlight range, smooth shading, opacity, back color).
- [x] Log panel: level-colored lines, auto-scroll, clear, copy, export.
- [x] Settings persistence, recent files: `AppSettings` (`settings.h/.cpp`) writes
      panel visibility and sizes, the pick-readout and log auto-scroll toggles, the
      video bitrate, the last-used directory and up to five recent files to a
      per-user INI (`~/Library/Application Support/Mapple/settings.ini`,
      `%APPDATA%/Mapple/settings.ini`, or `$XDG_CONFIG_HOME/Mapple/`).
      The app-owned Open/Save dialogs start in that directory and File > Open Recent
      lists the newest files (basename plus full-path tooltip, Clear Recent Files);
      missing files are pruned when the settings load.

Acceptance: open OBJ/PLY, orbit/zoom, switch active model, toggle drawables, restyle,
snapshot, copy/paste view, log feedback — on OpenGL and Vulkan.

### Phase 1 — inspection and interaction

- [x] Model data inspection: the selected model's path, vertex/edge/face counts,
      bounding box, and a collapsible property listing (`Model::property_stats`),
      drawn in the Models panel directly below the clicked model's name so it always
      describes the highlighted row.
- [x] Point/picking readouts in the status bar: nearest visible primitive under the
      pointer (world coordinates, face or point index), outlined in Click mode only;
      the query is throttled and uses `Viewer::pick` in logical window coordinates.
- [x] Selection tools: click/rect/lasso for point clouds and surface meshes written
      straight to the picker API (`PointCloudPicker`/`SurfaceMeshPicker`) instead of
      moving `tools/tool.cpp` to the overlay path. The rubber band/lasso is drawn
      through `graphics::DrawCommand`, so it is backend-neutral.
- [x] Selection operations: select all, invert, clear, delete selected (with a native
      confirmation). "Show/hide selected" was considered and left out: in a viewer,
      hiding selected points/faces hides geometry without a recovery affordance, and
      delete already covers the destructive case.
- [x] Clipping plane: a collapsible section in the Rendering panel drives the shared
      `ClippingPlane` (enable, fit to scene, guide visibility/color, cross section and
      relative thickness). The plane guide, `Alt+C/V/X` shortcuts, and `Alt`+drag
      manipulation come from `Viewer`, so Mapple adds UI/state wiring only.

Phase 1 design notes:

- Selection is stored as `v:select`/`f:select` booleans and displayed as a highlight
  mask over the drawable's own coloring (batch 122):
  `buffer::update_highlight_mask(model, drawable)` expands the property into one tint
  strength per rendered primitive (`setting::highlight_color` at 0.8), so a scalar
  field, colormap or texture stays visible while something is selected. Click/region
  changes only rebuild the mask. The selection display belongs to the selection, not to
  the tool: switching between Off/Click/Rect/Lasso keeps both the selection and the
  tint. Clearing the selection (Clear Selection, deselecting everything, or a
  replacement gesture that hits nothing) clears the mask, and the drawable's coloring
  was never touched.
- Deleting selected faces/points changes the topology, so the whole renderer is
  invalidated (`Renderer::update()`); otherwise edge/border/vertex drawables would keep
  drawing the deleted elements.
- The hover cue is an overlay, not a highlight mask (batch 124): in Click mode the
  hovered face itself is filled with a translucent depth-tested world-space overlay,
  so hovering never overwrites the selection tint (a Shift/Ctrl multi-selection keeps
  every selected face) and the whole polygonal face - not one of its triangles - is
  clearly indicated. The status-bar readout remains available in the other modes when
  Pick Readout is enabled; the cue belongs to Click only.
- Press/release/drag in selection mode are consumed by the app so the camera never
  sees them; `Esc` leaves selection mode. Input callbacks only queue work
  (`pending_pick_`, `pending_region_`, ...) because the graphics context is not
  guaranteed current during event dispatch; `process_pending_work()` runs at the start
  of `draw_gui()`, where pickers and textures can safely touch the device.
- Clipping is scene-wide, so it lives in the Rendering panel rather than per model, and
  stays usable with no model open. Enabling it fits the plane to the scene bounding
  sphere (the scale the guide and relative cross-section thickness assume). `Alt` is
  reserved for plane manipulation: a press with `Alt` bypasses an active selection
  tool so the plane remains draggable in every mode.

### Phase 2 — processing

Expose algorithms as ImGui forms behind logical menus/panels, driven by need rather
than by the Qt dialog list. Parameter forms can be small modal windows; results report
through the log panel.

- [x] Process menu with Point Cloud and Surface Mesh submenus; items are enabled only
      for the matching active model, and the point-cloud/mesh split keeps the
      "which model type" question out of the UI.
- [x] Point cloud: estimate normals (`PointCloudNormals::estimate`, neighbors +
      curvature), re-orient existing normals (`PointCloudNormals::reorient`, same
      neighbors parameter; warns instead of failing silently when the cloud has no
      normals), and simplify to a target point count
      (`PointCloudSimplification::uniform_simplification`, followed by
      `delete_vertex`/`collect_garbage`).
- [x] Surface mesh: smoothing (`SurfaceMeshSmoothing`, explicit iterations or implicit
      with the Qt dialog's boundary-aware rescaling), simplification to a target vertex
      count (`SurfaceMeshSimplification` with aspect ratio 10 and normal deviation 180
      degrees), uniform remeshing by a factor of the mean edge length
      (`SurfaceMeshRemeshing`), hole filling by maximum hole size
      (`SurfaceMeshHoleFilling::fill_holes`), and polygonization by angle threshold
      (`SurfaceMeshPolygonization`).
- [x] Point cloud: extract primitives (`PrimitivesRansac`, type toggles, the five
      detector parameters, and an option to use only the selected points; the result is
      shown with per-primitive colors in `v:color-segments`) and Poisson reconstruction
      (`PoissonReconstruction`, octree depth, samples per node, optional density trim).
      The reconstruction adds a new model named `<cloud>_poisson.ply`.
- [x] Surface mesh: fairing (minimize area, curvature, or curvature variation),
      Catmull-Clark/Loop/Sqrt3 subdivision (direct, scheme chosen in a Subdivide
      submenu), minimum-area triangulation, dual mesh, connected components and planar
      partition painted with per-component face colors (`f:color_components`,
      `f:color_planar_partition`), and uniform surface sampling into a new
      `<mesh>_sampled.ply` point cloud.
- [x] Point cloud: Delaunay 2D (`Delaunay2` on the XY projection, keeping the original
      z) and 3D tetrahedralization (`Delaunay3`; the result is a `PolyMesh`). Both add
      a named model (`<cloud>_delaunay_XY.ply`, `<cloud>_delaunay.ply`) and stop with
      a log warning instead of adding an empty model when the input is degenerate.
- [x] Surface mesh: parameterization (`SurfaceMeshParameterization`; LSCM or discrete
      harmonic with cotan/uniform weights, UVs in `v:texcoord`, optional checkerboard
      preview) and geodesic distance seeded by the vertices of the selected faces
      (`SurfaceMeshGeodesic`, shown as the `v:geodesic:distance` scalar field; the
      selection is cleared afterward so the distance colors are visible).
- [x] Surface mesh: clipping, splitting, and slicing by the clipping plane
      (`Surfacer::clip/split/slice` from `easy3d::algo_ext`, enabled by
      `Easy3D_ENABLE_CGAL`). Clip/split modify the active mesh in place; slice adds
      the cut polylines as a new graph model (`<mesh>_slice`). The commands appear
      only in CGAL-enabled builds and warn when the clipping plane is disabled or
      the plane misses the mesh.
- [x] Long-running commands (Poisson reconstruction, point-cloud/surface simplification,
      remeshing, uniform sampling) run on a worker thread behind a modal progress
      window instead of blocking the frame. The percentage comes from `ProgressLogger`
      where the algorithm reports it; otherwise the bar is indeterminate. Cancellation
      is cooperative, so the Cancel button (and Esc) is offered only for the two
      commands whose algorithms poll `ProgressLogger::is_canceled()` (remeshing and
      sampling); the others finish on their own.

Phase 2 design notes:

- Quick commands run synchronously inside `draw_gui()`; the long ones hand the model to
  a `ProcessJob` worker thread and only a modal progress window is drawn until it
  finishes. While the job runs, the panels are skipped because the worker mutates the
  model's properties (reading them from the main thread would race), and the open
  `process_op_` already blocks scene input. The worker publishes progress through
  `ProgressClient::notify()` into an atomic that the window reads each frame; the bar is
  indeterminate for algorithms that report none. `ProgressClient::cancel()` sets a flag
  that `ProgressLogger::is_canceled()` polls from the other thread, which is why that
  flag is atomic. The job's new model (Poisson, sampling) is adopted with `add_model()`
  on the main thread when the thread joins; the viewer destructor requests cancellation
  and joins before tearing down. Every command logs its duration and the resulting
  element counts when it finalizes. The shared `ProcessParams` struct keeps the
  last-used parameters; targets that depend on the model (point/vertex counts) are
  derived when the window opens.
- While a parameter window is open it is modal for the scene: mouse, keyboard, and
  hover queries are consumed before they reach `Viewer`, and a dim rectangle is drawn
  behind the window.
- After a command the whole renderer is invalidated (`Renderer::update()`) and the
  face/vertex normals are recomputed, so drawables and shading match the new geometry;
  the hover readout and the selection count cache are dropped. Polygonization rebuilds
  the mesh and discards its properties, including `f:select`/`v:select`, so the
  refreshed selection display is empty and the drawable keeps its own coloring.
- Commands without parameters (subdivision, triangulation, dual mesh, connected
  components, planar partition, Delaunay 2D/3D, geodesic distance, clipping/splitting/
  slicing) execute straight from the menu item through `run_process`; only
  parameterized commands open a window. The painting commands replace the
  drawable's appearance with their color property; `finalize_process` then
  refreshes the selection tint over that new appearance, so a selection survives
  a command that only recolors the mesh (a topology rebuild drops its
  `f:select`/`v:select` with the other properties).
- Geodesic seeds are the vertices of the selected faces, which reuses the existing
  selection tools; the command clears the selection afterward so the distance field
  is visible.
- Parameterization requires a triangle mesh with a boundary and warns otherwise. The
  checkerboard preview binds the default texture to `v:texcoord`; editing the faces'
  Color in the Rendering panel restores uniform coloring.
- Clipping, splitting, and slicing reuse the Rendering-panel clipping plane
  (`plane0()`), so the cut matches the guide exactly. Clip keeps the negative side
  (`clip_volume = false`), split keeps both sides as separate components, and slice
  adds a graph model whose closed polylines reuse their first vertex (no duplicate or
  degenerate closing edge). The commands exist only in CGAL-enabled builds and warn
  when the plane is disabled, the mesh is not triangulated, or the plane misses the
  mesh.

### Phase 3 — animation, capture, persistence

- [x] Camera path: a non-modal Camera Path window (keyframe count, Prev/Next
      navigation, playback, speed, frame rate, interpolation method, path visibility)
      plus Camera-menu commands to add (Alt+K), remove the last keyframe, clear the
      path, play/stop (Ctrl+K), show the path and keyframe cameras (Ctrl+T), and
      import/export `.kf` files. It drives `MappleViewer`'s own
      `KeyframeInterpolator`; the app's shortcuts and path overlay stay authoritative;
      the scene remains interactive while the window is open.
- [x] Video recording: Camera Path > Record Video... renders the interpolated path
      through `easy3d::video::VideoEncoder` (FFmpeg builds only; the button is
      disabled and labeled otherwise). Frames come from
      `KeyframeInterpolator::interpolate()` at the path's frame rate, are rendered
      with `Viewer::capture(..., graphics::FrameReadback::color)` at the current
      view size (cropped to the encoder's multiple-of-8 requirement), and are
      scene-only: the capture skips the viewer HUD (`snapshot_hud_` is off while
      recording) and `pre_draw()` drops the app's UI overlays for the captured
      frame. `FrameReadback::color` also skips the picking depth/ID work that the
      encoder never reads, which is the dominant per-frame cost otherwise. One
      frame is rendered and encoded per drawn frame behind a modal progress window
      (Cancel/Esc keeps the frames written so far); the camera and HUD state are
      restored at the end, and a view resize aborts the recording with the error
      logged. The bitrate and the recorded frames' multisample count are adjustable in the Camera
      Path window; the count is the recording's own choice, since the frames come from `capture()`
      rather than from the window.
- [x] View state files: Camera > Save View State... / Restore View State... write and
      read a `.view` JSON file with the window size and position, the background color,
      the projection type, the clipping/near coefficients, the scene radius and center,
      the field of view, the camera position/orientation and pivot point, and the frame
      sensitivities (rotation, translation, wheel, zoom, zooms-on-pivot). Since batch
      97 the file also carries the Snapshot dialog's settings (scale, samples,
      background, expand) as a `snapshot` object, so restoring a figure's state
      reopens the dialog with the values that figure was rendered with; a file
      without the block keeps the dialog's current values. Since batch 98 the
      timestamp is the file's first field (`saved`), with the remaining fields in
      alphabetical order. A missing or mistyped key
      keeps the current value, a window position saved on a monitor that is no longer
      connected is ignored, and restoring stops camera-path playback.
      This replaces the Qt app's row-based `.view`/`.state` text format. Mapple's
      files are JSON: Mapple-Qt's old text files are not read, and Mapple-Qt still
      reads and writes only its own format.
- [x] Snapshot dialog (scale with the resulting pixel size shown, samples, current/
      white/transparent background, frustum expansion), matching the Qt
      `DialogSnapshot`'s capabilities. Saving reuses the native file dialog and
      `Viewer::snapshot(file, scale, samples, background, expand)`; png/jpg/bmp/tga
      extensions are validated before rendering. The output contains only the scene:
      the viewer already drops its HUD, and the dialog drops the app's UI overlays
      with `set_overlays({})` immediately before capturing (the viewer renders client
      overlays in snapshots on purpose, e.g. annotations). `pre_draw()` rebuilds them
      on the next frame, so the window is unaffected. A successful save also writes
      the viewer state to `<image>.view` next to the image through
      `save_view_state(path)`: the window size, camera, background and the dialog's
      settings all come back with Restore View State..., so a figure can be
      re-rendered after an algorithm change. The View menu item, the toolbar
      button and `S` all open it.
- [x] App settings and panel layout persistence: the Phase 0 settings/recent-files
      item is implemented (`AppSettings`, File > Open Recent), so Phase 3 is complete.

### Phase 4 — retire Qt

Verify the acceptance list, migrate remaining workflows, then decide the fate of
`applications/Mapple-Qt` and the `Easy3D_ENABLE_QT` gate (remove it, or keep it for
other Qt tools). The final capability pass (batch 127) confirmed that every offered
capability was migrated, so retirement was executed on 2026-11-23: the gate, the build
wiring and the CI/README installs are gone, and `Mapple-Qt` is kept in the tree for
reference only, buildable standalone with the OpenGL backend.

The migration order agreed on 2026-11-15 is gaps first, retirement later: the Qt app
stays untouched until the missing capabilities exist in the ImGui app. The inspection
group (the four Property-menu commands), the rendering panel's color-scheme selector,
the mesh repair/orientation group (Process > Surface Mesh > Repair, plus Point
Cloud > Normalize Normals), property manipulation (Property > Manipulate
Properties...), and the small utilities (Edit menu with model manipulation,
tetrahedralization, creating a mesh from text, polyhedral boundary extraction, and
ambient occlusion) are migrated, as are the rendering effects (ambient occlusion,
eye-dome lighting, soft shadow, depth-peeling transparency) and camera state files
(Camera > Save/Restore View State...). The walk-through animation is migrated too
(Camera Path window modes: free, walking and orbit; see the 2026-11-17 changelog
entry). The Models panel's Qt extras (multi-select Duplicate/Merge/Decompose/Delete,
Auto focus, Selected only, Apply to all and in-place rename) are migrated too (see the
2026-11-17 "Models panel: selection and the remaining model commands" entry). The
load-translation options are migrated as File > Loading option (session-only, see the
2026-11-17 "File > Loading option" entry), and the status bar and info block now cover
graph and polyhedral mesh models (see the 2026-11-17 "Status-bar and info-block
graph/polyhedral readout" entry). Every capability from the Qt capability pass is
migrated; retirement proceeded on 2026-11-23, closing Phase 4.

## ImGui notes

- **Menu-bar height** = `FontSize + 2*FramePadding.y`; content is offset by
  `max(DisplaySafeAreaPadding.y - FramePadding.y, 0)`. Never push a `FramePadding`
  with `y < DisplaySafeAreaPadding.y` around `BeginMainMenuBar`: that was the real bug
  in `Tutorial_202_Viewer_imgui` (its `FramePadding.y = 0` clipped the labels), fixed
  on 2026-11-15. Default padding gives a 22 px bar.
- **Shortcuts**: the string in `MenuItem(label, "Ctrl+O")` is display-only; real
  shortcuts use `IsKeyPressed`/`Shortcut` and must be suppressed while
  `io.WantTextInput`.
- **Font/DPI**: atlas is rasterized at `16 * dpi_scaling()` with
  `FontGlobalScale = 1 / pixel_ratio`; rebuild when the pixel ratio changes.
- **Textures**: the overlay supports the font atlas plus the icons registered through
  `ImGuiLayer::icon()`. `<executable directory>/icons/<name>.png` (or, in a macOS bundle,
  `Contents/Resources/icons/<name>.png`) is decoded once into a
  `graphics::Image` (four channels, top row first, linear filtering) and the texture ID
  is the image pointer, as for the atlas; commands keep the image alive through their
  shared pointer. Icons are drawn at the font size, so the 32x32 files stay sharp on a
  2x framebuffer and are minified on a 1x one. Toolbar buttons use the icon with the
  label as a tooltip, and fall back to a text button when the file cannot be read.
  Popup-menu rows draw the icon in a leading column (`icon_menu_item()`), since
  `MenuItem()` cannot show an image.
- **Docking**: the vendored ImGui is 1.91.8 WIP, non-docking. Fixed panels are used
  now; switching to the docking branch later only affects the `3rd_imgui` sources.
- **HUD overlap**: the Viewer draws its own HUD in screen space; the new app disables
  the logo/fps HUD and repaints the information in the panels/status bar.
- **Input ownership**: decided at press time. A press over a panel is swallowed for
  the whole gesture; a press in the scene keeps its drag/release even if the pointer
  crosses a panel, so the camera never loses the button release.

## Validation

- Build the new target in both trees: `build-opengl-check` and `build-vulkan-check`.
- Smoke test both backends: launch, open a mesh, orbit/zoom, select model, toggle
  drawables, restyle, snapshot, copy/paste view, verify log output.
- Full suites stay green before any commit (`ctest -j 1 --output-on-failure`).
- Changes confined to `applications/Mapple` only need the Mapple target tested;
  the full Easy3D suites are reserved for library-wide changes.
- Changes are left uncommitted; summarize and wait.

## Changelog

### 2026-11-15 — Phase 0 shell

- Added `applications/Mapple-imgui` (target `Mapple-imgui`).
- `MappleViewer` with ImGui lifecycle, input routing, panel layout, log sink.
- Models/Rendering/Log panels, toolbar, status bar, menu bar, About.
- Added `Viewer::set_current_model(Model*)` so panels can change the active model.

### 2026-11-15 — Phase 0 built and smoke tested

- Target builds cleanly in `build-opengl-check` (OpenGL) and `build-vulkan-check`
  (Vulkan, tests ON).
- Smoke test with `resources/data/bunny.ply` on both backends: menu bar, toolbar,
  Rendering/Models/Log panels, splitters and status bar render; the model loaded from
  the command line is listed and active, its drawables appear in both panels, and log
  messages (loading, scalar-field clamping, UI-ready) reach the Log panel. The
  interactive controls were not scripted in this pass.
- Build fixes: use `easy3d::clamp()` (the project is C++11, so `std::clamp` is
  unavailable); forward declare `easy3d::Model` instead of a global `Model`;
  `ui/*.cpp` include the shell header as `"../mapple_viewer.h"`.
- Validation: serial `ctest -j 1 --output-on-failure` with tests ON in both check
  trees — OpenGL 111/111, Vulkan 145/145. `easy3d/util/version.h` reverted after
  configuring. The rebuilt OpenGL binary was launched once more to confirm it starts;
  dragging from the scene across a panel is covered by the press-time input latch
  (compiled, not scripted).

### 2026-11-15 — Tutorial_202 menu-bar clipping fixed

- `ViewerImGui::draw_gui()` pushed `FramePadding = (5, 0)` around `BeginMainMenuBar()`,
  which sets `MenuBarOffsetMinVal.y = max(DisplaySafeAreaPadding.y - FramePadding.y, 0)`
  while sizing the bar as `FontSize + 2*FramePadding.y` — labels were shifted down inside
  a bar with no room for them. It now keeps the style's `DisplaySafeAreaPadding.y` as the
  vertical padding (horizontal stays 5), so the default 22 px bar renders fully.
- Documented the rule in the `ViewerImGui` class comment (`viewer.h`) and in the
  "ImGui notes" above, so Mapple's own menu bar copies the corrected form.
- Validation: `opengl.imgui` and `vulkan.imgui` regression tests pass; both snapshots
  show the File/View/Help labels uncut.

### 2026-11-15 — Phase 1 inspection and selection

- Active-model inspection in the Rendering panel: path, counts, bounds, and a
  scrollable property listing.
- Status-bar pick readout: hovering resolves the nearest visible primitive and reports
  the model name, face/point index, and world position. In Click mode it also
  highlights the primitive through the highlight mask (`buffer::update_highlight_mask`,
  `gl_PrimitiveID` on both backends);
  Rectangle/Lasso/Off leave the scene untinted. Disable the readout with
  Select > Pick Readout.
- Select menu and toolbar toggles for Click/Rect/Lasso; Shift adds, Ctrl removes,
  plain gestures replace; Esc exits. `Ctrl+A`, `Ctrl+I`, Clear Selection, and
  Delete Selected (Del, native confirmation) operate on the active model's points or
  faces. Switching modes keeps the selection and its colors; an empty selection
  restores the drawable's own appearance.
- Selection display is a highlight mask over `v:select`/`f:select` (batch 122); the
  drawable keeps its own coloring and the mask is cleared when the selection becomes
  empty. Gestures are queued from input callbacks and executed in
  `draw_gui()`; the rubber band/lasso is overlay geometry clipped to the scene area.
- Deleting selected primitives invalidates all drawables of the model
  (`Renderer::update()`), so edges, borders, and vertices are rebuilt with the new
  topology.
- `Mapple-imgui` now links `easy3d::gui` for the pickers.
- Validation: target builds in `build-opengl-check` and `build-vulkan-check`; launched
  on both backends with `easy3d.ply`/`bunny.ply`. On Vulkan, rect/lasso gestures were
  exercised against `easy3d.ply` (1836 faces): selecting all and selecting none both
  logged the expected counts, the status bar showed `Select: <mode> (1836 selected)`,
  and the selected faces rendered in the highlight color. Click-selection, delete, and
  leaving selection mode were not scripted in this pass (the desktop was controlled
  through TeamViewer during validation).

### 2026-11-15 — Phase 1 follow-up fixes

- Deleting selected faces left stale edge/border/vertex buffers, because only the
  faces drawable was refreshed. The delete path now calls `Renderer::update()` so every
  drawable rebuilds from the new topology.
- Hovering highlighted primitives in Off mode. The highlight is now restricted to
  Click (pick) mode; Rectangle/Lasso/Off only report the readout.
- Switching Off/Click/Rect/Lasso visually cleared the selection because entering Off
  restored the saved drawable style. Selection display now persists across tool
  changes and is restored only when the selection becomes empty (Clear Selection,
  deselecting everything, or a replace gesture that misses).
- `refresh_selection_display()` re-applies the scalar selection coloring if a Rendering
  panel restyle replaced it while the selection was retained.
- The lasso outline is closed while drawing (the closing segment from the last point to
  the first) so the region matches how the picker closes the polygon.
- `Esc` leaves an active selection tool without touching the selection; with no tool
  active it would reach `Viewer`'s close-on-Esc behavior, so Mapple asks for
  confirmation before closing the window.
- Validation: both backends build. Runtime re-checking of these three paths was not
  scripted (keyboard/mouse injection was unavailable while the desktop was under
  TeamViewer control).

### 2026-11-15 — Phase 1 clipping plane

- Added a "Clipping Plane" section to the Rendering panel: Enabled (fits the plane to
  the scene on enable), Show guide, Cross section, relative Thickness (log slider), and
  guide color. It drives `ClippingPlane::instance()`; the guide rendering,
  `Alt+C/V/X` shortcuts, and `Alt`+drag manipulation are `Viewer` behavior and were
  reused unchanged.
- `Alt` presses bypass an active selection tool, so the plane can be dragged while
  Rectangle/Lasso/Click is selected.
- Validation: target builds in `build-opengl-check` and `build-vulkan-check`. The
  section was not exercised through scripted clicks.

### 2026-11-15 — Phase 2 processing (first slice)

- Added `ui/process.cpp` and the Process menu. Point cloud: estimate normals, simplify.
  Surface mesh: smooth, simplify, remesh, fill holes, polygonize. Each opens a small
  modal parameter window on the active model; results and timings go to the Log panel.
- `Mapple-imgui` now links `easy3d::algo`.
- Commands run synchronously in the frame; the parameter window consumes scene input
  while open. After a command the renderer and the face/vertex normals are refreshed,
  and the hover/selection state is revalidated.
- Validation: both backends build; the Vulkan binary was launched with `bunny.ply`
  without startup errors. Running each command through the UI was not scripted.

### 2026-11-15 — Phase 2 reconstruction and primitive extraction

- Point cloud: Poisson reconstruction (octree depth, samples per node, optional trim
  by density and island area ratio) adds a new `<cloud>_poisson.ply` mesh and makes it
  active; primitives via RANSAC (plane/sphere/cylinder/cone/torus, detector parameters,
  selected-points-only) color the cloud with `v:color-segments`.
- Both require `v:normal`; the command warns and stops otherwise instead of failing
  inside the algorithm.
- RANSAC colors become the cloud's appearance: the saved selection style is dropped so
  a later selection change cannot repaint over the segmentation.
- Validation: both backends build. The commands were not exercised through scripted
  clicks.

### 2026-11-15 — Model info moved to the Models panel

- "Model Info" left the Rendering panel and now sits above the Models list, driven by
  the selected model. With several models loaded it describes the highlighted row
  instead of whatever model happened to be active in the rendering panel.

### 2026-11-15 — Phase 2 remaining surface-mesh algorithms

- Surface mesh menu gained fairing (area/curvature/curvature-variation criterion),
  a Subdivide submenu (Catmull-Clark, Loop, Sqrt3), triangulation, dual mesh,
  connected components, planar partition, and surface sampling. Sampling adds a new
  `<mesh>_sampled.ply` point cloud.
- Commands that need no parameters run directly from the menu through `run_process`;
  only fairing and sampling open a parameter window.
- Connected components and planar partition paint faces (`f:color_components`,
  `f:color_planar_partition`) and drop any saved selection style, like RANSAC, so a
  later selection refresh cannot overwrite the painting.
- Validation: both backends build; the OpenGL binary was launched with
  `general_closed.obj` without startup errors. The commands were not exercised through
  scripted clicks.

### 2026-11-15 — Phase 2 Delaunay reconstruction

- Point cloud menu gained Delaunay 2D (XY projection) and Delaunay 3D. The 2D result is
  a `SurfaceMesh` carrying the original z values; the 3D result is a tetrahedral
  `PolyMesh`. Both add a named model and refresh face/vertex normals before it is
  shown.
- Degenerate input (fewer points than the simplex needs, or a projection with no
  triangles / tetrahedra) logs a warning and adds no model.
- `PolyMesh` needs no viewer changes: the rendering panel treats its drawables like
  any other, while the model info and status bar show the name only.
- Validation: both backends build; the app was launched with the `bunny.bin` point
  cloud. `algo.point_cloud_delaunay_triangulation_2D` and `_3D` pass in the OpenGL
  tree; the menu commands were not exercised through scripted clicks.

### 2026-11-15 — Phase 2 parameterization and geodesics

- Surface mesh menu gained Parameterize... (LSCM or discrete harmonic with cotan or
  uniform weights) and Geodesic Distance.
- Parameterization writes `v:texcoord`, requires a triangle mesh with a boundary, and
  can preview the result with the default checkerboard texture; editing the faces'
  Color in the Rendering panel restores uniform coloring.
- Geodesic distance is seeded by the vertices of the selected faces, reuses the
  selection tools instead of picking random vertices as the Qt demo did, and clears
  the selection afterward so the `v:geodesic:distance` scalar field is visible.
- Validation: both backends build; the app was launched with `general_open.obj`.
  `algo.surface_mesh_geodesic` and `algo.surface_mesh_parameterization` pass in the
  OpenGL tree; the menu commands were not exercised through scripted clicks.

### 2026-11-15 — Phase 2 clipping, splitting, and slicing (CGAL enabled)

- Enabled CGAL (6.0.1, `CGAL_DIR=~/Documents/Dev/CGAL-6.0.1/lib/cmake/CGAL`) in both
  validated trees and linked `easy3d::algo_ext` into Mapple-imgui when that target
  exists; the commands are compiled out when CGAL is unavailable.
- Surface mesh menu gained Clip by Clipping Plane, Split by Clipping Plane, and Slice
  by Clipping Plane. They use the Rendering-panel clipping plane, so the cut is
  exactly what the guide shows.
- Clip keeps the negative side (`clip_volume = false`); split cuts the mesh into two
  components without removing either side; slice adds the cut polylines as a new graph
  model (`<mesh>_slice`), with closed loops sharing their first vertex.
- The commands warn (instead of failing silently) when the plane is disabled, the mesh
  is not triangulated, or the plane misses the mesh.
- Validation: `algo.surface_mesh_clip`, `algo.surface_mesh_split`, and
  `algo.surface_mesh_slice` pass with CGAL 6.0.1; both backends build and launch with
  `general_open.obj`. The linker warns that Homebrew's gmp/mpfr were built for a newer
  deployment target (environment-specific, not an error).

### 2026-11-15 — Phase 2 background commands with progress and cancellation

- Poisson reconstruction, point-cloud/surface simplification, remeshing, and uniform
  sampling now run on a worker thread behind a modal progress window instead of
  blocking the frame, so the window keeps repainting and can show elapsed time.
- The window shows `ProgressLogger`'s percentage where the algorithm reports one and
  an indeterminate sweeping bar otherwise. Remeshing and sampling are cancelable
  (Cancel button or Esc; closing the window cancels and joins); the other algorithms
  never poll the cancel flag and say so.
- While a job runs only the progress window is drawn: the models and rendering panels
  stay out because the worker mutates the model's properties, and `process_op_` already
  blocks scene input. The job's new model (Poisson mesh, sampled cloud) is adopted with
  `add_model()` on the main thread when the thread joins; the viewer destructor
  requests cancellation and joins before teardown.
- `easy3d/util/progress.cpp`: `internal::Progress::canceled_` is now
  `std::atomic<bool>` because the main thread sets it through
  `ProgressClient::cancel()` while the worker polls `ProgressLogger::is_canceled()`.
- Validation: library suites green in both check trees (OpenGL 116/116, Vulkan 150/150,
  serial; batch 83). A threaded scratch probe confirmed cancellation stops the remesh
  early (67,330 faces at 1% versus 169,608 on completion) and that sampling returns no
  cloud when canceled. Both backends build and launch with `general_open.obj`; the
  progress window, Cancel button and Esc path were not exercised through scripted
  clicks.

### 2026-11-15 — Point-cloud normal re-orientation

- Added Re-orient Normals... directly below Estimate Normals in Process > Point Cloud,
  matching the Qt app's `pointCloudReorientNormals()`.
- It runs `PointCloudNormals::reorient` (Hoppe et al. 1992, minimum spanning tree over
  the k-neighbor graph) with the same Neighbors parameter as estimation. Unlike the Qt
  dialog it warns with "(Process > Point Cloud > Estimate Normals)" when the cloud has
  no `v:normal` property instead of relying on the algorithm's error log.
- Validation: both backends build and launch with `bunny.bin`; the algorithm itself is
  covered by `algo.point_cloud_algorithms` (green in both check trees). The menu command
  was not exercised through scripted clicks.

### 2026-11-15 — Phase 3 snapshot dialog

- View > Snapshot..., the toolbar button, and `S` now open a modal ImGui dialog instead
  of going straight to the viewer's one-shot native-dialog snapshot. It offers the Qt
  `DialogSnapshot`'s settings: scale 0.1-8 with the resulting pixel size shown, samples
  (defaults to the window's), background (current color, white, transparent), and
  frustum expansion for a different output aspect ratio.
- Saving uses the native save dialog with the viewer's png/jpg/bmp/tga filters; the
  extension is validated before rendering and the path (or the failure) is logged.
- The scene-only capture needs one extra step: the panels, menus and dialog are client
  overlays, and the viewer's file snapshot renders client overlays on purpose
  (`opengl.annotations`/`vulkan.annotations`), while only the HUD is dropped. The
  dialog therefore calls `set_overlays({})` right before `snapshot()`, and `pre_draw()`
  re-submits the UI on the next frame. An earlier manual save had the UI baked into the
  image; this is the fix.
- Like the process window, the dialog blocks scene input, closes on Esc or Cancel, and
  process commands cannot start while it is open.
- Validation: both backends build and launch with `general_open.obj`.
  `Viewer::snapshot(file, scale, samples, background, expand)` is covered by the viewer
  suites (green in both check trees). A scratch probe on both backends drew a
  full-screen client overlay and took three file snapshots: with the overlay set the
  image contains it, after `set_overlays({})` it does not, and after two more frames it
  is back (`kept=1 cleared=0 restored=1`); the probe then removed itself.

### 2026-11-15 — Phase 3 camera path window

- The Camera menu now carries the camera-path commands: Camera Path... (a floating,
  non-modal window), Add Keyframe (Alt+K), Remove Last Keyframe, Clear Camera Path,
  Play Camera Path / Stop Playback (Ctrl+K), Show Camera Path (Ctrl+T), and Import/
  Export Keyframes (.kf). Copy/paste view and the projection choice stay above them.
- The window shows the keyframe count, a Prev/Next navigator, playback, interpolation
  speed, frame rate, interpolation method (spline interpolation or fitting), and the
  path visibility. It drives the viewer's own `KeyframeInterpolator`; the existing
  viewer shortcuts therefore stay the single source of truth, and the scene remains
  interactive while the window is open (unlike the modal process/snapshot dialogs).
  Closing the window stops playback so the camera does not keep moving unattended;
  Ctrl+K still toggles it.
- Showing the path widens the scene radius over the keyframe positions (as Ctrl+T
  does) so the whole path and the keyframe cameras stay in the depth range, and
  hiding or clearing it restores the scene bounds. Import expands the radius when the
  path is already visible.
- Validation: both backends build and launch with `general_open.obj`; the
  `KeyframeInterpolator` interpolation, manual playback and `.kf` round-trip it calls
  are covered by the viewer camera-path tests (green in both check trees). The menu
  and window were not exercised through scripted clicks.

### 2026-11-15 — Phase 3 video recording

- The Camera Path window gains Record Video... (disabled below two keyframes) and a
  bitrate slider (1-50 Mbit/s, default 8). Saving goes through the native save
  dialog (mp4/mov/avi or any extension FFmpeg recognizes); the video uses the
  window's current frame rate, so the clip plays at the configured interpolation
  speed.
- Recording does not step the camera in real time. It copies
  `KeyframeInterpolator::interpolate()` and renders one frame per drawn frame
  between the UI build and the overlay submission in `pre_draw()`, so the modal
  progress window updates, Esc/Cancel work, and no other command can run while
  frames are written.
- Frames come from `Viewer::capture(samples, graphics::FrameReadback::color)`, i.e. the
  same view size as the window; a size cropped to multiples of 8 (the encoder's
  requirement) drops at most 7 rows or columns, keeping the view framing.
  `capture()`'s RGBA rows are top row first, matching the encoder. Frames are
  scene-only: `snapshot_hud_` is turned off for the recording (so neither backend
  composes the viewer HUD, including the camera-path overlay), and the app's client
  overlays are cleared just before each capture (the same `set_overlays({})`
  contract as the snapshot dialog; `pre_draw()` reinstalls the UI right after). The
  camera is restored when recording ends (success, cancel or failure), as is
  `snapshot_hud_`; a view resize mid-recording aborts it with an error rather than
  mixing frame sizes, and the frames written so far stay in the file.
- `FrameReadback::color` skips the picking output that the encoder never reads:
  Vulkan no longer copies IDs and depth (62 MB at 2880x1800) or allocates their
  host buffers per frame, and OpenGL no longer re-renders the scene once per
  drawable and scans the full depth buffer. Measured steady-state capture at
  2880x1800 with 4 samples on the `bunny.ply` + `bunny.kf` path: OpenGL Release
  21.8-23.1 -> 11.5-12.4 ms, Vulkan Release 5.3-6.1 -> 1.9-3.2 ms, Vulkan Debug
  (validation, `-O0`) 454-462 -> 140-146 ms; the color image is identical in both
  modes and the encoder still costs about 7-9 ms per frame. The 438-frame 60 fps
  recording that took 233 s in the Vulkan Debug build was dominated by the skipped
  readback; the app-level recording time was not re-measured because the dialog
  cannot be scripted.
- FFmpeg is optional: `applications/Mapple-imgui/CMakeLists.txt` links
  `easy3d::video` when `Easy3D_HAS_FFMPEG` is set (which also defines `HAS_FFMPEG`
  for the sources). Without it the button is disabled with a "requires FFmpeg"
  hint and the recorder compiles to no-ops.
- Validation: both backends build and launch with `general_open.obj`. A scratch
  probe linked against both build trees reproduced the recorder's exact sequence -
  `Viewer::OffScreen` at 645x481 (deliberately not multiples of 8), a three-keyframe
  path, per-frame `capture()`, top-left crop to 640x480, and
  `VideoEncoder::encode(..., PIX_FMT_RGBA_8888)` - and produced playable H.264
  files (61 frames at 30 fps) on OpenGL and Vulkan; an extracted frame is upright
  and scene-only. The probe then removed itself, and the app's menu/window flow was
  not exercised through scripted clicks.

### 2026-11-15 — Camera Path window layout

- Import... and Export... (the `.kf` keyframe files) now sit in the first row of the
  Camera Path window, above the keyframe count and editing controls, because loading
  or saving a path is the usual entry point when the window is opened. They had been
  at the bottom, below the recording controls.
- Record Video... and its "MP4, scene only" hint are now the last row, below the
  bitrate slider and the "needs at least two keyframes" hint that configure it.
- Validation: `applications/Mapple-imgui` builds and the app launches; the layout was
  not exercised through scripted clicks.

### 2026-11-15 — Phase 3 settings persistence and recent files

- `AppSettings` (settings.h/.cpp) stores the state that should outlive a session:
  panel visibility and sizes (left/right widths, log height), the pick-readout and
  log auto-scroll toggles, the video bitrate, the last-used directory and up to five
  recent files. It is a plain `key=value` file under the per-user configuration
  directory (`~/Library/Application Support/Mapple-imgui/settings.ini` on macOS,
  `%APPDATA%\Mapple-imgui\settings.ini` on Windows, `$XDG_CONFIG_HOME/Mapple-imgui/`
  or `~/.config` on Linux), written when the app exits and read at start-up.
  Malformed entries are skipped, missing keys keep their defaults, and recent files
  that no longer exist are dropped at load. Rendering parameters are not stored in
  this INI: since 2026-11-16 they live in `easy3d::setting` and are written to
  `rendering.json` in the same directory through `setting::save`/`setting::load`.
- File handling now belongs to the app: `MappleViewer` overrides `open()`/`save()`
  (both virtual in `ViewerBase`) so the dialogs start in the last-used directory and
  use Mapple's own filter list, which carries the aggregate "Supported formats" line
  like the Qt dialogs. Successful opens and saves feed the recent list, and File >
  Open Recent shows each entry as a numbered basename with the full path as a tooltip;
  a recent file that fails to load is dropped. `Viewer::open()`/`save()` are
  untouched, so the tutorials and other apps keep their behavior.
- Panel layout is persisted by the app rather than ImGui: `io.IniFilename` stays
  disabled because the panels are fixed windows laid out by `draw_panels()`, so there
  is no ImGui window state to save. The floating Camera Path window keeps its
  first-use default position and is not persisted yet.
- Validation: both trees build and launch. A scratch round-trip probe (linked against
  `easy3d_util`, removed afterwards) saved and reloaded every field, verified the
  newest-first recent order, and confirmed that a deleted recent file is pruned. A
  scripted run of the app itself (temporary exit timer, removed afterwards) wrote the
  file on a clean exit; a second run started from a hand-written file with custom
  sizes, visibility and bitrate and wrote the same values back, proving the
  constructor applies them, with a dead `recent.0` entry pruned. The native file
  dialogs and the Open Recent menu clicks were not scripted.

### 2026-11-15 — Rendering panel drawable order

- The per-model drawables of the Rendering panel now appear in a fixed order:
  faces, edges, borders, vertices, locks. The panel previously listed the
  renderer's three drawable collections in turn (triangles, then lines, then
  points), so the three loop passes are replaced by one pass over the collected
  drawables, stably sorted by a name rank. Names are matched by prefix so the
  polyhedral mesh's `faces:border`/`faces:interior` stay in the faces group and
  unknown drawables come last.
- Each drawable's "Visible" checkbox and "Color" swatch share one line; the
  type-specific controls (Smooth/Opacity for faces, Width for lines, Size for
  points) remain below. The "Back color" controls are shared by faces and points,
  since distinct back coloring is a `State` property of both; points drawables now
  enable it by default (batch 85 in docs/vulkan.md), so the checkbox starts checked.
- Validation: both trees build and the app launches; the row layout was not
  exercised through scripted clicks.

### 2026-11-15 — Panels stay visible during processing and recording

- A long-running background command used to take the whole UI off screen: `draw_gui()`
  returned after the progress window, so the Rendering, Models and Log panels vanished
  until the job finished. The menu, toolbar and the Rendering and Models panels now
  stay in place, drawn disabled so nothing can run a command against a model the
  worker owns. The status bar stays out (it reads vertex/face counts the worker is
  changing), and the Model Info section of the Models panel shows a "being processed"
  line instead of the live counts, bounds and properties.
- Video recording had the same early return, so the whole UI disappeared for the
  duration of a capture. The menu, toolbar and panels now stay laid out for the whole
  recording as well, drawn disabled because the recorder owns the scene: no control
  may change the model, its appearance or the camera while frames are written. The
  status bar stays out, as before.
- The Log panel remains fully usable in both cases: it is mutex-protected and never
  reads the model, so its Clear/Copy/Export buttons and scrolling keep working while
  a job runs or frames are captured.
- None of the UI reaches the output: the snapshot dialog and the video recorder drop
  the UI overlay commands before rendering their frame (`pre_draw()` captures between
  `draw_gui()` and the overlay submission), independently of whether the UI was drawn
  that frame.
- Validation: both trees build and the app launches. The disabled state during a
  running job or a recording was not exercised through scripted clicks.

### 2026-11-15 — Property menu (inspection commands)

- A `Property` top-level menu sits between Camera and Process, matching the Qt menu
  order, and exposes the four Qt inspection commands. Each is a `ProcessOp`, so it
  reuses the parameter window, the background-job/progress path and the Log feedback,
  and is disabled with the rest of the menu while the UI is busy.
- **Compute Height Field** writes `v:height_x/y/z` (positions), `e:height_x/y/z` (edge
  midpoints) and `f:height_x/y/z` (face centroids). Surface meshes additionally get
  refreshed `f:normal` and edge normals averaged from the adjacent faces (`e:normal`);
  polyhedral meshes get all three fields plus `f:normal`; point clouds get vertices
  only; graphs get vertices and edges. Unlike the Qt code, graphs are handled before
  the point-cloud branch: a `Graph` derives from `PointCloud`, so the Qt graph branch
  could never run.
- **Compute Curvatures...** carries the Qt dialog's two parameters (post-smoothing
  iterations 0-100, default 1; two-ring neighborhood, default on), runs
  `SurfaceMeshCurvature::analyze_tensor` and then writes `v:curv-min`, `v:curv-max`,
  `v:curv-mean`, `v:curv-gauss` and `v:curv-max_abs`. It is the one inspection command
  that runs in the background, since the tensor analysis is the slow part.
- **Color from Indexed Colors...** reads the Qt `.ic` format - a `v:<name>` or
  `f:<name>` header naming the index property, then `<index> <r> <g> <b>` lines with
  0-255 colors, ignoring blank lines and `#` comments - and writes
  `v:color_indexed`/`f:color_indexed`; indices without a color become black. The Qt
  implementation only handled point-cloud vertices and logged "not implemented yet"
  for meshes; the ImGui command also handles surface-mesh vertices and faces.
  *Removed 2026-11-16 (gap group 5): the command was unused, and Compute Ambient
  Occlusion took its place in the Property menu.*
- **Topology Statistics** logs the Qt report: connected components (first 10) with
  their sphere/disc/cylinder/torus classification and F/V/E/B counts, border sizes
  and the isolated-vertex count for a surface mesh; vertex/edge counts plus the degree
  histogram for a graph.
- Scope note: the Qt commands only store properties; displaying them goes through the
  rendering panel's color-scheme selector, which is migrated in the next entry. Until
  then the new properties were visible in Model Info, in the saved file and in the
  Log, not in the viewport.
- Validation (2026-11-15, macOS): `Mapple-imgui` builds in `cmake-build-release`
  (Vulkan), `build-vulkan-check` and `build-opengl-check` (OpenGL); each binary
  launches with `resources/data/bunny.ply` and reports "Mapple UI ready", then was
  stopped. The ImGui window is not scriptable, so the menu commands themselves were
  not exercised; the algorithm calls they wrap are the ones covered by
  `tests/algo/surface_mesh_algorithms_test.cpp`.

### 2026-11-15 — Rendering panel color schemes

- Every drawable in the Rendering panel has a "Color scheme" combo listing what its
  shader can consume, taken from the drawable's own model: "Uniform color", the
  `:color` properties, texture coordinates (`:texcoord`), and numeric scalar fields
  labeled "scalar - <name>". Triangles are offered the face properties, lines the
  edge properties, and all drawables the vertex properties; surface-mesh triangles
  also get the halfedge texture coordinates. `Graph` is tested before `PointCloud`,
  which it derives from. Vector properties (normals) and bool selection properties
  are not offered: the former are not scalars and the selection has its own display.
- Selecting a scalar field reveals the colormap controls: the eight bundled colormaps
  (`default`, `french`, `rainbow`, `blue_red`, `blue_white`, `blue_yellow`,
  `black_white`, plus the generated `random`), discrete coloring with 2-64 stripes,
  and value clamping with lower/upper percentiles kept below 100 together. Textures
  come from `TextureManager`, so identical requests share one texture; a colormap
  file that is missing falls back to the State's default scalar texture.
- The chosen style (colormap, discrete/stripes, clamping) is remembered per model and
  drawable name, so it survives frames and renderer updates that recreate drawables;
  the coloring itself stays in the drawable's State. Deleting a model drops its
  entries, like the selection styles.
- This closes the previous entry's scope note: height fields, curvatures and indexed
  colors are now viewable, and the combo also presents the `f:chart` segmentation
  coloring that the renderer applies automatically when a model has one (e.g.
  `bunny.ply` starts with the faces already scalar-colored).
- While a background command owns the model the combo is replaced by an "unavailable
  while processing" line, since the worker can add or remove properties concurrently.
- Divergences from Qt: Qt spread the same controls over six widgets (scheme, style,
  discrete, stripes, clamp, two clamp percentages) and offered `f:select`/`e:select`
  bool fields; the texture-file picker and texture repeat controls are still
  unmigrated, so textured schemes use the checkerboard texture.
- Validation (2026-11-15, macOS): builds in `cmake-build-release` (Vulkan),
  `build-vulkan-check` and `build-opengl-check` (OpenGL). All three launch with
  `bunny.ply` (surface mesh, already `f:chart` colored) and report "Mapple UI ready";
  the Vulkan release build additionally launched `graph.ply` (graph), `sphere.plm`
  (polyhedral mesh) and `polyhedron.bin` (point cloud), covering every model branch
  of the scheme list.
  Because the ImGui window is not scriptable, a temporary in-panel probe (removed
  afterwards) applied all eight colormaps - including the discrete variants - to
  bunny's `f:chart` and finished with a 20% clamp on both backends; `buffer.cpp`
  logged "scalar field range [0, 1000] clamped (20%, 20%) to [110, 737]", proving
  the style reached the texture-coordinate rebuild. The combo clicks themselves were
  not exercised.

### 2026-11-16 — Mesh repair and orientation (Phase 4 gap group 3)

- Process > Surface Mesh gains a Repair submenu with the Qt repair commands: Repair
  Polygon Soup, Orient and Stitch Polygon Soup, Stitch with/without Reorientation,
  Orient Outward, Reverse Orientation, Remove Isolated Vertices, Remove Duplicate and
  Folding Faces, Detect Self-Intersections, and Remesh Self-Intersections. Point Cloud
  gains Normalize Normals next to Re-orient Normals. The commands run immediately (no
  parameter window) and report to the Log panel.
- The heavy ones run on the existing worker thread with the indeterminate progress
  window: the two soup commands, both stitches, duplicate/folding removal, and
  self-intersection detection/remeshing. Reverse Orientation, Remove Isolated
  Vertices and Orient Outward stay on the main thread; Orient Outward validates
  "closed triangle mesh" before paying for the CGAL round trip, and Qt ran all of
  these synchronously.
- Repair/orient/stitch and Orient Outward rebuild the mesh through CGAL
  (`SurfaceMesh::clear()`), so every property - including the selection - is
  discarded. After the join the viewer drops the stored selection style and skips the
  selection display, instead of restoring a style whose `f:select` no longer exists
  (which would warn and fall back to uniform). Detect Self-Intersections instead
  marks both faces of every pair in `f:select` and lets the normal selection display
  show them; it wipes any previous selection first, as in Qt.
- CGAL gating matches Qt: repair, orient-and-stitch, remove duplicate/folding faces,
  detect and remesh log the "requires CGAL support" build hint when the app is built
  without it; both stitches and orient-and-stitch fall back to
  `SurfaceMeshStitching` with Qt's "install CGAL..." warning.
- Worker-thread commands now catch exceptions (CGAL preconditions throw) and log
  "failed" instead of letting the exception escape the thread and terminate the app;
  the main thread still finalizes, with a "stopped early" warning if it happened.
- Fixed: a color scheme could not return to a scalar field after "Uniform color".
  `apply_scalar_style` re-applied the *drawable's* property name, which uniform
  coloring resets to `uniform color`, so the buffer found no such property and fell
  back to uniform. The style now carries the chosen scheme's location and property;
  the colormap/clamp controls keep using the drawable's current property.
- Validation (2026-11-16, macOS): all three trees build; `cmake-build-release`
  (OpenGL on this machine), `build-vulkan-check` (Vulkan) and `build-opengl-check`
  launch and report "Mapple UI ready". A temporary probe (removed afterwards) called
  `run_process` with the same operations the menu items use, on files chosen for each
  path: `repair/self_intersection/pig.off` found "3 pairs of faces intersect" and
  remeshed 891 -> 899 faces (then 0 duplicate/folding faces); `blobby-shuffled.off`
  repaired 8844 -> 2027 vertices over 4050 faces, then oriented/stitched it and ran
  both stitches (0 border pairs after the repair) and isolated-vertex removal;
  `partial_overlap.off` removed 1 overlapping face (2 -> 1); `sphere.obj` (closed
  triangle mesh) reported "face orientations corrected to point outward" and then
  "face orientations reversed"; `fountain/pointcloud.ply` normalized 479187 normals.
  The duplicate/self-intersection probe was repeated on the Vulkan build and the soup
  probe on the OpenGL check build. The menu clicks themselves were not scripted.
  The non-CGAL `#else` branches were syntax-checked with the app's own compile flags
  minus `-DHAS_CGAL`. For the color-scheme fix, a probe switched bunny's faces to
  uniform and then back to `f:chart` on both backends: the drawable stayed
  `SCALAR_FIELD`, `buffer.cpp` logged
  "scalar field range [0, 1000] clamped (5%, 5%) to [11, 917]", and no
  "not found" warning appeared.

### 2026-11-16 — Property manipulation (Phase 4 gap group 4)

- Property > Manipulate Properties... opens a non-modal window on the whole model
  list: a model combo, vertex/face/edge/halfedge sections with property counts and
  types, and a toggle that reveals the properties the editor normally hides (mesh
  bookkeeping such as `v:locked`, and the selection display). Right-clicking a
  property offers Remove, Rename..., Convert to (the numeric types), and Generate
  color property. The window sizes to its content on first use, so a model with few
  properties gets a short window. The scene stays interactive while it is open.
- The four operations fix the defects of the Qt dialog instead of reproducing them:
  - Conversion now actually changes the data type. A typed conversion moves the
    values to a uniquely named temporary property (checked through the container's
    type query), removes the old one and gives the temporary the original name, so a
    pre-existing `<name><name>` property can no longer make the conversion fail
    silently. The menu offers only convertible numeric types; Qt listed vec2/vec3,
    which it could not convert.
  - Rename validates the destination first (`PropertyContainer::rename` itself
    replaces the name even when another property already has it) and rebuilds the
    name from the location prefix, so renaming `f:foo` on vertices yields `v:foo`
    instead of `v:f:foo`. Renaming a property to its own name just closes the dialog.
  - Drawables and the appearance saved by the selection display follow a rename or
    conversion; when the property a drawable displays is removed, the drawable keeps
    a valid uniform color instead of the old "property not found" fallback. Removing
    `v:select`/`f:select` also restores the style saved before the selection display.
  - A generated color property is shown immediately: the drawable that draws that
    location switches to it (or, while a selection is shown, it becomes the style
    restored when the selection ends), which is why generated colors are now visible
    without a trip to the Rendering panel. Names follow the Qt scheme
    (`v:color-<name>`, `f:color-<name>`); int/unsigned int/std::size_t/bool/unsigned
    char fields use one random color per segment and float fields the bundled rainbow
    colormap. The colormap sample is clamped to the last column (Qt read the first
    pixel of the following row at the maximum) and a constant float field is refused
    with a message, instead of producing a meaningless colormap.
  - `v:select`/`f:select` are listed only as internal properties and are not offered
    for conversion; both remain removable, which restores the saved selection style.
- Validation (2026-11-16, macOS): all three trees build (`cmake-build-release`,
  `build-vulkan-check`, `build-opengl-check`). A temporary probe (removed afterwards)
  called the same helpers the context menu calls and reported 26 passing checks on
  `bunny.ply` (four shared prefix checks plus: face int property converted to float
  with values preserved, rename, duplicate-destination detection, generated
  `f:color-probe-renamed` displayed on the faces drawable, drawable follows the
  renamed `f:colors`, uniform fallback after removal, random colors from an int
  segmentation, constant float field refused, cleanup) and 14 on
  `fountain/pointcloud.ply` (the four prefix checks plus: vertex segmentation colors
  displayed on the vertices drawable, int -> unsigned int, rename, uniform fallback).
  A second short probe put a float `f:color-chart` in the way before generating colors
  from bunny's `f:chart`: the colors were created as `f:color-chart-1` (vec3), and
  regenerating reused `f:color-chart`.
  The window was also forced open with internal properties shown for the duration of
  a run: no errors or assertions, and "Mapple UI ready" appears in the log. The
  context-menu clicks themselves were not scripted. Leaving changes uncommitted per
  the standing rule.

### 2026-11-16 — Small utilities (Phase 4 gap group 5)

- Edit menu, between Property and Process: Add Gaussian Noise... (point clouds and
  meshes; sigma defaults to 0.001, with a button that sets the Qt suggestion of 1% of
  the bounding-sphere radius), Translational Recenter, Apply Manipulated
  Transformation, and Give Up Manipulated Transformation.
- Every model now gets a `Manipulator` when it is added, so a model can be moved and
  rotated before its coordinates are changed. Alt+left-drag rotates and Alt+right-drag
  translates the current model; while the clipping plane is enabled Alt keeps
  belonging to the plane. The manipulation frame is drawn while Alt is held or while
  the model's transform is not the identity, so a pending transform stays visible.
  Apply bakes the matrix into the points and re-derives the mesh or point-cloud
  normals; Give Up resets the current model's manipulator; Translational Recenter
  subtracts the first model's bounding-box center from every model, resets their
  manipulators and fits the screen.
- Process > Surface Mesh > Tetrahedralization runs `SurfaceMeshTetrahedralization` in
  the background and adds `<base>_tetrahedralization.plm`, warning when the mesh is
  not a closed triangle mesh. Create from Text... drives `TextMesher` with the Qt
  defaults (text "Easy3D", 45 pt, extrusion 10, 4 bezier steps, collision-free) and a
  font picker; it is the one command that needs no current model, and when the text
  equals the current mesh's name it rebuilds that mesh in place instead of adding a
  second copy. Process > Polyhedral Mesh > Extract Boundary writes the boundary as
  `<base>_boundary.ply` through `SurfaceMeshBuilder`.
- Property > Compute Ambient Occlusion... replaces the unused Color from Indexed
  Colors... . It bakes the scalar `v:ao` and the vertex colors `v:ao_color` in the
  background (radius ratio, rays per vertex, bias ratio) on triangle meshes and shows
  `v:ao_color` on the faces drawable immediately, instead of leaving the result to be
  found in the Rendering panel. `v:ao_color` is listed by the Rendering panel's color
  scheme combo (which recognizes `:color` and `_color` names).
- Validation (2026-11-16, macOS): all three trees build (`cmake-build-release`,
  `build-vulkan-check`, `build-opengl-check`) and launch with "Mapple UI ready". A
  temporary probe (removed afterwards) called the algorithms the dialogs call and
  passed 23 checks on `sphere.obj`, `bunny.bin`, `general_closed.obj`, `sphere.plm`
  and the generated text mesh: noise moves mesh vertices and cloud points; adding a
  model attaches a manipulator; rotate/translate gestures change its matrix; Apply
  bakes exactly `matrix * p` into every vertex and resets the manipulator; Give Up
  leaves the points unchanged; recentering zeroes the first model's bounding-box
  center; tetrahedralization adds the PolyMesh; text creation without a current model
  adds a model and a rebuild regenerates the same one; boundary extraction produces
  80 faces/42 vertices from `sphere.plm`; AO writes `v:ao`/`v:ao_color` and colors the
  faces drawable. Menu and dialog clicks were not scripted. The probe closed the window
  before its first frame, which aborts during teardown; with the window kept open the
  run exits cleanly, so this is an artifact of that harness, not of the commands.
  Leaving changes uncommitted per the standing rule.

### 2026-11-16 — Rendering effects (view polish)

- The Rendering panel has an Effects section (collapsed by default) with the four
  full-frame effects the Qt app's Global Setting panel exposed: ambient occlusion
  (radius ratio 0.01–0.1, intensity 0–1, bias 0.001–0.05), eye-dome lighting
  (strength 0–2, sampling radius 0.5–8 pixels), soft
  shadow (Poisson 25x25 / 32x64 / 64x128 / 100x100 and regular 49x225 patterns, light
  distance 3–50, softness 0–1, darkness 0–1), and depth-peeling transparency.
- The effects are mutually exclusive, as in Qt: enabling one turns the others off.
  `MappleViewer::draw()` selects the active effect and wraps the scene render in its
  `begin()/end()` pair (OpenGL composites in `end()`, Vulkan publishes frame params
  that the next `Viewer::draw()` consumes). Soft shadow refreshes its virtual
  background color from the viewer background each frame; transparency draws the
  surfaces itself only when there are visible triangle surfaces, and otherwise
  draws the plain scene (without falling through to the other effects' objects,
  which are null - that fall-through crashed the first frame of a restored
  transparency session with no model loaded).
- The eye-dome lighting parameters mirror the two knobs of kleinicke/ply-visualizer
  (`strength` and `radius` of its EDL pass): the strength scales the depth response and
  the radius is the neighborhood each pixel compares its depth with, in pixels.
  `MappleViewer::apply_effect_parameters()` pushes them into
  `RenderSettings::eye_dome_lighting` alongside the enable flag, so the panel behaves
  exactly like the ambient-occlusion and shadow sliders (a control change re-pushes the
  settings and redraws).
- The effect switches and parameters are not app state: they are the `effect_*`
  variables of `easy3d::setting`, edited in the panel and pushed into the live effect
  when it is enabled or a control changes. They are persisted with the library's own
  JSON writer/reader (`setting::save(std::ostream&)` / `setting::load(std::istream&)`)
  to `rendering.json` next to `settings.ini`, so every rendering setting the library
  knows round-trips without the app keeping a copy; the restored switch re-creates
  the effect on the next launch. The app's INI file keeps only UI state.
- Validation (2026-11-16, macOS): a temporary probe (removed afterwards) loaded the
  bunny, applied non-default AO and shadow parameters, cycled AO → EDL → shadow →
  transparency → off, and passed 17/17 checks on both `build-opengl-check` and
  `build-vulkan-check`: each toggle leaves only the requested effect on, the AO and
  shadow parameters reach the live effects, and every effect frame differs from the
  plain frame. The shadow frame shows the soft ground shadow on both backends; the
  OpenGL penumbra on the white background is low-contrast, so its pixel delta is
  small. The Mapple-imgui target compiles and links in all three trees and launches
  with "Mapple UI ready"; UI clicks were not scripted. Persistence was checked from
  the CLI: a probe round-tripped `setting::save(std::ostream&)`/`load(std::istream&)`
  through a JSON file, a seeded `rendering.json` was restored at launch (the log
  shows "rendering settings loaded from ..." and "ambient occlusion enabled"), and a
  graceful Alt+F4 exit wrote it back ("rendering settings saved to ..."), so the
  effect state survives a restart. With transparency restored and no model loaded,
  the fixed builds of both backends stay up and exit cleanly.

### 2026-11-16 — Mapple promoted; Qt app becomes Mapple-Qt

- The ImGui app took over the Mapple name: `applications/Mapple-imgui` became
  `applications/Mapple` (CMake target and binary `Mapple`, app title "Mapple -
  OpenGL"/"Mapple - Vulkan"), and the Qt app became `applications/Mapple-Qt`
  (target `Mapple-Qt`, still OpenGL only and still behind `Easy3D_ENABLE_QT`).
  The rename was done with `git mv`, so both histories follow the directories.
- The per-user settings directory moved from `Mapple-imgui` to `Mapple`
  (`~/Library/Application Support/Mapple` on macOS, `%APPDATA%\Mapple` on Windows,
  `$XDG_CONFIG_HOME/Mapple` on Linux). On the first run as Mapple, `settings.ini`
  and `rendering.json` are copied over once from the old directory when they are
  missing, so recent files, layout and rendering state survive the rename; the log
  is now `<build>/bin/Mapple.log`.
- Validation (2026-11-16, macOS): all three trees reconfigured to pick up the new
  targets and fully rebuilt; the Qt bundle is now `Mapple-Qt.app` (release tree, Qt
  enabled). OpenGL `build-opengl-check` 116/116 and Vulkan `build-vulkan-check`
  150/150, green, no flakes. The Mapple binary launches and logs "Mapple UI ready"
  with the new `Mapple.log` and reads `~/Library/Application Support/Mapple`;
  `easy3d/util/version.h` is unchanged.

### 2026-11-16 — Camera state files (Phase 4 gap)

- Camera > Save View State... / Restore View State... (below Copy/Paste View)
  write and read a `.view` file holding the window size and position, the
  background color, the projection type, the clipping/near coefficients, the
  scene radius and center, the field of view, the camera position/orientation
  and pivot point, and the frame sensitivities (rotation, translation, wheel,
  zoom, zooms-on-pivot). The file is JSON (nlohmann, same library as
  `rendering.json`): a missing or mistyped key keeps the current value, so a
  file from another Mapple version restores the parameters it has.
- Restoring resizes the window first (the camera aspect follows), places it only
  when the saved position lies on a connected monitor's work area, stops
  camera-path playback (which would otherwise overwrite the restored camera on
  the next frame), and remembers the file's directory for the next dialog.
  Saving starts from `<model>.view` (or the last-used directory when no model is
  loaded).
- This is a capability migration, not a format migration: the Qt app's
  row-based `.view`/`.state` text files are not read, and Mapple-Qt still reads
  only its own format.
- Validation (2026-11-16, macOS): `Mapple` builds in `build-opengl-check` and
  `build-vulkan-check` and launches with "Mapple UI ready" on both backends.
  The library is unchanged, so the suites were not rerun; the save/restore
  dialogs were not scripted. `easy3d/util/version.h` is unchanged.

### 2026-11-16 — Rendering panel: drawable list and one editor

- The Rendering panel no longer repeats a full styling block for every drawable. The
  scene-wide controls stay at the top: background swatch, projection radios, and the
  Effects and Clipping Plane sections collapsed to one header each. The active
  model's drawables are then listed one line per drawable: visibility checkbox,
  uniform color swatch, name, and the current color scheme right-aligned. The line
  is a selectable spanning the row; the checkbox and the swatch take the clicks they
  cover. Hidden drawables are drawn dimmed.
- Below the list, a single editor shows the selected drawable: the color-scheme combo
  with its scalar-field controls (colormap, discrete/stripes, clamp range), then the
  type-specific controls (smooth shading, opacity and back color for triangles, width
  for lines, size and back color for points). The styling logic is unchanged; only
  the layout moved.
- The selection is stored by drawable name, the key the scalar styles already use,
  so it survives renderer updates that recreate the drawables. Picking a color in the
  row's swatch is an explicit request for uniform coloring; the editor's scheme combo
  stays the place to switch to a property or a scalar field. Previously every
  drawable had its own color edit sitting next to its scheme combo, so picking a
  color there silently reset a scalar coloring.
- The Effects and Clipping Plane headers name their state ("Effects (shadow)",
  "Clipping Plane (on)") and carry a stable id, so the title changes without losing
  the expanded state. The notes they used to print (one effect at a time, where the
  face opacity lives, the Alt-drag hint) moved into header/checkbox tooltips.
- Validation (2026-11-16, macOS): both check trees build. The panel was checked on
  OpenGL with a point cloud and a surface mesh: the five drawables of the mesh
  listed their visibility, color, name and scheme, and the selected row's editor sat
  below. The Vulkan tree launched ("Mapple UI ready (Vulkan)"); its window opened
  behind the OpenGL instance, so the panel was not re-checked there. The library is
  unchanged, so the suites were not rerun; no clicks were scripted.

### 2026-11-16 — Rendering editor: lighting modes, imposters, highlight range

- The drawable editor now opens with a `Lighting` combo that names the three modes the
  library's two flags encode: Unlit (`lighting()` off), Front (the default), and Front
  and back (`lighting_two_sides()` on). The `Back color` checkbox and its swatch stay
  disabled unless the drawable is two-sided, because the back color only takes effect
  then.
- Lines gained an `Imposter` combo (Plain, Cylinder, Cone) and points one (Plain,
  Sphere, Surfel), each next to the width or size control it interacts with. Points
  keep the width/size slider, whose tooltip already said it is the impostor's
  diameter for lines.
- A `Highlight range` block (checkbox plus From/To drag fields) tints a range of
  rendered primitives. Polygons are triangulated, so face indices count triangles;
  the range is stored per model and drawable name and survives renderer updates. While
  a configured range is on, the hover picking aid in Click mode leaves that drawable's
  highlight alone instead of overwriting it on every hover; enabling a range on the
  hovered drawable also clears the stale hover range.
- Still missing from the user's list: discrete textured shading with a stripe count
  and the vector-field display, which has no renderer/State API yet.
- Validation (2026-11-16, macOS): both check trees build. The OpenGL instance was
  checked with `bunny.ply` (Lighting "Front and back", Back color, Highlight range) and
  a point cloud (Imposter "Plain", Size); the Vulkan instance was captured by window id
  because CLion held focus, and its panel matched. The library is unchanged, so the
  suites were not rerun; no clicks were scripted.

### 2026-11-16 — Rendering editor: textures and vector fields

- Drawables colored by texture coordinates now get a `Texture` block: the image in
  use, a `Choose...` button (native dialog, starting in `resources/textures/`), a
  `Discrete` checkbox that quantizes the image into `Stripes` bands, and `Repeat` and
  `Fraction` drag fields. Picking a texture scheme applies the remembered image
  instead of resetting to the default checkerboard, and a drawable that already has a
  file texture shows its name.
- Every drawable gets a `Vector field` combo with the vec3 properties its primitive
  type samples (vertices for points, edges for lines, faces for triangles) and a
  `Scale` drag. The field is drawn by a `vector - <field>` lines drawable, which is
  shared by all drawables showing that field and stays out of the drawable lists
  (it is a rendering aid, not a drawable of the model); `Disabled` hides it. Graph
  models do not offer vector fields because the library's buffer update has no
  variant for them.
- Validation (2026-11-16, macOS): both check trees build and launch. Two temporary
  env-gated probes (removed before the final build) confirmed on OpenGL that
  `f:normal` produces visible arrows and the texture quantizes; the final builds on
  OpenGL and Vulkan show the new blocks with the texture scheme of `room.obj`. The
  library is unchanged, so the suites were not rerun; no clicks were scripted.

### 2026-11-16 — Rendering panel: controls appear only when they can take effect

- The drawable editor hides controls that cannot change the result instead of showing
  them disabled: `Smooth shading` only while the drawable is lit, `Back color` only
  for two-sided lighting (and only with lighting, since an unlit pass shades neither
  side), `Opacity` only while the Transparency effect is on (the only pass that
  applies alpha; the Vulkan renderer rejects an opacity other than 1 without it), and
  the highlight From/To fields only while the range is enabled.
- The Effects section shows the AO radius/intensity/bias fields only while ambient
  occlusion is on and the shadow pattern/light distance/softness/darkness fields only
  while the shadow is on. The Clipping Plane section shows its guide, cross-section
  and thickness controls only while the plane is enabled (thickness only with a cross
  section) and the guide color only while the guide is visible.
- The `vector - <field>` lines drawables the editor creates to draw field arrows are
  rendering aids of the field selection, not drawables of the model: they are left out
  of the Rendering panel's drawable list and the Models tree, whose groups list only
  the model's own drawables. The arrows stay visible and are still controlled by the
  `Vector field` combo.
- Validation (2026-11-16, macOS): both check trees build and launch ("Mapple UI ready
  (OpenGL/Vulkan)"). The gated panel was checked on OpenGL with `room.obj` (no Back
  color, Opacity or highlight fields when inapplicable) and on Vulkan with `bunny.ply`
  (two-sided lighting shows Back color while Opacity and the highlight fields stay
  hidden). A temporary env-gated probe (removed afterwards, together with its
  `<cstdlib>` include) selected `f:normal` at startup: the capture showed the arrows
  drawn while neither list contained a "vector - f:normal" row, and the probe-free
  builds list faces, edges, borders, vertices and locks only. The library is unchanged,
  so the suites were not rerun; no clicks were scripted.

### 2026-11-16 — Snapshots keep their view state

- A successful snapshot writes the viewer state to `<image>.view` next to the image
  through the `save_view_state(path)` overload (Camera > Save View State... shares the
  same writer). Restoring it brings back the window size, camera and background, so
  after an algorithm change a paper figure can be re-rendered from the previous view.
- The state file also records the Snapshot dialog's own settings under a `snapshot`
  object — scale, samples, background choice and frustum expansion — and restore
  applies them with the same limits the dialog enforces. A file without the block (or
  without one of its keys) keeps the dialog's current values. Opening the dialog after
  a restore keeps the restored sample count instead of re-seeding it from the window.
- The save block in `ui/snapshot.cpp` relies on `save_view_state`'s own logging (the
  duplicate "view state saved" line is gone) and no longer opens a throwaway ofstream
  as a writability test, so a failed write leaves no empty file behind.
- Validation (2026-11-16, macOS): both check trees build and launch. Temporary probes
  (removed afterwards; the only `getenv` left in the app is the pre-existing
  `XDG_CONFIG_HOME` one) saved a state at 1200x800 with the camera at (3.7, -2.1, 84),
  scale 2.5, samples 7, the white background and no frustum expansion; a fresh process
  restored it and logged exactly those values with the resized window, and the file
  held the `snapshot` block. No clicks were scripted; the library is unchanged, so the
  suites were not rerun.

### 2026-11-16 — macOS restore dialog and the `.view` header

- Restore View State... no longer greys out every file on macOS. The vendored
  portable-file-dialogs backend passed the filter to AppleScript as
  `choose file ... of type {"view"}`, and `choose file` reads a four-character string
  as a classic file type code, so the pattern matched nothing (`.jpeg` behaved the
  same; three-letter and five-character extensions worked). Four-character extensions
  are now left out of the `of type` list, and a filter with no expressible extension
  opens an unfiltered panel whose selection the caller validates.
- The `.view` file writes `saved` as its first field (through
  `nlohmann::ordered_json`); the other fields keep their alphabetical order, so a
  snapshot's state file still starts with the timestamp for a quick check of its age.
- Validation (2026-11-16, macOS): probes linked against both check trees' rebuilt
  `libeasy3d_util` opened the dialog with the app's filters and returned the `.view`
  path on both backends; a temporary init() probe (removed) confirmed the field order.
  Both binaries were rebuilt and relaunched afterwards. No clicks were scripted; the
  suites were run for the library change (OpenGL 116/116, Vulkan 149/150 with a
  desktop focus flake that passed in isolation).

### 2026-11-16 — Models panel: info under the clicked name

- The per-drawable visibility checkboxes left the Models panel; drawable visibility
  stays in the Rendering panel's drawable list. Models are now a flat list of
  selectable names (active row highlighted) with the same Fit to this model / Delete
  context menu.
- Clicking a name activates that model and draws its info - path, vertex/edge/face or
  point counts, bounding box and the collapsible property listing - directly below
  the name, indented; clicking another name moves the block there. The separate
  "Model Info" section above the list is gone, and a model being processed in the
  background shows its notice in the same place.
- Validation (2026-11-16, macOS): a mesh and a point cloud were opened on both
  backends; the info block sat under the active name with no drawable checkboxes and
  moved when the load order changed. The shared trees could not relink while
  `easy3d/util/setting.cpp` was mid-edit, so the panel file was compiled with each
  check tree's flags and linked against its libraries. Suites not rerun (app-only).

### 2026-11-17 — Distance measuring tool

- The toolbar gains `Measure` (`measure`, icon `resources/icons/measure.png`). It arms
  a one-shot two-click tool: the first left press in the scene places a marker, the
  second completes the segment, logs the distance, reports `Distance: <d>` (four
  decimals) in the status bar and disarms. While armed the button keeps the pressed
  background, the status bar prompts `Measure: click the first/second point`, and the
  scene hint reads `LMB measure   Esc cancel`.
- Esc clears an armed or completed measurement; with no measurement left the next Esc
  behaves as before (leave selection mode, or ask before closing). Arming Measure
  clears the previous measurement, cancels a camera-path tool and leaves the selection
  mode, and arming a selection mode or a path tool cancels an armed measurement, so
  only one tool consumes scene presses. Alt still belongs to the clipping plane and
  model manipulation.
- The annotation is a screen-space overlay (a warm-orange segment 2 logical pixels wide
  with square endpoint markers), not scene geometry: the chord between two picked
  surface points runs through the model, so a depth-tested line was invisible in the
  first implementation. The press defers its pick to `draw_gui()` like the selection
  picks, so the pick runs where the graphics context is current. Like the selection
  rubber band, the annotation is not part of snapshots or video captures.
- The armed button's pressed background is pushed under the pre-click armed state: the
  click toggles the state, and reading it again after the call pushed nothing on the
  arm click (and leaked the push on the disarm click), which aborted with
  `PopStyleColor() too many times` on the first arm. The push/pop pair now uses
  `measure_was_armed`, captured before `toolbar_button()`.
- Validation (2026-11-17, macOS, Release): both check trees build and launch; a
  temporary `MAPPLE_MEASURE_PROBE` probe (removed afterwards; `getenv` count zero)
  armed the tool and clicked two points on bunny.ply, and window captures on both
  backends show the segment, both markers, `Distance: 0.142902` in the status bar and
  the `Esc clears the measurement` hint; the probe log also shows the post-second-click
  `armed 0`. The armed one-point state was exercised by the probe but its window was
  used for a second click before the capture, so only the completed state was
  photographed. The reported crash was then reproduced by hand as loading graph.ply
  and clicking Measure; with the fix, the same real clicks arm and disarm the tool on
  both backends (graph.ply, `Distance: 12.9830` and `Distance: 35.6835` reported, no
  imgui assertion). Suites not rerun (app-only change).

### 2026-11-17 — Status-bar and info-block graph/polyhedral readout

- The status bar's current-model readout now covers the two remaining model types:
  a `Graph` shows `<name>  N vertices, N edges` and a `PolyMesh` shows
  `<name>  N vertices, N edges, N faces, N cells`. The four PolyMesh counts are the
  same set the Qt status bar displayed (Qt used separate `#faces`/`#vertices`/
  `#edges`/`#cells` labels; Mapple keeps its compact one-line form). The
  surface-mesh and point-cloud lines are unchanged.
- The Models panel's info block uses the same counts under the path: `Graph` adds
  `N vertices, N edges` and `PolyMesh` adds `N vertices, N edges, N faces, N cells`.
- Validation (2026-11-17, macOS, Release): Vulkan launched with `graph.ply` active
  showed `graph.ply 80 vertices, 120 edges` in the status bar and `80 vertices, 120
  edges` in the info block; Vulkan and OpenGL launched with `sphere.plm` active showed
  `42 vertices, 171 edges, 220 faces, 90 cells` in both places. Both check trees
  rebuilt. Suites not rerun (app-only change); no clicks scripted.

### 2026-11-17 — File > Loading option (load translation)

- The File menu starts with a Loading option submenu holding the Qt actions as an
  exclusive radio group: No translation (default), Translate relative to first vertex,
  and Translate relative to last known vertex. A choice sets the process-wide
  `easy3d::Translator` status that the file loaders consult and logs the mode; the
  last-known choice also logs the recorded offset, like the Qt messages.
- Session-only, as agreed: the choice is not saved in `settings.ini`, and the viewer
  constructor resets the translator to `DISABLED`, so every launch starts with No
  translation.
- Validation (2026-11-17, macOS, Release): a temporary env-gated probe called
  `set_load_translation` before loading two command-line models. First-vertex mode
  logged each mesh's first vertex as the recorded offset and shifted the bounds
  accordingly (`hemisphere.ply` by (0 0 1)); switching to last-known before the second
  file applied exactly the recorded offset (`fandisk.off` z-range became -1.511..-0.489).
  Default launches of both backends showed no translation log. The probe was removed,
  both check trees rebuilt. Suites not rerun (app-only change); the menu was not
  click-scripted.

### 2026-11-17 — Models panel: selection and the remaining model commands

- The panel is a clean list of model names; the active model's info (path, counts,
  bounds, properties) lives in its own region at the bottom of the panel, directly
  above the footer buttons. The region's height follows its content (measured on the
  previous frame, so expanding Properties or a longer wrapped path grows it) and the
  list takes all remaining room.
- Rows are now multi-selectable: a plain click selects only that row, Ctrl/Cmd toggles
  it, and Shift extends from the anchor; the clicked row also becomes the active model
  (the info block follows it). With no explicit selection the active model is the
  selected row, so the footer and context menu keep acting on it. Double-click a row
  (or Rename) edits the name in place; the edit keeps the parent directory and the
  extension, and an empty name is rejected. Esc drops the edit.
- Batch commands act on the selection in scene order (or on the active model when
  nothing is selected). The context menu offers Fit to this model, Duplicate, Merge
  selected, Decompose, Rename, Invert selection and Delete; the footer keeps only the
  Auto focus / Selected only checkboxes. The Fit and Delete buttons left the footer:
  Fit stays on the context menu (and the F key), Delete on the context menu, and
  Apply to all moved to the bottom of the Rendering panel, because it copies
  rendering styles. Delete asks once for the whole selection and is deferred to the
  end of the panel so the list is never modified while it is being drawn.
- Duplicate clones a surface mesh, point cloud, graph or polyhedral mesh to
  `<name>_copy` and makes the copy active. Merge joins the selected surface meshes
  into `merged_mesh` and the selected point clouds into `merged_point_set` (writing
  `f:index`/`v:index` like the Qt app), deletes the merged-away sources and selects
  the results. Decompose extracts the connected components of selected surface meshes
  into `<parent>/<base>_part_N` models, deletes the originals and selects the parts.
- Apply to all copies the active model's drawable state (including the colormap
  choice) and the point/line/triangle extras (point size and impostor, line width and
  impostor, smooth shading and opacity) onto same-named drawables of every other
  model. The button is pinned at the bottom of the Rendering panel (below a scrollable
  content child, disabled with fewer than two models), since the copy is rendering
  state rather than a model command. Visibility stays per model, and the panel's
  scalar-field/texture records are copied so its controls stay consistent; the scalar
  colormap is applied immediately. A selection display is restored before the copy and
  re-applied afterwards, so the highlight never becomes part of the propagated style.
- Auto focus fits the camera when the active model changes (and when the option is
  turned on). Selected only shows just the active model and is enforced every panel
  frame, so newly loaded or activated models obey it; turning it off shows every model
  again, as the Qt panel did. Both options persist in `settings.ini`
  (`models_auto_focus`, `models_selected_only`).
- The list height reserves exactly the fixed chrome below it: the two footer rows
  (`footer_height`), the separator above the info region, and the item gaps after the
  list, the separator and the info child. It previously reserved an extra text line,
  which surfaced as a gap under the Auto focus / Selected only row; the checkboxes now
  sit the window's normal 6 px bottom padding above the border (measured 12 device
  pixels on OpenGL and Vulkan).
- Validation (2026-11-17, macOS, Release): a temporary `/tmp` probe added two
  in-memory triangles and exercised rename (path and extension kept), duplicate
  (`b_copy`, count grows), merge (2 faces, one result, sources gone), decompose (two
  parts named `merged_mesh_part_N`), Apply to all (the target faces took the source's
  red), Selected only (visibility 0/1/0 around the active model), Auto focus (camera
  radius became the active triangle's) and the deferred delete (active fell back to the
  last model). The probe was removed, both check trees rebuilt, and Vulkan/OpenGL
  launches with two models showed the name-only list, the highlighted active row, the
  info block above the one-row footer, and the Apply to all button pinned at the
  bottom-left of the Rendering panel with the two-model state enabled; the settings
  files were unchanged.
  Suites not rerun (app-only change); dialogs and clicks were not scripted.

### 2026-11-17 — toolbar icons (ImGui texture registry)

- `ImGuiLayer` now has an icon registry. `icon("open")` decodes
  `resources/icons/open.png` on first use into a `graphics::Image` (four channels,
  top row first, linear filtering) and caches the texture ID, failures included;
  `render()` resolves each draw command's texture through the font atlas or that
  registry, so the old "font atlas texture only" exception is gone. Commands carry the
  image's shared pointer, which keeps it alive while they are queued.
- `MappleViewer::toolbar_button(icon, label)` draws one toolbar button: the named
  icon, or a text button when the file cannot be read (the failure is cached, so a
  missing icon is logged once). The label is the hover tooltip. The icon is drawn at
  the font size, so an ImageButton keeps the height of the text buttons.
- Toolbar: Open (`open`), Save (`save`), Fit (`fit`), Snapshot (`snapshot`), Copy
  View (`copy`), Paste View (`paste`) and Measure (`measure`, added with the distance
  tool) are icon-only buttons; Click (`pick`), Rect (`rect`) and Lasso (`lasso`) are
  icon-only toggle buttons that keep the pressed background while their mode is
  active. The text fallback remains for any icon whose file cannot be read.
- Menus: `MappleViewer::icon_menu_item(icon, label, shortcut)` draws a popup row with
  the icon in a leading column - `MenuItem()` cannot show an image. The row is a
  hidden `Selectable` (which owns hover, activation and popup closing) with the icon,
  label and shortcut drawn over it. The shortcut reserves MenuItem's checkmark column
  so it lines up with the other rows of the same popup. The icon is drawn with a white
  tint (alpha only when disabled) because `AddImage()` multiplies the texture by the
  vertex color, while the text takes the item colors. Used by Quit (`quit`, "Alt+F4")
  and About Mapple (`about`).
- The icons are 32x32 PNGs in `resources/icons` (the Qt tree is scheduled for
  retirement, and an installed app cannot reach it), and the top-level install rule
  ships that folder next to fonts, colormaps and textures.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees; both
  backends launch ("Mapple UI ready (Vulkan)" / "(OpenGL)") and window captures show
  all nine icons crisp in the toolbar, with the Save icon dimmed while no model is
  open. The File and Help menus were opened with a temporary `/tmp` probe: the Quit
  row shows the stop-sign icon, "Quit" and right-aligned "Alt+F4" level with the
  "Ctrl+S" of the text rows; the About row shows the question icon and "About
  Mapple". The probe was removed and the final builds re-captured. The text fallback
  was exercised when the files were renamed mid-way (Open and Save rendered as text
  buttons until the code used the new names, and Copy View stayed text after
  `duplicate.png` left the set). The settings files were unchanged afterwards. Suites
  not rerun (app-only change); activating the icon rows from the keyboard or mouse
  was not scripted.

### 2026-11-17 — Walk-through keyframe creation (Phase 4 gap)

- The Camera Path window now has a `Mode` row - `Free`, `Walk` and `Orbit` - over
  the Qt walk-through tool. `Free` is the existing behaviour (move the camera, press
  Alt+K to record the view, and the Add Keyframe button is enabled only there). The
  `Walk` and `Orbit` modes instead record with an Alt+click on the scene; the hint
  under the radio row says which: "Alt+click a surface to record a step." for walking
  and "Alt+click to set the rotation axis." for orbit. The Add Keyframe button is
  disabled in both, and Alt+K explains that it belongs to the free mode.
- Walking: the clicked surface point becomes the character's foot. The eye keyframe
  sits at the character's head, `character_height = 0.2 x scene` above the foot and
  `1.8 x character_height` behind it, matching the Qt formulas. `set_scene()` seeds the
  bounds from the visible models, and the first step enables the path overlay so the
  new keyframes are visible. The section's two sliders are `Follow the character`
  and `Character height` (0-100, "%.2f x scene") plus `Character distance to eye`
  (0-100, "%.2f x height"); removing the last keyframe also steps the camera back to
  the new last view in walking mode.
- Orbit: the Alt+click ray serves as the rotation axis through the scene center,
  exactly like the Qt dialog's axis picking. The section holds `Zoom out`, `Vertical
  offset` (-100..100), `Pitch` (-89..89 deg), `Keyframes per loop` (1..99) and
  `Loops` (1..99); each edit regenerates the path immediately. When a path already
  exists the click opens a `Replace Camera Path?` modal instead of silently
  discarding it.
- `WalkThrough` (new `walk_through.h/.cpp`) is a redesign rather than a copy: it
  borrows the viewer's camera and its `KeyframeInterpolator` instead of owning
  them, and it adds to the scene radius rather than widening it up front, because
  `MappleViewer` already uses the same interpolator for playback, `.kf` import/export
  and video recording. `move_to()` places the camera immediately through the frame
  and updates the pivot point (the Qt version animated on a timer). Deliberately not
  ported: the editor's threaded `preview()`, because `start_manual_interpolation()`
  refuses an interpolator that was ever timer-driven; the tool-side path drawing,
  which `MappleViewer`'s own overlay already does; and the separate "record path" flag.
  Alt+click priority is the clipping plane (when on), then the path tool, then model
  manipulation, and the GPU picks run at draw time from `process_pending_work()`.
- Validation (2026-11-17, macOS): all three trees build; both backends launch
  cleanly with `torusknot.obj` ("Mapple UI ready (Vulkan)" / "(OpenGL)"). A
  temporary in-app probe (removed) generated a walk keyframe at the designed eye
  position (z = -11.243 on a box of range 37.48) and a 20-keyframe orbit at radius
  77.63 = the scene diagonal with constant z. Suites not rerun (app-only); the radio
  row, Alt+click recording and the replace modal were not scripted.

### 2026-11-17 — the camera path is owned by the app, not the Viewer

- The base `Viewer` no longer carries a `KeyframeInterpolator` (batch 104): no path
  state, playback step, Vulkan path renderer, Alt+K/Alt+D/Ctrl+K/Ctrl+T handlers or
  usage lines. `MappleViewer` owns the interpolator it already drove, so the Camera
  menu, the Camera Path window, `.kf` import/export, video recording and `WalkThrough`
  behave as before; the shortcuts now live in `MappleViewer::key_press_event`.
- Playback keeps its UI-thread clock: `pre_draw()` calls `advance_camera_path()`, which
  applies one manual-interpolation sample per interpolation period. The Vulkan guide
  commands are registered in `draw()` through the protected annotation slot (and again
  before a video capture, which renders outside `draw()`); OpenGL still draws the guides
  directly after `Viewer::draw()`.
- Validation (2026-11-17, macOS, Release): both check trees rebuilt; Vulkan 149/149 and
  OpenGL 116/116 serial; Mapple launches with `sphere.obj` to "Mapple UI ready (Vulkan)"
  and "(OpenGL)". The path keys and overlay were not exercised through scripted input.

### 2026-11-17 — camera-path builders in the walkthrough tool (batch 106)

- `WalkThrough` now separates path generation from the interactive tools. Three pure
  builders return keyframe poses and never move the camera or touch the interpolator,
  so a caller can preview, filter or edit them first:
  `orbit_frames(axis, center)`, `ground_frames(feet, up, eye_height)` and
  `flight_frames(positions, targets, up)`. The rotate-around-axis mode delegates to
  `orbit_frames`, so the existing entry points and callers are unchanged.
- Orbit: the rotate offsets are now relative to the scene extent along the picked axis
  instead of the box's maximum z (which assumed the scene sat on z=0), and the path
  closes the requested number of loops: `keyframes per loop x loops` segment steps with
  the last pose equal to the first, instead of stopping one step short of the start.
  A 10 x 2 orbit therefore has 21 keyframes rather than 20.
- Ground: eye poses one `eye_height` above the walking plane, aiming along the path
  with central-difference tangents. A corner bisects its turn, repeated waypoints are
  skipped instead of producing a NaN heading, and fewer than two feet yield no path.
  Terrain following needs per-foot heights (and scene ray casts), so it is not applied.
- Flight: positions and aim points are separate tracks of equal length; the camera
  looks at the matching target and roll stays referenced to the `up` vector. The
  interpolator smooths both tracks; between stations the aim is the interpolated
  orientation, not an exact target lock.
- Timing stays with the interpolator: per-segment easing and slowing down near points
  of interest are not exposed by this class. The naming changes discussed for the tool
  (a capability name, a `Mode` enum, quantity-in-name parameters) were deferred so the
  existing callers keep compiling.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees; a
  temporary headless probe linked against the app's `walk_through.cpp.o` verified the
  orbit count/closure/radius/level plane, constant eye height and path-aligned headings,
  duplicate-waypoint finiteness, dual-track aim, mismatched-input rejection, and that
  `generate_camera_path()` inserts the builder poses. Both backends launch with
  `sphere.obj` ("Mapple UI ready (Vulkan)/(OpenGL)", no warnings or errors). Suites were
  not rerun (Mapple-only change); the probe was removed.

### 2026-11-17 — the walkthrough tool is `CameraPathBuilder` (batch 107)

- The tool is named after its capability: `WalkThrough` is now `CameraPathBuilder`, in
  `camera_path_builder.h/.cpp` (the Qt app keeps its own `WalkThrough` class). The
  status enum becomes `enum class Mode { Off, Free, GroundWalk, Orbit }` with
  `mode()`/`set_mode()`, replacing `Status`, `STOPPED`, `FREE_MODE`, `WALKING_MODE`
  and `ROTATE_AROUND_AXIS`. `MappleViewer::set_camera_path_mode()` now takes that
  enum instead of 0/1/2, and the viewer member follows (`camera_path_builder_`); the
  unused private `camera_path_tool()` accessor is gone.
- Parameters now state the quantity and the unit they are expressed in:
  `height_factor` is `eye_height_in_scene_heights`, `third_person_forward_factor` is
  `eye_distance_in_character_heights`, `zoom_out_factor` is
  `orbit_radius_offset_in_object_heights` (an offset added to the scene diagonal, not
  the radius itself), `vertical_offset_factor` is
  `orbit_vertical_offset_in_object_heights`, `pitch_angle` is `pitch_degrees`, and
  `keyframe_samples` is `keyframes_per_loop`. The private helpers follow:
  `character_height()` is `eye_height()`, `third_person_forward_distance()` is
  `eye_distance()`, and `character_head()` is `eye_position()`. The Camera Path
  window's labels, ranges and behavior are unchanged.
- The app source list and the callers were updated (`mapple_viewer.h/.cpp`,
  `ui/animation.cpp`, `applications/Mapple/CMakeLists.txt`). No test target builds
  this tool, so no test file changed.
- Validation (2026-11-17, macOS): Mapple rebuilt in both check trees; both backends
  launch with `sphere.obj` ("Mapple UI ready (Vulkan)/(OpenGL)") and exit cleanly.
  Suites were not rerun (app-only, pure rename with identical mode mapping); no
  clicks were scripted. `easy3d/util/version.h` is unchanged.

### 2026-11-17 — one-shot path tools and a dragged walking route (batch 108)

- The Camera Path window's persistent `Free`/`Walk`/`Orbit` radio row is gone. Two
  buttons, `Walk a route...` and `Orbit...`, arm a tool for **one** gesture: while it
  is armed the window shows that tool's hint and its parameters, `Cancel` (or Esc, or
  clicking the armed button again) disarms it, and applying the gesture disarms it
  automatically. Free recording is not a mode - `Add Keyframe` is always enabled, and
  Alt+K keeps recording the current view.
- Walking is now a single left-drag on the scene instead of one click per step. The
  press starts a stroke on the horizontal plane at the bottom of the visible scene's
  bounding box (the walking plane is therefore the scene's floor, not the picked
  surface under the cursor), which needs no GPU pick, so every sample is available
  while the drag runs. The stroke is drawn live as a highlight-colored line in the
  scene overlay layer (same coordinate and DPI contract as the lasso). On release the
  stroke is resampled by arc length at the new
  `keyframe_spacing_in_character_heights` setting (default 1, i.e. about one character
  height apart), converted by `ground_frames()` into first-person eye-height poses
  that aim along the route, and appended to the path - so one gesture records a whole
  street walk, and a second stroke continues it. A stroke too short to produce a
  keyframe changes nothing and leaves the tool armed; rays that graze the ground and
  would meet the plane implausibly far away (`> 4 x` the scene radius from the center)
  are rejected. Arming requires a visible model, and the scene box is recomputed at
  that moment.
- Orbit remains a one-shot click: the ray through the click becomes the axis, the
  path is generated when it is empty, and a non-empty path is still replaced only
  through the existing `Replace Camera Path?` modal. Its parameter sliders are now
  chosen before the click; editing them no longer regenerates an existing orbit.
- The click-to-walk API this supersedes is removed rather than left dead:
  `walk_to()`, `set_follow_up()`/`follow_up()`,
  `set_eye_distance_in_character_heights()`/`eye_distance_in_character_heights()`,
  and the helpers `eye_distance()`, `eye_position()`, `move_to()`,
  `delete_last_keyframe()`, `clear()`, `current_keyframe_index()`,
  `add_keyframe(pos, dir)`, plus `Mode::Free` (the enum is now
  `{ Off, GroundWalk, Orbit }`). The orbit setters lost their `re_generate`
  parameter, and `set_scene()` now invalidates the box when no visible model remains,
  so the tools can refuse to arm. The Camera Path window, `MappleViewer` input
  routing (`arm_camera_path_tool()`, `cancel_camera_path_tool()`,
  `commit_ground_route()`, `apply_orbit_pick()`, `route_point_at()`,
  `append_path_stroke_overlay()`) and `camera_path_builder.h/.cpp` were updated; the
  removed walk-specific UI controls are replaced by `Eye height` and
  `Keyframe spacing`.
- The remaining six-part interaction plan is recorded in `ToDo.md`: orbit by dragging
  the axis with a turntable default and Replace/Append plus undo (3), editable
  keyframe handles (4), a path snapshot with local undo replacing the modal (5), and
  a flight recorder feeding `flight_frames()` (6).
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees
  (`build-opengl-check`, `build-vulkan-check`); both backends launch with `sphere.obj`
  ("Mapple UI ready (OpenGL)" / "(Vulkan)") and exit. A temporary headless probe
  (removed afterwards) exercised `generate_ground_route()`: a straight 10-unit stroke
  at eye height 2 produced 6 keyframes 2 units apart, all one eye height above the
  plane and aiming along the route; a 20-unit L-stroke produced 11 with the corner
  pose on the bisector; a repeated point was skipped; a stroke shorter than the
  spacing kept its two ends; a second stroke appended; a single point generated
  nothing. Suites were not rerun (Mapple-only change) and the arm/drag gestures were
  not scripted. `easy3d/util/version.h` is unchanged.

### 2026-11-17 — route walks follow the picked surface (batch 109)

- The walking route no longer assumes that world Z is up and that the walking plane
  is a horizontal plane at the bottom of the scene box. That assumption is wrong for
  any model that is not Z-up: `resources/data/domik/domik.obj` is Y-up (its extents
  are 7207 x 3305 x 10858, so Z is the house's depth), and the old code put the
  stroke plane on a vertical plane through the house (z = -5418.67) and lifted the
  keyframes along Z, producing a path through the air along the house's depth.
- Every drag sample is now picked on the visible surface with `Viewer::pick()`, so
  the stroke heights follow the terrain: `route_point_at()` returns the hit position,
  the `route_plane_` member is gone, and a drag that leaves the visible surface ends
  the current segment (the remaining stroke becomes another route rather than a
  straight cut through the gap). Samples are picked at least ~4 logical pixels apart
  because each pick re-renders the scene into the pick target; the live ribbon still
  shows the whole accepted drag trail in the overlay layer.
- `CameraPathBuilder` gained
  `enum class GroundUpAxis { Auto, X, Y, Z }`, `ground_up_axis()` /
  `set_ground_up_axis()` and `ground_up_direction()`. Auto (the default) resolves to
  the shortest extent of the visible scene box - the height of a building- or
  terrain-like scene (domik: +Y) - and the Walk tool's parameters now show an
  `Up axis` combo (`Auto (box shortest)`, `+X`, `+Y`, `+Z`) for scenes whose height
  is not the shortest extent (a standing figure). The former member
  `ground_plane_normal_` is removed.
- Every pose is `foot + up * eye_height` and aims level along the route, so the feet
  keep their own surface heights (the builder documents `ground_frames()` as
  per-foot rather than plane-constrained). `eye_height_in_scene_heights` now scales
  the scene extent along the up axis - the Z extent when +Z is chosen, exactly as
  before; the eye height slider and tooltip say so.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees
  (`build-opengl-check`, `build-vulkan-check`); both backends launch with `domik.obj`
  ("Mapple UI ready (OpenGL)" / "(Vulkan)"). A temporary headless probe (removed
  afterwards) set a renderer on `domik.obj` so `set_scene()` produced a valid box:
  Auto resolved +Y; a stroke climbing 800 units in Y over 4000 in X produced
  keyframes each 0.2 x 3304.89 = 660.98 above their own foot along Y, on the
  stroke's Z plane, aiming level with zero vertical component, about one eye height
  apart; the explicit +Z override measured the scene along Z (2171.53) and kept the
  foot heights. Suites were not rerun (Mapple-only change), the arm/drag gestures
  were not scripted (picking is the same `Viewer::pick()` path the hover readout
  uses), and `easy3d/util/version.h` is unchanged.

### 2026-11-17 — walker upright in the view; keyframe cameras as scene triangles (batch 110)

- The walking route no longer guesses the up axis from the scene box. The walker
  stands upright in the current view, so `CameraPathBuilder::ground_up_direction()`
  is the camera's (normalized) up vector, and the route rises from the traced
  surface along it; a rolled view tilts the walker. `eye_height()` measures the
  scene extent along that direction, so the eye-height ratio keeps its meaning in
  any view. The `GroundUpAxis` enum, `ground_up_axis()`/`set_ground_up_axis()` and
  the Walk tool's Up axis combo are removed (batch 109's Auto/X/Y/Z choice is
  superseded); the window instead shows the resolved direction, e.g.
  `Up axis  (0.00, 1.00, 0.00)`, with a tooltip. `domik.obj` viewed upright still
  yields +Y, but the answer now follows the view rather than the box.
- The keyframe camera glyphs are scene triangles instead of annotations
  (`MappleViewer::update_camera_markers()`): one glyph per keyframe, posed by
  `Frame::matrix()` into a standalone `TrianglesDrawable`
  ("camera path markers", uniform green `(0.2, 0.7, 0.3)`) added with
  `add_drawable()` (the glyph builder moved into the core as
  `KeyframeInterpolator::update_cameras_drawable()`, batch 117, which Tutorial 206
  uses too). They are rebuilt in `pre_draw()` only when the poses or the
  glyph width change, hidden with `set_visible(false)` while playback runs (or when
  the width is 0), and removed by `release_camera_markers()` before
  `restore_scene_bounds()`
  in `set_camera_path_visible(false)` and `clear_camera_path()` so the hidden path
  leaves no keyframe extent in the scene bounds. Width is 3% of the models' box
  diagonal (the keyframe spread when no model is loaded) rather than 5% of
  `camera()->scene_radius()`, because the glyphs are now part of the scene bounds
  and a radius-based width would grow with its own bounds.
- This gives the glyphs a written depth: the scene pass hides them behind the
  surfaces (the far side no longer shades through), and because standalone
  drawables are in the scene depth and pick passes on both backends,
  `point_under_pixel()` (the Z / Shift + left-click pivot gesture) lands on a glyph
  and `pick()` reports it (`PickResult::model` is null). `Viewer::draw()` and its
  effects draw them with the models (the OIT transparency mode, which renders only
  the model surfaces itself, still omits every standalone drawable - a pre-existing
  limitation of that mode).
- The Vulkan annotation slot now carries only the path polyline
  (`KeyframeInterpolatorRenderer::draw_path()`); Mapple no longer calls
  `draw_cameras()`, and the OpenGL `draw_camera_path()` likewise draws only the
  line. The core renderer's `draw_cameras()` stays for the camera-path tests and
  Mapple-Qt (Tutorial 206 switched to the shared scene drawable in batch 117), and
  the viewer-level annotation pivot hook and the Vulkan
  culled-overlay pipeline tried on the way here were removed again (the core
  libraries are unchanged from HEAD).
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees
  (`build-opengl-check`, `build-vulkan-check`); both backends launch with
  `domik.obj` ("Mapple UI ready (OpenGL)" / "(Vulkan)"). A temporary headless probe
  (removed afterwards, built against both trees) placed glyphs over a ground quad
  and required, on both backends: the glyph is in the scene depth (the probe point
  returns z > 1 for a glyph at z = 2 over ground z = 0), it is drawn (the capture
  differs), `pick()` returns the glyph drawable with no model, a hidden glyph
  leaves the depth alone, a glyph behind the ground is occluded (the probe point and
  the pick report the ground) and deleting it restores the bare capture. Suites were
  not rerun (Mapple-only change), keyframes and the pivot gesture were not
  scripted, and `easy3d/util/version.h` is unchanged.

### 2026-11-17 — the walker stands upright on the terrain (batch 111)

- The walking route's up direction is now the surface under each foot, not the
  view (batch 110's camera-up choice is superseded). `MappleViewer::route_point_at()`
  also returns the walker's up at the picked point: the hit face's normal
  (`SurfaceMesh::compute_face_normal(Face(PickResult::face_index))`), flipped to
  face along `ground_up_direction()` because the winding decides its sign, and the
  view's up when the hit has no face (a point cloud or a standalone drawable).
  A dragged route keeps a `RouteSample {point, up}` per sample instead of a bare
  point, and `commit_ground_route()` hands the points and directions to
  `CameraPathBuilder::generate_ground_route(stroke, foot_up_directions)`.
- The builder resamples points and directions through one arc-length plan
  (`arc_length_samples()` records `{segment, t}` and `sample_value()` interpolates
  either array), normalizes each direction and aligns it with the view's up,
  smooths them along the route with two 1-2-1 passes (picked facet normals step at
  facet edges), and `ground_frames(feet, up_directions, eye_height)` now builds
  every pose along its own foot's up, projecting the central-difference heading
  onto that foot's tangent plane. The walker therefore tilts with the terrain and
  the route still follows it. An empty direction vector keeps the view's up
  (`ground_up_direction()` is now documented as that fallback and still scales the
  eye height); directions that do not pair with the stroke, or a degenerate one,
  produce no keyframes.
- The Walk window's `Up axis  (x, y, z)` readout (batch 110) is replaced by
  `Up  surface normal under each foot`, with a tooltip that names the fallback; the
  eye-height tooltip now says each pose rises along its foot's normal, measured
  against the scene extent along the view's up.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees
  (`build-opengl-check`, `build-vulkan-check`); both backends launch with
  `domik.obj` ("Mapple UI ready (OpenGL)" / "(Vulkan)"). A temporary headless probe
  (removed) walked a 30-degree ramp with constant surface normals: 11 keyframes
  were generated, every keyframe's up equals the ramp's normal, every pose sits one
  eye height above the ramp line along that normal, every heading lies in the
  terrain plane, the keyframes advance along the stroke, a route without
  directions falls back to the view's up, and mismatched directions are refused.
  The drag gesture itself (picking a face normal under the cursor) was not
  scripted, so the on-screen tilt was not captured; suites were not rerun
  (Mapple-only change, core libraries at HEAD), and `easy3d/util/version.h` is
  unchanged.

### 2026-11-17 — route ups turn to the camera-facing side (batch 112)

- Batch 111 oriented each picked face normal toward the view's up, which is not
  always the side of the surface the camera sees: a slope can face any way relative
  to that up, so some `RouteSample::up` directions were inverted and the eye centers
  landed behind the terrain. `MappleViewer::route_point_at()` now orients the normal
  against the camera's view direction (`Camera::view_direction()` points from the
  camera into the scene): the walker's up must oppose it - the front-facing side of
  any rendered surface - and is negated otherwise. The view's up remains only the
  fallback for hits without a face (point clouds, standalone drawables).
- `CameraPathBuilder::generate_ground_route()` applies the same rule to the whole
  input before resampling, so a route traced with arbitrary (or mixed) face winding
  cannot cancel out in the interpolation; the 1-2-1 smoothing preserves the sign
  because every sample is already on the camera side. `ground_up_direction()` no
  longer flips the directions; it still supplies the no-normal fallback and the
  eye-height scale.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees;
  both backends launch with `domik.obj` ("Mapple UI ready (OpenGL)" / "(Vulkan)").
  A temporary headless probe (removed) looked down at a 30-degree ramp: keyframes
  generated from the normal keep their up on the camera-facing side, the same
  stroke with every normal inverted produces the same ups (the inversion is
  corrected), and an every-other-sample inversion resolves to the same up
  (resampling does not cancel). The drag itself was not scripted; suites were not
  rerun (Mapple-only change, core at HEAD), and `easy3d/util/version.h` is
  unchanged.

### 2026-11-17 — orbit by dragging its axis, with a turntable default (batch 113)

- Arming Orbit now defines the axis with a press-drag in the scene instead of an
  Alt+click that used the scene center. The press must land on a visible model
  surface and the axis passes through that hit point. Dragging sets the axis along
  the dragged screen segment, mapped through the camera's right and up vectors; a
  press-and-release without a drag (under 2 logical pixels) keeps the turntable
  default - the view's up axis through the picked point, giving a horizontal circle
  around it.
- The preview is the axis itself: the overlay extends the drag direction into a
  full-length line across the view through the press point (the screen trace of
  the 3D axis), in the same highlight ribbon as the walking stroke. A click previews
  the view's up axis, so the default is visible before the release.
- The axis direction is sign-corrected so `orbit_frames()`'s `up = -axis.direction()`
  stays the view's up: an upward drag orbits upright instead of upside down. The
  orbit's `Zoom out`, `Vertical offset`, `Pitch angle`, `Keyframes per loop` and
  `Loops` parameters are unchanged.
- The "Replace Camera Path?" modal is gone. The Orbit section offers `Replace path`
  / `Add to the path`; the gesture applies the choice directly. Arming either path
  tool snapshots the path and `Ctrl+Z` restores that snapshot (one level; it is
  consumed by the restore), so a replaced or appended orbit - and a walking route
  appended by mistake - can be undone without a dialog. The window shows the
  restore hint while a snapshot is pending. This also closes the separate
  camera-path snapshot/undo roadmap item.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees;
  both backends launch with `domik.obj` ("Mapple UI ready (OpenGL)" / "(Vulkan)").
  A temporary headless probe (removed) drove `CameraPathBuilder::orbit_frames()`
  directly: with the view's up axis every camera center stays at the picked height,
  every camera up equals the view's up, every camera looks level, the centers stay
  one scene diagonal from the axis, the path closes, the vertical offset moves the
  circle up the axis, and an upward axis (the pre-flip gesture direction) orbits
  upside down as the sign rule expects; a snapshot restore keeps every pose and
  time. The drag/press/clicks were not scripted; suites were not rerun
  (Mapple-only change, core at HEAD), and `easy3d/util/version.h` is unchanged.

### 2026-11-17 — editable keyframe handles (batch 114)

- The Camera Path window gains `Edit keyframe handles`. Turning it on shows the path
  if it was hidden and selects the last keyframe; a plain press on a visible keyframe
  camera glyph then grabs that keyframe. The grab uses the scene pick: the keyframe
  glyphs stay one triangle drawable, and `update_camera_markers()` stores the
  glyph's triangle count so the picked primitive maps back to its keyframe
  (`primitive / faces_per_glyph`). A press anywhere else keeps its usual meaning
  (camera navigation, selection); an armed path tool still owns the press.
- The drag moves the pose's position only (the orientation is untouched) in the
  screen plane through the pose, so it follows the cursor; holding Shift at the
  press uses the pose's own up as the plane normal - the terrain plane for a walking
  pose, the orbit plane for a turntable pose - which keeps the pose's height along
  its up. The plane is fixed at the press; a ray parallel to it or a plane behind
  the press is ignored, and the scene radius grows with the moved pose as when a
  keyframe is added. Esc (or losing focus, or closing the window) restores the
  position; the undo snapshot is taken on the first movement, so a press that only
  selects does not consume the existing undo point.
- `Insert After` inserts a keyframe between the selected keyframe and the next: the
  pose is the position midpoint and the orientation slerp of the two, and the time is
  their midpoint, so the section keeps its timing and shape. Past the last keyframe
  the last segment is extended (the position step and the time gap are repeated) so
  the new glyph does not sit on top of an existing one. `Delete Selected` removes the
  selected keyframe. Both buttons act on the selection shared with Prev/Next and the
  handle grab, and the overlay marks that handle with a highlight-colored square.
- `KeyframeInterpolator` only appends, so the edits rebuild the path:
  `rebuild_camera_path()` stops playback, clears the path and re-adds the frames with
  their times; `Ctrl+Z` uses the same rebuild from a snapshot, so an insert or a
  delete can be undone. Both actions snapshot the path first.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees; both
  backends launch with `domik.obj` ("Mapple UI ready (OpenGL)" / "(Vulkan)"). A
  temporary headless probe (removed) checked the drag and rebuild arithmetic: the
  screen-plane intersection starts under the cursor and follows it to a new cursor
  within one logical pixel, stays in the screen plane, the pose-up plane keeps the
  pose's height along its up (also for a 30-degree tilted pose), a ray parallel to
  the plane and a plane behind the press are rejected; an insert produces the
  midpoint pose and time (1.5 s between 1 s and 2 s), rebuilding keeps the ordering,
  deleting keeps the surviving times, and the past-the-end extension repeats the last
  step. The glyph pick, Shift modifier and buttons were not scripted; suites were not
  rerun (Mapple-only change, core at HEAD), and `easy3d/util/version.h` is unchanged.

### 2026-11-17 — the camera path is scene geometry too; no Vulkan path renderer (batch 118)

- The path polyline joins the keyframe glyphs as ordinary scene geometry:
  `update_camera_markers()` became `update_camera_path_guides()`, which maintains
  "camera path markers" (`TrianglesDrawable`) and "camera path line"
  (`LinesDrawable`, filled by the new `KeyframeInterpolator::update_path_drawable()`)
  side by side. Both are rebuilt on the same pose/width change and hidden while
  playback runs, while the path is hidden, when the width is 0, or (the line) when
  there is no curve to show; `release_camera_path_guides()` removes both before
  `restore_scene_bounds()`. The line is a 2-pixel cylinder impostor in the library's
  blue, and because it is scene geometry the models occlude it and it writes depth
  and IDs like the glyphs. A video capture includes both, since the capture renders
  the scene the guides were just rebuilt into.
- The Vulkan annotation slot and the immediate `draw_camera_path()` are gone, along
  with `vulkan::KeyframeInterpolatorRenderer` and its `camera_path_renderer_` member
  (the class is deleted from the library, batch 118). `draw()` no longer refreshes or
  draws a path itself, and `pre_draw()` no longer has an annotation refresh before a
  video frame.
- Validation (2026-11-17, macOS, Release): Mapple rebuilt in both check trees; both
  backends launch ("Mapple UI ready (OpenGL)" / "(Vulkan)") with the settings files
  unchanged afterwards. The paths were not exercised by scripted interaction; the
  suites (which cover the shared helpers through `vulkan.camerapath` and
  `opengl.cameraguides`) ran with Vulkan 150/150 and OpenGL 118/118. See the
  batch-118 entry in docs/vulkan.md.

### 2026-11-17 — the hover cue is a face overlay (batch 124)

- The Click-mode hover no longer uses the drawable's highlight mask. It installed a
  one-interval mask over the hovered *rendered triangle*, which replaced the
  selection's whole mask - a Shift/Ctrl multi-selection lost its tint while the
  pointer moved - and tinted only one triangle of a polygonal face. `update_hover()`
  now resolves the picked primitive to its mesh face (the drawable's
  `source_faces`, or `f:triangle_range` through `face_from_primitive()` where that
  mapping is unavailable), tessellates the face the same way the renderer does
  (`Tessellator`, nonzero winding, so a concave face is not covered by a fan that
  strays outside it) and stores its triangles in world space (`hover_face_`).
  `append_hover_overlay()` projects them and submits the fill as a depth-tested
  overlay among `pre_draw()`'s hint commands - the same overlay path as the
  selection rubber band - in `setting::highlight_color` at alpha 0.35, so the face's
  own shading stays readable. A selection or a Rendering-panel highlight range
  therefore keeps its tint while hovering, and the cue always covers exactly the
  face that the click selects. Batch 94's "the hover aid yields to a configured
  range" and the panel's reset of a stale hover range are gone with the mask
  bookkeeping.
- Validation (2026-11-17, macOS): Mapple rebuilt in both check trees; both backends
  launch ("Mapple UI ready (OpenGL)" / "(Vulkan)") with the settings files restored
  afterwards. A temporary headless probe (removed) added a quad, forced its buffer
  upload, and checked that both rendered triangles map to the one face
  (`f:triangle_range` 0..1, Vulkan `source_faces` 0 0), that `pick()` resolves the
  rendered triangle to face 0, and two snapshots around the face fill: the face
  center shifted toward the highlight color ((255,230,136) -> (255,149,88)) while a
  point just outside the face was unchanged, identically on OpenGL and Vulkan. The
  hover gesture itself was not scripted; the suites were not rerun (Mapple-only
  change).

### 2026-11-17 — interactive keyframe handles on the glyph (batch 127)

- The Camera Path window's `Edit keyframe handles` now puts a gizmo on the selected
  keyframe that is sized to its camera glyph: `keyframe_handle_at()` projects three
  pose axes (the keyframe orientation's local X/Y/Z) as arrows reaching 1.25x the
  marker width and three rings at 0.75x that width, and resolves a hover or press to
  a `KeyframeHandle` (`move_x..move_z`, `turn_x..turn_z`, or `free` for the glyph).
  Arrows and rings are screen-space tests with a 7-logical-pixel tolerance, accepted
  before the scene pick so they win where they overlap the glyph; an axis seen
  end-on (|dot(axis, view)| > 0.97, or a projected arrow shorter than 10 pixels)
  offers no arrow, and a ring seen edge-on (< 0.2) offers no ring. The same
  handlers draw the gizmo as overlay lines in axis colors - red/green/blue, the
  hovered or grabbed element full and 2.5x thick, the others dimmed to alpha 0.25 -
  so the element a gesture will act on is unmistakable.
- Dragging an arrow moves the pose along that axis: the cursor ray's nearest
  parameter on the axis line (the new `ray_axis_parameter()` helper) is applied to
  the position captured at the press, so the pose stays exactly on the axis.
  Dragging a ring turns the pose around that axis by the accumulated cursor angle in
  the ring's plane (unwrapped with `std::remainder`, so crossing the seam does not
  flip the pose) applied to the orientation captured at the press;
  the glyph drag keeps its batch-114 meaning (screen plane, or the pose's up plane
  with Shift). The undo snapshot is still taken on the first movement, Esc restores
  both position and orientation, and `end_keyframe_drag()` logs whether the pose was
  moved or turned.
- Fixed after the first build: the drag axis was derived as `handle % 3`, but the
  handle enum starts with `none, free` (`move_x` is 2), so every handle acted on the
  next pose axis (x dragged along z, y along x, z along y) - arrows and rings alike.
  The axis is now the handle's offset within its `move_`/`turn_` triple, the same
  index the gizmo draws and hit-tests, so a constrained drag follows the element
  under the cursor. Both check trees rebuilt.
- Fixed after the first build: a glyph drag moved the station to the cursor's plane
  intersection, so grabbing the glyph anywhere but exactly at the station square
  teleported the pose to the clicked point on the first drag event. The press now
  records the in-plane offset from that intersection to the station and adds it back
  on every move, so the grabbed point of the glyph stays under the cursor (a press
  that never moves no longer takes an undo snapshot or logs a move).
- Fixed after the first build: `< Prev`/`Next >` call `goto_camera_keyframe()`, which
  sets the camera exactly to the selected station. The station square, the gizmo and
  the hover test then projected that station, whose homogeneous w is exactly zero at
  the eye; `Camera::projected_coordinates_of()` rejects the division
  (`invalid homogeneous coordinate`), the exception escaped the viewer loop, and
  Mapple exited after stepping onto a keyframe with the edit handles on. The
  keyframe data itself is current - `set_keyframe_position()`/`set_keyframe_orientation()`
  mutate the interpolator's stored frames, the glyphs and `goto_camera_keyframe()`
  read them back. Mapple's `project_to_screen()` now rejects a non-finite point and,
  for a perspective camera, a view depth under half the near plane (nothing nearer
  is visible), and the measure, flight-station and station-square overlays call it
  instead of the checked projection directly. A station without a screen position
  also has no usable gizmo: the handle hit-test and the gizmo overlay give up before
  it, so the handles are neither grabbed nor drawn from inside the glyph. A headless
  probe put a camera exactly on a keyframe frame: the direct projection threw with
  w = 0 while a point three units in front projected normally; both check trees
  rebuilt and launch cleanly.
- The handling otherwise follows batch 114: an armed path tool or a running playback
  keeps its meaning, the gizmo appears only while the edit tool is on, and
  `Ctrl+Z` restores the path from before the drag. `ToDo.md`'s open "attach a
  Manipulator to each camera" item is closed by this gizmo - the path is not a
  model, so a per-keyframe handle is the direct-manipulation equivalent.

### 2026-11-17 — the Qt dialog capability pass (batch 127)

- A last audit of `applications/Mapple-Qt/dialogs` against the ImGui app found five
  real gaps in `ui/process.cpp`, plus the missing PolyMesh save, all closed:
  - Point-cloud simplification keeps the expected-count strategy but regains Qt's
    distance-threshold strategy: `Uniform (minimum spacing)` calls
    `uniform_simplification(cloud, epsilon)` and the unchecked variant calls
    `grid_simplification(cloud, cell)`, with the read-only average spacing filled by
    `average_space(cloud, nullptr, 6)` on demand (reset to unknown when the window
    reopens).
  - Remeshing regains the scheme choice - uniform (`mean edge * factor`, factor
    0.1..5, default 1.0) or adaptive (`0.001 / 0.1 / 0.001` of the bounding-box
    diagonal) - and feature preservation: `SurfaceMeshFeatures::clear()`,
    `detect_angle(dihedral)` and `detect_boundary()` run before either scheme, with
    the dihedral angle (1..180, default 60) enabled only when the box is checked.
  - Hole filling now matches the Qt semantics instead of `fill_holes(size)`, which
    compares halfedge counts and excludes the bound: it scans the boundary loops
    once, skips holes around non-manifold vertices, fills each hole whose boundary
    edge count is at most the requested size (default 50), and reports the smallest
    and largest hole when none qualifies.
  - Defaults and bounds follow Qt: smoothing starts at 5 iterations, `RANSAC`
    starts with the plane only, normal estimation/reorientation clamps k to
    6..1000, and Poisson clamps the octree depth to 1..15 and samples per node to
    1..20. The inline trim now checks the reconstruction's `v:density` range first
    and skips with a warning when the trim value is outside it, as the Qt dialog
    did (rather than silently producing an empty mesh).
- Also fixed: `File > Save` now writes `PolyMesh` through `PolyMeshIO::save()`
  (the filters already advertised `*.plm *.pm *.mesh`).
- Judged intentional, not gaps: the ImGui slice cuts with a clipping plane instead
  of Qt's ten-plane 2D section; a snapshot always writes the matching `.view`
  state (Qt made it optional); Qt's "vec2/vec3" conversion targets were dead (the
  conversion switch never handled them) and are deliberately absent; the library
  has no PPM writer, so PPM is not offered, and the `*.ic` indexed-colors import is
  not worth carrying over (Qt implemented it for point-cloud vertices only); Qt's
  `OrientClosedTriangleMesh` (CGAL-gated) exists in the ImGui app as
  `Process > Surface Mesh > Orient Outward` with the same closed-triangle-mesh
  guard, so there is nothing to port there.
  Everything else in the Qt dialogs (normal estimation/reorientation, RANSAC,
  smoothing, fairing, simplification, sampling, remeshing, hole filling, Poisson,
  parameterization, curvature, text, Gaussian noise, snapshot, properties,
  walkthrough) already existed in the ImGui app, which additionally offers AO,
  geodesic, planar partition, components, triangulation, dual, subdivision,
  repair/stitch, self-intersection removal, tetrahedralization, height fields and
  topology statistics.
- Validation (2026-11-17, macOS): Mapple rebuilt in the OpenGL release tree and the
  Vulkan debug tree; both backends launch with `bunny.ply` ("Mapple UI ready
  (OpenGL)" / "(Vulkan)") with no errors or warnings in `Mapple.log`, and the
  Mapple settings files were unchanged afterwards. The process dialogs and the
  gizmo gestures were not scripted (no synthetic input); suites were not rerun
  (Mapple-only change) and `easy3d/util/version.h` is unchanged.

### 2026-11-17 — deleting the selection no longer crashes on a stale highlight mask

- Deleting selected elements exited the viewer with
  `Viewer failed: highlight mask must have one strength per rendered primitive`.
  `delete_selected_primitives()` compacts the model and invalidates the renderer,
  but `finish_selection_change()` -> `refresh_selection_display()` then applied the
  mask through `buffer::update_highlight_mask(model, drawable)` while the
  selection drawable still held the buffers from before the edit. A vertex mask is
  sized per surviving vertex of the model, so it no longer matches the drawable's
  pre-deletion primitive count and the consistency check in
  `Drawable::update_highlight_mask()` throws. A new model's drawable (e.g. a
  duplicate that carries `f:select`/`v:select`) hits the same check from the other
  side, zero built primitives against a non-empty mask.
- `MappleViewer::refresh_selection_after_model_change(model)` now rebuilds the
  selection drawable with `buffer::update(model, drawable)` (which re-extracts the
  geometry and applies the mask itself) when the model still holds a selection, and
  is called at the model-change funnels before `finish_selection_change()`:
  `delete_selected_primitives()` and `finalize_process()` (every process dialog that
  removes geometry). A drawable that has not been extracted yet is rebuilt first in
  `refresh_selection_display()` (a duplicated or never-drawn model with a
  selection). With no selection left the mask is cleared without a size check, so
  the drawable stays lazy. No library code changed.
- Validation (2026-11-17, macOS): a headless probe outside the repository, linked
  against the Vulkan debug libraries, reproduced the exact exception with the old
  order on a deleted point cloud (10 primitives in the drawable, 8 in the model)
  and on a fresh drawable, and showed no exception with the rebuild first (8 mask
  entries in both cases). Both check trees rebuilt; both backends launch with
  `bunny.ply` ("Mapple UI ready (OpenGL)" / "(Vulkan)") on an error-free
  `Mapple.log`, with the settings files restored afterwards. The delete gesture was
  not scripted; suites were not rerun (Mapple-only change) and
  `easy3d/util/version.h` is unchanged.

### 2026-11-18 — heavier keyframe strokes and a station aim indicator

- The selected station square is drawn 2 logical pixels wide (was 1), and the
  keyframe gizmo's arrows and rings are 2 pixels thicker (3 dimmed, 4.5 for the
  hovered or grabbed element, was 1 and 2.5), so both read against dense geometry.
- The selected station now also draws a dim aim segment along the pose's view
  direction: the keyframe's rendered glyph alone does not say which way its camera
  looks, and a flight path is only as good as its aims. The direction is the stored
  keyframe orientation applied to camera-space -Z (the same computation as
  `Camera::view_direction()`, and `goto_camera_keyframe()` copies that orientation
  onto the camera frame), scaled by the scene radius. It uses the same guarded
  `project_to_screen()` as the square for both ends, so with the camera standing on
  the station (the station at the eye) neither the square nor the aim line is drawn.
- Validation (2026-11-18, macOS): both check trees rebuilt; both backends launch
  `bunny.ply` with an error-free `Mapple.log` and the settings files restored. The
  edit-mode appearance was not exercised by scripted interaction; suites were not
  rerun (Mapple-only change) and `easy3d/util/version.h` is unchanged.

### 2026-11-18 — depth-tested keyframe annotations

- The keyframe gizmo (three arrows and three turn rings), the selected station's
  square and its aim segment are now world-space line ribbons built with
  `graphics::shape::draw_lines_3d()` and the camera's view-projection matrix, so
  the drawn glyph and the model hide the parts behind them instead of the
  annotations floating over everything as before.
- They stay overlays (`overlay_depth_test`), not scene drawables: the depth test
  reads scene depth without writing it, and the annotations remain outside scene
  picking, EDL, clipping planes and video capture - all of which a
  `LinesDrawable` would join. Self-occlusion between the handles is consequently
  not applied; where rings and shafts cross, they blend as before.
- On-screen sizes are preserved in world units through a new
  `logical_pixel_size()` helper (one logical pixel at a given depth, measured by
  projection). The arrow heads are camera-facing triangles in the plane of the
  axis and its screen side, capped at 12 logical pixels; the station square is a
  camera-facing square with a 7-logical-pixel half-size, and the aim segment is
  two logical pixels wide.
- A ring is still sampled in 3D and clipped homogeneously by `draw_lines_3d`, so
  segments crossing the eye plane no longer have to be dropped by the caller.

### 2026-11-18 — click the scene to aim the selected keyframe

- Turning the rings to aim a station is fiddly, so with "Edit keyframe handles"
  on and a station selected, a plain click on the model now turns that station so
  its view direction (the pose's -Z, as `Camera::view_direction()` for the live
  camera) points at the picked surface point. The pose's own up is kept, so the
  roll is unchanged; a target straight along that up falls back to the pose's X
  axis, as `Camera::set_view_direction()` does.
- The press only records the position and the pick runs in `draw_gui()` with the
  other deferred picks; moving more than two pixels, a modifier (Shift sets the
  pivot, Ctrl drags a zoom region, Alt manipulates), another tool or an ImGui
  panel cancels it. Only model hits aim: the glyphs and the path are annotations,
  and a click on them keeps its meaning. The pose edit snapshots the path first,
  so Ctrl+Z restores it; a click that misses the scene does nothing.
- The live camera does not move: the pose turns under the working view, which the
  station's aim segment shows. With the camera standing on the station the click
  is a no-op in effect, since the station already looks along the clicked ray.

### 2026-11-18 — validation of the two entries above

- Both check trees rebuilt; OpenGL (release) and Vulkan (debug) both launch
  `resources/data/bunny.ply` with "Mapple UI ready" and an error-free `Mapple.log`
  (the shared log was not deleted; the settings files were backed up, found
  unchanged, and left as they were). The aim gesture and the clipped appearance
  were not exercised by scripted interaction (no clicks are synthesized); suites
  were not rerun (Mapple-only change) and `easy3d/util/version.h` is unchanged.

### 2026-11-18 — the keyframe editing UI moves into the renderer library (batch 128)

- The interactive keyframe editing had grown inside `MappleViewer`: handle hit
  tests, the three drag kinds, Esc cancel, the gizmo/station/aim drawing and the
  insert/delete path edits. It is now two classes in the renderer module (listed in
  `easy3d/renderer/CMakeLists.txt`), so other viewers can reuse it and the app
  keeps only its policy.
- `easy3d/renderer/keyframe_gizmo.{h,cpp}` is stateless. `Handle` names the three
  move arrows, the three turn rings, `free` and `none`; `geometry()` derives the
  pose axes and handle sizes from the camera-glyph width, `handle_at()` hit-tests
  the handles (arrows win over rings, end-on and edge-on elements are skipped),
  `axis_parameter_at()`/`ring_angle_at()` map the cursor onto an arrow's line
  parameter or a ring's angle, and `append_overlay()` draws the gizmo as
  depth-tested line ribbons with the grabbed/hovered handle full and thick. The
  per-pixel world size moved here as `pixel_size_at()` (the app's
  `logical_pixel_size()` is gone).
- `easy3d/renderer/keyframe_editor.{h,cpp}` is the stateful half: it borrows the
  camera and the interpolator, owns the selection (clamped to the path), the
  editing flag, the glyph width and the drag state, and implements `press()`,
  `drag()`, `release()` (reporting the keyframe and whether it moved or turned),
  `cancel()`, `aim_at()`, `insert_after_selected()`, `delete_selected()` and
  `append_overlay()` (station square, aim ray, gizmo). It performs no picking: the
  `press()` callback returns the keyframe whose glyph is under the cursor, and it
  is only consulted after the editor's own handle hit test, so the handles take
  precedence. It also draws nothing into the scene; the host submits the returned
  overlay commands. `begin_edit` fires once when a change is about to happen
  (first actual drag movement, insert, delete, aim) so the host snapshots for undo.
- `MappleViewer` keeps `keyframe_at()` (its deferred pick resolves the glyph's
  triangle to a keyframe), `sync_keyframe_editing()` (editing follows Camera Path
  editing mode and `Alt`; see the 2026-11-21 entry), the undo hook
  (`begin_edit = snapshot_camera_path`) and its UI, logging and path-visibility
  handling; the `KeyframeHandle` enum, the five projection/geometry helpers, all
  drag members and the gizmo/station overlay code are removed from the app. The
  Camera Path window and the path tools select through the editor.
- Validation: both check trees rebuilt; OpenGL (release) and Vulkan (debug) both
  launch `resources/data/bunny.ply` with "Mapple UI ready" and an error-free
  `Mapple.log` (the shared log was not deleted; the settings files were backed up,
  found unchanged, and left as they were). No clicks are synthesized, so the drags
  were not exercised; the suites were not rerun because the new classes are
  self-contained and no existing library code changed; `easy3d/util/version.h` is
  unchanged.

### 2026-11-18 — one aim process for the walk, orbit and flight paths (batch 129)

- The three path modes now share one way of choosing aims. Each path gesture
  commits with its mode's default aim and the result is playable at once - the
  walking poses aim along the route, the orbit poses at the axis, and the flight
  poses aim down at the ground they were lifted from (the flight's previous
  default, aiming at nothing, is gone). The Camera Path window then shows "Aims of
  the new path: along the route / down at the ground / at the orbit axis", "Not
  satisfied with the aims?" and an `Aim...` button; the second step is never
  forced.
- `Aim...` arms the one-shot `PathTool::Aim`: a click on a visible model aims every
  keyframe of the new path at the picked surface point, and a drag over the surface
  traces the aims along the path, one target per keyframe in path order (the stroke
  uses the same `route_point_at()` sampling as the walk and flight strokes; its
  points go through `aim_targets()`). The tool refuses to arm without a generated
  range, disarms on Esc, Cancel or clicking the armed button, and its gesture
  snapshots the path first so Ctrl+Z restores the previous aims.
- In the builder library, `flight_stations()` now returns `FlightStation
  {position, foot}` pairs: the lifted camera position and the ground-stroke point it
  rose from. The flight default - `flight_frames(stations, {}, up)` and
  `generate_flight(stations, {})` with an empty target list - aims every station at
  its own foot, i.e. along the reverse of its lift: a station lifted straight up
  looks straight down, and a station lifted along a slope's normal looks along that
  normal, so a tilted track is not forced to one global down. The roll reference
  stays the view's up (level horizon). The new `aimed_frames(frames, targets,
  roll_ups)` re-aims existing poses at one target per pose: positions are kept, the
  default roll reference is each pose's own up (a walking pose keeps standing on its
  terrain, an orbit pose keeps the orbit's up), and a supplied `roll_ups` list
  replaces it per pose (the flight passes the view's up). Mismatched or empty inputs
  return no poses.
- Mapple keeps an `AimRange {valid, mode, first, last}` for the keyframes the last
  path gesture produced; `commit_ground_route()`, `commit_flight_track()` and
  `apply_orbit_gesture()` record it after appending, `aim_path_range()` applies the
  targets through `aimed_frames()` with the mode's roll reference, and
  `commit_aim_stroke()` turns the picked points into the targets. Adding, removing,
  inserting or deleting a keyframe, clearing or importing the path, and undo all
  clear the range, so the prompt never offers a range that has moved. The flight's
  old pending-flight aim gesture (`flight_tracking_`, `flight_aiming_`,
  `flight_aim_ready_`, `flight_positions_`, `commit_flight_aim()`,
  `clear_flight_gesture()`) is removed; aiming is no longer a flight-only step.
- The `camera_path_builder` test covers the new behavior: `flight_stations()` keeps
  each station's foot and lifts it along the surface normal there, a default-aimed
  flight through both `flight_frames()` and `generate_flight()` looks along the
  reverse of its lift (straight down for an upright lift, the slope's normal for a
  30-degree one), `aimed_frames()` re-aims the orbit's default poses without moving
  them while keeping each pose's own up as the roll reference, a re-aimed flight
  with the `(0,1,0)` roll list looks level, and unpaired targets or roll references
  are refused. `opengl.camerapathbuilder` (release tree) and
  `vulkan.camerapathbuilder` (debug tree) pass.
- Validation: both check trees rebuilt; OpenGL (release) and Vulkan (debug) both
  launch `resources/data/bunny.ply` with "Mapple UI ready" and an error-free
  `Mapple.log` (the shared log was not deleted; the settings files were backed up
  before the smoke launches and, because the maintainer's own debug session had
  changed the panel toggles in between, were left as the maintainer set them rather
  than restored from the stale backup). No clicks are synthesized, so the aim
  gesture was not exercised; `easy3d/util/version.h` is unchanged.

### 2026-11-18 — the Camera Path hints are shortened (batch 130)

- The Camera Path window's hint lines and item tooltips were rewritten as one or
  two short sentences each, without dropping what a control does, its default or
  its undo. The armed-tool hints now read "Click to aim every keyframe there, or
  drag to trace the aims along the path. Esc cancels." and "Drag to set the orbit
  axis; a click uses the vertical axis. Esc cancels."
- The `Aim...` button tooltip repeats the click-or-stroke choice and
  "Ctrl+Z restores the previous aims."; `Insert After` is "Inserts one after the
  selected, halfway to the next (past the end the last segment is extended); drag
  its glyph to place it."; the `Edit keyframe handles` checkbox tooltip is "Drag
  the glyph or a ring/arrow to move or turn the selected keyframe (Shift: its own
  plane); click the scene to aim it. Ctrl+Z restores; Esc cancels."; and the
  selected-keyframe line says "Click the scene to aim the selected keyframe there."
- The parameter tooltips were cut to their definition: the walk `Up` tooltip is
  "Poses stand on the normal under each foot (the view's up where there is none)
  and look along the route; Aim... re-aims them.", eye height and flight height
  are "as a fraction of the scene's extent along the view's up", and the spacings
  are "Spacing along the route, in character heights." / "Spacing along the track,
  in flight heights." The orbit `Axis` tooltip is "The camera circles around the
  dragged segment through the surface under the press; a click uses the vertical
  axis. Poses look at the axis; Aim... re-aims them. Ctrl+Z restores the path.",
  which also stops calling the click axis the view's up while the hint calls it
  vertical, and the flight `Track` tooltip is "Poses rise along the surface normal
  under each traced point (the view's up where there is none) and look straight
  down at the ground; Aim... re-aims them."
- No behavior changed. Validation (2026-11-18, macOS): both check trees rebuilt;
  the OpenGL (release) and Vulkan (debug) backends launch with "Mapple UI ready"
  and no errors in the appended tail of the shared `Mapple.log` (not deleted);
  the settings files were backed up before the smoke launches and are byte-wise
  unchanged afterwards. No clicks are synthesized, so the tooltips were not
  displayed; `easy3d/util/version.h` is unchanged.

### 2026-11-18 — camera stations are sampled at equal steps along the stroke (batch 131)

- The stroke resampler walked the polyline in `spacing` steps and then forced the
  last point, so a stroke whose length was not a multiple of the spacing ended with
  a shortened interval (as small as a quarter spacing). The aim sampler, in turn,
  spreads its targets over the aim stroke at `count` equal fractions with both ends
  included, so the aims drifted out of step with the stations: the keyframe under
  arc fraction 0.8 of the camera stroke aimed at fraction 0.8 of the aim stroke
  only by accident.
- `arc_length_samples()` now rounds `length / spacing` to a whole number of
  intervals and places the samples at equal fractions of the stroke's arc length,
  both ends included (a stroke shorter than half the spacing still keeps its two
  ends). Walking routes and flight stations share the helper, so consecutive poses
  and consecutive stations are always the same distance apart along the stroke -
  and the surface ups, which are resampled and smoothed on the same samples, now sit
  on evenly spaced feet. With the same rule on both sides, `aim_targets()`'s equal
  fractions line up with the stations whenever the aim stroke follows the camera
  stroke.
- The builder header's contract is updated: the keyframe-spacing setter explains
  that the spacing rounds to a number of equal intervals rather than being stepped
  out verbatim, and `generate_ground_route()`, `flight_stations()` and
  `resample_stroke()` say the ends are included and no interval is left short.
- The builder test gains an equal-step block - a 7-unit stroke at a 1.5-unit
  spacing becomes five intervals of 1.4, every pose exactly 1.4 apart - and pins
  the interactive flight's middle station at the stroke's midpoint, which the old
  fixed-spacing-plus-end rule put at 5 of 8 units. `opengl.camerapathbuilder` and
  `vulkan.camerapathbuilder` pass.
- Validation (2026-11-18, macOS): both check trees rebuilt; the OpenGL (release)
  and Vulkan (debug) backends launch with "Mapple UI ready" and no warnings or
  errors in the appended tail of the shared `Mapple.log` (not deleted); the
  settings files were backed up and are byte-wise unchanged afterwards. The
  gestures were not scripted; `easy3d/util/version.h` is unchanged.

### 2026-11-18 — the Camera Path window keeps a minimum width and a fitted height (batch 132)

- The window was created 360 px wide on first use and never re-fit after that, so the
  one-line tool hints were clipped (the Aim tool's hint is the longest) and the
  taller modes - the orbit parameters, most of all - could need a scrollbar.
- `draw_animation_window()` now sets `SetNextWindowSizeConstraints(ImVec2(w, 0),
  ImVec2(FLT_MAX, FLT_MAX))` with `w = kCameraPathWindowWidth` (430 logical px) and
  turns on `ImGuiWindowFlags_AlwaysAutoResize`: the width never drops below the
  minimum that keeps the button rows and the parameter block from cramping, grows
  by itself if a mode ever needs a longer row, and the height fits the widgets of
  the current mode. Arming or disarming a tool (which swaps hints and parameter
  blocks) no longer leaves a clipped hint or a stray scrollbar behind, and the
  window opens at the same size every session.
- The 430 px minimum was tuned by eye against the idle panel and the armed modes
  (the orbit parameter block is the tallest); the one-line hints stay on one line
  at the panel's width. Item tooltips are popups and are unaffected.
- Validation (2026-11-18, macOS): both check trees rebuilt and both backends launch
  with "Mapple UI ready" and no errors in the appended log tails; a capture with
  the window shown at startup (one-line header toggle, reverted and the trees
  rebuilt) shows Import/Export, the hints, Add/Remove/Clear, Insert/Delete,
  Prev/Next, the playback and spline settings, the checkboxes and the
  bitrate/record row with no clipping and no scrollbar, and the height fitting the
  content. Window visibility is not persisted, so the settings files are
  byte-wise unchanged. No clicks were scripted and `easy3d/util/version.h` is
  unchanged.

### 2026-11-18 — the orbit always replaces the path and only starts on a surface (batch 133)

- The Orbit panel offered `Replace path` / `Add to the path` radios. An orbit is one
  closed path around the axis, so appending it to an existing path only produced a
  path that jumps between two unrelated routes.
- The radios and the `orbit_replaces_path_` member are gone. `apply_orbit_gesture()`
  always clears the path before `generate_orbit()` (the pre-arm snapshot keeps that
  undoable through Ctrl+Z), logs "camera path replaced by an orbit (Ctrl+Z restores
  it)" and records the aim range from keyframe 0. The `Axis` tooltip now says the
  orbit replaces the path.
- An orbit's press is validated up front: `mouse_press_event()` picks at the press
  and only starts the drag - and therefore only shows the axis preview line - when
  the press lands on a visible surface, which is the same requirement
  `apply_orbit_gesture()` already enforced at the release. A press in empty space
  now logs "the orbit has to start on a visible model surface" and leaves nothing
  behind, instead of previewing an axis that the release would then refuse; a click
  on the surface still supplies the turntable default, the vertical axis through
  the picked point.
- Validation (2026-11-18, macOS): both check trees rebuilt and both backends launch
  with error-free appended log tails, and the settings files are byte-wise unchanged.
  The armed panel and the drag cannot be reached without clicks, so they were
  reviewed in the code rather than captured; no clicks were scripted and
  `easy3d/util/version.h` is unchanged.

### 2026-11-18 — the Camera Path window groups its widgets by mode and purpose (batch 134)

- The window now opens with a mode row of radio buttons - Free, Orbit..., Walk...,
  Flight... - instead of the three tool buttons plus Cancel. Free is manual
  keyframing (its hint is "Add keyframes (Alt+K), or choose a mode."); picking a
  path mode arms its tool, which owns the scene's left press until its gesture
  commits (the window then returns to Free) or Esc/Free takes it back, so the
  redundant Cancel button is gone. The Aim tool is not a mode: while it is armed
  the radios show no selection and the Aim hint replaces the mode hint.
- `Add Keyframe` was shown only in Free (removed in batch 137, when the hint's
  Alt+K and the Camera menu took over), because the path modes create their
  keyframes from the gesture; `Insert After`, `Remove Last`, `Delete Selected` and
  `Clear` stay available in every mode.
- The widgets are ordered by what they belong to: the file row (Import/Export and
  the `.kf` note), then the mode (radios, hint, the "Aims of the new path" prompt
  with `Aim...`, the mode's own parameters - walk up/eye height/spacing, orbit
  axis/zoom/offset/pitch/keyframes per loop/loops, flight track/height/spacing - and
  the Spline strategy, which shapes the path every mode makes and so belongs with
  the mode rather than the playback), then the keyframes (count, the add/remove/clear
  row, insert/delete with the selection note, Prev/Next, the show-path and
  edit-handles checkboxes with the click-to-aim line, and the Ctrl+Z hint), then
  playback (Play with its Ctrl+K note, Speed, Frame rate), then recording (Record
  Video with its MP4 note, the "needs at least two keyframes" note, and the bitrate).
- Validation (2026-11-18, macOS): both check trees rebuilt. Probe captures with the
  window shown at startup - as it opens in Free, and with the tool read forced to
  Orbit for the longest parameter block (probe reverted and the trees rebuilt) -
  show both layouts laid out as above with no clipping; both backends launch with
  "Mapple UI ready" and error-free log tails; the settings files are byte-wise
  unchanged. The radio clicks and gestures were not scripted; `easy3d/util/version.h`
  is unchanged.

### 2026-11-18 — Clear moves to the file row (batch 135)

- `Clear` empties the whole path, unlike its neighbors in the keyframe row, which
  act on the selection or the last keyframe. The button now closes the file row at
  the far right - Import/Export, the `.kf` note, then `Clear` aligned to the right
  edge of the content area - so it is visibly a path-wide action and kept apart
  from the keyframe tools. The keyframe row kept `Add Keyframe` (Free) and
  `Remove Last` (the latter moves beside `Delete Selected` in batch 136).
- Validation (2026-11-18, macOS): both check trees rebuilt and both backends launch
  with "Mapple UI ready" and error-free log tails; a startup-window probe capture
  shows `Clear` flush right on the file row with nothing clipped (probe reverted
  and the trees rebuilt), and the settings files are byte-wise unchanged. No
  clicks were scripted and `easy3d/util/version.h` is unchanged.

### 2026-11-18 — Remove Last joins the selection buttons (batch 136)

- `Remove Last` drops the last keyframe and never depends on the selection, so it
  used to sit alone at the start of a row while `Insert After` and `Delete
  Selected` shared the next. It now sits between them - `Insert After`, `Remove
  Last`, `Delete Selected`, with Remove Last directly left of Delete Selected - so
  the three keyframe actions read as one row, and `Remove Last` stays enabled
  while the selection-dependent pair is disabled. The selection note moves to its
  own line under the row, flush right, so it is read next to `Delete Selected`; on
  the button row itself it would widen the auto-sized window (the row needs 485 px
  against 414), and right-aligning the note alone keeps the 430 px window (it moves
  beside `Next` in batch 138). The three buttons measure 351 px against the 414 px
  of content the window leaves, so the row fits without widening.
- Validation (2026-11-18, macOS): both check trees rebuilt; startup-window probe
  captures show the three buttons on one row with `Remove Last` enabled while
  nothing is selected and the note flush right underneath, nothing clipped; a probe
  logging `GetWindowSize()` confirmed the window stays at 430 px, where the note on
  the row had widened it to 501 px (probe reverted and the trees rebuilt). Both
  backends launch with "Mapple UI ready" and error-free log tails; the settings
  files are byte-wise unchanged. No clicks were scripted and
  `easy3d/util/version.h` is unchanged.

### 2026-11-18 — Add Keyframe leaves the panel (batch 137)

- The `Add Keyframe` button duplicated the Alt+K shortcut (and the Camera menu's
  Add Keyframe item), so it is removed; the Free hint already names Alt+K. The
  keyframe group now opens with the count and goes straight to the `Insert After`,
  `Remove Last`, `Delete Selected` row, so the panel loses one row and the height
  follows it (the width stays at 430 px). `add_camera_keyframe()` is unchanged: the
  shortcut and the menu still call it.
- Validation (2026-11-18, macOS): both check trees rebuilt; a startup-window probe
  capture shows the keyframe group without the button row, the three buttons and
  the flush-right selection note unchanged and nothing clipped (probe reverted and
  the trees rebuilt); both backends launch with "Mapple UI ready" and error-free
  log tails; the settings files are byte-wise unchanged. No clicks were scripted
  and `easy3d/util/version.h` is unchanged.

### 2026-11-18 — The selection note follows Next (batch 138)

- The selection note ("no keyframe selected" / "no. N selected") now ends the
  keyframe navigation row, straight after `Next >`, instead of sitting flush right
  on a line of its own. It is no longer right-aligned (so the `CalcTextSize` there
  is gone) and stays outside the `BeginDisabled` block, so it is never greyed out
  with the navigation when the path is empty. The row measures 395 px at most
  (Prev 80, the count, Next 80, the note 132), inside the 414 px of content the
  430 px window leaves.
- Validation (2026-11-18, macOS): both check trees rebuilt; a startup-window probe
  capture shows the note right after `Next >` with nothing clipped, and a probe
  logging `GetWindowSize()` confirms the window stays at 430 px (probe reverted and
  the trees rebuilt); both backends launch with "Mapple UI ready" and error-free
  log tails; the settings files are byte-wise unchanged. No clicks were scripted
  and `easy3d/util/version.h` is unchanged.

### 2026-11-20 — progress refresh: what reached Mapple since batch 138

- The changelog stopped at batch 138 (2026-11-18) while six more batches landed. `git log` over
  `applications/Mapple` since then names exactly three commits, all of them part of batches
  142 and 143:
  - batch 142 (`an unaffordable sample count steps down instead of failing`, and its follow-up
    `Offer only the counts the viewer can render`; see the batch-142 entry in docs/vulkan.md):
    the Snapshot dialog's `Samples` field stopped being a free text box and became a combo built
    from `supported_sample_mask()` on every frame, so only counts this viewer can render are
    offered and the stored count is normalized to the largest offered value at most it. Measured
    there, not assumed: a probe forced the restored count to 3 and both backends logged
    `mask=7 listed=1,2,4 normalized_from_3_to=2`.
  - batch 143 (`the window settings become a WindowOptions struct`): `MappleViewer`'s constructor
    takes `WindowOptions` like every other caller instead of repeating the six positional
    parameters.
- Batches 139, 140, 141 and 144 changed library and test code only; nothing under
  `applications/Mapple` is theirs, so there is no Mapple behavior to record.
- Validation: read from `git log --name-only` over `applications/Mapple` and cross-checked against
  the batch entries in docs/vulkan.md. No code changed in this entry.

### 2026-11-20 — The Camera Path window chooses the video's sample count (batch 145)

- A recorded video inherited the window's multisampling: `record_camera_path()` set
  `VideoRecording::samples` from `samples()`, and on this machine that is 1 even though the
  device renders offscreen targets at 4 - so the user could not raise the quality of the file
  they were producing, because the frames never go through the window at all (they are rendered
  by `Viewer::capture()` into an offscreen target).
- The Camera Path window now has a `Samples` combo, between the `Record Video...` row and the
  `Bitrate (Mbit/s)` slider, built exactly like the Snapshot dialog's (batch 142): the ladder
  `{1,2,4,8,16,32,64}` filtered by `supported_sample_mask()`, the stored count normalized to the
  largest offered value at most it, and the same "1 means no multisampling" hint. The choice is
  the app's, not the figure's, so it persists with the bitrate: `video_samples` in
  `settings.ini` (`AppSettings::video_samples`, default 4), loaded and saved under `HAS_FFMPEG`
  next to `video_bitrate_mbps`.
- `record_camera_path()` now uses `supported_sample_count(video_samples_)`, so the number in the
  list is the number the encoder receives, and the start-of-recording log line names it
  ("recording N frames at F fps with S samples and B Mbit/s into ...").
  `VideoRecording::samples` is now documented as the panel's choice rather than the view's.
- Validation (2026-11-20, macOS, DPI-2 host): all three trees build (Vulkan Debug with FFmpeg,
  OpenGL RelWithDebInfo with FFmpeg, the FFmpeg-off OpenGL check tree, where the whole recording
  block compiles out). A temporary probe (removed afterwards) drove the window from the
  environment, since the native save dialog cannot be answered from here:
  - both backends report `mask=7`, i.e. the combo lists 1, 2 and 4, and normalize a stored count
    onto the list: `0->1, 3->2, 5->4, 7->4, 16->4, 32->4, 128->4, 6->4, 9->4, 1->1, 2->2, 4->4`.
  - the window with the new row measures 474 x 468 with content 458 x 434 and
    `scrollbarY=0, scrollbarX=0`, and the capture shows the combo between the two-keyframes note
    and the bitrate slider with nothing clipped.
  - recording the same three-keyframe path through the real recorder at 1 and at 4 samples logs
    `asked 1, recording->samples=1` and `asked 4, recording->samples=4`, both with
    `windowSamples=1` - the video count is independent of the view's. Asking for 128 logs
    `sample count 128 is not supported, using 4` and records at 4.
  - the two 840 x 640 files differ where they should: in the extracted frame, pixels part-way
    between background and face (the MSAA coverage blend) number 0 in the 20-60 and 60-150 bands
    at 1 sample and 206 + 504 at 4 samples on Vulkan, 0 + 0 against 231 + 552 on OpenGL.
  - `settings.ini` now carries `video_samples=4` alongside `video_bitrate_mbps`; the other keys
    are unchanged.
- Not exercised: the combo click itself (the values were driven through `video_samples_`), and the
  native dialog (the probe named the output file). `easy3d/util/version.h` is unchanged.
- Suites were not required (the change is confined to `applications/Mapple`) and were run anyway,
  one tree at a time and each serially: Vulkan Debug 151/151 (214.50 s), OpenGL RelWithDebInfo
  119/119 (37.74 s), the FFmpeg-off OpenGL check tree 118/118 (36.69 s).
- The pass before that had launched the three trees simultaneously and each OpenGL suite lost one
  desktop test there (`opengl.input`, `opengl.portablepick`). Reproduced deliberately by running
  the two OpenGL trees as two concurrent `ctest -j1` processes: trial 1 reported
  `opengl.input (Subprocess aborted)`, trial 2 `opengl.viewerloop (Timeout)` - a different test in
  each trial - and `opengl.input`, `opengl.portablepick` and `opengl.viewerloop` all pass on their
  own (1.82 s, 0.74 s, 0.38 s) and in the serial runs above. What exactly about two windowed
  suites sharing the display is responsible was not isolated; the shape matches the parallel `-j4`
  Vulkan result in docs/vulkan.md, so a failure seen only in concurrent local runs describes this
  host rather than the code. OpenGL suites are therefore run one tree at a time here.

### 2026-11-21 — Alt belongs to the keyframes in Camera Path editing mode; dwell under the timeline

> **Partly superseded (2026-11-22):** the `Not measured:` at the end of this entry is closed — the
> maintainer looked at the glyph and ring drags and at the box's absence in a live session, and the
> gestures work as intended. Their confirmation is recorded in the last entry of this changelog and
> in docs/keyframes.md; the probe and log measurements above stand.

- With the Camera Path window open, `Alt` no longer manipulates the model: `Alt` + left-drag in
  the scene is the keyframe handles' modifier instead. `MappleViewer` tracks the key in
  `set_alt_held()`, fed from the modifier bits of every scene event (`mouse_press_event()`,
  `mouse_drag_event()`, `mouse_free_move_event()`, `key_press_event()`, `key_release_event()`)
  rather than from Alt's own press/release events: those reach the app only while the scene owns
  the keyboard, while the modifiers ride along on the mouse events the scene does receive. It is
  cleared on `focus_event(false)`, so a lost key release cannot strand the handles.
  `sync_keyframe_editing()` turns the editor on only while Camera Path editing mode is on (the
  Camera Path window is open) **and** `Alt` is down - the handles appear with `Alt` and go away
  when it is released. The `Edit keyframe handles` checkbox is gone (its job is now the key); a
  disabled line in its place says "Hold Alt to drag the selected keyframe's glyph, ring or arrow
  (Shift: its own plane), or Alt+click the scene to aim it."
- Editing mode is the window, not the path's visibility: `camera_path_editing_mode()` is
  `show_animation_window_`, so `Alt` is the handles' modifier (and never the model's) even while
  `Show path and keyframe cameras` is off; the editor's on/off, the model-manipulation guard in
  `mouse_press_event()` and the box announcement below all read that one predicate.
- `Alt` in that mode no longer announces the model's box. `append_manipulator_frame()` drew it from
  ImGui's `IO.KeyAlt`, which knows nothing about the editing mode and is not the state the
  gestures are keyed off; the announcement now follows the app's own `alt_held_` and is suppressed
  in editing mode, so there Alt draws nothing while outside it a pending transform (apply or give
  up) stays apparent. `Alt`+`K`/`Alt`+`D` (insert/delete), the clipping plane's `Alt` drag and the
  `Shift` pivot are untouched: a press that grabs neither a handle nor a glyph falls through to
  them.
- Aiming the selected pose is `Alt`+click, and the old plain-click branch is deleted: it demanded
  `modifiers == 0` while `editable_keyframe()` is only non-negative with `Alt` down, so the two
  could not hold at once and it never ran. Now such a press arms `aim_click_pending_`,
  `mouse_drag_event()` drops the arm as soon as the cursor moves (that is a camera gesture, not a
  click), and a release within two pixels queues the same deferred GPU pick the other scene picks
  use; its answer turns the pose with `aim_at()` and says so ("keyframe N aimed at the clicked
  point", Ctrl+Z restores it).
- The `Dwell (s)` spin box moved up to sit immediately below the timeline strip, so the timing
  control is next to the bars it edits; `Show path and keyframe cameras` and the rest of the
  window follow it.
- `docs/keyframe_video.md` is now `docs/keyframes.md` (title "Keyframes: Camera Path Timing and
  Motion"); the references in `ToDo.md` follow it.
- Measured rather than assumed. A temporary environment-gated probe drove the events without a
  hand on the keyboard (window open with `Alt`: editor on, no box command; window closed with
  `Alt`: editor off, box command; `Alt` press on the model in editing mode: aim armed, no drag, no
  model manipulation; the release: the deferred pick ran and the pose was aimed; `Alt` press with
  the window closed: model manipulation, no aim). The probe and the debug logging of the unfinished
  pass are removed again. The behavior was then seen in a live session: Mapple (Vulkan) with the
  19-keyframe `domik.kf` logged "keyframe 19 aimed at the clicked point (Ctrl+Z restores it)" twice
  from an `Alt`+click, played the path (667 frames, 22.0 s) and exited with its settings saved. The
  three build trees are clean and both backends launch the fixture with "Mapple UI ready" and an
  error-free `Mapple.log`; the suites were not rerun (the change is app-only). Not measured: the
  glyph/ring drags by eye with a hand on `Option`, and the box's absence by eye (the aim above is
  what the log shows).
- `easy3d/util/version.h` is unchanged. The change is confined to `applications/Mapple` and the
  docs.

### 2026-11-21 — Removing a keyframe from a loaded path no longer ends the session

- Reported: with a `.kf` loaded, `Remove Last` or `Delete Selected` in the Camera Path window
  stopped Mapple. The user's log: `19 keyframes loaded from /Users/lnan/Downloads/domik.kf` at
  23:33:47.781, `last keyframe removed (18 remaining)` at 23:33:52.078, and two milliseconds later
  `E viewer.cpp:738] Viewer failed: vector`; four earlier repeats, two of them after
  `keyframe no. 19 deleted (18 remaining)`. No `.ips` crash report, because the exception was
  caught, the settings saved and the viewer terminated politely ("viewer terminated. Bye!").
- `Viewer failed: vector` is a caught `std::out_of_range` whose `what()` is `vector`, i.e.
  libc++'s `std::vector::at`. Every `.at()` over the keyframe vector sits in
  `keyframe_interpolator.cpp` (the accessors at :122-:184), so the question was which caller
  handed it an index the shortened path no longer had. The editor clamps its own selection, the
  dwell widget guards on a non-empty path, and the timeline's click branch bounds its index — but
  the frame had already captured the selection.
- Reproduced without a hand on the mouse. Two temporary environment hooks: one called
  `open_recent_file()` (the way File > Open Recent does, which is what selects the *last* keyframe
  and makes both buttons bite) and opened the window; the other called the button's handler at the
  same point in `draw_animation_window()` that a click does, leaving the frame to continue with the
  indices captured above it. The unfixed binary logged, inside one millisecond,
  `path has 18 keyframes, selected_index is still 18` and then the same `Viewer failed: vector` —
  the reported failure, from a launch with no clicking.
- The throwing frame, from lldb with a break on `__cxa_throw`:
  `vector<Keyframe>::__throw_out_of_range` ← `vector<Keyframe>::at(this=size=18, __n=18)` ←
  `easy3d::KeyframeInterpolator::keyframe_dwell(index=18)` at keyframe_interpolator.cpp:152 ←
  `MappleViewer::draw_animation_window()` at the `Dwell (s)` line ← `draw_gui()` ← `pre_draw()` ←
  `Viewer::draw_frame()`. The window reads its count and selection once at the top
  (animation.cpp:97-98); the dwell field below the buttons reused that selection after the button
  above had shortened the path in the same frame. `keyframe_dwell()` is `keyframes_.at()`, so 18 of
  18 threw.
- Fixed at the use: the dwell field reads `keyframe_editor_->selected()` on its own line and
  disables itself when nothing is selected. Both probe variants (`remove_last`, `delete_selected`)
  then performed the removal, drew the rest of the frame, and were still running when the
  measurement ended; no `Viewer failed` in either log.
- A second defect of the same family, found while measuring the first: `KeyframeTimeline` caches
  one marker per keyframe and rebuilt only on its `invalidate()` flag, which `Insert After`,
  `Delete Selected`, a dwell edit and undo call — but not `Remove Last`, `Clear` or `Alt+K`. Its
  hover tooltip read `kfi_->keyframe_dwell(kf)` with `kf` from the stale cache and only `kf >= 0`
  checked, so the same throw was reachable by moving the mouse over the strip; the bars and the
  total also stayed laid out for the removed keyframe. `cache_is_current()` now compares the cached
  marker count with the path and rebuilds on any difference, so an index the strip hands out always
  names a keyframe that is there. Measured with the probe calling the real handler: the strip read
  22 s for a path that then held 18 keyframes and 21 s with the old predicate, and 21 s after the
  change — both agreeing with `KeyframeInterpolator::total_duration()`.
- The probe and its hooks are removed again. The three build trees (Vulkan debug, OpenGL
  relwithdebinfo, OpenGL check) compile Mapple cleanly, and a normal launch of the Vulkan app with
  `domik.obj` logs `Mapple UI ready (Vulkan)` with no failure line. The suites were not rerun: the
  change is app-only.
- `easy3d/util/version.h` is unchanged. The change is confined to `applications/Mapple` and the
  docs.

### 2026-11-22 — Insert and delete keep the timeline's pause bars

- Seen in the window: deleting a keyframe left the timeline strip without a single gray pause bar,
  and the strip's total dropped by every dwell the path had. The cause is not in `applications/Mapple`
  but in the library behind it: `KeyframeEditor::delete_selected()` (and `insert_after_selected()`)
  rebuild the path from the poses and times they keep, and `add_keyframe()` gives every rebuilt
  keyframe the default dwell of 0 — so the strip, which draws what `keyframe_dwell()` says, showed an
  honest picture of a path that had really been flattened. `Remove Last` uses the library's
  `delete_last_keyframe()` and was never affected.
- `rebuild()` now carries the dwells with the poses; the detail and its regression test
  (`tests/renderer/keyframe_editor_test.cpp`, `opengl.`/`vulkan.keyframeeditor`) are in
  docs/keyframes.md.
- Measured in the app with a temporary probe on the same fixture as yesterday: `domik.kf`, 19
  keyframes, 2 s dwells at 8 and 16, 22 s total. Deleting keyframe 1 gave back 18 keyframes with the
  dwells at 7 and 15, a total of 21 s (the one second of travel that went with the deleted step) and
  the strip reading the same 21 s. The probe is removed again.
- Not run: the full CTest suites. This change reaches `easy3d/renderer`, but
  `easy3d/core/random.h`, `easy3d/renderer/renderer.h` and `easy3d/util/version.h` carry unrelated
  edits made in the same tree at the same time, so a suite result now would not describe this
  change; the keyframe tests — the CPU coverage of the edited code — pass in all three build trees.
  Superseded the same day: the edits finished and the suites were run, green both ways — see the last
  entry of this changelog.
- The fix itself is in the library (`easy3d/renderer/keyframe_editor.{h,cpp}`) plus its new test; no
  file under `applications/Mapple` changed, and the strip needed no change: it was already drawing
  the dwells it was given.

### 2026-11-22 — Mapple-Qt colors its slices and components by index

- `easy3d::color_from_index()` — new in `easy3d/core/random.h`, together with `color_table()` and the
  `hsv_to_rgb()` the two share — replaces `random_color()` in two places of
  `applications/Mapple-Qt/main_window.cpp`. `surfaceMeshSlice()` gives each polyline the color of its
  running vertex index and `surfaceMeshExtractConnectedComponents()` gives each component the color of
  its position in the list (the loop is now over `std::size_t`, so the comparison is no longer signed
  against unsigned). A slice or a component keeps its color across a rerun and for a second viewer,
  where a draw gave it a new one every run. The API, the golden-angle step and the measured distances
  between the colors of a table are recorded in `ToDo.md`.
- Not run by hand: the two dialogs of Mapple-Qt. `core.random` covers the library function, and the
  suites below cover the app's build.
- The suites that the entry above left unrun are green: OpenGL `cmake-build-relwithdebinfo` 121/121 —
  Qt ON with Vulkan OFF, which is the configuration that builds `Mapple-Qt.app` — and Vulkan Debug
  `cmake-build-debug` 153/153, run serially, one tree at a time, after the two new functions settled on
  `std::size_t`. The wall times of these runs vary (121/121 measured in 43, 67 and 64 s, 153/153 in
  221, 257 and 259 s); the counts are the stable claim. The third tree
  (`build-opengl-check`) passes its three CPU tests. `easy3d/util/version.h` is at `HEAD`. The last run
  above covers one edit of the maintainer's own under `applications/Mapple` that this entry's earlier
  "no file changed" sentence predates: `ui/process.cpp` now hides the `"vertices"` points drawable
  after a slice (`add_model(graph)` followed by `set_visible(false)`), so a slicing result shows the
  polylines without the raw points. It compiles and the suites pass with it; the visual effect is the
  maintainer's to confirm, not something I looked at.
- The `Not measured: the glyph/ring drags by eye, and the box's absence by eye` line of the
  2026-11-21 entry above is closed: the maintainer looked at the `Alt` gestures in a live session on
  2026-11-22 and they work as expected. Their observation, not a measurement of mine; the details are
  in the last entry of docs/keyframes.md.

### 2026-11-23 — Mapple-Qt retired

- Retirement executed: the `Easy3D_ENABLE_QT` gate and its wiring are removed from the top-level
  and application CMake files, the Qt install steps are dropped from the CI workflow, the README no
  longer lists Qt as an optional backend, and the retired `Mapple-Qt` is kept in the tree for
  reference — source plus the Qt CMake helper moved to `applications/Mapple-Qt/cmake/UseQt.cmake` —
  and can only be built as a standalone project against Easy3D with the OpenGL backend
  (`Easy3D_ENABLE_VULKAN=OFF`). The Qt app itself (source, dialogs, widgets, tools, resources,
  README) is untouched.
- The ImGui app `applications/Mapple` is the supported Mapple; it runs on both the OpenGL and
  Vulkan backends through the backend-neutral overlay path, and no Easy3D tree is configured with
  Qt any more.
- Not run: the CTest suites (the retirement touches no library code). Both check trees were
  reconfigured after the retirement edits and the `Mapple` target rebuilt clean in each; the
  ImGui app was unchanged, so the suites were not rerun. The uncommitted release bump in
  `easy3d/util/version.h` and the top-level `CMakeLists.txt` (2.6.1 → 2.7.0, release date
  2026-11-23) is untouched by this retirement.

### 2026-11-24 — The Camera Path window draws the scene's axes as the "up" reference

- `MappleViewer::append_scene_axes_overlay()` (`applications/Mapple/mapple_viewer.cpp`) draws an
  overlay while `show_camera_path_` is on -- whenever the path is on screen, which is when its
  direction is being chosen or edited: the three world axes through the center of
  `CameraPathBuilder::scene_box()`, the same box `ground_up_direction()` resolves `Auto` from,
  each one a full line whose far half is dimmed and whose near end carries an arrowhead in the
  gizmo arrows' colors. While no model has been measured, the camera's own scene center and radius
  stand in.
- It is a single `graphics::shape::draw_lines_3d()` command handed to `Viewer::set_overlays()`
  from `pre_draw()`, not `Viewer::draw_corner_axes()`: Mapple turns the corner triad off, and
  reviving it would mean touching both backend halves of `viewer.cpp` for a hint that belongs to
  the path window rather than to the viewer.
- The command stays thin (2.5 logical px) and translucent (alpha 0.7) on purpose, and it carries
  `overlay_depth_test`: it belongs to the scene, so the model hides the parts of it that lie behind
  the model, and it draws with the keyframe gizmos rather than over them.
- `draw_ground_up_rule()`'s resolved-vector tooltip now says the axes are on screen.
- Proofreading the anti-gravity change around this fixed two more comments of this app: the
  declaration of `commit_flight_track()` still described stations rising along the surface normal
  and aiming straight down, and `draw_keyframe_spacing()` claimed a `kFieldWidth` constant that
  does not exist (the rows line up on the window's default item width).
- Measured: both trees (Vulkan Debug, OpenGL RelWithDebInfo) build the `Mapple` target clean and
  `easy3d_camera_path_builder_test` and `easy3d_keyframe_interpolator_test` pass. Not measured:
  how the triad reads over a real model -- the app was not launched, so the reach, the alpha and
  the arrowhead size are still unverified by eye.

### 2026-11-24 — One click and the Up rule set the orbit axis

- The Orbit gesture no longer needs a drag. `apply_orbit_gesture()` takes the one screen point of
  the click, picks the surface under it, and builds the axis as the line through that point along
  `-ground_up_direction()` (`orbit_frames()` takes the axis as the reversed camera up, so a rule
  pointing up is an axis pointing down). The click is the press in `mouse_press_event()`: arming
  the tool and clicking the surface is the whole interaction, and a drag afterwards is the camera
  looking for a better angle rather than part of the gesture.
- Removed with the drag: the `orbit_dragging_`, `orbit_drag_from_` and `orbit_drag_to_` members,
  the release and move branches that consumed them, and the overlay that drew the dragged segment
  across the view as the axis preview -- previewing a direction fixed by a combo would only repeat
  the combo. `cancel_path_gesture()` now cancels just the stroke.
- The `Up` combo is drawn for Orbit as well as for Walk and Flight, because all three generated
  modes now resolve a direction from it, and its tooltip says what each mode does with the answer.
  The `Follow slopes` checkbox belongs to the two ground tracks alone, so it moved into a
  `draw_follow_slopes_rule()` of its own that Orbit does not call.
- The mode's hint, its `Axis` parameter row and the arming message describe the click and the rule
  now; the old wording ("drag across the scene; a click uses the vertical axis") described a
  gesture that no longer exists.
- `CameraPathBuilder`'s orbit vertical offset default moved to 0.1 object heights; the constructor
  note and the accessor brief that said 0.05 follow it.
- Measured: both trees (Vulkan Debug, OpenGL RelWithDebInfo) build the `Mapple` target clean. Not
  measured: the click itself -- the app was not launched, so neither the new gesture nor the
  occluded triad has been seen on screen.

### 2026-11-24 — Generated paths keep their input and rebuild when parameters change

- The Camera Path window no longer treats a generated path as frozen. After a one-shot Walk,
  Flight or Orbit tool disarms, its parameters stay visible and editing one regenerates the
  existing block from its stored input. An armed tool still configures its next gesture; the
  last generated block's mode supplies the controls while no tool is armed.
- `CameraPathBuilder::Source` stores the original ground strokes or picked orbit anchor/center
  and any raw aim points. `GeneratedPath` in `generated_path.h` pairs that source with the
  settings used for its last successful build and the inclusive keyframe range it owns.
  `settings_changed_for()` keeps irrelevant controls from rebuilding a mode.
- `ui/path_generation.cpp` owns provenance, generation commits, rebuilding, snapshots and undo.
  `rebuild_generated_paths()` keeps keyframes outside generated ranges verbatim and splices in
  new poses. A block's first pose starts at its previous time (shifted by earlier span
  changes), new poses target one-second intervals, and later unowned keyframes retain their travel
  intervals and dwells. Generated poses retain dwell by generated-pose ordinal, excluding
  manual gaps; selected keyframes are remapped to the rebuilt ranges.
- A degenerate setting (zero eye/flight height or a non-positive orbit count) leaves the last
  accepted poses in place and remembers the refused settings, so moving an unrelated control
  does not retry and warn on every frame. The whole replacement is validated before the old
  path is deleted; no partially written path is left behind.
- Clicked or traced aims remain raw source data, so they survive spacing, height and orbit
  edits. Orbit omits its closing duplicate before sampling traced aims, matching the poses the
  interpolator can actually store. Orbit replacement still owns the old whole range long
  enough for Ctrl+Z to restore it. Camera-path snapshots now carry generated provenance along
  with poses, timing and selection, so undoing a later stroke leaves earlier generated paths
  parameter-driven. A gesture commit keeps the snapshot taken when its tool was armed instead
  of overwriting it with the pending new source.
- Parameter drags coalesce into one undo point. The first rebuild snapshots the path, later
  rebuilds in the same drag keep that snapshot, and the next idle UI frame closes the drag's
  undo boundary. Add Keyframe, Insert After, Remove Last and Delete Selected update provenance
  instead of discarding it. A manual pose inserted inside a generated range is stored as a gap
  anchored by the number of generated poses before it; regeneration preserves that pose, its
  timing and dwell while replacing only the generated poses. Imports and path deletion still
  clear provenance because their ranges or meaning no longer match the generated blocks.
- Measured: both trees (Vulkan Debug, OpenGL RelWithDebInfo) build `Mapple`, and
  `easy3d_camera_path_builder_test` and `easy3d_keyframe_interpolator_test` pass in each. The
  dedicated `easy3d_generated_path_test` (`opengl.generatedpath` / `vulkan.generatedpath`) covers
  edit-surviving provenance: append at the end, insertions inside and before a range,
  generated/manual deletion, Remove Last, an empty generated range and restoring an earlier
  generated path from an undo snapshot. It lives in `tests/mapple`, separate from the renderer
  library tests. Not measured: the controls, drag/undo granularity, mixed generated/free path
  behavior or the visual result -- Mapple was not launched.

### 2026-11-25 — Review fixes for parameter-driven regeneration

A correctness and structure pass over the generated-path work made these targeted changes:

- Preserved manual poses keep their existing timestamps during regeneration; a timestamp is
  nudged only when it would otherwise collide with its predecessor. Previously every replacement
  pose was pushed at least one second past the previous pose, moving midpoint manual edits.
- Re-aim preflights the candidate source before storing new aims. A degenerate rebuild therefore
  cannot leave the Aim tool disarmed with unsaved input and a misleading success result.
- Whole-path replacement resets playback elapsed time as well as stopping interpolation, so a
  parameter rebuild cannot leave a stale playback readout or timeline position.
- Closing the Camera Path window through its title bar clears the rebuild drag's undo boundary,
  just like the normal close path. Add Keyframe and Remove Last now also take undo snapshots.
- Builder documentation distinguishes raw arc-length aim strokes and settings-only change
  detection; scene-box and resolved-view-up changes still require a forced rebuild by the caller.
- Builder tests assert actual frame changes and aim resampling, not only influence booleans.
  Application provenance coverage moved to its own `tests/mapple` target.
- Validation: both `Mapple` targets build; the three camera-path tests pass on each backend;
  the complete non-desktop CTest suites pass (OpenGL RelWithDebInfo 47/47, Vulkan Debug 66/66).
  Interactive Mapple controls and gestures remain unmeasured.

### 2026-11-25 — Walk and Flight keep one anti-gravity up

This is the Camera Path window's record of the anti-gravity change implemented on 2026-11-24;
the design, renderer details and proofreading notes live in `changes/keyframes.md` under
"Proposal: one anti-gravity up for the Walk and Flight paths". The omission from this Mapple
history was found and filled during the ToDo review.

- A ground pick now supplies only its contact point. `MappleViewer::route_point_at()` no longer
  reads or flips a face normal, and the traced stroke is `std::vector<vec3>` end to end. Meshes,
  point clouds and picks without face provenance therefore follow the same rule; the surface no
  longer decides which way the camera leans.
- Walk and Flight share the `Up` rule: `Auto (box shortest)`, `+X`, `+Y`, `+Z`, or `Up from the
  view`. `draw_ground_up_rule()` shows the rule and its resolved vector together. The choice is
  stored in `settings.ini`, so a scene that needs an explicit axis does not silently return to
  `Auto` next session. Orbit adopted the same rule later; its gesture change has its own entry.
- Poses rise straight along that one path up from their contact points. Eye height and flight
  height are measured along it, against the scene extent in the same direction. The shared
  `Follow slopes` switch keeps each pose its own height above its foot when on; when off, the
  whole track keeps the first stroke point's altitude plus its height.
- Flight's default aim looks at the ground ahead rather than straight down at each station: the
  two-station look-ahead clamps at the track's end and is lowered by the current station's own
  height. The later tail-roll fix keeps that downward aim while inheriting the previous camera's
  known roll when the view aligns with Up; see `changes/keyframes.md`.
- Walk and Flight also share one scene-relative `Keyframe spacing` control. It resamples both
  tracks without letting eye height or flight height change pose density. The mode hints and
  tooltips describe the straight-up lift, ground-following behavior and ground-ahead flight aim
  where the user chooses them.
- Measured for the implementation: both Mapple trees build, the camera-path tests pass, and the
  complete non-desktop suites pass (OpenGL RelWithDebInfo 47/47, Vulkan Debug 66/66). Interactive
  Mapple controls and the resulting camera motion remain unmeasured by eye.

### 2026-11-25 — Walk and Flight spacing measures the lifted camera track

- Equal arc-length samples of the raw ground stroke did not imply equal camera motion when
  `Follow slopes` was off. A steep stroke could spend most of its length moving along `Up`, even
  though lifting it to one altitude removed that motion from the camera track. This made level
  Walk and Flight paths denser than their visible spacing required.
- `CameraPathBuilder::resample_track()` now lifts the complete source stroke first, measures arc
  length on those camera positions, and uses each resulting segment parameter to interpolate both
  the lifted position and its original ground foot. Flight therefore keeps exact terrain-contact
  provenance; feet are never reconstructed from the level camera path. Walk consumes the lifted
  positions directly, and Flight still joins its strokes before resampling while Walk keeps each
  stroke independent.
- With `Follow slopes` on, spacing includes the full 3D lifted track and therefore terrain
  elevation. With it off, every camera position shares the first stroke point's altitude plus the
  mode's height, so only motion perpendicular to the selected `Up` contributes. The existing
  rounded equal-interval rule and both endpoints are unchanged, and the calculation is independent
  of whether `Up` is +X, +Y, +Z or a resolved view direction. No spline smoothing was introduced.
- Regressions cover steep rising-and-falling terrain for Walk and Flight in both slope modes,
  with +Y and +Z Up. They check keyframe/station counts, equal lifted-track intervals, endpoints,
  and Flight's original feet. Existing multi-stroke and generated-path provenance tests still
  cover independent Walk strokes, joined Flight strokes and deterministic regeneration.
- Validation: both Mapple targets build; the complete non-desktop suites pass (Vulkan Debug
  66/66, OpenGL RelWithDebInfo 47/47), including `generatedpath` on both backends. The builds emit
  only the existing Homebrew FFmpeg versus macOS deployment-version linker warnings. Interactive
  Mapple behavior and the resulting camera motion were not verified visually.

### 2026-11-25 — Orbit is one closed circuit

- The Orbit parameters no longer offer `Loops`. `CameraPathBuilder::Settings` drops the loop
  count, and `orbit_frames()` always makes one circuit at the requested keyframe density. The
  density control is now labeled `Keyframes`; values below two are refused because a one-segment
  orbit would need two consecutive identical keyframes, which the interpolator rejects.
- `orbit_frames()` still assigns its final frame from the first, making the closing position and
  orientation exactly identical rather than merely close after quaternion accumulation.
  `frames_of()` now retains that closing pose instead of discarding it, so generated and rebuilt
  Mapple orbits end where they start. The interpolator accepts this non-consecutive duplicate and
  gives the closing keyframe the usual one-second travel interval.
- Traced Orbit aims are sampled across the retained closing pose, so the first and last aims reach
  their own stroke endpoints. Density edits still regenerate only Orbit and resample those raw
  aims; Walk, Flight and Orbit provenance/timing behavior are otherwise unchanged.
- Regressions verify the single-circuit pose count, exact position and orientation closure,
  storage of the closing keyframe, refusal of a one-segment orbit, source regeneration, settings
  influence and aim resampling after a density edit.
- Validation: both Mapple targets build; the complete non-desktop suites pass (Vulkan Debug
  66/66, OpenGL RelWithDebInfo 47/47), including `generatedpath` on both backends. The builds emit
  only the existing Homebrew FFmpeg versus macOS deployment-version linker warnings. Interactive
  Mapple controls and the resulting camera motion were not verified visually.

### 2026-11-25 — Orbit interpolation closes smoothly

- An exact copied closing pose made Orbit's stored keyframes a loop, but the interpolator still
  treated them as an open natural spline: curvature vanished at both copies of the seam pose and
  the first/last SQUAD tangents did not see the opposite side of the orbit.
- `KeyframeInterpolator` now has an explicit periodic path mode. For cubic interpolation it solves
  a cyclic natural spline over the unique poses plus the closing interval, and computes SQUAT
  tangents with wrapped neighbours. Before computing each wrapped tangent, both neighbours are
  sign-aligned with the centre quaternion; otherwise an antipodal representation turns a short
  rotation into its long complement. The last unique pose also wraps its successor to the first
  unique pose, rather than skipping it. These two orientation errors made angular motion stall and
  reverse near the seam even after positional motion was smooth. The duplicated endpoint, timeline,
  visualization, playback and recording all continue through the same `interpolate()` result. A
  dwell-free loop crosses the shared closing pose at cruise speed. Explicit dwells and open-path
  start/end easing are unchanged.
- Mapple enables the mode only when one generated Orbit owns the whole path. Parameter rebuilds
  and undo restore that state, keyframe-editor rebuilds preserve it, and clearing or importing a
  path returns to open interpolation. Walk, Flight, appended paths and manually opened orbits keep
  the previous endpoint behavior; a requested periodic path whose endpoints no longer match falls
  back to open interpolation.
- A periodic spline through finite keyframes is seamless and C2, but it remains a near-circular
  approximation rather than a mathematically exact circle. Exact analytic circle sampling would
  require a separate Orbit-only playback path instead of the shared interpolator.
- Regressions compare open and periodic seam tangents, check per-frame angular speed for stalls and
  jumps, verify circular radius and exact endpoint poses, and cover the open fallback, clear/reset
  behavior, Orbit generation, appending and editor rebuilds.
- Validation: both Mapple targets build; the complete non-desktop suites pass (Vulkan Debug
  66/66, OpenGL RelWithDebInfo 47/47), including `generatedpath` on both backends. The builds emit
  only the existing Homebrew FFmpeg versus macOS deployment-version linker warnings. Interactive
  Mapple controls and the resulting camera motion were not verified visually.

### 2026-11-25 — Camera paths persist their generation provenance

- Mapple's `.kf` writer still puts the ordinary keyframes first, then appends a versioned
  `provenance:` JSON section. The library serializer owns only the keyframes; the new
  `applications/Mapple/camera_path_file.cpp` composes the file because generation sources and
  their build context belong to Mapple, not `KeyframeInterpolator`.
- Each generated block records its Walk/Flight/Orbit source, complete builder settings, build-time
  scene box, camera scene radius and View-up direction, owned keyframe span, and manual-gap
  anchors. The section also records frame rate, interpolation speed and interpolation method.
  Thus multiple generated paths can retain different settings, while inserted manual poses and
  unowned leading/trailing poses remain ordinary keyframes. Every successful parameter rebuild
  refreshes the block's build context to the scene and camera values that actually produced it.
- Loading reads the ordinary poses first and then validates provenance against them. Validation
  checks the version, keyframe count, ordered spans and anchors, and regenerates every owned position
  from its stored source and context. Position validation uses an absolute tolerance so a large
  world coordinate cannot hide a manual edit. Serialized orientations remain authoritative and may
  contain manual aim edits without discarding otherwise reproducible route provenance. A successful
  load retains the exact serialized poses and restores the generation records and playback settings;
  a whole-path Orbit again enables periodic interpolation, including when it contains manual interior
  poses. Missing, malformed, incompatible or non-reproducing provenance leaves the ordinary
  keyframes usable and logs a warning instead of replacing them. A refused parameter rebuild is
  marked non-reproducible, so saving falls back to ordinary keyframes rather than writing provenance
  that cannot regenerate.
- A restored shared settings snapshot can contain a zero Walk or Flight height that the loaded
  path's mode never used. Arming Walk or Flight now replaces only that mode's degenerate height with
  its default, so a new stroke is not rejected with a misleading "stroke is too short" warning. The
  height controls for new parameter edits start at 0.01; zero remains meaningful for an existing
  generated block, where regeneration is refused and its last accepted poses are retained. The
  gesture checks now distinguish an invalid height from genuinely short geometry.
- `GenericBox(pmin, pmax)` starts invalid before growing to its corners. Previously, zero-initialized
  vector components expanded positive minima to the origin, changing Walk/Flight positions far from
  the world origin and making valid provenance fail replay. Early version-1 provenance without a
  `playback` object is accepted with interpolator defaults; malformed present playback is rejected.
- Import, export and automatic sibling `.kf` loading use the same app-level reader/writer.
  `KeyframeInterpolator` now exposes stream-based `save_keyframes(std::ostream&)` and
  `load_keyframes(std::istream&)`; the retired Qt app uses those streams and safely ignores the
  trailing provenance while reading ordinary keyframes.
- Regressions cover Walk with a manual gap, View-up fallback without scene bounds, Flight with
  explicit aims, multiple generated blocks, Orbit periodicity with and without a manual gap,
  non-default playback settings, original-format files, missing/malformed/incompatible provenance,
  positive scene bounds without playback metadata, orientation-only edits that retain provenance,
  mode-switch height recovery, manually edited generated positions at ordinary and large world
  coordinates, and refused rebuilds. They compare stored poses, timing, dwells, periodic state and
  interpolated positions/orientations.
- Validation: both Mapple targets build; the complete non-desktop suites pass (Vulkan Debug
  67/67, OpenGL RelWithDebInfo 48/48), including `camerapathfile`, `keyframeinterpolator`,
  `camerapathbuilder` and `generatedpath` on both backends. The builds emit only the existing
  Homebrew FFmpeg versus macOS deployment-version linker warnings. Interactive import/export,
  playback and recorded-video equivalence were not verified visually.

### 2026-11-25 — selecting a keyframe positions playback

- Timeline clicks and Prev/Next now call `KeyframeInterpolator::seek_to_keyframe()` through
  `goto_camera_keyframe()`. Selection pauses playback, applies the exact stored camera pose,
  and moves the red playhead to that keyframe's timeline position, including preceding dwells.
  Resume/Play starts at the first sample at or after the selected keyframe.
- Mapple's duplicate `camera_path_elapsed_` clock is removed. The timeline, paused-time readout,
  Resume/Play label and playback loop all use the interpolator's authoritative position, so a
  speed change, pause or seek cannot desynchronize the controls from rendering. The app clock
  still restarts when playback resumes, avoiding catch-up through time spent paused.
- Validation: both Mapple targets build; the complete non-desktop suites pass (Vulkan Debug
  67/67, OpenGL RelWithDebInfo 48/48), and the Vulkan camera-path desktop regression passes.
  Interactive timeline clicks, Prev/Next and Resume/Play were not visually checked.

### 2026-11-25 — Mapple uses keyframe naming

- Camera Path labels, menu entries, comments, logs and the retired Qt Mapple sources now use
  "keyframe" rather than split-word or hyphenated variants. Mapple's types and includes follow
  the renamed `KeyframeInterpolator` API and `keyframe_interpolator.h` header.
- `.kf` import/export remains compatible with existing files while newly saved files and the
  bundled examples use `num_keyframes:`. The file regression checks the legacy count header.

### 2026-11-25 — Camera-path helpers belong to Mapple

- `camera_path_builder.{h,cpp}`, `keyframe_editor.{h,cpp}` and `keyframe_gizmo.{h,cpp}` move
  from `easy3d/renderer` to `applications/Mapple` and from namespace `easy3d` to `mapple`.
  They are compiled into the Mapple executable rather than the installed renderer library;
  `KeyframeInterpolator` remains a renderer API.
- Mapple's viewer, UI and provenance headers include the local helpers and qualify their
  `mapple` types. Include guards and class documentation follow the new ownership. The
  builder, editor, file and generated-path tests compile the application sources directly,
  following the existing camera-path file test pattern.
- This supersedes the library placement recorded by batches 115 and 128: these helpers are
  application policy, not public renderer facilities. Historical entries keep their original
  paths.
- Validation: Mapple and all affected tests build with Vulkan and OpenGL; the complete
  non-desktop suites pass (OpenGL RelWithDebInfo 48/48, Vulkan Debug 67/67). The rebuilt
  renderer library exports none of the three moved classes. Interactive Mapple behavior was
  not visually checked.

### 2026-11-25 — CameraPath replaces CameraPathBuilder

- The Mapple-owned authoring class is now `CameraPath`, matching its
  `applications/Mapple/camera_path.{h,cpp}` files. Include guards, Doxygen references,
  the viewer's `camera_path_` member, generated-path bookkeeping, UI callers and tests use
  the same name.
- `.kf` composition remains in `camera_path_io.{h,cpp}`. `save_camera_path()` and
  `read_camera_path()` remain free functions; neither the file format nor path generation,
  editing, interpolation or playback behavior changes.
- The generation and file-I/O regressions are now `camera_path_test.cpp` and
  `camera_path_io_test.cpp`, registered as `camerapathgeneration` and `camerapathio` in
  each backend. Historical entries retain the names used at the time.
- Validation: Mapple and the three affected test targets build with Vulkan Debug and
  OpenGL RelWithDebInfo. `camerapathgeneration`, `camerapathio` and `generatedpath` pass
  on both backends (3/3 each).

### 2026-11-28 — Transparency and EDL keep the UI visible

- Mapple's menus, toolbar, status bar, and ImGui panels remain visible when Transparency, AO, or EDL is
  active. Its existing `draw()` paths do not manipulate Viewer presentation state: the frame driver
  resets the state before the virtual `draw()`, and legacy composites defer their overlays until
  after `end()` rather than marking overlays as already presented.
- The transparency branch replaces `Viewer::draw()` and does not need an application-level backend
  `#ifdef` or a manual `draw_overlays()` tail. EDL/AO wrappers publish their frame parameters through
  the compatibility effect classes so the Viewer can defer the overlays that their offscreen
  composite would otherwise discard.
- Validation: Mapple builds in `build-opengl`; the pixel-level `opengl.legacyeffectoverlay`
  regression covers replacement drawing, EDL, AO, foreground/background ordering, and a deferred
  depth-texture overlay; complete serial suites passed OpenGL 131/131 and Vulkan 155/155.
  Interactive panel clicks were not scripted. See
  [section 8.25 of the unification report](Vulkan-OpenGL-unification.md#825-deprecation-archive-and-legacy-effect-overlay-presentation).

### 2026-11-29 — Transparent-bunny picking no longer expands every face

- The initial OpenGL transparency-stall fix left one expensive caller: Mapple's hover readout calls
  `Viewer::pick()` each frame, and its ID/depth query still requested sorted transparency. OpenGL
  therefore expanded the bunny's 30,779 transparent faces into individual GPU geometries on every
  pick, competing with presentation and driving memory toward 2.8 GB.
- Query-only rendering now skips transparent-triangle expansion. ID/depth output is selected by
  depth testing, so color draw order cannot change the picked surface; ordinary sorted-transparency
  presentation retains its existing per-triangle ordering. A regression exercises both pixel and
  region queries with 8,194 transparent triangles.
- Focused OpenGL transparency, snapshot, effect, RenderDevice, MultiViewer, and ImGui tests passed
  (6/6), and the complete serial suites passed OpenGL 126/126 and Vulkan 155/155. The first Vulkan
  sweep had the known transient `vulkan.pointselectionviewer` failure; it passed in isolation and on
  the full rerun. Profiling after the correction no longer showed repeated per-pick buffer creation;
  the sampled process held about 194 MB RSS. The maintainer confirmed in a live session that bunny
  transparency now allows smooth pan/orbit.

### 2026-12-08 — OBJ material parts: every face drawable is picked, selected and edited

- `MappleViewer::add_model(file, ...)` loads OBJ files through `load_obj_materials()`, so a model
  whose MTL has several materials (or faces with and without UVs) becomes one textured drawable per
  part (`faces_<n>`, `faces_<n>_untextured`) instead of a single `"faces"` drawable. Every other
  format, and every caller that creates its own drawables, keeps `Viewer::add_model`; a re-opened
  file is still rejected as already loaded, and a failure while creating the parts deletes the
  half-set-up model instead of leaving an empty scene entry.
- The parts replace only the face drawable: `Renderer::create_default_drawables(false)` — the former
  private helper, now public with a `create_faces` parameter — adds the standard
  `vertices`/`edges`/`borders` drawables, so a textured OBJ renders, picks and edits like every other
  mesh, and the Rendering panel ranks the drawables by name as before.
- Picking, selection and the Process commands that color faces no longer assume one face drawable.
  `SurfaceMeshPicker` submits every visible `TrianglesDrawable` in one ID/depth pass, one object ID
  each, and maps the winning primitive through that drawable's own `source_faces`, so a click, a
  rectangle or a lasso reaches every part while the nearest triangle still wins.
  `MappleViewer::face_drawables()` is the app-side equivalent and feeds `selection_target()`,
  `apply_color_property()` and the parameterization preview, geodesic distance, connected-component
  and planar-partition commands.
- The selection tint is the one place that stays drawable-specific: the parts number only their own
  triangles, so the mesh-wide `f:triangle_range` ranges that `buffer::update_highlight_mask()`
  follows (see the Phase 1 design notes) cannot address them. `update_part_highlight_mask()` builds
  the mask from the drawable's realized face provenance instead, and falls back to the library helper
  when the provenance does not cover the primitives. Single-drawable models are unchanged, which
  keeps the range contract `tests/viewer/capture_test.cpp` locks intact.
- The parts are live rather than import snapshots: `load_obj_materials()` records `f:material_part`
  (the index of each face's part) and `ObjMaterialMesh::tessellate_part()` rebuilds a part from the
  mesh, so `Renderer::update()` after a Process command re-tessellates the parts instead of leaving
  the triangles imported from the file — the tessellation is the library's, not a copy in the app. A
  part whose faces were deleted or moved uploads no vertices and no indices, so it draws nothing;
  when a command discards model properties (Dual does) part 0 draws the whole mesh, so no geometry is
  lost or drawn twice. File > Loading's translation is applied and recorded by `load_obj_materials()`
  itself, as the plain OBJ loader does, so the app no longer translates a model after loading.
- Validation: Mapple builds in `build` (OpenGL) and `build-vk` (Vulkan); `opengl.objmaterials`,
  `opengl.portablepick`, `opengl.portableselection`, `opengl.capture`, `opengl.drawablecontract`,
  `gui.meshpicker` and `opengl.meshpicker` pass. Headless harnesses (not kept) confirmed that a part
  follows a moved vertex, that an emptied part uploads no geometry and no provenance, that the
  missing-property fallback draws the whole mesh once, that the loader's translation moves the mesh
  and the part geometry, and that a two-part model picks each part's own face and a region spanning
  both parts returns both. `opengl.meshpicker` keeps the last case as a regression: a mesh drawn by
  two triangles drawables is clicked over each part and region-selected across both. The ImGui panels
  and interactive picking in the running app were not visually checked.

### 2026-12-08 — One resources folder per platform, and the icons join it

- The toolbar and menu PNGs are no longer packaged in an `icons/` directory of their own: each
  platform keeps them inside its single resources folder — `<output>/resources/icons` on Windows
  and Linux where fonts/colormaps/textures already live, `Contents/Resources/icons` in a macOS
  bundle, next to the fonts there. No package has a second resource folder.
- macOS: the whole resource tree moved into `Contents/Resources`, the folder the platform reserves
  for an application's files, so the bundle no longer carries both `Contents/Resources` (app icon,
  icons) and `Contents/MacOS/resources` (fonts, colormaps, textures, shaders). `Contents/MacOS`
  holds only the executable and `lib/`.
- `easy3d::resource::directory()` grew that case: it now tries both a `resources` and a
  `Resources` sub-directory in the executable's directory and in the five directories above it, so a
  bundle's `Contents/Resources` is found on any disk rather than through the case-insensitive match
  of `Contents/resources`. The search is otherwise unchanged (same locations, same order, same
  fallback), and it already covers Windows and Linux, where the resources sit next to the executable
  in a lower-case `resources`. Mapple needs no code of its own for this.
- `ImGuiLayer::icon_directories()` keeps two candidates matching those folders,
  `<executable directory>/resources/icons` and `<exe>/../Resources/icons`, documented in
  `imgui_layer.h`. The CMake build stages the PNGs without the packaging script (macOS
  `MACOSX_PACKAGE_LOCATION "Resources/icons"`, elsewhere a POST_BUILD copy into `resources/icons`)
  for build-tree runs, and `deploy/package_mapple.py` copies them into `<resources>/icons`
  unconditionally on every platform, so the script no longer has a per-platform icon branch and
  takes only `Info.plist` and `Mapple.icns` from the build.
- Validation: `package_mapple.py` byte-compiles; Mapple is configured and built here; the packager
  runs against that build into a temporary `--output`, whose `Contents/Resources` holds Mapple.icns,
  icons/ (12 PNGs), fonts/, colormaps/, shaders/ and textures/ with `Contents/MacOS` reduced to
  Mapple and lib/. A probe compiled from `resource.cpp` with an unreachable compiled-in default found
  the resources in a fake bundle on a case-sensitive APFS image (`/Volumes/E3DCase/My.app/Contents/
  Resources`), in a portable layout there (`<dir>/resources`), and in a case-insensitive bundle. The
  Linux/Windows branches were not executed on this host, and the app was not launched to see the
  icons.

### 2026-12-08 — OBJ material parts render every coloring scheme, not only their materials

- A part drawable filled its own buffers with `ObjMaterialMesh::tessellate_part()`, so its update
  function replaced `buffer::update()` entirely: the Rendering panel's color schemes — a scalar field
  such as a height field or a curvature, a color property, a changed texture — never reached an OBJ
  model with MTL materials. Each part now calls `buffer::update()` for the layout its scheme needs and
  keeps only the triangles of its own faces (`f:material_part`, matched against the model face each
  triangle records as provenance), so the parts
  still cover the mesh exactly once, keep their own face provenance for picking and selection, and a
  triangle-mesh texture keeps its seam-split vertices. `create_drawables()` sets the imported uniform
  color or texture before the first fill, so a textured part starts with its texture coordinates.
- A mesh that lost the part property (Dual discards model properties) still falls back to part 0
  drawing the whole mesh and the other parts drawing nothing.
- A part with nothing to draw (all its faces gone, or no part property outside part 0) now uploads no
  vertex, normal, color or texture-coordinate buffer, so the renderer never sees an attribute left
  over from the part's previous scheme.
- Validation: Mapple builds and links. A temporary headless probe (removed) on the viewer's OBJ
  fixture, rendered off-screen with OpenGL, found that a vertex scalar field reaches all four parts
  (the image changes, and the material image returns byte for byte when the scheme is restored), that
  each part's face provenance names only its own faces, that the parts' triangle counts add up to the
  mesh's 14 triangles, and that part 0 alone draws them once the property is removed, with no
  rendering validation errors. The Rendering panel in the running app was not clicked through.

### 2026-12-08 — Render buffer builders share four helpers

- `buffer.cpp` repeated the same four blocks in every primitive builder: the clamped range of a
  scalar field, the element buffer of a triangle mesh, the face-to-triangle numbering of a triangle
  mesh, and the unpacking of the tessellated vertices. They are now `internal::scalar_range()`,
  `internal::triangle_indices()`, `internal::number_faces_as_triangles()` and
  `internal::unpack_vertices()`, used 9, 4, 7 and 7 times, so a builder only says what its scheme
  appends. `scalar_range()` returns its two ends as a pair instead of writing them through two
  references, and `scalar_coordinate()` takes that pair, so a builder holds one value
  (`const auto range = ...`) and passes it on.
- The three long explanations that repeated in every builder now sit once, at the top of the
  `buffer` internals. A dead commented-out branch in the polyhedral uniform color builder and one
  scope that only held it are gone. `buffer.cpp` is 293 lines shorter and behaves the same.
- New test `opengl.bufferupdate`/`vulkan.bufferupdate`
  (`tests/renderer/buffer_update_test.cpp`, CPU only, no device): it reads each drawable's buffer
  snapshot and checks the layout of every scheme on a triangle mesh (uniform, per-face and
  per-vertex scalar field, per-face and per-vertex color, per-vertex and per-halfedge texture), on a
  mesh with quad faces (the tessellated layouts), on a point cloud (including deleted slots and a
  vector field), on a graph, and on a tetrahedral polyhedral mesh (border part against an empty
  interior part), plus the range clamp, the fallback when a property is missing, the clearing of
  attributes when the scheme changes, and the empty-model path. The triangle layout of the two
  locations is also compared corner by corner.
- The test found that the point and line builders did not clear the attribute their scheme leaves
  out (the surface-mesh triangle builders did), so a point cloud that switched from a scalar field
  to a color property kept its texture coordinates. All ten point and line builders now empty the
  attribute they do not fill before they write their own, the same way the triangle builders do.
  The test asserts that clearing in both directions for points and for lines. A comma in place of a
  semicolon after `d_points.reserve(...)` in the tessellated per-face scalar builder is fixed, and
  the two line texture-coordinate builders, which reserved `d_points` twice, now reserve
  `d_texcoords` with the second call.
- Validation: Mapple builds and links. A temporary headless probe (removed) rendered an OBJ with
  material parts, a quad mesh (tessellated path) and a tetrahedral mesh off-screen with OpenGL: a
  new scheme changed the image, and every scheme left positions, normals, colors and texture
  coordinates either empty or one per vertex, an element buffer or one vertex per corner, provenance
  for every triangle, and `f:triangle_range` covering exactly the triangles. The Rendering panel in
  the running app was not clicked through.

### 2026-12-09 — A new color scheme keeps the highlight when the geometry stays the same

- The highlight mask (the selection and the Rendering panel's range) numbers the rendered primitives,
  not the vertices, so it outlives a new attribute layout. A scheme change rebuilt the drawable, and
  every geometry upload cleared the mask, so the tint disappeared from a set that the new layout still
  numbered the same way.
- `Drawable::realize_buffers()` now keeps the mask across a rebuild when the rebuild leaves the same
  number of primitives, so switching the coloring scheme (per-face against per-vertex, a uniform color,
  a texture) keeps the selection, and keeps it on an OBJ drawn with material parts as well. A rebuild
  that changes the count — a topology edit, or a drawable narrowed to a part — clears the mask, as
  before. The geometry setters still clear it, so an upload outside a rebuild never leaves a mask sized
  for other geometry. `buffer.h` and `drawable.h` state the new rule.
- Mapple needs no code of its own for this: the Rendering panel already calls `drawable->update()`.
- Validation: `easy3d_buffer_update_test` builds and `opengl.bufferupdate` passes, including three new
  cases: a scheme switch on the same triangles keeps the mask and its strengths, the same switch on an
  OBJ material part keeps it (that drawable narrows to its own triangles, from an indexed layout to one
  vertex per face corner), and a third triangle clears it. The Rendering panel in the running app was
  not clicked through.

### 2026-12-09 — Style edits stop rebuilding the geometry

- The Rendering panel rebuilt a drawable's buffers for every style edit, although a texture edit changes
  none of them: the positions, normals, colors and texture coordinates are the same, only the image they
  sample differs. The texture controls (image, discrete, stripes, repeat, fraction) and the colormap and
  stripe edits of a scalar field no longer call `Drawable::update()`; they set the state and redraw.
  `MappleViewer::apply_scalar_style()` now sets the state only, and its callers rebuild when the buffers
  really change.
- Edits that still rebuild: a new color scheme (it fixes the vertex layout), the clamp range of a scalar
  field (the texcoords come from the clamped range), and the styles copied onto another model by "Apply to
  all". Selecting the scheme that is already in use now does nothing instead of rebuilding it.
- The new texture reaches the renderer without a rebuild: `DrawableRenderer` reads `drawable->texture()`
  for every draw command and caches the image by its pixel data, and the repeats are applied to the
  texture coordinates in the command.
- Validation: Mapple builds and links. The panel was not clicked through, so the missing rebuilds were
  not watched in the running app.

### 2026-12-09 — The element buffer is filled and cleared through one setter

- `Drawable::disable_element_buffer()` is gone: an empty index list does the same work (clear the indices and
  the provenance, drop the index count and the highlight mask, advance the revision), so
  `update_element_buffer({})` replaces it. Every buffer now has the same shape — `update_vertex_buffer()`,
  `update_normal_buffer()`, `update_color_buffer()`, `update_texcoord_buffer()` and `update_element_buffer()`
  take the new data, and an empty list clears the buffer.
- The `update_element_buffer(const std::vector<std::vector<unsigned int>>&)` overload is gone as well: with it,
  `update_element_buffer({})` is ambiguous between the two list types. Its only C++ caller,
  `tests/viewer/texture_test.cpp`, passes one flat list now, and the Python binding and
  `tests/python/rendering.py` follow.
- Validation: the whole build passes, and the seven tests that use the API pass (`opengl.devicecontract`,
  `opengl.drawablecontract`, `opengl.bufferupdate`, `opengl.cameraguides`, `opengl.objmaterials`,
  `opengl.texture`, `opengl.portableselection`). The library behaviour is unchanged: both spellings cleared
  the same state and advanced the revision once. `tests/viewer/screen_lines_test.cpp` is built only with the
  Vulkan backend, which this build has off, and the Python bindings and `tests/python/rendering.py` were
  edited but not built or run here.
- Validation (later): the Vulkan tree builds and runs `vulkan.screenlines`, and the Python module built
  with `PyEasy3D.so` imports in `/opt/homebrew/bin/python3` (3.15) and clears the index list with
  `update_element_buffer([])`. The same module does not load in Apple's `/usr/bin/python3` (3.9.6), which
  is a different Python version, not a build error.

### 2026-12-09 — The material part property name comes from a function

- The Windows CI link step failed with `LNK2019` on `easy3d::material_part_property`: the global
  `const std::string` was referenced by `buffer_update_test`, but a Windows DLL cannot export a global data
  symbol that a client links against (`CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS` covers functions, not data
  imports). The name is now returned by a header-inline function, `material_part_property()`, so each
  client gets it without a data import. The property name itself, `f:material_part`, is unchanged, and the
  library, `tessellate_part()` and the test call the function.
- Validation: the release build compiles `obj_materials.cpp`, `easy3d_buffer_update_test` and `PyEasy3D`, and
  `opengl.bufferupdate` and `opengl.objmaterials` pass. The Windows link itself was not run here.

### 2026-12-09 — A background command shows its progress in the status bar

- The modal progress window of a processing command is gone. Its place is the status bar, as in PolyFit:
  the left side shows the command's title, its elapsed time and how to cancel it ("Esc cancels", "canceling..."
  or "this command cannot be interrupted"), and the right end shows a progress bar with its percentage. An
  algorithm without a progress callback still sweeps the bar under "Working..." instead of showing a frozen
  number.
- The dark overlay and the Cancel button are gone with the window. `Esc` still cancels a cancelable command
  (`key_press_event()` handles it while `process_op_` is not `NONE`), and the status bar says so. The model
  and selection counts stay out while the command runs, because the worker is changing the model they read.
- `MappleViewer::draw_process_progress()` and its declaration are removed. The recording progress window is
  unchanged: it has its own timing and stop control.
- `MappleViewer::notify()` wakes the loop when the percentage changes: it posts an empty event through
  `update()` (as PolyFit's `progress_changed()` pumps a frame), so a job that reports progress repaints at once
  and not only at the next idle tick of the event wait. The store itself never woke the wait. `update()` is one
  of the few GLFW calls that a thread other than the main one may make.
- Validation: Mapple builds, and the bar was watched in the running app on macOS (OpenGL/Metal). During a
  background Ambient Occlusion bake the status bar showed "Compute Ambient Occlusion <n> s  this command cannot
  be interrupted" with the sweeping "Working..." bar, and the elapsed time advanced from 10 s to 27 s over two
  captures three seconds apart, so the loop keeps drawing frames while the worker runs. Ambient Occlusion has no
  progress callback, so the percentage label itself was not seen in the running app.

### 2026-12-09 — Paths keep one separator style

- `%APPDATA%` comes from `SHGetFolderPathA()` with backslashes, while Mapple joined path pieces with a
  literal `/`: a log line read `C:\Users\...\AppData\Roaming/Mapple/rendering.json`. The library now has
  `file_system::append_path(dir, entry)`, the counterpart of `join_path()` that inserts
  `native_path_separator()` and rewrites the separators inside `entry`, so a path keeps one style
  throughout. An empty directory gives the entry unchanged and a trailing separator in the directory is
  reused, as with `join_path()`.
- `applications/Mapple` uses it everywhere it appended `"/"`: the settings and rendering settings paths
  (`settings.cpp`), the icon directories and icon file names (`imgui_layer.cpp`), the default open and save
  directories and the view-state default name (`ui/menu.cpp`), the colormap and texture directories plus
  the split-part and renamed-model paths (`ui/panels.cpp`), the text font file (`ui/process.cpp`) and the
  rainbow colormap image (`ui/properties.cpp`).
- Validation: the release Vulkan tree builds, `tests/util/file_system_test.cpp` covers the new function and
  `util.file_system` passes, and a Mapple run logs all four settings lines with backslashes only and still
  draws the toolbar icons and the colormaps, which are loaded from the joined paths.

### 2026-12-09 — Two GPUs, two backends, two cards

- The two backends can run on different GPUs of the same machine. On the development Windows machine (an
  RTX 3090 and an RTX 2080 Ti, 1920x1080 at 60 Hz on the 2080 Ti) the OpenGL build reported
  `NVIDIA GeForce RTX 3090` and the Vulkan build `NVIDIA GeForce RTX 2080 Ti`, so frame rates from the two
  backends are not a like-for-like comparison on such a machine.
- Vulkan enumerates every device, scores it (discrete GPU 3, integrated 2, other 1, times two, plus one when
  the graphics queue also does compute) and keeps the first device with the best score. Two discrete cards tie,
  so the order the driver lists them decides, and the chosen card only has to support the window, not drive
  the display. `DeviceOptions::device_name` is the only way to pin the card; Mapple does not set it.
- OpenGL has no device selection (`create_device()` rejects a non-empty `device_name`) and takes the adapter
  that Windows, the driver or the display server assigns to the application. On Windows the card is chosen per
  executable in Settings > System > Display > Graphics, or in the NVIDIA Control Panel's "OpenGL rendering GPU".
- Rendering on the card that does not drive the display copies every frame across the bus, so pinning the
  OpenGL build to the display card is the fast choice when both backends are measured.
- The comments that state this sit in `easy3d/viewer/viewer.h` (`DeviceOptions::device_name`),
  `easy3d/renderer/render_device.h`, the Vulkan scoring loop in `backends/vulkan/render_device.cpp` and the
  OpenGL factory in `backends/opengl/render_device.cpp`. `README.md` and `changes/backend-parity.md` state the
  user-facing side.

### 2026-12-09 — A mesh command removes the drawables it emptied

- `MappleViewer::finalize_process()` now calls `Renderer::remove_empty_triangles_drawables()` before
  `Renderer::update()`. An OBJ is drawn by one triangles drawable per material part, and a command that rebuilds
  the mesh (e.g. `surface polygonize`) discards the face property that records the part of each face: part 0 then
  draws the whole mesh and the other parts draw nothing. Those empty drawables are removed, and the log reports
  how many. The drawable that is left takes the name `faces` and the color `setting::surface_mesh_faces_color`,
  so it shows the same entry and the standard face color as a mesh that was not loaded with materials; without
  that, the color of the first material covered the whole surface. Verified on `resources/data/house/house.obj`:
  14 drawables before polygonization, 1 after, named `faces`, with the whole surface in it and the standard
  color 1.0, 0.8, 0.4 instead of the material gray 0.51.
- A single-part OBJ shows the standard name `faces` in the drawables panel from the start: `MappleViewer::add_model()`
  gets it from `ObjMaterialMesh::create_drawables()`, which is where the rename happens (`changes/vulkan.md`).

### 2026-12-10 The packages say which machines they start on, and reach older ones

Why: the CI artifacts were built for the newest machine the runners offer. The Linux package came
from ubuntu-24.04, so it needed glibc 2.39 and refused on 22.04, Debian 12 and RHEL 9. The Windows
package imported the C/C++ runtime from the machine, so a target machine without the Visual C++
Redistributable did not start. The macOS app declared macOS 13 in its Info.plist while the Homebrew
bottles bundled into it were poured from bottles that were built for a newer macOS, and the number
nobody printed was the one dyld enforces.

Code:

- `.github/workflows/tests.yml` builds the two Linux jobs on `ubuntu-22.04` (glibc 2.35 instead of
  2.39), so the portable directory runs on Ubuntu 22.04+, Debian 12+, RHEL 9+ and the systems derived
  from them. The workflow carries the reason and the 2027-04-17 retirement date of that runner.
- `applications/Mapple/deploy/package_mapple.py` copies the Microsoft C/C++ runtime
  (`msvcp140*.dll`, `vcruntime140*.dll`, `concrt140.dll`) next to `Mapple.exe`, taking it from
  `%SystemRoot%\System32` when the build and conda directories do not carry it; a missing one is
  reported as a warning that names the Redistributable. Only the runtime DLLs that an import table
  actually names are copied, so a build that needs none of them gets no warning. App-local
  deployment of these files is what the Microsoft licence allows.
- The same script prints the oldest OS the package starts on: on macOS the highest minimum version
  of any Mach-O file in the bundle (the app and every bundled library, universal slices included),
  compared with the `LSMinimumSystemVersion` of the copied Info.plist; on Linux the newest
  `GLIBC_x.y` symbol version the executable or a bundled library asks for. macOS warns when the two
  numbers differ, so the next runner image or bottle update cannot silently raise the floor again.
- `CMakeLists.txt` no longer forces `CMAKE_OSX_DEPLOYMENT_TARGET` into the cache, so
  `-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0` is honoured by a build whose libraries are old enough. The
  default stays 13.0.
- `create_dmg()` tries `hdiutil create` up to five times, with a growing pause (2, 4, 6, 8 s) and the
  partial image removed before each attempt. The hosted macOS job stopped the first run with
  `hdiutil: create failed - Resource busy`: hdiutil mounts a temporary volume to copy the folder into
  the image, and Spotlight (`mds`) reads that volume at the same moment, which is the documented race
  on hosted runners. It is not a bad input, so the same command is tried again; the last error is
  still raised when every attempt fails. A volume of the same name that is still mounted is detached
  first, because it would keep every attempt busy, and a missing `hdiutil` ends in the same clean
  error instead of a traceback.

Checked: `python3 -m py_compile` on the packaging script; the script packaged the local Vulkan
build into a `.app` and reported the macOS floor it measured, which is the local Homebrew `ffmpeg`
bottle (`26.0`) and not the 13.0 the plist declares, so the new warning fires; `actionlint` accepts
the workflow; a fresh configure honours `-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0`. Not checked: no CI
run was started, so the Ubuntu 22.04 jobs, the Windows runtime DLLs and the glibc line are
unexercised here. The first hosted run on the new platform then stopped the `VULKAN (ubuntu-22.04)`
job on the Vulkan headers 1.3.204 that the distribution ships, which lack the names of the
`VK_KHR_portability_enumeration` extension; that build fix is in the 2026-12-10 entry of
`changes/vulkan.md`. The same run's macOS job built and bundled the app, reported the floor as
macOS 15.0 (`libSvtAv1Enc.4.dylib`, an ffmpeg dependency) and then stopped in `hdiutil`: that is
what the retry above answers. Locally the packager built the `.app` and a 24.5 MiB `.dmg`, and
`hdiutil verify` accepted it, but the retry path itself (a busy volume) did not occur on this
machine, so it was exercised with a stubbed `run()`: two busy answers give three attempts and a
created image, a run that never succeeds stops after five with its last error as a clean message, and
a missing `hdiutil` ends in the same clean message instead of a traceback. The detach of a stale
volume is the one branch left unrun, because no volume of that name was mounted here.

### 2026-12-09 Apply to all stays within one model type and rebuilds the targets

Why: `apply_style_to_all_models()` copied a drawable's state onto every same-named drawable of every other
model, whatever its type, and it never rebuilt the target's buffers. `Drawable::update()` is what turns a
coloring scheme into buffers (see `buffer::update()`), so each target kept drawing the colors of its old scheme
and the button looked dead. A point cloud's `vertices` also took the style of a surface mesh's `vertices`.

Code:

- `MappleViewer::apply_style_to_all_models()` skips a model whose type differs from the active model's
  (`typeid`), so a surface mesh styles surface meshes only, never a point cloud or a polygonal mesh.
- `MappleViewer::propagate_drawable_style()` pairs drawables by name inside one drawable kind, copies the state
  (visibility and selection included) and the kind's extras (point size and impostor, line width and impostor,
  smooth shading and opacity), and calls `to->update()` after the copy. The scalar colormap record is still
  applied before that update. Visibility and selection used to stay with the target model; they now travel with
  the state, as the user asked.

Checked: Mapple builds. The panel was not driven, so the copied style was not seen on screen.

### 2026-12-12 — A split face keeps its properties, and triangles stay inside a concave face

Why: `Process > Surface Mesh > Triangulate` showed only part of the faces of a polygonal OBJ
(`Fig4g_cpp_polygonalized.obj`: 100 vertices, 59 faces, 47 of them quads). Mapple draws an OBJ with one
triangles drawable per material part, and the face property `f:material_part` tells each drawable which
faces are its own. `SurfaceMeshTriangulation` splits a face by calling `SurfaceMesh::insert_edge()`, and
the new face took the default value of that property (`-1`), so it belonged to no part and no drawable
drew it: 137 of the 196 triangles were invisible. The same held for every other face property, a color or
a segmentation for example. The second problem was the choice of diagonals: the dynamic program looked at
every pair of vertices of a face, so for a concave face it could pick a diagonal that leaves the face. Both
objectives can prefer such a diagonal — `MIN_AREA` when it makes the triangles small, `MAX_ANGLE` when it
makes them well shaped. With `MAX_ANGLE` on the same model, 20 of the triangles lay outside the face they
came from, and 3 faces found no split at all (193 faces instead of 196).

Code:

- `SurfaceMesh::insert_edge()` copies the face properties of the face it splits to the new face: the new
  face is a part of the old one, so it starts with the same color, material part or segmentation.
- `SurfaceMesh::triangulate(Face)` does the same for every triangle it cuts off. Ear clipping and the
  triangle fan it falls back to share one helper, so one copy covers both.
- `SurfaceMeshTriangulation::compute_valid_diagonals()` marks, once per face, which pairs of polygon
  vertices give a diagonal inside the face: the segment must cross no edge of the polygon and its midpoint
  must be inside it (`geom::point_in_polygon`). Edges of the polygon are always valid, and a face without a
  plane (degenerate geometry) keeps the old behaviour. The face is centered and projected by dropping the
  axis it is most perpendicular to, so a mesh far from the origin keeps its precision.
- `SurfaceMeshTriangulation::compute_weight()` returns the largest weight for a triangle that uses an
  invalid diagonal, so the dynamic program considers only diagonals inside the face. The rule applies to
  both `MIN_AREA` and `MAX_ANGLE`. When no split is left the face is not touched and the existing warning
  is printed, as before.
- `MIN_AREA` results can change for concave faces, because it could also choose a diagonal outside the
  face. Convex faces keep their result: every pair of their vertices is inside them. Mapple still calls
  `MIN_AREA` in `ui/process.cpp`.

Checked: `easy3d_core`, `easy3d_algo` and `Mapple` build (OpenGL release tree). A temporary program
loaded the model above and counted the triangles that lie outside the face they came from, in the plane of
that face: with `MAX_ANGLE` 20 triangles outside before the rule and 0 after, and 193 faces before against
196 after, because 3 faces had found no split; with `MIN_AREA` 0 outside and 196 faces before and after. The
new regression tests in `tests/core/surface_mesh_test.cpp` (a face property survives `insert_edge()` and
`triangulate(Face)`) and in `tests/algo/surface_mesh_algorithms_test.cpp` (L-shaped, U-shaped and star
faces, both objectives, every triangle centre inside the source polygon, every triangle keeps `f:part`)
pass. Each test was also run with its fix disabled: it fails with "insert_edge lost a face property",
"triangulate lost a face property" and "a triangle of a concave face lies outside the face". Not checked:
the Mapple window itself was not driven, so the fixed view was not seen on screen.

### 2026-12-15 — Alt manipulates the clipping plane or the model, never both

Why: with the clipping plane enabled, `Alt` + drag could also manipulate the model instead of
only the plane.

Code:

- `MappleViewer::mouse_press_event()` starts model manipulation only while the clipping plane is
  disabled and not in Camera Path editing mode; the plane keeps its `Alt` drag from `Viewer`.
- `MappleViewer::mouse_drag_event()` ends a model manipulation gesture if the clipping plane
  becomes enabled or Camera Path editing mode starts while the button is held, then falls
  through to `Viewer::mouse_drag_event()`, which moves the plane.
- `MappleViewer::append_manipulator_frame()` draws the bounding box of every visible model
  whose transform is not the identity, not only the current model's, so several manipulated
  models show their boxes at once. The box only marks a pending manipulation transform, so
  Alt, the clipping plane and Camera Path editing do not change its visibility.
- The Clipping Plane tooltip in the Rendering panel says that `Alt` does not manipulate the
  model while the plane is enabled.

Checked: `Mapple` builds (Vulkan release tree). The gesture was not driven in the window, so the
plane-only drag and the box visibility were not seen on screen.

### 2026-12-15 — Highlight range counts faces on a surface mesh

Why: the Rendering panel's `Highlight range` sent its From/To indices straight to the
drawable's rendered triangles. On a polygonal mesh, range `0 - 13` therefore tinted the
first 14 triangles, which were all triangles of face 0 in `gemstone_blocks.obj` (a 16-gon),
not faces 0 to 13.

Code:

- The panel now maps a range to faces for a surface mesh's face drawable, using each
  triangle's face provenance (`source_faces`, which also serves OBJ material parts), so
  every polygon in the range lights up whole. Other drawables keep the rendered points or
  lines range. The tooltip and the `HighlightRange` comment say so.

Checked: `Mapple` builds (Vulkan release tree). The panel was not driven in the window, so
faces 0 to 13 were not seen highlighted.

### 2026-12-15 — OBJ faces with duplicate vertices are skipped, not fatal

Why: loading `glbscene_All_camTrue_meshTrue_blackFalse_whiteFalse.obj` failed with `face has
duplicate vertices` and `invalid OBJ (face rejected by mesh builder)`. One bad face stopped the
whole file from loading.

Code:

- `load_obj_materials()` checks each face for repeated vertices and skips it with a warning
  (`face skipped: duplicate vertices`), so `SurfaceMeshBuilder` never sees it and does not log an
  error. A face with fewer than three vertices is skipped the same way.
- A face still rejected by the mesh builder (`add_face()` fails) is skipped with a warning
  (`face skipped: rejected by the mesh builder`) instead of throwing. File-level errors (invalid
  indices, non-finite data, unreadable or empty files) still throw as before.

Checked: `Mapple` builds (Vulkan release tree). The named file was not loaded in the window, so
the warning and the loaded model were not seen on screen.

### 2026-12-16 — Polygon tessellation keeps vertex attributes finite

Why: loading `smoothed_bunny.obj` (10632 vertices, 10630 quad faces, no normals) failed with
`Viewer failed: non-finite vertex normal`. The mesh and its computed normals were finite; the
NaN came from `Tessellator::combineCallback()`, which read the blend weights as `float` although
the GLU tessellator passes `double`, so new intersection vertices blended attributes with
garbage weights (two split vertices got NaN normals).

Code:

- `Tessellator::combineCallback()` now takes `const double weight[4]`, matching the GLU
  callback. It also blends only finite positive weights and falls back to a contributing
  vertex's data when no valid weight remains or the blend is not finite, so a generated
  intersection vertex always gets finite attributes.

Checked: `easy3d_algo` and `Mapple` build (Vulkan release tree). A probe loading the OBJ
through `load_obj_materials()` now reports 0 non-finite normals in the tessellated part
(before the fix: 2). The model was not opened in the Mapple window.
