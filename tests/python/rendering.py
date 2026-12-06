"""Exercise the same packaged viewer APIs with either configured backend."""
import copy
import gc
import math
from pathlib import Path
import struct
import sys
import tempfile
import warnings

import numpy as np

sys.path.insert(0, sys.argv[1])
import easy3d


def bitmap(path):
    data = path.read_bytes()
    assert data[:2] == b"BM"
    offset = struct.unpack_from("<I", data, 10)[0]
    width, height = struct.unpack_from("<ii", data, 18)
    channels = struct.unpack_from("<H", data, 28)[0] // 8
    assert width > 0 and height != 0 and channels in (3, 4)
    stride = (width * channels + 3) & ~3

    def pixel(x, y):
        row = abs(height) - 1 - y if height > 0 else y
        pos = offset + row * stride + x * channels
        return tuple(data[pos:pos + 3][::-1])

    return width, abs(height), pixel


def add_triangle(host, path):
    model = host.add_model(str(path))
    assert model is not None and len(host.models()) == 1
    faces = model.renderer().get_triangles_drawable("faces")
    faces.set_lighting(False)
    faces.set_uniform_coloring(easy3d.vec4(1, 0, 0, 1))
    host.fit_screen()
    return model


def check_ownership(directory):
    assert easy3d.PropertyContainer().arrays() == []

    mesh_file = directory / "ownership.off"
    mesh_file.write_text("OFF\n3 1 0\n0 -1 -1\n0 1 -1\n0 0 1\n3 0 1 2\n")
    mesh = easy3d.SurfaceMeshIO.load(str(mesh_file))
    assert mesh is not None and mesh.n_vertices() == 3
    assert easy3d.SurfaceMeshIO.load(str(directory / "missing.off")) is None

    array = easy3d.PropertyArray_easy3d_Vec_3_float_t("points", easy3d.vec3(1, 2, 3))
    array.resize(3)
    clone = array.clone()
    empty = array.empty_clone()
    assert clone.name() == "points" and len(clone.vector()) == 3
    assert empty.name() == "points" and len(empty.vector()) == 0
    del array
    gc.collect()
    assert clone.name() == "points" and len(clone.vector()) == 3

    class PythonOwnedArray(easy3d.PropertyArray_easy3d_Vec_3_float_t):
        def clone(self):
            result = easy3d.PropertyArray_easy3d_Vec_3_float_t("python clone", easy3d.vec3(4, 5, 6))
            result.resize(2)
            return result

    owned = PythonOwnedArray("source", easy3d.vec3(1, 2, 3))
    owned.resize(2)
    python_clone = owned.clone()
    assert python_clone.name() == "python clone" and len(python_clone.vector()) == 2

    observed = easy3d.PropertyArray_easy3d_Vec_3_float_t("observed", easy3d.vec3(1, 2, 3))
    observed.resize(2)
    borrowed = easy3d.Property_easy3d_Vec_3_float_t(observed)
    view = borrowed.array()
    view[0].x = 7
    assert observed[0].x == 7 and borrowed[0].x == 7
    first = borrowed.data()
    first.x = 8
    assert observed[0].x == 8
    del borrowed, first
    gc.collect()
    assert view[0].x == 8 and len(observed.vector()) == 2

    sampled = easy3d.SurfaceMeshSampler.apply(mesh, 100)
    assert sampled is not None and sampled.n_vertices() == 100

    ptx_file = directory / "scan.ptx"
    ptx_file.write_text("2\n1\n0 0 0\n1 0 0\n0 1 0\n0 0 1\n"
                        "1 0 0 0\n0 1 0 0\n0 0 1 0\n0 0 0 1\n"
                        "0 0 0 0.5 255 0 0\n1 0 0 0.5 0 255 0\n")
    reader = easy3d.PointCloudIO_ptx(str(ptx_file))
    scan = reader.load_next()
    assert scan is not None and scan.n_vertices() == 2
    assert reader.load_next() is None
    try:
        copy.copy(reader)
    except TypeError:
        pass
    else:
        raise AssertionError("PTX reader must be non-copyable")
    retained_scan = scan
    del scan
    gc.collect()
    assert retained_scan.n_vertices() == 2

    host = easy3d.OffScreen(32, 24)
    added = host.add_model(mesh)
    assert added is not None and host.models()[0] is added and host.current_model() is added
    assert host.delete_model(added)
    gc.collect()
    assert mesh.n_vertices() == 3 and host.current_model() is None

    class TrackingOffScreen(easy3d.OffScreen):
        def __init__(self):
            super().__init__(16, 12)
            self.model_calls = []
            self.drawable_calls = []

        def add_model(self, model, create_drawables=True, fit_scene=True):
            self.model_calls.append(model)
            return None

        def add_drawable(self, drawable):
            self.drawable_calls.append(drawable)
            return None

    tracking = TrackingOffScreen()
    assert tracking.add_model(str(mesh_file)) is None
    assert tracking.add_model(mesh) is None
    drawable = easy3d.PointsDrawable("virtual dispatch")
    assert tracking.add_drawable(drawable) is None
    assert tracking.model_calls[0] == str(mesh_file) and tracking.model_calls[1] is mesh
    assert tracking.drawable_calls == [drawable]


def check_compatibility_wrappers(viewer):
    faces = viewer.models()[0].renderer().get_triangles_drawable("faces")

    # The portable buffer snapshot replaces the native-handle wrappers. No
    # first-party deprecation warning may be emitted by these APIs.
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        data = faces.buffer_data()
        assert data is not None and len(data.vertices) > 0
        assert faces.num_vertices() == len(data.vertices)
        assert faces.num_indices() == len(data.indices)
        assert not any(hasattr(faces, name) for name in ("vao", "vertex_buffer", "color_buffer", "element_buffer"))
        assert faces.highlight_mask() == []
        faces.update_highlight_mask([0.5])
        assert faces.highlight_mask() == [0.5]
        faces.update_highlight_mask([])
        assert faces.highlight_mask() == []
        faces.enable_ao(False)
    assert not any(issubclass(w.category, DeprecationWarning) for w in caught)


