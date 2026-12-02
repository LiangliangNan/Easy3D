## Easy3D Python Bindings
Python bindings for the Easy3D library, enabling easy integration of 3D data processing and visualization in Python applications.

For more information about Easy3D, visit:
https://github.com/LiangliangNan/Easy3D

### Obtain/Build Easy3D Python bindings

Prebuilt Python bindings are available for download on the [Releases](https://github.com/LiangliangNan/Easy3D/releases) page. 
Simply download the appropriate wheel file for your platform and Python version, and install it using `pip`:
```bash
pip install easy3d-3.0.0-py3-none-any.whl  # <-- Use your actual wheel file name
```

#### Build from source
If prebuilt bindings are not available for your platform or specific Python version, you can build the bindings from 
the source code. Here’s how:
- Ensure you have [Python](https://www.python.org/downloads/) installed on your system.
- In your CMake configuration, enable `Easy3D_BUILD_PYTHON_BINDINGS`.
  Select the backend with `Easy3D_ENABLE_VULKAN=ON` (Vulkan) or `OFF` (OpenGL).
  Both builds expose `Viewer`, `MultiViewer` and `OffScreen` using the same names
  and common constructor arguments. The Vulkan build requires a Vulkan SDK at
  build time and a working Vulkan implementation (MoltenVK on macOS) at runtime.
- Run CMake to configure the project and then build Easy3D. 
- After building, the Python bindings module, `PyEasy3D`, will be available in `YOUR_BUILD_DIRECTORY/lib/python/easy3d`.

#### Use Easy3D bindings in Python code

Once the Python bindings module is built (or installed), you can use it in your Python code. Here's a simple example:

``` python
import sys
sys.path.append("YOUR_BUILD_DIRECTORY/lib/python")  # <-- Use your actual build path. Not required if the wheel is installed

import easy3d

easy3d.initialize()
viewer = easy3d.Viewer("Test")
viewer.add_model(easy3d.resource_directory() + "/data/bunny.ply")
viewer.run()
```

**Note**: the Python version used for running your code should match the version used for building the bindings.

### Tutorials

The [tutorials](https://github.com/LiangliangNan/Easy3D/tree/main/python/tutorials) use the portable 3.0-preview API. In particular:

- [201](tutorials/tutorial_201_viewer.py): windowed `Viewer` and model loading.
- [202](tutorials/tutorial_202_multiviewer.py): multi-view model assignment.
- [205](tutorials/tutorial_205_offscreen.py): headless rendering to a file.
- [209](tutorials/tutorial_209_render_settings.py): effects and transparency through
  `RenderSettings`, plus `FrameImage` capture.
- [210](tutorials/tutorial_210_render_device.py): CPU `Geometry`, `DrawCommand`,
  `RenderDevice`, and ID queries without native handles.

Tutorials 205, 209, and 210 use `OffScreen` and can run without interactive input.
Adjust the build path in the tutorial or install the wheel first. Low-level OpenGL
device creation requires a current context, so construct an `OffScreen` host
before calling `easy3d.create_graphics_device()`.

See the [3.0 preview notes](https://github.com/LiangliangNan/Easy3D/blob/main/changes/20261129_release_3.0.0.md) and
[migration guide](https://github.com/LiangliangNan/Easy3D/blob/main/changes/Migration-guide.md) before migrating 2.x code.

### (Optional) Create a distributable installer for Easy3D Python bindings

If you prefer not to build Easy3D from source on each machine, you can create a wheel (`.whl`) installer for easier
distribution and installation. This will allow you to install Easy3D like any other Python package (e.g., [NumPy](https://numpy.org/)).

Follow these steps to create and install the wheel file (after you have successfully built the bindings following the steps above):

- Step 1: Install the `build` tool (if not already installed)

  - `pip install build`

- Step 2: Navigate to the bindings directory and build the wheel

  - `cd YOUR_BUILD_DIRECTORY/lib/python`

  - `python -m build`

You can then find the generated wheel file in the `dist` directory. Users can use this wheel file to install Easy3D Python bindings without needing to build from source:

`pip install dist/easy3d-3.0.0-py3-none-any.whl` # <-- Use your actual wheel file name

You can verify the installation by running the following command:

`pip show easy3d`

Viewer constructors follow the C++ argument order: `title`, `width`, `height`,
`samples` (default 1), `full_screen`, `visible`, `resizable`, `options`.
MultiViewer starts with `rows`, `cols`, then the same arguments. Use keywords
for clarity and pass an `easy3d.DeviceOptions` instance through `options=` when
overriding host defaults. The old positional OpenGL version/depth arguments are
no longer supported. Constructor dimensions and counts use C++ `int`; nonpositive
dimensions or negative sample counts raise `ValueError`. Rebuild C++ consumers
and Python extensions compiled against the former unsigned constructor
signatures.

`viewer.run_frames(n)` runs a bounded viewer loop, and
`point, found = viewer.point_under_pixel(x, y)` queries logical window coordinates.
`world_to_window(world)` / `window_to_world(window)` convert between world space and
logical window coordinates; `world_to_pixel(world)` / `pixel_to_world(pixel)` convert
between world space and framebuffer pixels (these replaced the old `project_point` /
`unproject_point` / `unproject_pixel` names). `models()` and `drawables()` expose the
viewer's shared scene objects.

`OffScreen.capture()` and `Viewer.capture()` return a `FrameImage`. Its `rgba`,
`depth`, and `ids` properties are read-only NumPy copies independent of the
host and `FrameImage`; install NumPy in the Python environment before using
these properties or running the Python smoke test.

When `Easy3D_BUILD_TESTS=ON` and Python bindings are built,
`ctest --test-dir BUILD -R python.rendering --output-on-failure` checks the
deployed package's import, viewer callbacks, multi-view assignment, picking,
snapshots, offscreen rendering, render settings, capture-array values and
lifetimes, overlays, clipping, and low-level rendering/selection. It needs a
desktop session (or Xvfb on Linux) for both configurations. Deleted legacy
effect facades and GUI picker classes without a Vulkan counterpart are not
exposed; this does not add implementations for those features.
