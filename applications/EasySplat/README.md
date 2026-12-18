# EasySplat

EasySplat is an interactive viewer for 3D Gaussian Splatting scenes in PLY format.
It is built on Easy3D and runs on Vulkan or OpenGL.

## Features

- Loads 3D Gaussian Splatting PLY files with SH degree 0 to 3.
- Reads `opacity` (logit) and `opacity_linear` (linear).
- Supports `SplatRenderMode: mip` anti-aliased opacity compensation.
- Loads scenes in a worker thread with progress and cancel support.
- Renders splats on the GPU with projection, SH evaluation, and radix sorting.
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
- The Vulkan and OpenGL render devices contain the GPU projection, SH, and
  radix-sort shaders. The Vulkan shader files are in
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
- `Ctrl+O`: open a PLY file.
- `C`: cancel a running load.
- `F`: fit the opaque splats to the current view.
- `1`, `2`, `3`, `4`: select the SH degree.
- `Shift` + left click: set the orbit pivot to the splat under the cursor.
- `Shift` + right click: reset the pivot to the scene center.
- `B`: toggle the background between white and dark.

## Tests and benchmarks

The tests in `tests/easysplat/` compare `SplatModel` and both render backends
with an independent CPU reference implementation. The build generates the
reference fixtures with Python 3, numpy, and Pillow. See
`tests/easysplat/README.md` for details.

Performance measurements and the rendering architecture decision are in
`changes/easysplat-performance.md`.