def check_mesh_states(directory):
    # One front-facing and one back-facing triangle side by side in the plane
    # the default camera looks at. Both use their own vertices so normals and
    # primitive indices stay independent.
    path = directory / "two_faces.off"
    path.write_text("OFF\n6 2 0\n"
                    "0 -0.9 -0.6\n0 -0.9 0.6\n0 -0.3 0\n"
                    "0 0.3 -0.6\n0 0.3 0.6\n0 0.9 0\n"
                    "3 0 1 2\n3 3 5 4\n")
    viewer = easy3d.Viewer("Python mesh state", width=181, height=151, samples=1, visible=False)
    viewer.set_usage("")
    viewer.set_background_color(easy3d.vec4(0, 0, 0, 1))
    model = viewer.add_model(str(path))
    faces = model.renderer().get_triangles_drawable("faces")
    assert faces is not None
    faces.set_source_faces([0, 1])
    assert faces.buffer_data().source_faces == [0, 1]
    faces.set_source_faces([])
    faces.set_uniform_coloring(easy3d.vec4(0, 0, 1, 1))
    faces.set_material(easy3d.State.Material(easy3d.vec4(0, 0, 0, 0), easy3d.vec4(0, 0, 0, 0), 1))
    faces.set_smooth_shading(True)
    assert viewer.run_frames(1) == 0

    def probes(name, visible=True):
        image = directory / name
        assert viewer.snapshot(str(image), 1, 1, 0, True)
        w, h, pixel = bitmap(image)
        scale_x, scale_y = w / viewer.width(), h / viewer.height()

        def probe(model_y, model_z):
            screen = viewer.world_to_window(easy3d.vec3(0, model_y, model_z))
            x, y = int(round(screen.x)), int(round(screen.y))
            point, found = viewer.point_under_pixel(x, y)
            assert found == visible and (not found or abs(point.x) < 1e-4)
            return pixel(int(round(x * scale_x)), int(round(y * scale_y)))

        # Symmetric interior points of the two triangles. The upper half of the
        # viewport keeps them clear of the lower-left orientation-axes HUD, which
        # Vulkan file snapshots include by design.
        return probe(-0.8, 0.3), probe(0.4, 0.3)

    def blue(p):
        return p[2] > 60 and p[2] > 2 * p[0] and p[2] > 2 * p[1]

    def green(p):
        return p[1] > 60 and p[1] > 2 * p[0] and p[1] > 2 * p[2]

    # Unlit rendering is the exact uniform color: back-face color is ignored.
    faces.set_lighting(False)
    faces.set_distinct_back_color(True)
    faces.set_back_color(easy3d.vec4(0, 1, 0, 1))
    unlit = probes("state_unlit.bmp")
    assert unlit == ((0, 0, 255), (0, 0, 255))

    # Selection and the highlight mask tint the final color with or without lighting.
    faces.set_selected(True)
    unlit_selected = probes("state_unlit_selected.bmp")
    assert unlit_selected[0] != unlit[0] and unlit_selected[1] != unlit[1]
    faces.set_selected(False)
    faces.update_highlight_mask([0.8, 0.8])
    unlit_range = probes("state_unlit_range.bmp")
    assert unlit_range[0] != unlit[0] and unlit_range[1] != unlit[1]
    faces.update_highlight_mask([])

    # Lighting: the distinct back color must reach exactly the back-facing side.
    faces.set_lighting(True)
    faces.set_lighting_two_sides(True)
    back = probes("state_back.bmp")
    assert (blue(back[0]) and green(back[1])) or (green(back[0]) and blue(back[1]))
    faces.set_distinct_back_color(False)
    assert all(blue(p) for p in probes("state_front.bmp"))
    faces.set_distinct_back_color(True)

    # The highlight mask follows rasterized primitive order: each strength tints
    # one triangle and leaves the other untouched.
    faces.update_highlight_mask([0.8, 0.0])
    first = probes("state_range0.bmp")
    assert (first[0] != back[0]) != (first[1] != back[1])
    faces.update_highlight_mask([0.0, 0.8])
    second = probes("state_range1.bmp")
    assert (second[0] != back[0]) != (second[1] != back[1])
    assert (first[0] == back[0]) != (second[0] == back[0])
    faces.update_highlight_mask([])
    assert probes("state_clear.bmp") == back

    # Whole-drawable selection and visibility keep depth/IDs unchanged.
    faces.set_selected(True)
    selected = probes("state_selected.bmp")
    assert selected[0] != back[0] and selected[1] != back[1]
    faces.set_selected(False)
    assert probes("state_unselected.bmp") == back
    faces.set_visible(False)
    assert probes("state_hidden.bmp", False) == ((0, 0, 0), (0, 0, 0))
    faces.set_visible(True)
    assert probes("state_visible.bmp") == back
    viewer.clear_scene()
    del viewer


