# CloudExpert

CloudExpert is a native point-cloud workspace built on Easy3D's portable
`Viewer`. It combines Potree 2.x octree ingestion, deterministic level of detail,
bounded rendering, and transactional property editing without embedding a
browser or the Potree JavaScript runtime.

The same source builds against either Easy3D backend. Rendering, picking,
snapshots, and document output have been validated with both OpenGL and Vulkan.

## Supported inputs

- **Potree 2.0**: `metadata.json`, `hierarchy.bin`, and `octree.bin`, supplied
  either as a directory or as the path to `metadata.json`.
  - Raw (`DEFAULT`, `UNCOMPRESSED`, or no encoding) and Brotli node payloads.
  - `int32[3]` `position` or `POSITION_CARTESIAN` attributes.
  - `rgb` as `uint8[3]` or `uint16[3]`.
  - Optional `intensity` (`uint8`, `uint16`, or `float`) and `classification`
    (`uint8`).
  - Normal, proxy, and leaf nodes are traversed. Proxy nodes are not rendered as
    duplicate representations.
- **CloudExpert `.cex`**: version 2 of the portable native paged format written by
  `--convert` or `--save`. Version-1 documents remain readable and are upgraded
  when saved.
- **Easy3D point clouds**: formats supported by the installed Easy3D package,
  including LAS and LAZ.

Potree 1.x, split octree files, RLE, unsupported mappings for recognized
attributes, and other unknown encodings are rejected explicitly. Unrecognized
attributes are skipped. Potree RGB values above 255 are reduced to their high
byte for display, matching Potree's display convention.

Easy3D's LAS/LAZ reader exposes classification but not intensity. When RGB is
absent, it synthesizes grayscale colors from intensity, so those inputs display
through the color path; editable intensity starts at zero. Both properties remain
editable and persist in `.cex`.

## Architecture

```text
                         CloudViewer
             camera, input, overlays, one working set
                              |
                   +----------+-----------+
                   |                      |
             select_lod()             CloudDocument
       frustum + spacing + budget    LRU pages, selection,
                   |                 sparse edits, undo/redo
                   +----------+-----------+
                              |
                         PointStore
                   node metadata + page decoding
                   /                        \
          PotreeStore                  MemoryStore
       lazy Potree node reads       in-memory Easy3D input
                   \                        /
                    portable .cex persistence
```

- `PointStore` exposes random-access node metadata and page decoding. Source
  coordinates remain double precision.
- `CloudDocument` owns an LRU resolved-page cache, stable dataset IDs, selection,
  edit overlays, and command history.
- `select_lod()` first culls against the view frustum, then chooses one global
  projected-spacing threshold for the entire visible scene. A binary search over
  the actual visible node errors finds the finest threshold that fits the strict
  point budget, preventing a dense region from consuming the budget at the
  expense of sparse regions. If every refinement fits, it is selected;
  otherwise the same deterministic spacing priority keeps prefixes of the
  initial globally distributed representatives within the strict budget.
- The previous threshold is reused while it remains within a factor of two of
  the new optimum and fits the budget. This temporal hysteresis suppresses
  repeated branch switching during small pan and orbit movements.
- LOD depth is measured in Easy3D's positive camera-space coordinates, using the
  nearest point of each node's bounding sphere. Nodes intersecting the eye or
  near plane therefore refine instead of selecting coarse samples behind them.
- `CloudViewer` maintains one Easy3D point drawable for the selected working
  set. Plain point impostors keep a logical-pixel size independent of view
  depth and avoid perspective sphere clipping at the near plane. Draw-order
  indices are mapped back to stable dataset IDs for selection.
- Source color and intensity presence is preserved. Colors are displayed when
  present; otherwise intensities are normalized over the source range and shown
  in grayscale. Clouds without either property use neutral gray.
- Only the UI thread mutates viewer-owned drawables and graphics resources.

### Spatial hierarchy and stable IDs

For Easy3D and converted inputs, CloudExpert builds a deterministic binary
spatial hierarchy:

- Leaves own at most 8,192 points.
- Internal nodes own at most 4,096 deterministic representative samples.
- Samples are selected with a stable hash of the input index, and the remaining
  points are partitioned around a spatial median.
- Every input point belongs to exactly one contiguous ID range. Internal-node
  samples and descendant leaves are disjoint, so edits cannot be duplicated
  through overlapping ranges.

A Potree source has no persistent point IDs. CloudExpert therefore assigns each
stored node representation its own contiguous ID range; IDs remain stable for
the lifetime of that loaded source document.

### Paging and rendering

Potree nodes are decoded synchronously on demand. `CloudDocument` caches
resolved pages under a configurable point budget, while the viewer uploads only
the LOD-selected working set to Easy3D.

Easy3D's public `Drawable` API copies CPU vectors into buffers and does not expose
zero-copy page-owned GPU buffers. CloudExpert consequently bounds the rendered
working set rather than claiming to keep an entire enormous cloud resident on
the GPU.

## Selection and editing

Selection projects the centers of every point in the document and returns stable
dataset IDs, so the same lasso selects the same points at any zoom level and
points hidden by other points or omitted by the LOD working set are included. It
is intentionally independent of depth/raster occlusion, matching Easy3D's
portable point-selection behavior. A large region reads every page it covers, so
expect a pause on very large clouds.

