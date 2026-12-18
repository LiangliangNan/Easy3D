# EasySplat

EasySplat is an interactive viewer for 3D Gaussian Splatting scenes in PLY format.
It is built on Easy3D and runs on Vulkan or OpenGL.

## Features

- Loads 3D Gaussian Splatting PLY files with SH degree 0 to 3.
- Handles common 3DGS PLY layouts (graphdeco, Postshot, Nerfstudio/gsplat, and
  Brush/LichtFeld style), ASCII or binary, reordered properties, and extra
  `nx`/`ny`/`nz` fields.
- Reads `opacity` (logit) and `opacity_linear` (linear).
- Supports `SplatRenderMode: mip` anti-aliased opacity compensation.
- Requires contiguous `f_rest_0..N-1` SH fields (N = 0, 9, 24, or 45) and
  reports partial or malformed SH layouts clearly.
- Loads scenes in a worker thread with progress and cancel support.
- Shows a status HUD with the file name, splat count, SH degree, load progress,
  load errors, and an FPS readout.
- Renders splats on the GPU. OpenGL 4.3 and Vulkan use GPU projection, SH
  evaluation, and radix sorting. OpenGL 4.1 uses a GPU projection and drawing
  path with CPU depth sorting. Older contexts use the CPU reference fallback.
- Includes a CPU reference renderer for tests.
- Supports scene depth compositing, near-plane culling, and the SuperSplat
  screen-size clamp for large splats.
- Fits the opaque splats when no camera view is saved.
- Saves and restores the camera view in a `.txt` file next to each scene.
- Accepts camera position, target, up vector, and field of view on the command line.

## How it works

- `SplatModel` loads and validates the PLY data. It stores positions,
  covariances, opacities, and SH coefficients in compact arrays. It also
  computes bounds from opaque splats for camera fitting.
- `splat_math` contains the CPU projection, SH evaluation, culling, sorting,
  and covariance math. It is the reference implementation.
- `SplatRenderer` builds the draw commands for the current camera and viewport,
  and caches them to avoid rebuilding unchanged frames. The app uses its GPU
  path. The tests also use its CPU reference path.
- The Vulkan and OpenGL render devices contain the GPU projection and SH
  shaders. Vulkan and OpenGL 4.3 sort on the GPU; the OpenGL 4.1 path projects
  with transform feedback, sorts depth keys on the CPU, and draws instanced
  splat quads on the GPU. The Vulkan shader files are in
  `resources/shaders/vulkan/`.
- `SplatViewer` owns the viewer window, camera, file dialog, loading thread,
  keyboard shortcuts, and saved camera views.
- `main.cpp` parses the command line and starts the viewer.

## Build

Build EasySplat from the Easy3D root directory. Vulkan is the default backend.
Use `-DEasy3D_ENABLE_VULKAN=OFF` for OpenGL.

```sh
cmake -S . -B cmake-build-release -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-release --target EasySplat -j
```

## Run

```sh
./cmake-build-release/bin/EasySplat [scene.ply] [options]
```

If no scene path is given, EasySplat opens `resources/data/3dgs_fly.ply`.
If that file is missing, EasySplat prints a clear error and exits. You can open
another file with `Ctrl+O` or drop a `.ply` file on the window.

### Camera options

```sh
EasySplat scene.ply --camera x y z --target x y z --up x y z --fov degrees
```

- `--camera x y z` sets the camera position.
- `--target x y z` sets the point to look at. The default is the scene center.
- `--up x y z` sets the camera up vector. The default is `0 -1 0`.
- `--fov degrees` sets the vertical field of view from 1 to 179 degrees.
- `-h`, `--help` prints the usage text.

When no camera option is given, EasySplat restores the saved view for the
scene. When any camera option is given, EasySplat uses the default fit plus
your options and ignores the saved view for that open. On close, EasySplat
saves the resulting view to the `.txt` file.

## Saved camera view

When you close EasySplat or open another scene, EasySplat writes the current
camera to a text file next to the scene. The file has the same base name as
the scene and the `.txt` extension. For example, `scene.ply` uses `scene.txt`.
The path is based on the scene path you pass, so relative paths work.

The file format is:

```txt
position x y z
target x y z
up x y z
fov degrees
```