def check_raster_states(directory):
    # OffScreen images are scene-only on both backends (no logo, axes, or
    # hints), so the probes below are not affected by backend HUD differences.
    viewer = easy3d.OffScreen(129, 97)
    viewer.set_background_color(easy3d.vec4(0, 0, 0, 1))
    camera = viewer.camera()
    camera.set_type(easy3d.Camera.ORTHOGRAPHIC)
    camera.set_scene_bounding_box(easy3d.vec3(-1), easy3d.vec3(1))
    camera.set_view_direction(easy3d.vec3(0, 0, -1))
    camera.set_up_vector(easy3d.vec3(0, 1, 0))
    camera.show_entire_scene()

    def probes(name, points):
        image = directory / name
        assert viewer.render(str(image), 1, 1, 0, True)
        w, h, pixel = bitmap(image)
        assert (w, h) == (viewer.width(), viewer.height())

        def sample(world):
            # projected_coordinates_of() uses the same top-down rows as bitmap().
            screen = camera.projected_coordinates_of(world)
            return pixel(int(round(screen.x)), int(round(screen.y)))

        return [sample(point) for point in points]

    def red(p):
        return p[0] > 120 and p[0] > 2 * p[1] and p[0] > 2 * p[2]

    def green(p):
        return p[1] > 120 and p[1] > 2 * p[0] and p[1] > 2 * p[2]

    def blue(p):
        return p[2] > 120 and p[2] > 2 * p[0] and p[2] > 2 * p[1]

    def yellow(p):
        return p[0] > 150 and p[1] > 150 and p[2] < 80

    # Per-vertex colors interpolate across the primitive identically on both
    # backends. Probes sit 80% toward each vertex, where that vertex dominates.
    triangle = easy3d.TrianglesDrawable("vertex colors")
    triangle.update_vertex_buffer([easy3d.vec3(-0.8, -0.8, 0), easy3d.vec3(0.8, -0.8, 0),
                                   easy3d.vec3(0, 0.8, 0)])
    triangle.update_color_buffer([easy3d.vec3(1, 0, 0), easy3d.vec3(0, 1, 0), easy3d.vec3(0, 0, 1)])
    triangle.set_coloring_method(easy3d.State.COLOR_PROPERTY)
    triangle.set_lighting(False)
    assert viewer.add_drawable(triangle)
    colors = probes("raster_vertex_colors.bmp",
                    [easy3d.vec3(-0.64, -0.64, 0), easy3d.vec3(0.64, -0.64, 0),
                     easy3d.vec3(0, 0.64, 0)])
    assert red(colors[0]) and green(colors[1]) and blue(colors[2])
    assert viewer.delete_drawable(triangle)

    # A 4x1 texture with a distinct texel per quarter. Texel centers keep the
    # LINEAR filtering of the file-loaded texture to a single texel.
    texture = directory / "raster_4x1.bmp"
    assert easy3d.ImageIO.save(str(texture), [255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 0],
                               4, 1, 3, True)
    quad = easy3d.TrianglesDrawable("textured")
    quad.update_vertex_buffer([easy3d.vec3(-0.8, -0.8, 0), easy3d.vec3(0.8, -0.8, 0),
                               easy3d.vec3(0.8, 0.8, 0), easy3d.vec3(-0.8, 0.8, 0)])
    quad.update_texcoord_buffer([easy3d.vec2(0, 0), easy3d.vec2(1, 0),
                                 easy3d.vec2(1, 1), easy3d.vec2(0, 1)])
    quad.update_element_buffer([[0, 1, 2], [0, 2, 3]])
    quad.set_lighting(False)
    quad.set_texture(str(texture))
    quad.set_coloring_method(easy3d.State.TEXTURED)
    assert viewer.add_drawable(quad)

    clamp = probes("raster_texture_clamp.bmp",
                   [easy3d.vec3(x, 0, 0) for x in (-0.6, -0.2, 0.2, 0.6)])
    assert red(clamp[0]) and green(clamp[1]) and blue(clamp[2]) and yellow(clamp[3])

    # The repeat factor scales the texcoords, and the REPEAT wrap makes the
    # sampling periodic: one period is 1/3 of the quad.
    quad.set_texture(str(texture), True)
    quad.set_texture_repeat(3)
    repeated = probes("raster_texture_repeat.bmp",
                      [easy3d.vec3(x, 0, 0) for x in (-0.6, -0.6 + 1.6 / 3, -0.6 + 3.2 / 3)])
    assert all(p[1] > 120 and p[1] > p[0] and p[1] > p[2] for p in repeated)
    assert not red(repeated[0])
    assert max(max(abs(a - b) for a, b in zip(repeated[0], p)) for p in repeated) <= 16
    assert viewer.delete_drawable(quad)
    viewer.clear_scene()