| Action | Control |
|---|---|
| Open another point cloud or Potree metadata | `Ctrl+O` |
| Add a lasso selection | `Shift` + left drag |
| Remove a lasso selection | `Shift` + right drag |
| Select all | `A` |
| Clear selection | `N` |
| Increment classification | `C` |
| Increment intensity by 0.1 | `I` |
| Undo | `Ctrl+Z` |
| Redo | `Ctrl+Y` |
| Save | `Ctrl+S` |
| Remove the selected points | `Delete` |
| Export the selection | `Ctrl+E` |

Removing points rebuilds the spatial index from the points that remain, so the
result can be saved or edited further, and `Ctrl+Z` restores both the removed
points and the previous selection. Exporting writes only the selected points,
with their current classification and intensity, to a new `.cex` document; the
source document is left unchanged.

`Ctrl+O` accepts the same inputs as the command line. The new document replaces
the active one only after loading succeeds; selection, edit history, working set,
and camera view are then reset. `Ctrl+S` targets the opened file itself for
`.cex` inputs, or an adjacent `.cex` path for other inputs.

Classification and intensity edits are transactional. Undo restores the previous
values and redo reapplies them. Edited properties are stored as a sparse overlay
and persist in `.cex`; the current selection is intentionally not persisted.

## Build

CloudExpert can be built in the Easy3D tree or standalone against an installed
Easy3D 3.0 package. It requires the nlohmann JSON headers; the Brotli decoder is optional (without it, Brotli-compressed Potree nodes are unsupported).
The in-tree build uses the bundled JSON headers.

```sh
cmake -S applications/CloudExpert -B /tmp/cloudexpert-vulkan \
    -DEasy3D_DIR=/tmp/easy3d-rc-vulkan/lib/CMake
cmake --build /tmp/cloudexpert-vulkan

cmake -S applications/CloudExpert -B /tmp/cloudexpert-opengl \
    -DEasy3D_DIR=/tmp/easy3d-rc-opengl/lib/CMake
cmake --build /tmp/cloudexpert-opengl
```

For an in-tree build, configure the desired Easy3D backend and enable
`Easy3D_BUILD_TESTS`; the parent `applications/CMakeLists.txt` adds the
`CloudExpert` executable and `cloudexpert.core` test.

## Run

```sh
/tmp/cloudexpert-vulkan/CloudExpert
/tmp/cloudexpert-vulkan/CloudExpert resources/data/bunny.ply
/tmp/cloudexpert-opengl/CloudExpert --point-budget 500000 resources/data/bunny.ply
/tmp/cloudexpert-vulkan/CloudExpert --convert /tmp/site.cex /path/to/potree
/tmp/cloudexpert-vulkan/CloudExpert --select-all --classify 2 \
    --save /tmp/classified.cex /tmp/site.cex
```

With no input, `CloudExpert` opens an empty viewer and models are loaded from the
window with `Ctrl+O`, so the application can also be started from a desktop
shortcut instead of a command line. The same dialog opens a different document at
any later point; no restart is needed.

Useful command-line options:

```text
input                  Potree metadata.json, .cex document, or Easy3D point cloud
                       (optional; omit it to start an empty viewer)
--frames N             render N frames; zero keeps the viewer open
--point-budget N       maximum points submitted per frame
--convert FILE         convert the input to .cex and exit
--save FILE            apply edits, save .cex, and exit
--snapshot FILE        render and save one frame, then exit
--select-all           select every point
--clear-selection      clear selection
--box X0 Y0 X1 Y1      select projected points in a logical-pixel rectangle
--classify N           set classification (0-255) on selected points
--intensity N          set intensity on selected points
--undo / --redo        undo or redo the latest property command
--remove-selected      remove the selected points (undoable)
--export-selection F   write only the selected points to a .cex document
```

`--convert` writes the source representation without applying edit options.
`--save` runs the normal selection/edit pipeline before writing. If `--frames`
is also supplied, the viewer continues for that many frames after saving.
Options that need a document (`--convert`, `--save`, `--snapshot`, and the
selection/edit options) are rejected when no input is supplied.

## Tests

The backend-neutral `cloudexpert.core` test covers native round trips, hierarchy
validation, Potree raw and Brotli decoding, zero-byte inner-node traversal, LOD
behavior, spatial paging, stable ID ownership, and transactional edits. Brotli
fixture tests are enabled when the Brotli encoder is available.

```sh
ctest --test-dir build -R cloudexpert.core --output-on-failure
ctest --test-dir build-opengl -R cloudexpert.core --output-on-failure
```

Real-data validation used a 29,219,688-point LAZ. Both backends produced
byte-identical `.cex` files after rectangle selection and classification/intensity
edits, including an undo/redo round trip.

## Current limitations

- Potree page decoding is synchronous on the UI thread; large page reads can
  still cause frame stalls.
- The page cache and rendered working set are bounded, but undo history and
  sparse edit overlays are not. Very large selections or edit sessions can grow
  memory.
- Building the spatial hierarchy for an in-memory Easy3D input requires the
  source points and a 32-bit permutation index in memory. Inputs above
  `UINT32_MAX` points are rejected.
- Native `.cex` persistence streams pages, but metadata is loaded into memory.
- Lasso selection walks the whole document, so its cost grows with the number of
  points the region covers rather than with the rendered working set. A node that
  cannot be read is skipped with a warning instead of failing the selection.
- Removing points rebuilds the whole spatial index in memory, and undo keeps the
  previous store alive, so the peak cost is roughly two copies of the cloud.
- LOD hysteresis smooths small camera movements, but large view changes still
  switch representations discretely; the point drawable has no per-point alpha
  cross-fade.
- The native save routine is portable but is not guaranteed to be atomic on
  every platform, notably Windows.