Lines starting with `#` are ignored. EasySplat restores this view the next
time you open the scene without camera options. Press `F` to reset to the
default fit. Delete the `.txt` file to forget the saved view. An invalid or
incomplete `.txt` file is ignored and EasySplat uses the default fit. If
EasySplat cannot write the file, it logs a warning and the view is not saved.

## Controls

- Left drag: rotate the camera.
- Right drag: pan the camera.
- Middle drag or mouse wheel: zoom.
- Drop a `.ply` file on the window: open it.
- `Ctrl+O`: open a PLY file.
- `C`: cancel a running load.
- `F`: fit the opaque splats to the current view.
- `1`, `2`, `3`, `4`: select the SH degree.
- `Shift` + left click: set the orbit pivot to the splat under the cursor.
- `Shift` + right click: reset the pivot to the scene center.
- `B`: toggle the background between white and dark.
- `Ctrl+F`: toggle the frame-rate HUD.
- `F1`: print the full shortcut help.

## Supported PLY data

EasySplat reads the standard 3DGS vertex fields `x`, `y`, `z`, `f_dc_0..2`,
`opacity` or `opacity_linear`, `scale_0..2`, `rot_0..3`, and optional
`f_rest_*`. SH fields must be exactly `f_rest_0..f_rest_8` (degree 1),
`f_rest_0..f_rest_23` (degree 2), or `f_rest_0..f_rest_44` (degree 3). With no
`f_rest_*` field, the scene uses degree 0. A missing, duplicated, malformed, or
unsupported SH group is rejected with an error.

Properties may be reordered, and extra fields such as `nx`, `ny`, `nz` are
ignored. Standard binary little-endian all-float files use the fast streaming
loader. ASCII files and other layouts use the Easy3D PLY reader. Invalid splats
are skipped and counted.

## Tests and benchmarks

The tests in `tests/easysplat/` compare `SplatModel` and both render backends
with an independent CPU reference implementation. An optional target generates
images from Inria's original 3DGS CUDA rasterizer for comparison. The build
generates the reference fixtures with Python 3, numpy, and Pillow. See
`tests/easysplat/README.md` for details.

Performance measurements and the rendering architecture decision are in
`changes/easysplat-performance.md`.

## Limitations

- PLY is the only supported input format. Compressed formats such as `.spz`,
  `.splat`, and `.ksplat` are not read. Optional loaders can be added later
  without changing the PLY path.
- EasySplat shows one splat model as an overlay. It does not edit or clip
  splats, and it does not mix several splat models in one scene. Shift click
  only picks a splat to set the orbit pivot, using the CPU projection path.
- Camera animation, camera paths, snapshots, and video export are not part of
  this milestone. The rendering core stays independent of them.
- The full OpenGL compute splat path needs OpenGL 4.3. OpenGL 4.1 (for example
  macOS) uses a GPU projection and drawing path but sorts depth keys on the CPU.
  Contexts without the OpenGL 4.1 path use the CPU reference renderer.



Overlay vs. Non-overlay?

Keep the current overlay approach for EasySplat. For the current scope, it is the more elegant design. A non-overlay splat renderer is only more elegant if splats must become general scene objects in Easy3D.

Why overlay fits now
- The whole splat renderer stays inside EasySplat. The engine needs no splat-specific logic in its scene, depth, or picking passes.
- The overlay still uses the scene depth buffer. This is enough because EasySplat shows splats alone. The background, camera, SH degree, and pivot marker all work in one small command path.
- Picking needs only a small app-level override. The picker reuses the same CPU projection math as the reference renderer. It is easy to test.

What overlay does not give you
- Overlays are drawn after the scene. They do not write depth or object IDs, and scene picking skips them. That is why SplatViewer::point_under_pixel() must scan splats on the CPU.
- A mixed scene with meshes and splats would have weak points: transparency order, clipping, shadows, object selection, and GPU picking would need special handling.
- Every new feature that expects normal scene objects will add another app-level exception. Too many such exceptions make the code less clear.

When to change. Move splats into the scene as a first-class drawable only when you need at least one of these:
- Splats and meshes in the same scene.
- Per-splat selection, editing, or clipping.
- Fast hover picking or object IDs through the normal scene pass.
- Several splat models with separate visibility and order.

That work belongs in the engine and must cover both render backends and the depth and picking passes. Simply turning off the overlay flag is not enough.

So the recommendation is: keep the overlay now, and keep the SplatRenderer and picker boundary clean. Do not build the engine integration until a concrete feature needs it.