def check_point_line_states(directory):
    # Same scene-only DPI-1 harness as check_raster_states(). The default
    # highlight color is red, so base colors avoid red wherever a tint must
    # be observable.
    viewer = easy3d.OffScreen(129, 97)
    viewer.set_background_color(easy3d.vec4(0, 0, 0, 1))
    camera = viewer.camera()

    def frame():
        camera.set_type(easy3d.Camera.ORTHOGRAPHIC)
        camera.set_scene_bounding_box(easy3d.vec3(-1), easy3d.vec3(1))
        camera.set_view_direction(easy3d.vec3(0, 0, -1))
        camera.set_up_vector(easy3d.vec3(0, 1, 0))
        camera.show_entire_scene()

    frame()

    def image(name):
        path = directory / name
        assert viewer.render(str(path), 1, 1, 0, True)
        w, h, pixel = bitmap(path)
        assert (w, h) == (viewer.width(), viewer.height())
        return pixel

    def at(pixel, world, dx=0, dy=0):
        screen = camera.projected_coordinates_of(world)
        return pixel(int(round(screen.x)) + dx, int(round(screen.y)) + dy)

    def thin(pixel, world):
        # Size-2 points and width-1 lines may rasterize into either adjacent
        # pixel depending on the sub-pixel center; take the strongest neighbor.
        screen = camera.projected_coordinates_of(world)
        x, y = int(round(screen.x)), int(round(screen.y))
        return max((pixel(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)), key=sum)

    def blank(pixel, world, dy):
        screen = camera.projected_coordinates_of(world)
        x, y = int(round(screen.x)), int(round(screen.y))
        return all(pixel(x + dx, y + dy + j) == (0, 0, 0)
                   for dx in (-1, 0, 1) for j in (-1, 0, 1))

    def green(p):
        return p[1] > 120 and p[1] > 2 * p[0] and p[1] > 2 * p[2]

    def blue(p):
        return p[2] > 120 and p[2] > 2 * p[0] and p[2] > 2 * p[1]

    left, right = easy3d.vec3(-0.5, 0.3, 0), easy3d.vec3(0.5, 0.3, 0)

    # Plain points: uniform color, point size coverage, per-point colors,
    # selection and primitive-range highlighting without lighting, visibility.
    points = easy3d.PointsDrawable("plain points")
    points.update_vertex_buffer([left, right])
    points.set_lighting(False)
    points.set_uniform_coloring(easy3d.vec4(0, 0, 1, 1))
    assert viewer.add_drawable(points)
    pixel = image("points_plain_small.bmp")
    assert thin(pixel, left) == (0, 0, 255) and thin(pixel, right) == (0, 0, 255)
    assert blank(pixel, left, 8)
    points.set_point_size(21)
    pixel = image("points_plain_large.bmp")
    assert at(pixel, left, 0, 8) == (0, 0, 255) and at(pixel, right, 0, -8) == (0, 0, 255)
    assert at(pixel, left, 0, 14) == (0, 0, 0)
    points.update_color_buffer([easy3d.vec3(0, 1, 0), easy3d.vec3(0, 0, 1)])
    points.set_coloring_method(easy3d.State.COLOR_PROPERTY)
    pixel = image("points_plain_colors.bmp")
    assert thin(pixel, left) == (0, 255, 0) and thin(pixel, right) == (0, 0, 255)
    points.set_selected(True)
    selected = image("points_plain_selected.bmp")
    assert thin(selected, left) != (0, 255, 0) and thin(selected, right) != (0, 0, 255)
    points.set_selected(False)
    # An unlit highlight mask tints exactly one point.
    points.update_highlight_mask([0.8, 0.0])
    first = image("points_plain_range0.bmp")
    assert thin(first, left) != (0, 255, 0) and thin(first, right) == (0, 0, 255)
    points.update_highlight_mask([0.0, 0.8])
    second = image("points_plain_range1.bmp")
    assert thin(second, left) == (0, 255, 0) and thin(second, right) != (0, 0, 255)
    points.update_highlight_mask([])
    pixel = image("points_plain_clear.bmp")
    assert thin(pixel, left) == (0, 255, 0) and thin(pixel, right) == (0, 0, 255)
    points.set_visible(False)
    pixel = image("points_plain_hidden.bmp")
    assert thin(pixel, left) == (0, 0, 0) and thin(pixel, right) == (0, 0, 0)
    points.set_visible(True)
    assert viewer.delete_drawable(points)

    # Sphere impostors: the orthographic radius is point_size/2 pixels on both
    # backends (sphere_radius = point_size * world_pixel_ratio / 2).
    spheres = easy3d.PointsDrawable("sphere points")
    spheres.update_vertex_buffer([left, right])
    spheres.set_impostor_type(easy3d.PointsDrawable.SPHERE)
    spheres.set_point_size(25)
    spheres.set_lighting(False)
    spheres.set_uniform_coloring(easy3d.vec4(0, 1, 0, 1))
    assert viewer.add_drawable(spheres)
    pixel = image("points_sphere_unlit.bmp")
    assert at(pixel, left) == (0, 255, 0) and at(pixel, right) == (0, 255, 0)
    assert at(pixel, left, 0, 10) == (0, 255, 0)
    assert at(pixel, left, 0, 16) == (0, 0, 0)
    spheres.update_highlight_mask([0.8, 0.0])
    first = image("points_sphere_range0.bmp")
    assert at(first, left) != (0, 255, 0) and at(first, right) == (0, 255, 0)
    spheres.update_highlight_mask([])
    spheres.set_lighting(True)
    spheres.set_material(easy3d.State.Material(easy3d.vec4(0, 0, 0, 0), easy3d.vec4(0, 0, 0, 0), 1))
    pixel = image("points_sphere_lit.bmp")
    assert green(at(pixel, left)) and green(at(pixel, right))
    assert at(pixel, left, 0, 16) == (0, 0, 0)
    assert viewer.delete_drawable(spheres)

    # Plain lines of width 1: uniform color, per-vertex interpolation along the
    # segment, and mask highlighting (plain lines are never lit).
    a, b = easy3d.vec3(-0.7, -0.3, 0), easy3d.vec3(-0.1, -0.3, 0)
    c, d = easy3d.vec3(0.1, -0.3, 0), easy3d.vec3(0.7, -0.3, 0)
    mid_ab, mid_cd = easy3d.vec3(-0.4, -0.3, 0), easy3d.vec3(0.4, -0.3, 0)
    lines = easy3d.LinesDrawable("plain lines")
    lines.update_vertex_buffer([a, b, c, d])
    lines.set_lighting(False)
    lines.set_uniform_coloring(easy3d.vec4(0, 1, 0, 1))
    assert viewer.add_drawable(lines)
    pixel = image("lines_plain_thin.bmp")
    assert thin(pixel, mid_ab) == (0, 255, 0) and thin(pixel, mid_cd) == (0, 255, 0)
    assert blank(pixel, mid_ab, 5)
    lines.update_color_buffer([easy3d.vec3(1, 0, 0), easy3d.vec3(0, 0, 1),
                               easy3d.vec3(0, 0, 1), easy3d.vec3(1, 0, 0)])
    lines.set_coloring_method(easy3d.State.COLOR_PROPERTY)
    pixel = image("lines_plain_colors.bmp")
    p = thin(pixel, mid_ab)
    assert p[0] > 60 and p[2] > 60 and p[1] < 60
    lines.update_highlight_mask([0.8, 0.0])
    first = image("lines_plain_range0.bmp")
    assert thin(first, mid_ab) != p and thin(first, mid_cd) == thin(pixel, mid_cd)
    lines.update_highlight_mask([])
    lines.set_selected(True)
    selected = image("lines_plain_selected.bmp")
    assert thin(selected, mid_ab) != p and thin(selected, mid_cd) != thin(pixel, mid_cd)
    lines.set_selected(False)
    # Plain lines are never lit: lines_plain_color.frag has no lit branch, so
    # enabling lighting must not change the native width-1 rasterization.
    lines.set_lighting(True)
    lit = image("lines_plain_lit.bmp")
    assert thin(lit, mid_ab) == p and thin(lit, mid_cd) == thin(pixel, mid_cd)
    lines.set_lighting(False)

    # Wide plain lines use the width-control shader: the width extends the
    # coverage, mask strengths tint individual segments, and lighting stays
    # irrelevant (plain lines are never lit).
    lines.set_line_width(9)
    pixel = image("lines_plain_wide.bmp")
    assert at(pixel, mid_ab, 0, 3) == at(pixel, mid_ab)
    assert at(pixel, mid_ab, 0, 8) == (0, 0, 0)
    lines.update_highlight_mask([0.8, 0.0])
    wide_range = image("lines_plain_wide_range.bmp")
    assert at(wide_range, mid_ab) != at(pixel, mid_ab)
    assert at(wide_range, mid_cd) == at(pixel, mid_cd)
    lines.update_highlight_mask([])
    lines.set_lighting(True)
    lit = image("lines_plain_wide_lit.bmp")
    assert at(lit, mid_ab) == at(pixel, mid_ab) and at(lit, mid_cd) == at(pixel, mid_cd)
    lines.set_lighting(False)
    assert viewer.delete_drawable(lines)

    # Cylinder impostors: selection and the highlight mask tint the final color
    # with or without lighting.
    cylinders = easy3d.LinesDrawable("cylinder lines")
    cylinders.update_vertex_buffer([a, b, c, d])
    cylinders.set_impostor_type(easy3d.LinesDrawable.CYLINDER)
    cylinders.set_line_width(15)
    cylinders.set_uniform_coloring(easy3d.vec4(0, 0, 1, 1))
    cylinders.set_material(easy3d.State.Material(easy3d.vec4(0, 0, 0, 0), easy3d.vec4(0, 0, 0, 0), 1))
    assert viewer.add_drawable(cylinders)
    pixel = image("lines_cylinder_lit.bmp")
    assert blue(at(pixel, mid_ab)) and blue(at(pixel, mid_cd))
    assert at(pixel, mid_ab, 0, 10) == (0, 0, 0)
    cylinders.update_highlight_mask([0.8, 0.0])
    lit_range = image("lines_cylinder_lit_range.bmp")
    assert at(lit_range, mid_ab) != at(pixel, mid_ab)
    assert at(lit_range, mid_cd) == at(pixel, mid_cd)
    cylinders.update_highlight_mask([])
    cylinders.set_selected(True)
    lit_selected = image("lines_cylinder_lit_selected.bmp")
    assert at(lit_selected, mid_ab) != at(pixel, mid_ab)
    cylinders.set_selected(False)
    cylinders.set_lighting(False)
    pixel = image("lines_cylinder_unlit.bmp")
    assert at(pixel, mid_ab) == (0, 0, 255) and at(pixel, mid_cd) == (0, 0, 255)
    cylinders.set_selected(True)
    unlit_selected = image("lines_cylinder_unlit_selected.bmp")
    assert at(unlit_selected, mid_ab) != (0, 0, 255) and at(unlit_selected, mid_cd) != (0, 0, 255)
    cylinders.set_selected(False)
    cylinders.update_highlight_mask([0.8, 0.0])
    unlit_range = image("lines_cylinder_unlit_range.bmp")
    assert at(unlit_range, mid_ab) != (0, 0, 255) and at(unlit_range, mid_cd) == (0, 0, 255)
    cylinders.update_highlight_mask([])
    assert viewer.delete_drawable(cylinders)

    # Cone impostors follow the same highlight contract as cylinders.
    cones = easy3d.LinesDrawable("cone lines")
    cones.update_vertex_buffer([a, b, c, d])
    cones.set_impostor_type(easy3d.LinesDrawable.CONE)
    cones.set_line_width(15)
    cones.set_lighting(False)
    cones.set_uniform_coloring(easy3d.vec4(0, 0, 1, 1))
    cones.set_material(easy3d.State.Material(easy3d.vec4(0, 0, 0, 0), easy3d.vec4(0, 0, 0, 0), 1))
    assert viewer.add_drawable(cones)
    pixel = image("lines_cone_unlit.bmp")
    assert at(pixel, mid_ab) == (0, 0, 255) and at(pixel, mid_cd) == (0, 0, 255)
    cones.update_highlight_mask([0.0, 0.8])
    cone_range = image("lines_cone_range.bmp")
    assert at(cone_range, mid_ab) == (0, 0, 255) and at(cone_range, mid_cd) != (0, 0, 255)
    cones.update_highlight_mask([])
    cones.set_selected(True)
    cone_selected = image("lines_cone_selected.bmp")
    assert at(cone_selected, mid_ab) != (0, 0, 255) and at(cone_selected, mid_cd) != (0, 0, 255)
    cones.set_selected(False)
    assert viewer.delete_drawable(cones)

    # The tutorial API path: a PointCloud built in Python exposes its default
    # "vertices" drawable, and a loaded mesh exposes "edges" (Tutorial 204).
    cloud = easy3d.PointCloud([left, right])
    assert viewer.add_model(cloud) is not None
    frame()
    vertices = cloud.renderer().get_points_drawable("vertices")
    assert vertices is not None
    vertices.set_impostor_type(easy3d.PointsDrawable.SPHERE)
    vertices.set_point_size(25)
    vertices.set_lighting(False)
    vertices.set_uniform_coloring(easy3d.vec4(0, 1, 0, 1))
    pixel = image("cloud_vertices.bmp")
    assert at(pixel, left) == (0, 255, 0) and at(pixel, right) == (0, 255, 0)
    assert viewer.delete_model(cloud)

    mesh_file = directory / "edge_mesh.off"
    mesh_file.write_text("OFF\n3 1 0\n0 -0.9 -0.6\n0 -0.9 0.6\n0 -0.3 0\n3 0 1 2\n")
    mesh = viewer.add_model(str(mesh_file))
    assert mesh is not None
    frame()
    faces = mesh.renderer().get_triangles_drawable("faces")
    edges = mesh.renderer().get_lines_drawable("edges")
    assert faces is not None and edges is not None
    faces.set_visible(False)
    edges.set_visible(True)
    edges.set_impostor_type(easy3d.LinesDrawable.CYLINDER)
    edges.set_line_width(15)
    edges.set_uniform_coloring(easy3d.vec4(0, 0, 1, 1))
    edges.set_material(easy3d.State.Material(easy3d.vec4(0, 0, 0, 0), easy3d.vec4(0, 0, 0, 0), 1))
    pixel = image("mesh_edges.bmp")
    assert blue(at(pixel, easy3d.vec3(0, -0.6, 0.3)))
    assert at(pixel, easy3d.vec3(0.5, 0.5, 0)) == (0, 0, 0)
    viewer.clear_scene()


