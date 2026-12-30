# Migrating to Easy3D 3.0 preview

This guide covers the current **3.0 preview**, not the 2.8 compatibility archive.
See the [3.0 preview release notes](20261129_release_3.0.0.md) for a downstream-facing summary.
Native public handles and the legacy effect facades have already been deleted;
there is no source-compatibility layer that restores them. The historical policy
and removal gates remain in
[unification §8.7–8.8](Vulkan-OpenGL-unification.md#87-migration-and-deprecation-policy).
For current test coverage and limitations, see the
[backend parity matrix](backend-parity.md).

## Start with the portable API

Choose the backend at configure time (`Easy3D_ENABLE_VULKAN=ON` or `OFF`), not
in application code. Use `easy3d::Viewer`, `OffScreen`, `GridViewer`,
`graphics::RenderDevice`, `graphics::DrawCommand`, and `RenderSettings`. Their
public signatures do not require backend selection macros. `viewer.h` uses one
opaque `Impl`, so `Viewer` has the same public class layout in either backend.
Optional native Vulkan surface interop is the documented exception. Installed
packages no longer ship the private GLEW header; ordinary clients do not include
backend graphics headers. Subclasses
use the common protected extension points such as `draw_commands()` and
`callback_event_resize()`; backend-specific protected members are now private
implementation details and are not a portable subclass contract.

```cpp
#include <easy3d/viewer/offscreen.h>
#include <easy3d/renderer/render_settings.h>

easy3d::OffScreen canvas(800, 600);
auto model = canvas.add_model("bunny.ply"); // non-owning observer; host owns it
canvas.fit_screen();

easy3d::RenderSettings settings;
settings.transparency.enabled = true;
settings.transparency.method = easy3d::graphics::TransparencyMethod::sorted;
canvas.set_render_settings(settings);

auto frame = canvas.capture(1); // sample count, full readback
canvas.render("result.png");
```

Keep models/drawables alive with `std::shared_ptr` when retaining them beyond a
host operation. `add_model(std::shared_ptr<Model>, ...)` and
`add_drawable(std::shared_ptr<Drawable>)` retain shared ownership but still
return raw, non-owning observer pointers. `delete_model()`/`delete_drawable()`
remove host membership; they do not invalidate an independently retained
`shared_ptr`. `device()` returns a borrowed reference valid only while the host
lives. `DrawableRenderer` owns CPU caches only, not scene objects or devices.

Owning factories now express ownership in their return type:
`SurfaceMeshIO::load`, `PolyMeshIO::load`, `GraphIO::load`,
`PointCloudIO::load`, and `PointCloudIO_ptx::load_next` return
`std::shared_ptr` and null on failure. Texture creation and every
`TextureManager::request` overload return `std::shared_ptr<Texture>`.
Surface sampling, Poisson reconstruction/trimming, tetrahedralization,
component-to-mesh conversion, text-mesh generation, and the owning extrusion
overload also return `std::shared_ptr`; destination-taking overloads still
borrow their output object. `BasePropertyArray::clone()` and `empty_clone()`
return `std::unique_ptr`. Format-specific loaders still fill a
caller-provided destination and return `bool`; their destination and const save
arguments are borrowed raw pointers. `ImageIO` continues to use owning pixel
vectors. Host/model/drawable getters and `Drawable::model()` remain borrowed raw
observers and must not be used to extend or transfer ownership.
`TextureManager::release()` and `terminate()` release only manager references;
an independently retained texture handle keeps the texture alive.
`PointCloudIO_ptx` is non-copyable and non-assignable because it owns its input
stream.

## Exact C++ replacements

All removals in this table have happened in the preview. “No wrapper” means no
old declaration, forwarding header, or Python callable is retained.

| 2.8 or older API | 3.0 preview replacement | Compatibility status |
|---|---|---|
| `Viewer(title, WindowOptions, VulkanOptions/OpenGLOptions)` | `Viewer(title, WindowOptions, easy3d::DeviceOptions)` | Old type names, overloads, and `DeviceOptionsTag` removed; parameter order/defaults retained. |
| `OffScreen(width, height, VulkanOptions/OpenGLOptions)` | `OffScreen(width, height, easy3d::DeviceOptions)` | No separate wrapper. |
| `MultiViewer(rows, cols, title, WindowOptions, VulkanOptions/OpenGLOptions)` | `GridViewer(rows, cols, title, WindowOptions, easy3d::DeviceOptions)` | Old name, header, and alias removed; use `GridViewer` (see [Renamed](#renamed)). |
| Positional `RenderDevice::render(w, h, commands, background, samples, transparency, peel_layers, readback)` | `render(w, h, commands, graphics::RenderOptions)` | Positional overload removed; options overload is the primary virtual. |
| `RenderDevice::present(...)` | Host presentation through `Viewer`/`GridViewer`; headless code uses `render()` | Public method removed; presentation is private. |
| `graphics::DeviceOptions` | `graphics::RenderDeviceOptions` | Low-level type renamed; the host `easy3d::DeviceOptions` type is unchanged. |
| `RenderDevice::supported_sample_counts(PointStyle)` / `supported_sample_counts(LineStyle)` | `RenderDevice::supported_sample_counts()` | Style argument removed; every point and line style reports the same sample-count mask. |
| `create_opengl_device()` / `create_vulkan_device(...)` | `graphics::create_device(graphics::RenderDeviceOptions)` | Old factories removed. |
| Public `OpenGLDevice` | `graphics::RenderDevice` from `create_device()` | Class and installed header removed. |
| `graphics::VulkanSurface`, `create_vulkan_window_device(...)` | `graphics::backends::vulkan::VulkanSurface` and factory in [surface.h](../easy3d/renderer/backends/vulkan/surface.h) | Old facade removed; explicit advanced interop remains, requires native Vulkan headers, and the caller owns the window. |
| `Drawable::draw(camera)`, `gl_draw()` | Add the drawable to a host, override host `draw_commands()`, or call `graphics::DrawableRenderer::command(drawable, id, camera, planes, selected)` | Native draw methods removed; no native fallback for an unsupported custom command. |
| `Drawable::vao()`, `vertex_buffer()`, `color_buffer()`, `normal_buffer()`, `texcoord_buffer()`, `element_buffer()` | `Drawable::buffer_data() const`, `cpu_buffers()`, and existing `update_*_buffer()` methods | Native handles removed. `buffer_data()` realizes pending updates lazily and returns the authoritative CPU snapshot. |
| Non-const `Drawable::buffer_data()` | `const BufferData& buffer_data() const` | Const accessor retained. |
| `Texture::id()`, `bind()`, `release()` | CPU `Texture::pixels()`/`width()`/`height()`; `graphics::Image` plus `DrawCommand::texture` | Public `Texture` is CPU-only; native IDs and upload/destroy methods removed. |
| `State::set_ao_texture(id)` and application-owned AO framebuffer handoff | `RenderSettings::ambient_occlusion` through `set_render_settings()` | No equivalent native AO-texture injection API. |
| `Shadow`, `SoftShadow`, `AmbientOcclusion`, `EyeDomeLighting`, `AverageColorBlending`, `DualDepthPeeling`, `PerPixelLinkedListsOIT` and their `draw()`/`generate()` methods | `RenderSettings` plus `graphics::DrawCommand` effect factories in [shape.h](../easy3d/renderer/shape.h) | All public effect facades removed; no wrapper. |
| `Viewer::window()` / `ViewerBase::window()` | `set_title()`, `set_position()`, `resize()`, and other portable window methods | Public native-window accessor removed; native integration is not a normal host API. |
| Raw-pointer ownership-transfer `add_model(Model*, ...)` / `add_drawable(Drawable*)` | `std::shared_ptr` overloads | Raw-pointer overloads removed; return types remain raw observers. |
| Owning raw returns from model I/O factories and `PointCloudIO_ptx::load_next()` | `std::shared_ptr<SurfaceMesh>`, `std::shared_ptr<PolyMesh>`, `std::shared_ptr<Graph>`, `std::shared_ptr<PointCloud>` | Old raw return signatures removed; null failure semantics retained. |
| Owning raw returns from `Texture::create` and `TextureManager::request*()` | `std::shared_ptr<Texture>` | Cache release no longer destroys independently retained textures. |
| Owning raw returns from sampling, reconstruction/trimming, tetrahedralization, component conversion, text generation, and owning extrusion | Corresponding `std::shared_ptr` result | Destination-taking overloads remain borrowed raw-pointer APIs. |
| Raw owning returns from `BasePropertyArray::clone()` / `empty_clone()` | `std::unique_ptr<BasePropertyArray>` | Old raw return signatures removed; property containers remain sole owners. |
| Public `FramebufferObject`, `ShaderProgram`, `ShaderManager`, `VertexArrayObject`, `OpenGLTimer` | Private backend targets/shaders/layouts; `RenderDevice` diagnostics | Public classes and forwarding headers removed. |
| `opengl::read_color`, `read_depth`, `_ms` variants, `snapshot_color`, `snapshot_depth` | `RenderDevice::render()`, `FrameImage`, `sample_pixel()`, `sample_ids()` | Native readback helpers removed. |
| `opengl::OverlayRenderer` | `Viewer::set_overlays(std::vector<graphics::DrawCommand>, bool foreground)` | Public class removed; OpenGL overlay implementation is private. |
| `opengl::shape` immediate-mode helpers | `graphics::shape::draw_triangles()`, `draw_quad_filled()`, `draw_quad_wire()`, `draw_quad_textured()`, `draw_lines_2d()`, `draw_lines_3d()`, `draw_box_wire()`, and depth/effect factories | Public immediate-mode helpers removed. |

### Renamed

The multi-view host was always a rows-by-columns grid, so it is now named for
that layout. Constructor signatures, cell semantics and every other public
member are unchanged; only the name and its default window title
(`"Easy3D GridViewer"`) differ.

| Old name | Replacement | Compatibility status |
|---|---|---|
| `easy3d::MultiViewer` (`easy3d/viewer/multi_viewer.h`) | `easy3d::GridViewer` (`easy3d/viewer/grid_viewer.h`) | Old header, deprecated alias, and Python alias removed; update includes and names to `GridViewer`. |
| `easy3d.MultiViewer` | `easy3d.GridViewer` | Alias removed; update imports and names to `GridViewer`. |

The tutorial that demonstrates the layout follows the class name. It was
`Tutorial_205_MultiView` before the 2.7 renumbering, became
`Tutorial_203_MultiView`, and is now `tutorials/Tutorial_203_GridView`: the
scene is unchanged, while the directory, the example target and binary, the
window title (`EXAMPLE_TITLE`) and the generated smoke-test target
(`Tutorial_203_GridView_test`) all carry the new name. The CTest entry keeps its
number-based name (`opengl.tutorial203` or `vulkan.tutorial203`). No forwarding
directory is kept, so a stale tutorial path in a build script must be updated.

| Old name | Replacement | Compatibility status |
|---|---|---|
| `tutorials/Tutorial_203_MultiView` (formerly `Tutorial_205_MultiView`) | `tutorials/Tutorial_203_GridView` | Directory and example target renamed; no forwarding directory is retained. |

The earlier names still appear in the historical records — the
[2.7.0 release notes](20261123_release_2.7.0.md), `ToDo-history.md` and
`vulkan.md` — which describe the state of those releases and are not rewritten.

### Low-level rendering

Construct immutable CPU geometry once and submit commands through the same
interface on both backends:

```cpp
using namespace easy3d;
using namespace easy3d::graphics;

std::vector<Vertex> vertices(3);
vertices[0].position = vec3(-0.8f, -0.8f, 0);
vertices[1].position = vec3( 0.8f, -0.8f, 0);
vertices[2].position = vec3( 0.0f,  0.8f, 0);
auto geometry = std::make_shared<const Geometry>(
    vertices, std::vector<std::uint32_t>{0, 1, 2}, Topology::triangles);

DrawCommand command;
command.geometry = geometry;
command.color = vec4(0.2f, 0.7f, 1.0f, 1.0f);
command.object_id = 7;
RenderOptions options;
options.samples = 4;
easy3d::OffScreen context(512, 512); // supplies a current context on OpenGL
auto device = graphics::create_device();
auto frame = device->render(512, 512, {command}, options);
```

Matrices use Easy3D/OpenGL conventions (Y up, clip depth `[-w,w]`). Command
viewports and image rows are top-left based. The adapter performs backend
coordinate conversion; clients must not add a second conversion.

## Exact Python replacements

The Python surface exposes the portable hosts, model/drawable state and geometry
updates, `RenderSettings`, low-level graphics value/resource types,
`RenderDevice`, picking/selection, overlays, clipping, and `FrameImage` capture.
Native drawable buffers, textures, VAOs, framebuffers, draw methods, and effect
facades are not exposed.

Host constructor options use `easy3d.DeviceOptions`. Low-level device options
use `easy3d.RenderDeviceOptions`, matching the two C++ type names, and
`graphics::create_device()` is bound as
`easy3d.create_graphics_device()`. OpenGL low-level creation requires a current
context; create an `OffScreen` host first, as in the example below.

Owning Python factories return shared model handles or exclusive property-array
objects. Host collection getters return shared handles, while `current_model()`,
renderers, drawables, and manipulators are borrowed observers. Retaining a
`shared_ptr` in C++ or keeping the corresponding Python model object alive keeps
it valid after `delete_model()` or `delete_drawable()` removes it from its host.

| Old Python API | 3.0 preview replacement | Status |
|---|---|---|
| Raw drawable buffer/handle getters; `draw(camera)`, `gl_draw()`, `vao()` | `drawable.buffer_data()` and host rendering; `num_vertices()`, `num_indices()`, `set_source_faces()` | Bound. Native draw/handle bindings are deleted. |
| `State.set_ao_texture(id)` | `RenderSettings` plus `host.set_render_settings(settings)` | Bound, including shadow, AO, EDL, transparency, and clipping settings. |
| Native texture IDs/operations (if supplied by downstream bindings) | CPU texture loading through `drawable.set_texture(file)`; `easy3d.Image` for advanced use | File-based `State::set_texture()`, `Image`, `Sampler`, and command textures are bound; native handles are not. |
| Missing common host operations | `run_frames`, `show`, `hide`, `device`, clipping, overlays, render settings, capture, `delete_model`, `delete_drawable` | Bound for the portable hosts. |
| Missing `OffScreen.capture()` / `FrameImage` | `frame.rgba`, `frame.depth`, `frame.ids` | Bound as read-only NumPy copies independent of the host and `FrameImage`. |
| Flattened constructor keywords | Keep existing Python keywords (`width=`, `height=`, `samples=`, `visible=`), with optional `options=` | Positional/keyword constructor compatibility is retained; `WindowOptions` is intentionally not a Python constructor type. |
| `update_highlight_mask(strengths, dynamic)` | `update_highlight_mask(strengths)` | Stale two-argument form is deleted; strengths are one value per rendered primitive in `[0,1]`, or an empty list to clear. |
| `easy3d.GraphicsDeviceOptions` | `easy3d.RenderDeviceOptions` | Renamed; host `easy3d.DeviceOptions` is unchanged. |

`FrameImage.rgba` has shape `(h,w,4)` and dtype `uint8`; `depth` has shape
`(h,w)` and dtype `float32`; `ids` has shape `(h,w,2)` and dtype `uint32`.
The ID channels are `(object, primitive)`. Arrays are copies and remain valid
after the host is destroyed. Color-only readback returns empty one-dimensional
`depth` and `ids` arrays. Accessing these arrays requires NumPy.

Current Python rendering example:

```python
canvas = easy3d.OffScreen(1024, 768)
model = canvas.add_model("bunny.ply")
canvas.fit_screen()
settings = easy3d.RenderSettings()
settings.transparency.enabled = True
settings.transparency.method = easy3d.TransparencyMethod.sorted
canvas.set_render_settings(settings)
canvas.render("result.png", 1, 1, 0, True)
frame = canvas.capture(samples=1)
pixels = frame.rgba  # height x width x 4, top row first
```

Low-level Python rendering uses the same command model as C++:

```python
canvas = easy3d.OffScreen(512, 512)  # current OpenGL context when needed
device = easy3d.create_graphics_device(easy3d.RenderDeviceOptions())
vertices = []
for position in ((-1, -1, 0), (1, -1, 0), (0, 1, 0)):
    vertex = easy3d.Vertex()
    vertex.position = easy3d.vec3(*position)
    vertices.append(vertex)
geometry = easy3d.Geometry(vertices, [], easy3d.Topology.triangles, [0])
command = easy3d.DrawCommand()
command.geometry = geometry
command.color = easy3d.vec4(0.2, 0.7, 1.0, 1.0)
command.object_id = 7
options = easy3d.RenderOptions()
options.background = easy3d.vec4(0, 0, 0, 1)
frame = device.render(512, 512, [command], options)
```

## Intentional behavioral differences

- **One point material model:** OpenGL and Vulkan shade point clouds with the same
  material terms. Two-sided lighting (`lighting_two_sides`, on by default for
  points via `points_drawable_two_side_lighting`) reflects both the diffuse and
  the specular term, so a surfel keeps its specular highlight on the side that
  faces away from the eye. With two-sided lighting off, an away-facing surface
  keeps only its ambient term. OpenGL previously forced the absolute diffuse
  term for surfels regardless of that flag and always computed the specular
  term one-sidedly, which made the backside of a surfel flat and without a
  highlight.
- **Capture versus presentation:** `capture()` reads submitted scene and overlay
  color commands but deliberately excludes presentation effects (shadow, AO,
  EDL, and settings-driven transparency). Live frames and file snapshots include
  supported effects. Depth/IDs describe scene geometry, not overlays.
- **Frame contents:** `FrameImage` color and IDs are top-row-first; depth is
  `[0,1]` with clear depth `1`. Background IDs are `UINT32_MAX`; a foreground
  primitive may be `UINT32_MAX` when provenance is unavailable. The NumPy `ids`
  shape `(h,w,2)` is `(object, primitive)`, not a scalar primitive ID.
- **Transparency is explicit:** setting a transparency method alone does not
  enable the presentation pass. Set `RenderSettings::transparency.enabled`.
  Sorted transparency applies `TrianglesDrawable::opacity()`; ordinary opaque
  commands do not implicitly enable transparency from alpha.
- **Effects are settings, not layers:** hosts submit one command stream. There is
  no public `EffectModule`, render-pipeline layer API, or native effect object.
  Low-level effect commands require their documented geometry/flags.
- **Eye-dome lighting ignores empty space:** the pass darkens depth
  discontinuities among surfaces only and compares depths logarithmically, so a
  sparse point cloud is no longer outlined point by point and the shading does not
  depend on the scene size or the zoom level. Darkening is capped, so neither a
  depth step nor the rim of a point sprite can shade geometry to black.
  `shape::draw_eye_dome_lighting()` therefore no longer takes the scene size,
  only the near and far planes.
- **Eye-dome lighting has settings:** `RenderSettings::eye_dome_lighting` is now an
  `EyeDomeLightingSettings`, like the shadow, ambient-occlusion and transparency
  settings, with `enabled`, `strength` and `radius`. `strength` (default 1.0) scales
  the depth response, is nonnegative, and turns the shading off at zero; `radius`
  (default 2.5) is the sampling neighborhood in framebuffer pixels and must be
  positive. Both are validated even while the effect is disabled. The parameters
  reach the pass through
  `shape::draw_eye_dome_lighting(width, height, z_near, z_far, radius = 2.5f, strength = 1.0f)`,
  whose command carries them in `color` as (near plane, far plane, radius, strength);
  both backends validate them and reject non-finite values. The fourth component no
  longer carries the empty-space depth: each backend reports the value it clears scene
  depth to (an OpenGL uniform and a Vulkan specialization constant, both fed from the
  constant that also performs the clear), so the pass and the depth buffer cannot
  drift apart. Mapple's Rendering panel
  exposes them as the Strength and Radius (pixels) sliders of the eye-dome lighting
  controls, persisted as `setting::effect_edl_strength` and
  `setting::effect_edl_radius`. Python clients use
  `render_settings.eye_dome_lighting.enabled/strength/radius`.
- **Overlays:** straight alpha; they do not write scene depth or IDs.
  Scene-depth-tested annotations need back-to-front submission when overlapping.
  Independent-depth HUD triangles use a separate depth buffer. Overlays ignore
  scene clipping.
- **Images and sizing:** `graphics::Image`/`FrameImage` use top-row-first CPU rows;
  scene texture V remains conventional bottom-left, while screen-space overlay
  UVs are top-left. Plain point/line sizes are logical drawable dimensions;
  hosts convert to framebuffer pixels. Impostor radii are world/view-space
  quantities, not pixel sizes.
- **Eager validation:** `PointsDrawable::set_point_size`, `LinesDrawable::set_line_width`,
  `LinesDrawable2D::set_line_width` and `TrianglesDrawable::set_opacity` throw
  `std::invalid_argument` for invalid values instead of failing at draw time.
- **Removed picker hooks:** `Picker::screen_to_opengl()` and the framebuffer hooks
  (`setup_framebuffer`, `fbo_`) are gone; pickers render through the `RenderDevice`.
- **Checkerboard textures:** the default checkerboard texture repeat is 1.0 (was 5.0)
  so textured models show the image once; call `set_texture_repeat()` for the old tiling.
- **Buffer preparation owns the buffers:** `buffer::update()` (and so a drawable
  realization) writes one complete set from the model and the coloring scheme and
  clears the attributes the scheme does not fill. Attributes staged with
  `Drawable::update_*_buffer()` on a model-backed drawable do not survive a
  realization, and a scheme change replaces the geometry instead of mixing layouts
  (per-face properties: one vertex per face corner, no element buffer; per-vertex
  properties and uniform color: shared vertices with an element buffer). Put
  renderable data in model properties, not in uploads.
- **Custom rendering:** unsupported custom draw commands are not silently
  redrawn with deleted native APIs. Express supported state through `Drawable`
  and `DrawCommand`; a custom host override must submit portable commands.
- **Performance and drivers:** allocation strategy, shaders, frame time, and
  driver-reported strings are not parity guarantees.

## Capability checks and fallbacks

`graphics::RenderDeviceOptions` is for low-level `create_device()`;
`easy3d::DeviceOptions` is for host constructors. They are distinct types.
Host constructors accept and ignore fields inapplicable to the configured
backend; low-level OpenGL creation instead rejects explicit Vulkan-only
validation, profiling, and physical-device selection requests and requires a
current context. Create an `OffScreen` host first, or manage the context through
an explicit native integration. Requested
validation, synchronization validation, device-name selection, or failure to
create a usable context/device is an error, not a fallback. An OpenGL host
requests exactly `easy3d::DeviceOptions::major`/`minor` and never a lower
version; the default asks for 4.3 because linked-list transparency needs it, and
`major = 3, minor = 3` targets the 3.3 baseline deliberately. A version the
driver cannot create falls back to 4.1 and then to the 3.3 floor with a one-time
warning.

| Request | Behavior |
|---|---|
| MSAA `0`/`1` in host constructors | Both normalize to one sample. Low-level `RenderOptions::samples` uses `1` for no MSAA. Per-call snapshot/capture sample requests reject `0`. |
| Unsupported valid power-of-two MSAA count | Step down to the largest supported count with a warning. Invalid counts throw. Query `supported_sample_counts()` for the authoritative mask. |
| Vulkan native large points | Used only when `largePoints` is available and `use_native_large_points` is true; otherwise expanded portable points. OpenGL reports its own capability without depending on a Vulkan feature. |
| OpenGL average-color transparency | Requires blending into 32-bit float color targets. An advertised float-blend extension or OpenGL 4.4 satisfies this directly; otherwise the device verifies the operation with a one-time execution probe, so drivers that blend floats without advertising it (e.g. Apple's GL 4.1 stack) keep average-color output. If the probe fails, warns once and falls back to sorted transparency. Vulkan implements average-color directly. |
| OpenGL linked-list transparency | Requires OpenGL 4.3, which is the default context request; an explicit lower request warns once and falls back to depth peeling. On macOS a request above 4.1 is clamped to 4.1 (the newest context the platform provides), so the feature is unsupported there; only the context-reduction warning is logged. Vulkan implements linked lists and reports dropped fragments through `oit_dropped_fragments()`. |
| `layers` / `peel_layers` | Depth-peeling layer limit (zero requests all layers, backend-capped); linked-list fragments-per-pixel capacity hint. Positive settings are validated before render-time fallback selection. |
| Point lasso selection | Same source-slot bitset result. Vulkan uses compute; OpenGL currently evaluates the CPU-backed snapshot, so throughput/upload diagnostics differ. |

`DeviceCapabilities` reports shadow, AO, EDL, transparency methods, and native
large-point availability. Hosts validate setting **values**; `RenderDevice`
validates backend support and owns fallback diagnostics. Low-level unsupported
commands/methods are rejected explicitly. There is no host-side simulation of a
low-capability device.

## Compatibility and removal gates

The [2.8 archive](Vulkan-OpenGL-unification.md#825-deprecation-archive-and-legacy-effect-overlay-presentation)
was historical: it retained deprecated symbols without compiler or Python
runtime warnings. The preview has now removed that surface. Section 8.7's
2.8/3.0 wrapper tables describe the transition, not APIs still available today.
Do not restore an old backend factory, native handle, effect facade, or
positional overload as a “compatibility” wrapper.

Before removing any **remaining** public wrapper, all original gates still
apply: documented portable replacement on both backends; relevant parity and
fallback tests; all in-tree C++/Python/tutorial/example/test callers migrated;
public-header and installed-consumer builds without backend macros/native
includes (except explicit advanced interop); published migration/release notes
naming signatures and differences; at least one complete 2.8.x release; and
coordinated removal of declarations, definitions, bindings, forwarding headers,
CMake/install entries, and test dependencies.

Current release gates are not all closed: publication of the downstream-facing
[3.0 preview release notes](20261129_release_3.0.0.md) and the 2.8.x
deprecation-release gate remain outstanding. Hosted
[run #118](https://github.com/LiangliangNan/Easy3D/actions/runs/46296004138)
passed all six backend/platform jobs on `9b6b145`. The native-interop exception is documented: optional
`graphics::backends::vulkan::VulkanSurface` requires native Vulkan headers,
while ordinary hosts and installed consumers are backend-neutral. The final
local Viewer-layout validation is recorded in
[unification §8.32](Vulkan-OpenGL-unification.md#832-backend-neutral-viewer-pimpl-and-layout);
it does not certify those release gates.