def check_settings(offscreen):
    defaults = easy3d.RenderSettings()
    assert not defaults.shadow.enabled and defaults.shadow.map_size == 1024
    assert not defaults.ambient_occlusion.enabled and defaults.ambient_occlusion.radius_ratio > 0
    assert not defaults.eye_dome_lighting.enabled and defaults.eye_dome_lighting.strength == 1.0
    assert defaults.eye_dome_lighting.radius == 2.5 and not defaults.transparency.enabled
    assert defaults.transparency.method == easy3d.TransparencyMethod.sorted
    assert defaults.transparency.layers == 4 and defaults.clipping_planes == []
    easy3d.validate_render_settings(defaults)

    settings = easy3d.RenderSettings()
    settings.shadow.enabled = True
    settings.shadow.map_size = 2048
    settings.ambient_occlusion.enabled = True
    settings.ambient_occlusion.intensity = 0.5
    settings.eye_dome_lighting.enabled = True
    settings.transparency.enabled = True
    settings.transparency.method = easy3d.TransparencyMethod.peeling
    settings.clipping_planes = [easy3d.vec4(1, 0, 0, 0)]
    easy3d.validate_render_settings(settings, offscreen.device().capabilities())
    offscreen.set_render_settings(settings)
    round_trip = offscreen.render_settings()
    assert round_trip.shadow.map_size == 2048 and round_trip.ambient_occlusion.intensity == 0.5
    assert round_trip.eye_dome_lighting.enabled and round_trip.transparency.method == easy3d.TransparencyMethod.peeling
    assert len(round_trip.clipping_planes) == 1
    settings.shadow.map_size = 1024
    assert round_trip.shadow.map_size == 2048
    offscreen.set_render_settings(defaults)
    invalid = easy3d.RenderSettings()
    invalid.shadow.map_size = 3
    try:
        offscreen.set_render_settings(invalid)
    except ValueError:
        pass
    else:
        raise AssertionError("invalid render settings were accepted")
    unsupported = easy3d.RenderSettings()
    unsupported.shadow.enabled = True
    try:
        easy3d.validate_render_settings(unsupported, easy3d.DeviceCapabilities())
    except ValueError:
        pass
    else:
        raise AssertionError("unsupported effect passed capability validation")
    try:
        offscreen.set_clipping_planes([easy3d.vec4(1, 0, 0, 0)] * 3)
    except ValueError:
        pass
    else:
        raise AssertionError("more than two clipping planes were accepted")


def check_frame_array(array, shape, dtype):
    assert isinstance(array, np.ndarray) and array.shape == shape and array.dtype == dtype
    assert not array.flags.writeable


def check_capture(offscreen, model):
    w, h = offscreen.width(), offscreen.height()
    frames = [offscreen.capture(), offscreen.capture(1),
              offscreen.capture(1, easy3d.FrameReadback.color_depth_ids)]
    for frame in frames:
        assert (frame.width, frame.height) == (w, h)
        check_frame_array(frame.rgba, (h, w, 4), np.uint8)
        check_frame_array(frame.depth, (h, w), np.float32)
        check_frame_array(frame.ids, (h, w, 2), np.uint32)
        assert np.all(frame.depth[0] == 1)
        assert np.all(frame.ids[0] == np.uint32(0xffffffff))
        assert np.any(frame.rgba[..., 0] == 255)
        assert np.any((frame.ids[..., 0] != np.uint32(0xffffffff)) &
                      (frame.ids[..., 1] != np.uint32(0xffffffff)))
    color_only = offscreen.capture(1, easy3d.FrameReadback.color)
    assert color_only.depth.shape == (0,) and color_only.ids.shape == (0,)
    empty = easy3d.FrameImage()
    assert empty.rgba.shape == empty.depth.shape == empty.ids.shape == (0,)
    rgba = frames[0].rgba
    depth = frames[0].depth
    ids = frames[0].ids
    rgba_copy, depth_copy, ids_copy = rgba.copy(), depth.copy(), ids.copy()
    frames.clear()
    gc.collect()
    assert rgba.shape == (h, w, 4) and ids.shape == (h, w, 2)
    np.testing.assert_array_equal(rgba, rgba_copy)
    np.testing.assert_array_equal(depth, depth_copy)
    np.testing.assert_array_equal(ids, ids_copy)
    return rgba, ids


def check_graphics_device():
    context_host = easy3d.OffScreen(16, 16)
    device = easy3d.create_graphics_device(easy3d.GraphicsDeviceOptions())
    assert device.backend() in (easy3d.Backend.opengl, easy3d.Backend.vulkan)
    assert device.name() and device.capabilities() is not None
    assert device.supported_sample_counts(easy3d.PointStyle.plain)
    assert device.supported_sample_counts(easy3d.LineStyle.plain)
    options = easy3d.GraphicsDeviceOptions()
    options.use_native_large_points = False

    vertices = []
    for position in ((24, 52, 0), (56, 52, 0), (40, 24, 0)):
        vertex = easy3d.Vertex()
        vertex.position = easy3d.vec3(*position)
        vertices.append(vertex)
    geometry = easy3d.Geometry(vertices, [0, 1, 2], easy3d.Topology.triangles, [17])
    assert geometry.topology() == easy3d.Topology.triangles and geometry.primitive_ids() == [17]
    command = easy3d.DrawCommand()
    command.geometry = geometry
    command.color = easy3d.vec4(1, 0, 0, 1)
    command.object_id = 23
    assert tuple(command.viewport) == (0, 0, 0, 0)
    command.viewport = (0, 0, 80, 80)
    assert tuple(command.viewport) == (0, 0, 80, 80)
    command.model_view_projection = easy3d.screen_space_projection(80, 80)
    assert command.depth_range().x == 0 and command.depth_range().y == 1
    command.set_depth_range(easy3d.vec2(0.1, 0.9))
    assert abs(command.depth_range().x - 0.1) < 1e-4
    render = easy3d.RenderOptions()
    render.background = easy3d.vec4(0, 0, 0, 1)
    render.samples = 1
    frame = device.render(80, 80, [command], render)
    check_frame_array(frame.rgba, (80, 80, 4), np.uint8)
    assert tuple(frame.rgba[40, 40, :3]) == (255, 0, 0), tuple(frame.rgba[40, 40, :3])
    assert frame.ids[40, 40, 0] == 23 and frame.ids[40, 40, 1] == 17
    assert 0 <= frame.depth[40, 40] <= 1
    pixel = device.sample_pixel(80, 80, [command], 40, 40)
    assert pixel.id.object == 23 and pixel.id.primitive == 17
    region = device.sample_ids(80, 80, [command], 40, 40, 3, 3)
    assert any(value.object == 23 and value.primitive == 17 for value in region)
    render.readback = easy3d.FrameReadback.color
    color = device.render(80, 80, [command], render)
    assert color.depth.shape == color.ids.shape == (0,)

    points = easy3d.PointData([easy3d.vec3(-0.5, 0, 0), easy3d.vec3(0.5, 0, 0),
                               easy3d.vec3(0, 0.5, 0)], [4, 8, 12], 13)
    request = easy3d.PointSelectionRequest()
    request.points = points
    request.polygon = [easy3d.vec2(20, 20), easy3d.vec2(60, 20),
                       easy3d.vec2(60, 60), easy3d.vec2(20, 60)]
    request.words = [0]
    request.model_view_projection = easy3d.mat4(40, 0, 0, 0,
                                                0, 40, 0, 0,
                                                0, 0, -40, 0,
                                                0, 0, 0, 40)
    request.width, request.height = 80, 80
    assert device.select_points(request) == [4368]
    request.deselect = True
    request.words = [4368]
    assert device.select_points(request) == [0]
    assert not device.validation_errors()


def check_overlays_and_clipping(offscreen):
    w, h = offscreen.width(), offscreen.height()
    base = offscreen.capture(1)
    vertices = []
    for position in ((0, 0, 0), (w, 0, 0), (w, h, 0), (0, h, 0)):
        vertex = easy3d.Vertex()
        vertex.position = easy3d.vec3(*position)
        vertices.append(vertex)
    overlay = easy3d.DrawCommand()
    overlay.geometry = easy3d.Geometry(vertices, [0, 1, 2, 0, 2, 3])
    overlay.model_view_projection = easy3d.screen_space_projection(w, h)
    overlay.color = easy3d.vec4(0, 1, 0, 0.25)
    overlay.overlay = True
    offscreen.set_overlays([overlay])
    blended = offscreen.capture(1)
    center = blended.rgba[h // 2, w // 2, :3].astype(int)
    assert abs(center[0] - 191) <= 1 and abs(center[1] - 64) <= 1 and center[2] == 0, tuple(center)
    assert np.array_equal(base.ids, blended.ids) and np.array_equal(base.depth, blended.depth)
    offscreen.set_overlays([])
    offscreen.set_clipping_planes([easy3d.vec4(1, 0, 0, 0)])
    assert len(offscreen.clipping_planes()) == 1
    offscreen.set_clipping_planes([])


class Window(easy3d.Viewer):
    def __init__(self):
        super().__init__("Python Viewer", width=181, height=151, samples=4, visible=False)
        self.before = self.after = 0

    def pre_draw(self):
        self.before += 1

    def post_draw(self):
        self.after += 1


class Grid(easy3d.GridViewer):
    def __init__(self):
        super().__init__(1, 2, "Python GridViewer", width=301, height=151, visible=False)
        self.snapshots = 0

    def snapshot(self, file, scale, samples, background, expand):
        self.snapshots += 1
        return super().snapshot(file, scale, samples, background, expand)


class DrawOverride(easy3d.Viewer):
    def __init__(self):
        super().__init__("Python draw override", width=81, height=61, visible=False)
        self.draws = 0

    def draw(self):
        self.draws += 1
        return True


easy3d.initialize(False)
# Signed constructor arguments reach C++ validation instead of unsigned conversion.
for constructor, arguments in (
    (easy3d.Viewer, dict(width=-1, visible=False)),
    (easy3d.Viewer, dict(height=0, visible=False)),
    (easy3d.Viewer, dict(samples=-1, visible=False)),
    (easy3d.Viewer, dict(samples=-(2**31), visible=False)),
    (easy3d.OffScreen, dict(width=-1)),
    (easy3d.OffScreen, dict(height=0)),
    (easy3d.GridViewer, dict(rows=1, cols=2, width=-1, visible=False)),
    (easy3d.GridViewer, dict(rows=1, cols=2, samples=-1, visible=False)),
    (easy3d.GridViewer, dict(rows=-1, cols=2, width=31, height=23, visible=False)),
):
    try:
        constructor(**arguments)
    except ValueError:
        pass
    else:
        raise AssertionError("invalid signed constructor argument was accepted")

host_options = easy3d.DeviceOptions()
host_options.major = 3
host_options.minor = 3
zero_samples = easy3d.Viewer("No MSAA", width=31, height=23, samples=0, visible=False, options=host_options)
assert zero_samples.samples() == 1
del zero_samples

with tempfile.TemporaryDirectory(prefix="easy3d-python-") as directory:
    root = Path(directory)
    mesh_file = root / "triangle.off"
    mesh_file.write_text("OFF\n3 1 0\n0 -1 -1\n0 1 -1\n0 0 1\n3 0 1 2\n")
    viewer = Window()
    viewer.set_usage("")
    model = add_triangle(viewer, mesh_file)
    # Software rasterizers (for example llvmpipe under Xvfb) expose no multisample visual,
    # and the viewer reports the single sample it actually got.
    assert viewer.samples() in (1, 4) and viewer.run_frames(2) == 0
    assert viewer.before >= 2 and viewer.after == 2
    before, after = viewer.before, viewer.after
    point, found = viewer.point_under_pixel(viewer.width() // 2, viewer.height() // 2)
    assert found and abs(point.x) < 1e-4
    projected = viewer.world_to_window(point)
    restored = viewer.window_to_world(projected)
    assert sum((getattr(restored, c) - getattr(point, c)) ** 2 for c in "xyz") < 1e-8
    image = root / "viewer.bmp"
    assert viewer.snapshot(str(image), 1, 4, 1, True)
    w, h, pixel = bitmap(image)
    assert (w, h) == (viewer.framebuffer_width(), viewer.framebuffer_height())
    assert pixel(w // 2, h // 2) == (255, 0, 0)
    assert (viewer.before, viewer.after) == (before, after)
    assert viewer.models()[0] is model
    check_compatibility_wrappers(viewer)
    viewer.clear_scene()
    assert not viewer.models() and model.n_vertices() == 3

    grid = Grid()
    grid.set_usage("")
    shared = add_triangle(grid, mesh_file)
    grid.assign(0, 0, shared)
    grid.assign(0, 1, shared)
    grid.set_division_visible(False)
    assert grid.run_frames(2) == 0
    image = root / "grid.bmp"
    assert easy3d.Viewer.snapshot(grid, str(image), 1.25, 4, 1, True)
    assert grid.snapshots == 1
    w, h, pixel = bitmap(image)
    assert (w, h) == (math.ceil(grid.framebuffer_width() * 1.25), math.ceil(grid.framebuffer_height() * 1.25))
    for x in (w // 4, 3 * w // 4):
        assert pixel(x, h // 2) == (255, 0, 0)
    for x in (grid.width() // 4, 3 * grid.width() // 4):
        point, found = grid.point_under_pixel(x, grid.height() // 2)
        assert found and abs(point.x) < 1e-4
    grid.set_layout(2, 2)
    assert grid.rows() == 2 and grid.columns() == 2
    grid.clear_scene()
    assert shared.n_vertices() == 3

    offscreen = easy3d.OffScreen(101, 77)
    model = add_triangle(offscreen, mesh_file)
    image = root / "offscreen.bmp"
    assert offscreen.render(str(image), 1, 4, 1, True)
    w, h, pixel = bitmap(image)
    assert (w, h) == (101, 77) and pixel(w // 2, h // 2) == (255, 0, 0)
    check_settings(offscreen)
    rgba, ids = check_capture(offscreen, model)
    check_overlays_and_clipping(offscreen)
    assert offscreen.delete_model(model) and not offscreen.models()
    assert model.n_vertices() == 3
    del offscreen
    gc.collect()
    assert rgba.shape == (77, 101, 4) and ids.shape == (77, 101, 2)

    check_graphics_device()
    check_mesh_states(root)
    check_raster_states(root)
    check_point_line_states(root)
    check_ownership(root)

    override = DrawOverride()
    override.set_usage("")
    assert override.run_frames(2) == 0 and override.draws == 2
    del model, shared, grid, viewer, override
    gc.collect()
print("Packaged Python Viewer, GridViewer and OffScreen passed")
