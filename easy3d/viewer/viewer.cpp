/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

#include <easy3d/viewer/viewer.h>

// Standard headers used by the backend-independent section below.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>


// Headers shared by both backends.
#include <easy3d/core/model.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/graph.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/frustum.h>
#include <easy3d/renderer/backends/presentation_device.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_lines_2D.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/fileio/point_cloud_io.h>
#include <easy3d/fileio/point_cloud_io_ptx.h>
#include <easy3d/fileio/graph_io.h>
#include <easy3d/fileio/surface_mesh_io.h>
#include <easy3d/fileio/poly_mesh_io.h>
#include <easy3d/fileio/ply_reader_writer.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/setting.h>
#include <easy3d/util/dialogs.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/resource.h>
#include <easy3d/renderer/text_layout.h>
#include <easy3d/renderer/drawable_renderer.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/backends/clipping.h>
#include <easy3d/util/timer.h>

#ifdef EASY3D_HAS_VULKAN
// vulkan.h must precede glfw3.h (first pulled in by viewer_loop.h): GLFW declares
// glfwCreateWindowSurface only when VK_VERSION_1_0 is defined.
#include <vulkan/vulkan.h>
#endif
#include <easy3d/viewer/backends/glfw_runtime.h>
#include <easy3d/viewer/backends/viewer_loop.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h> // for glfw functions

#ifdef EASY3D_HAS_VULKAN
#include <easy3d/renderer/backends/vulkan/surface.h>
#else
#include <easy3d/viewer/grid_viewer.h>
// Backend-private GL helpers stay inside this implementation; the public
// renderer/opengl*.h facades are gone.
#include <easy3d/renderer/backends/opengl/opengl.h>
#include <easy3d/renderer/backends/opengl/opengl_error.h>
#include <easy3d/renderer/backends/opengl/opengl_util.h>
#include <easy3d/core/matrix.h>
#endif


namespace easy3d {
    struct Viewer::ImplBase {
        std::vector<graphics::DrawCommand> overlays;
        bool overlays_foreground = false;
        std::vector<graphics::DrawCommand> viewer_overlays;
        std::vector<graphics::DrawCommand> viewer_3d_overlays;

        vec2 pivot_pixel = vec2(0);
        std::chrono::steady_clock::time_point pivot_expires;
        mutable std::shared_ptr<const graphics::Geometry> corner_axes_geometry;
        mutable std::vector<graphics::DrawCommand> corner_axes_commands;
        // Insets of the corner HUD (the Easy3D logo and the corner axes), in framebuffer pixels.
        int hud_inset_left = 0;
        int hud_inset_top = 0;
        int hud_inset_bottom = 0;

        RenderSettings render_settings;
        mutable std::vector<vec4> effective_planes;

        // Snapshot dimensions describe the full output; overlay_tile_ selects the
        // rectangle rasterized by the current draw().
        struct SnapshotFrame {
            bool active = false;
            int width = 0, height = 0;
            unsigned samples = 1;
            vec4 background = vec4(0);
            graphics::FrameImage image;
        } snapshot;

        virtual ~ImplBase() = default;
        virtual bool submit(const std::vector<graphics::DrawCommand> &commands,
                            const graphics::RenderOptions &options) = 0;
    };

    namespace {
        const char *const default_manual =
            "--------------------------------------------------------------\n"
            " Easy3D Viewer Usage (Shortcuts might be overridden):         \n"
            "--------------------------------------------------------------\n"
            "  F1:                      Show help                                          \n"
            "  F2:                      Toggle animation (if available)                    \n"
            "  Ctrl + 'o':              Open file                                          \n"
            "  Ctrl + 's':              Save file                                          \n"
            "  Fn + Delete:             Delete current model                               \n"
            "  '<' or '>':              Switch between models                              \n"
            "  's':                     Take a snapshot                                    \n"
            "  'p':                     Switch between perspective and orthographic projections\n"
            "  Ctrl + 'f':              Toggle frame rate display                          \n"
            "  'a':                     Toggle axes visibility                             \n"
            "  Alt + 'c':               Toggle clipping plane                              \n"
            "  Alt + 'v':               Toggle clipping plane visibility                   \n"
            "  Alt + 'x':               Toggle cross-section                               \n"
            "  Alt + Left drag:         Rotate the clipping plane                          \n"
            "  Alt + Right drag:        Move the clipping plane along its normal           \n"
            "  Left drag:               Rotate the camera                                  \n"
            "  Right drag:              Move the camera                                    \n"
            "  'x' + Left drag:         Rotate the camera around the horizontal axis       \n"
            "  'x' + Right drag:        Move the camera along the horizontal axis          \n"
            "  'y' + Left drag:         Rotate the camera around the vertical axis         \n"
            "  'y' + Right drag:        Move the camera along the vertical axis            \n"
            "  'o' + Left drag:         Rotate the camera around the ortho-screen axis     \n"
            "  Middle button or Wheel:  Zoom in/out                                        \n"
            "  Ctrl + '+'/'-':          Zoom in/out                                        \n"
            "  Left/Right Arrow:        Turn camera left/right                             \n"
            "  Ctrl + Left/Right Arrow: Move camera left/right                             \n"
            "  Up/Down Arrow:           Move camera forward/backward                       \n"
            "  Ctrl + Up/Down Arrow:    Move camera up/down                                \n"
            "  Ctrl + 'c':              Copy current view status to clipboard              \n"
            "  Ctrl + 'v':              Restore view status from clipboard                 \n"
            "  'f':                     Fit screen (all models)                            \n"
            "  'c':                     Fit screen (current model only)                    \n"
            "  'z' + Left click:        Zoom to target point on model                      \n"
            "  'z' + Right click:       Zoom to fit screen                                 \n"
            "  Shift + Left click:      Define a target point on model                     \n"
            "  Shift + Right click:     Undefine the target point (if any) on model        \n"
            "  Ctrl + Left drag:        Zoom to fit region                                 \n"
            "  '-'/'=':                 Decrease/Increase point size                       \n"
            "  '['/']':                 Decrease/Increase line width                       \n"
            "  'b':                     Toggle borders visibility                          \n"
            "  'e':                     Toggle edges visibility                            \n"
            "  'v':                     Toggle vertices visibility                         \n"
            "  'l':                     Toggle locked vertices visibility                  \n"
            "  'm':                     Toggle smooth shading (for SurfaceMesh)            \n"
            "  'd':                     Print model information                            \n"
            "  Space:                   Align camera with world axes                       \n"
            "  Escape / Alt + F4:       Close viewer (asks first)                         \n"
            "-------------------------------------------------------------------";

        // Shared by both backends so they cannot drift apart.
        using detail::QueryContext;
        // OpenGL calls need the window's context current; Vulkan has no such notion.
        void make_current(GLFWwindow *window) {
#ifndef EASY3D_HAS_VULKAN
            glfwMakeContextCurrent(window);
#else
            (void)window;
#endif
        }

        bool is_valid_sample_count(unsigned samples) { // powers of two up to 64
            return samples && samples <= 64 && !(samples & (samples - 1));
        }

        std::string window_title(const std::string &title) {
#ifndef NDEBUG
            return title + " - Debug Version";
#else
            return title;
#endif
        }

        // Z up, looking along -X: the default orientation of every viewer camera.
        void set_default_camera_orientation(Camera &camera) {
            camera.set_up_vector(vec3(0, 0, 1));
            camera.set_view_direction(vec3(-1, 0, 0));
        }
    }

#ifndef EASY3D_HAS_VULKAN
    struct Viewer::Impl : Viewer::ImplBase {
        Viewer &owner;
        explicit Impl(Viewer &viewer) : owner(viewer) {}
        std::shared_ptr<detail::GlfwRuntime> runtime;
        std::unique_ptr<graphics::DrawableRenderer> drawable_renderer;

        // Created on first use: it owns GL resources, so it needs a current context.
        graphics::DrawableRenderer &drawables() {
            if (!drawable_renderer)
                drawable_renderer.reset(new graphics::DrawableRenderer);
            return *drawable_renderer;
        }
        void clear_drawables() { drawable_renderer.reset(); }
        std::unique_ptr<graphics::RenderDevice> query_device;
        float dpi_scaling = 1.0f;

        bool submit(const std::vector<graphics::DrawCommand> &commands,
                    const graphics::RenderOptions &options) override;
    };
#endif

    namespace {
        // Light-space data for a declarative shadow frame. Computing it here keeps
        // the settings path independent of backend-specific legacy effect classes.
        struct SettingsShadowFrame {
            mat4 shadow_matrix;
            std::vector<vec3> background_corners;
            vec4 background_color = vec4(0);
            unsigned shadow_map_size = 1024;
            float darkness = 0;
            float softness = 0;
            float light_near = 1;
            float light_far = 2;
        };

        bool compute_settings_shadow_frame(const Camera &camera, const ShadowSettings &settings,
                                           SettingsShadowFrame &data) {
            if (!settings.enabled)
                return false;

            Frustum camera_frustum(Frustum::PERSPECTIVE);
            camera_frustum.set_perspective(float(camera.field_of_view()) + 0.2f,
                                           float(camera.aspect_ratio()),
                                           float(camera.z_near()), float(camera.z_far()));
            const vec3 &position = camera.position();
            camera_frustum.orient(position, position + camera.view_direction(), camera.up_vector());

            Frustum light_frustum(Frustum::PERSPECTIVE);
            const vec3 &center = camera.scene_center();
            const mat3 transform = transform::normal_matrix(inverse(camera.model_view_matrix()));
            vec3 direction = normalize(transform * vec3(-vec3(setting::light_position)));
            const float radius = camera.scene_radius();
            const vec3 light_position = center - direction * radius * std::max(1.1f, settings.light_distance);
            light_frustum.orient(light_position, center, transform * vec3(0, 1, 0));

            float max_z = -std::numeric_limits<float>::max();
            float min_z = std::numeric_limits<float>::max();
            const mat4 light_view = light_frustum.view_matrix();
            const vec4 center_in_light = light_view * vec4(center, 1.0f);
            max_z = std::max(max_z, center_in_light.z + radius);
            min_z = std::min(min_z, center_in_light.z - radius);
            if (!settings.virtual_background) {
                for (const auto &point : camera_frustum.vertices()) {
                    const vec4 projected = light_view * vec4(point, 1.0f);
                    min_z = std::min(min_z, projected.z);
                }
            }
            float near_distance = -max_z;
            float far_distance = -min_z;
            far_distance = std::min(far_distance, near_distance + radius * 10.0f);

            float max_x = -std::numeric_limits<float>::max();
            float max_y = -std::numeric_limits<float>::max();
            light_frustum.set_ortho(-1.0f, 1.0f, -1.0f, 1.0f, near_distance, far_distance);
            const mat4 initial_shadow_matrix = light_frustum.projection_matrix() * light_view;
            const vec4 center_projected = initial_shadow_matrix * vec4(center, 1.0f);
            max_x = std::max(max_x, center_projected.x + radius);
            max_y = std::max(max_y, center_projected.y + radius);
            near_distance = std::max(near_distance, 0.001f);
            light_frustum.set_frustum(max_x * 2.0f, max_y * 2.0f, near_distance, far_distance);

            if (settings.virtual_background) {
                const vec3 normal = normalize(transform * vec3(setting::light_position));
                const float offset = radius * 0.002f;
                const vec3 background_center = light_frustum.far_center() + normal * offset;
                const vec3 up = light_frustum.up_vector();
                const vec3 dx = normalize(cross(up, normal)) * light_frustum.far_width();
                const vec3 dy = normalize(up) * light_frustum.far_height();
                data.background_corners = {background_center - dx - dy, background_center + dx - dy,
                                           background_center + dx + dy, background_center - dx + dy};
            } else
                data.background_corners.clear();

            const mat4 clip_to_texture(
                vec4(0.5f, 0.0f, 0.0f, 0.0f),
                vec4(0.0f, 0.5f, 0.0f, 0.0f),
                vec4(0.0f, 0.0f, 0.5f, 0.0f),
                vec4(0.5f, 0.5f, 0.5f, 1.0f)
            );
            data.shadow_matrix = clip_to_texture * light_frustum.projection_matrix() * light_view;
            data.background_color = settings.virtual_background_color;
            data.shadow_map_size = settings.map_size;
            data.darkness = settings.darkness;
            data.softness = settings.softness;
            data.light_near = light_frustum.near_distance();
            data.light_far = light_frustum.far_distance();
            return true;
        }

        // Crop a command by transforming clip coordinates, not by shrinking its
        // viewport (which would rescale geometry and can exceed backend viewport limits).
        bool remap_command_to_tile_impl(graphics::DrawCommand &command, ivec4 viewport, ivec4 tile) {
            const int left = std::max(tile.x, viewport.x), top = std::max(tile.y, viewport.y);
            const int right = std::min(tile.x + tile.z, viewport.x + viewport.z);
            const int bottom = std::min(tile.y + tile.w, viewport.y + viewport.w);
            if (right <= left || bottom <= top)
                return false;
            const int width = right - left, height = bottom - top;
            const float scale_x = float(viewport.z) / float(width);
            const float scale_y = float(viewport.w) / float(height);
            const float offset_x = (2.0f * float(viewport.x - left) + float(viewport.z)) / float(width) - 1.0f;
            const float offset_y = (2.0f * float(viewport.y - top) + float(viewport.w)) / float(height) - 1.0f;
            mat4 clip = mat4::identity();
            clip(0, 0) = scale_x;
            clip(0, 3) = offset_x;
            clip(1, 1) = scale_y;
            clip(1, 3) = offset_y;
            command.model_view_projection = clip * command.model_view_projection;
            command.projection = clip * command.projection;
            // Settings effects are attached after GridViewer cells are cropped, so
            // retain the tile-to-output transform for their later shadow matrix.
            command.shadow_matrix = command.shadow_matrix * inverse(clip);
            command.viewport = ivec4(left - tile.x, top - tile.y, width, height);
            return true;
        }

        // Effect shaders interpret UVs in their render target, so map each tile's
        // clip rectangle back into the full snapshot projection.
        mat4 projection_for_region(const mat4 &projection, ivec2 origin, ivec2 size, ivec2 output_size) {
            if (origin.x == 0 && origin.y == 0 && size.x == output_size.x && size.y == output_size.y)
                return projection;
            mat4 result = projection;
            const float scale_x = float(size.x) / float(output_size.x);
            const float scale_y = float(size.y) / float(output_size.y);
            const float offset_x = (2.0f * float(origin.x) + float(size.x)) / float(output_size.x) - 1.0f;
            const float offset_y = (2.0f * float(origin.y) + float(size.y)) / float(output_size.y) - 1.0f;
            for (int col = 0; col < 4; ++col) {
                result(0, col) = (projection(0, col) - offset_x * projection(3, col)) / scale_x;
                result(1, col) = (projection(1, col) - offset_y * projection(3, col)) / scale_y;
            }
            return result;
        }

        // Shadow lookup reconstructs full-image clip coordinates from tile-local UVs.
        mat4 shadow_matrix_for_region(const mat4 &matrix, ivec2 origin, ivec2 size, ivec2 output_size) {
            if (origin.x == 0 && origin.y == 0 && size.x == output_size.x && size.y == output_size.y)
                return matrix;
            const float scale_x = float(size.x) / float(output_size.x);
            const float scale_y = float(size.y) / float(output_size.y);
            const float offset_x = (2.0f * float(origin.x) + float(size.x)) / float(output_size.x) - 1.0f;
            const float offset_y = (2.0f * float(origin.y) + float(size.y)) / float(output_size.y) - 1.0f;
            mat4 local_to_output = mat4::identity();
            local_to_output(0, 0) = scale_x;
            local_to_output(0, 3) = offset_x;
            local_to_output(1, 1) = scale_y;
            local_to_output(1, 3) = offset_y;
            return matrix * local_to_output;
        }

        // This is the only builder of settings-driven effect commands. Both viewers
        // submit the result through graphics::RenderDevice; capture() never calls it.
        void build_settings_effects(std::vector<graphics::DrawCommand> &commands, const Camera &cam,
                                     int width, int height, const RenderSettings &settings,
                                     ivec4 tile = ivec4(0), ivec2 output_size = ivec2(0)) {
            if (width <= 0 || height <= 0)
                return;
            if (output_size.x <= 0 || output_size.y <= 0)
                output_size = ivec2(width, height);
            const ivec2 origin(tile.x, tile.y);
            const ivec2 size(width, height);
            if (settings.shadow.enabled) {
                SettingsShadowFrame data;
                if (compute_settings_shadow_frame(cam, settings.shadow, data)) {
                    const mat4 clip_to_shadow = data.shadow_matrix * inverse(cam.model_view_projection_matrix());
                    for (auto &command : commands) {
                        if (command.overlay || !command.geometry ||
                            command.geometry->topology() != graphics::Topology::triangles)
                            continue;
                        command.shadow_caster = true;
                        command.shadow_matrix = clip_to_shadow * command.shadow_matrix;
                        command.shadow_map_size = data.shadow_map_size;
                    }
                    if (!data.background_corners.empty()) {
                        std::vector<graphics::Vertex> vertices(4);
                        for (unsigned i = 0; i < 4; ++i)
                            vertices[i].position = data.background_corners[i];
                        graphics::DrawCommand background;
                        background.geometry = std::make_shared<graphics::Geometry>(
                            std::move(vertices), std::vector<uint32_t>{0, 1, 2, 0, 2, 3});
                        background.color = data.background_color;
                        background.object_id = UINT32_MAX;
                        background.model_view_projection = cam.model_view_projection_matrix();
                        background.shadow_background = true;
                        background.shadow_matrix = clip_to_shadow;
                        background.shadow_map_size = data.shadow_map_size;
                        if (tile.z > 0 && tile.w > 0)
                            remap_command_to_tile_impl(background, ivec4(0, 0, output_size.x, output_size.y), tile);
                        commands.push_back(std::move(background));
                    }
                    commands.insert(commands.begin(),
                                    graphics::shape::draw_shadow(unsigned(width), unsigned(height),
                                                                 shadow_matrix_for_region(clip_to_shadow, origin, size,
                                                                                          output_size),
                                                                 data.darkness, data.softness, data.light_near,
                                                                 data.light_far, data.shadow_map_size));
                }
            }
            if (settings.ambient_occlusion.enabled) {
                const auto &ao = settings.ambient_occlusion;
                const float radius = std::max(cam.scene_radius() * ao.radius_ratio, 1e-4f);
                commands.insert(commands.begin(),
                                graphics::shape::draw_ambient_occlusion(
                                        unsigned(width), unsigned(height), radius, ao.bias, ao.intensity,
                                        projection_for_region(cam.projection_matrix(), origin, size, output_size)));
            }
            if (settings.eye_dome_lighting.enabled) {
                float z_near, z_far;
                if (cam.type() == Camera::PERSPECTIVE) {
                    z_near = cam.z_near();
                    z_far = cam.z_far();
                } else {
                    const float radius = cam.scene_radius();
                    z_near = 2.0f * radius;
                    z_far = 10.0f * radius;
                }
                commands.insert(commands.begin(),
                                graphics::shape::draw_eye_dome_lighting(
                                        unsigned(width), unsigned(height), z_near, z_far,
                                        settings.eye_dome_lighting.radius,
                                        settings.eye_dome_lighting.strength));
            }
        }

        // Portable guide for the process-wide clipping plane. It replaces the
        // native ClippingPlane::draw() path on both backends so snapshots, captures,
        // queries and live frames all compose the same command stream.
        std::vector<graphics::DrawCommand> clipping_guide_commands(const Camera &cam, int width, int height) {
            const ClippingPlane &plane = *ClippingPlane::instance();
            if (!plane.is_enabled() || !plane.is_visible() || width <= 0 || height <= 0 || !plane.manipulator())
                return {};
            const float radius = plane.scene_radius();
            const std::vector<vec3> corners{vec3(-radius, -radius, 0), vec3(radius, -radius, 0),
                                            vec3(radius, radius, 0), vec3(-radius, radius, 0)};
            std::vector<graphics::Vertex> vertices;
            for (unsigned i : {0u, 1u, 2u, 0u, 2u, 3u}) {
                graphics::Vertex vertex;
                vertex.position = corners[i];
                vertices.push_back(vertex);
            }
            const mat4 mvp = cam.model_view_projection_matrix() * plane.manipulator()->frame()->matrix();
            graphics::DrawCommand fill;
            fill.geometry = std::make_shared<graphics::Geometry>(std::move(vertices));
            fill.model_view_projection = mvp;
            fill.color = plane.color();
            fill.object_id = UINT32_MAX;
            fill.overlay = fill.overlay_depth_test = true;

            const std::vector<vec3> edges{corners[0], corners[1], corners[1], corners[2],
                                          corners[2], corners[3], corners[3], corners[0]};
            auto wire = graphics::shape::draw_lines_3d(edges, std::vector<vec3>(8, vec3(1)), mvp,
                                                       unsigned(width), unsigned(height));
            wire.color = plane.color();
            wire.object_id = UINT32_MAX;
            return {fill, wire};
        }

        void report_dropped_fragments(const graphics::RenderDevice &device,
                                      graphics::TransparencyMethod method) {
            const auto dropped = device.oit_dropped_fragments();
            if (method == graphics::TransparencyMethod::linked_lists && dropped > 0)
                LOG_N_TIMES(1, WARNING) << "per-pixel linked lists dropped " << dropped
                                        << " transparent fragments; increase RenderSettings::transparency.layers";
        }

        int picked_face_index(SurfaceMesh *mesh, const Drawable *drawable, std::uint32_t primitive) {
            if (!mesh || !drawable || primitive == UINT32_MAX)
                return -1;
            // Source provenance is authoritative; it preserves original face handles
            // across triangulation and explicit custom-drawable mappings.
            const auto &faces = drawable->buffer_data().source_faces;
            if (primitive < faces.size() && faces[primitive] >= 0) {
                const SurfaceMesh::Face face(faces[primitive]);
                if (mesh->is_valid(face) && !mesh->is_deleted(face))
                    return int(face.idx());
            }
            // Buffer edits invalidate provenance. The face property still maps the
            // unchanged draw order for the default surface drawable.
            const auto *renderer = mesh->renderer();
            if (!renderer || renderer->get_triangles_drawable("faces", false) != drawable)
                return -1;
            const auto ranges = mesh->get_face_property<std::pair<int, int> >("f:triangle_range");
            if (!ranges)
                return -1;
            for (auto face : mesh->faces()) {
                const auto range = ranges[face];
                if (range.first >= 0 && primitive >= std::uint32_t(range.first) &&
                    primitive <= std::uint32_t(range.second))
                    return int(face.idx());
            }
            return -1;
        }
    }

    void Viewer::validate_render_settings_for_presentation() const {
        validate_render_settings(render_settings());
    }

    void Viewer::strip_settings_transparency(std::vector<graphics::DrawCommand> &commands,
                                             const std::vector<DrawSource> &sources,
                                             const std::vector<graphics::DrawCommand> &source_commands) const {
        if (!render_settings().transparency.enabled)
            return;
        for (size_t i = 0; i < commands.size(); ++i) {
            auto &command = commands[i];
            if (command.overlay || !command.geometry ||
                command.geometry->topology() != graphics::Topology::triangles)
                continue;
            command.transparent = false;
            // Source-mapped commands use compact IDs, while raw capture keeps
            // model/standalone IDs. Match by command position, not by those IDs.
            if (i >= source_commands.size())
                continue;
            const auto id = source_commands[i].object_id;
            if (id < sources.size() && sources[id].drawable)
                command.color.w = sources[id].drawable->color().w;
        }
    }

    RenderSettings Viewer::presentation_render_settings() const {
        RenderSettings result = render_settings();
        const auto capabilities = device().capabilities();
        if (result.shadow.enabled && !capabilities.shadow) {
            LOG_N_TIMES(1, WARNING) << "device does not support shadows; ignoring RenderSettings shadow";
            result.shadow.enabled = false;
        }
        if (result.ambient_occlusion.enabled && !capabilities.ambient_occlusion) {
            LOG_N_TIMES(1, WARNING) << "device does not support ambient occlusion; ignoring RenderSettings ambient occlusion";
            result.ambient_occlusion.enabled = false;
        }
        if (result.eye_dome_lighting.enabled && !capabilities.eye_dome_lighting) {
            LOG_N_TIMES(1, WARNING) << "device does not support eye-dome lighting; ignoring RenderSettings eye_dome_lighting";
            result.eye_dome_lighting.enabled = false;
        }
        if (result.transparency.enabled) {
            const auto &supported = capabilities.transparency_methods;
            const auto requested = result.transparency.method;
            if (std::find(supported.begin(), supported.end(), requested) == supported.end()) {
                graphics::TransparencyMethod fallback = graphics::TransparencyMethod::sorted;
                bool found = false;
                for (auto candidate : {graphics::TransparencyMethod::sorted, graphics::TransparencyMethod::average,
                                       graphics::TransparencyMethod::peeling,
                                       graphics::TransparencyMethod::linked_lists}) {
                    if (std::find(supported.begin(), supported.end(), candidate) != supported.end()) {
                        fallback = candidate;
                        found = true;
                        break;
                    }
                }
                LOG_N_TIMES(1, WARNING) << "device does not support the requested transparency method; "
                                        << (found ? "using a supported method" : "using sorted transparency");
                result.transparency.method = fallback;
            }
        }
        return result;
    }

    bool Viewer::remap_command_to_tile(graphics::DrawCommand &command, ivec4 viewport, ivec4 tile) {
        return remap_command_to_tile_impl(command, viewport, tile);
    }

    void Viewer::ensure_text_layout_engine() const {
        if (fonts_tried_)
            return;
        fonts_tried_ = true;
        try {
            text_layout_.reset(new graphics::TextLayoutEngine);
            text_layout_->add_font(file_system::append_path(resource::directory(), "fonts/en_Earth-Normal.ttf"));
            text_layout_->add_font(file_system::append_path(resource::directory(), "fonts/en_Roboto-Medium.ttf"));
        } catch (const std::exception &e) {
            text_layout_.reset();
            LOG(WARNING) << "Viewer HUD font unavailable: " << e.what();
        }
    }

} // namespace easy3d

#ifdef EASY3D_HAS_VULKAN
namespace easy3d {
    struct Viewer::Impl : Viewer::ImplBase {
        std::unique_ptr<graphics::RenderDevice> device;
        Viewer &owner;
        explicit Impl(Viewer &viewer) : owner(viewer) {}
        std::shared_ptr<Window> window_host;
        graphics::DrawableRenderer drawable_renderer;

        graphics::DrawableRenderer &drawables() { return drawable_renderer; }
        void clear_drawables() { drawable_renderer.clear(); }

        bool submit(const std::vector<graphics::DrawCommand> &commands,
                    const graphics::RenderOptions &options) override {
            int width = 0, height = 0;
            owner.frame_size(width, height);
            if (width <= 0 || height <= 0)
                return false;
            if (!snapshot.active) {
                auto *presenter = dynamic_cast<graphics::detail::PresentationDevice *>(device.get());
                if (!presenter)
                    throw std::logic_error("Vulkan viewer device does not support window presentation");
                const bool presented =
                    presenter->present(unsigned(width), unsigned(height), commands, options);
                report_dropped_fragments(*device, options.transparency);
                return presented;
            }
            snapshot.image = device->render(unsigned(width), unsigned(height), commands, options);
            report_dropped_fragments(*device, options.transparency);
            return true;
        }

        graphics::FrameImage capture(const Camera &cam,
                                     const vec4 &bg,
                                     unsigned samples = 1,
                                     int width = 0,
                                     int height = 0,
                                     bool include_hud = true,
                                     graphics::FrameReadback readback = graphics::FrameReadback::color_depth_ids) const {
            if (!width)
                width = cam.screen_width();
            if (!height)
                height = cam.screen_height();
            graphics::RenderOptions options;
            options.background = bg;
            options.samples = samples;
            options.readback = readback;
            auto commands = owner.frame_commands(cam, width, height, nullptr, include_hud);
            // GridViewer::draw_commands() remaps IDs when sources are requested;
            // capture() must keep the model/standalone IDs used by pick(). Recover
            // drawable colors from a parallel source-mapped command list without
            // changing the IDs in the captured command list.
            std::vector<DrawSource> sources;
            std::vector<graphics::DrawCommand> source_commands;
            if (owner.render_settings().transparency.enabled) {
                if (const auto *multi = dynamic_cast<const GridViewer *>(&owner))
                    source_commands = multi->draw_commands(cam, width, height, &sources);
                else
                    source_commands = owner.draw_commands(cam, width, height, &sources);
            }
            owner.strip_settings_transparency(commands, sources, source_commands);
            return device->render(uint32_t(width), uint32_t(height), std::move(commands), options);
        }
    };

    struct Viewer::Window {
        std::shared_ptr<detail::GlfwRuntime> runtime;
        GLFWwindow *handle = nullptr;
        std::string title;
        int width, height;
        unsigned samples;
        // Vulkan expresses "no MSAA" as VK_SAMPLE_COUNT_1_BIT, which is what this field
        // holds: the constructor's 0 (the OpenGL spelling of no multisampling) and a
        // request of 1 both normalize to the single sample count. The OpenGL backend
        // needs the opposite translation, done in Viewer::create_window().
        Window(const std::string &text, int w, int h, int sample_count, bool full_screen, bool visible, bool resizable)
            : title(text), width(w), height(h), samples(sample_count > 1 ? unsigned(sample_count) : 1u) {
            if (w <= 0 || h <= 0)
                throw std::invalid_argument("window dimensions must be positive");
            if (sample_count < 0 || (sample_count && !is_valid_sample_count(unsigned(sample_count))))
                throw std::invalid_argument("invalid viewer sample count");
            runtime = detail::GlfwRuntime::acquire(true);
            if (!glfwVulkanSupported())
                throw std::runtime_error("GLFW could not find Vulkan loader/driver support");
            glfwDefaultWindowHints();
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
            // A requested window appears with its first frame (draw_frame()), never empty. A
            // full-screen window shows at once.
            glfwWindowHint(GLFW_VISIBLE, visible && full_screen ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_RESIZABLE, resizable ? GLFW_TRUE : GLFW_FALSE);
            GLFWmonitor *monitor = nullptr;
            if (full_screen) {
                monitor = glfwGetPrimaryMonitor();
                const GLFWvidmode *mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
                if (!mode)
                    throw std::runtime_error("no monitor available for a full-screen window");
                width = mode->width;
                height = mode->height;
            }
            const std::string title_str = window_title(title);
            handle = glfwCreateWindow(width, height, title_str.c_str(), monitor, nullptr);
            if (!handle)
                throw std::runtime_error("could not create a GLFW Vulkan window");
        }
        ~Window() {
            if (handle)
                glfwDestroyWindow(handle);
        }
        std::unique_ptr<graphics::RenderDevice> device(const DeviceOptions &options) {
            uint32_t count = 0;
            const char **required = glfwGetRequiredInstanceExtensions(&count);
            if (!required || !count)
                throw std::runtime_error("GLFW has no Vulkan surface extensions for this platform");
            graphics::backends::vulkan::VulkanSurface surface;
            surface.loader = runtime->vulkan_loader();
            for (uint32_t i = 0; i < count; ++i)
                surface.instance_extensions.emplace_back(required[i]);
            surface.create = [this](VkInstance instance, VkSurfaceKHR *result) {
                return glfwCreateWindowSurface(instance, handle, nullptr, result);
            };
            graphics::DeviceOptions device_options;
            device_options.validation = options.validation;
            device_options.sync_validation = options.sync_validation;
            device_options.profiling = options.profiling;
            device_options.use_native_large_points = options.use_native_large_points;
            device_options.device_name = options.device_name;
            return graphics::backends::vulkan::create_vulkan_window_device(surface, device_options);
        }
        int modifiers() const {
            return detail::GlfwRuntime::modifiers(handle);
        }
        template <class Function> static void dispatch(GLFWwindow *handle, const Function &call) noexcept {
            auto *viewer = static_cast<Viewer *>(glfwGetWindowUserPointer(handle));
            if (!viewer)
                return;
            try {
                call(*viewer);
            } catch (...) {
                viewer->callback_error_ = std::current_exception();
                glfwSetWindowShouldClose(handle, GLFW_TRUE);
            }
        }
        void callbacks(Viewer *viewer) {
            glfwSetWindowUserPointer(handle, viewer);
            glfwSetWindowRefreshCallback(handle, [](GLFWwindow *w) { dispatch(w, [](Viewer &v) { v.update(); }); });
            // Native events use logical window coordinates, identical to OpenGL; the
            // shared ViewerBase routers own all input state and event ordering.
            glfwSetCursorPosCallback(handle, [](GLFWwindow *w, double px, double py) {
                dispatch(w, [&](Viewer &v) {
                    v.handle_cursor_pos(int(px), int(py), detail::GlfwRuntime::modifiers(w));
                });
            });
            glfwSetMouseButtonCallback(handle, [](GLFWwindow *w, int button, int action, int mods) {
                dispatch(w, [&](Viewer &v) {
                    double px, py;
                    glfwGetCursorPos(w, &px, &py);
                    v.handle_mouse_button(int(px), int(py), button, action, mods);
                });
            });
            glfwSetScrollCallback(handle, [](GLFWwindow *w, double dx, double dy) {
                dispatch(w, [&](Viewer &v) {
                    double px, py;
                    glfwGetCursorPos(w, &px, &py);
                    v.handle_scroll(int(px), int(py), dx, dy);
                });
            });
            glfwSetKeyCallback(handle, [](GLFWwindow *w, int key, int, int action, int mods) {
                dispatch(w, [&](Viewer &v) { v.handle_key(key, action, mods); });
            });
            glfwSetCharCallback(handle, [](GLFWwindow *w, unsigned int code) {
                dispatch(w, [&](Viewer &v) { v.handle_character(code); });
            });
            glfwSetDropCallback(handle, [](GLFWwindow *w, int count, const char **files) {
                dispatch(w, [&](Viewer &v) {
                    std::vector<std::string> names;
                    for (int i = 0; i < count; ++i)
                        names.emplace_back(files[i]);
                    v.handle_drop(names);
                });
            });
            glfwSetWindowFocusCallback(handle, [](GLFWwindow *w, int focused) {
                dispatch(w, [&](Viewer &v) { v.handle_focus(focused != 0); });
            });
            glfwSetFramebufferSizeCallback(handle, [](GLFWwindow *w, int, int) {
                dispatch(w, [&](Viewer &v) {
                    int width, height;
                    glfwGetWindowSize(w, &width, &height);
                    v.callback_event_resize(width, height);
                });
            });
            // // The close button asks the same question as the keys: clear the close flag the
            // // window system has just set, and let the next frame ask.
            // glfwSetWindowCloseCallback(handle, [](GLFWwindow *w) {
            //     dispatch(w, [w](Viewer &v) {
            //         glfwSetWindowShouldClose(w, GLFW_FALSE);
            //         v.request_close_confirmation();
            //     });
            // });
        }
    };
} // namespace easy3d
#endif


//============================================================================
// Backend-independent implementation.
//
// Frame assembly, HUD construction, model/drawable management and file IO are
// shared. Context/device binding, capture, picking, window creation and target
// submission live in the backend sections that follow.
//============================================================================
namespace easy3d {
    void Viewer::resize_render_target(int w, int h) {
        if (w <= 0 || h <= 0)
            throw std::invalid_argument("offscreen dimensions must be positive");
        framebuffer_width_ = w;
        framebuffer_height_ = h;
        if (!window_) {
            width_ = w;
            height_ = h;
        }
        // The camera always carries logical window dimensions (framebuffer pixels
        // are GPU-only). For an offscreen canvas logical units equal pixels.
        int cw, ch;
        viewer_size(cw, ch);
        camera()->set_screen_width_and_height(cw, ch);
    }

    const RenderSettings &Viewer::backend_render_settings() const {
        return impl_->render_settings;
    }

    const std::vector<vec4> &Viewer::backend_clipping_planes() const {
        impl_->effective_planes = graphics::effective_clipping_planes(backend_render_settings().clipping_planes,
                                                                      *ClippingPlane::instance());
        return impl_->effective_planes;
    }

    void Viewer::backend_set_render_settings(const RenderSettings &settings) {
        RenderSettings normalized = settings;
        normalized.clipping_planes = graphics::normalize_clipping_planes(settings.clipping_planes);
        impl_->render_settings = std::move(normalized);
    }

    void Viewer::backend_set_clipping_planes(const std::vector<vec4> &planes) {
        RenderSettings settings = backend_render_settings();
        settings.clipping_planes = graphics::normalize_clipping_planes(planes);
        validate_render_settings(settings);
        backend_set_render_settings(settings);
    }

    const std::vector<vec4> &Viewer::clipping_planes() const {
        return backend_clipping_planes();
    }

    void Viewer::set_clipping_planes(const std::vector<vec4> &planes) {
        backend_set_clipping_planes(planes);
    }

    const RenderSettings &Viewer::render_settings() const {
        return backend_render_settings();
    }

    void Viewer::set_render_settings(const RenderSettings &settings) {
        validate_render_settings(settings);
        backend_set_render_settings(settings);
    }

    void Viewer::append_settings_effects(std::vector<graphics::DrawCommand> &commands,
                                         const Camera &camera, int width, int height) const {
        if (commands.empty())
            return;
        const RenderSettings settings = presentation_render_settings();
        build_settings_effects(commands, camera, width, height, settings);
    }

    ivec2 Viewer::snapshot_output_size() const {
        return ivec2(impl_->snapshot.width, impl_->snapshot.height);
    }

    void Viewer::frame_size(int &width, int &height) const {
        if (!impl_->snapshot.active) {
            framebuffer_size(width, height);
            return;
        }
        const bool tiled = overlay_tile_.z > 0 && overlay_tile_.w > 0;
        width = tiled ? overlay_tile_.z : impl_->snapshot.width;
        height = tiled ? overlay_tile_.w : impl_->snapshot.height;
    }

    graphics::FrameImage Viewer::render_snapshot_frame(int width,
                                                       int height,
                                                       const mat4 &projection,
                                                       const vec4 &background,
                                                       unsigned samples) const {
        if (width <= 0 || height <= 0)
            throw std::invalid_argument("snapshot dimensions must be positive");
        Camera *cam = const_cast<Camera *>(camera());
        const mat4 original_projection = cam->projection_matrix();
        // A snapshot must not schedule repaints while it temporarily changes the
        // camera. Suppressing Viewer::update() keeps other signal listeners intact.
        struct UpdateGuard {
            const Viewer *viewer;
            bool old;
            explicit UpdateGuard(const Viewer *v)
                : viewer(v), old(v->snapshot_update_suppressed_) {
                viewer->snapshot_update_suppressed_ = true;
            }
            ~UpdateGuard() { viewer->snapshot_update_suppressed_ = old; }
        } guard(this);
        try {
            auto &frame = impl_->snapshot;
            frame.width = width;
            frame.height = height;
            frame.samples = samples;
            frame.background = background;
            frame.image = graphics::FrameImage();
            frame.active = true;
            cam->set_projection_matrix(projection);
            draw();
            auto result = std::move(frame.image);
            frame.active = false;
            cam->set_projection_matrix(original_projection);
            const size_t expected_w = overlay_tile_.z > 0 ? size_t(overlay_tile_.z) : size_t(width);
            const size_t expected_h = overlay_tile_.w > 0 ? size_t(overlay_tile_.w) : size_t(height);
            if (result.rgba.size() != expected_w * expected_h * 4)
                throw std::runtime_error("the captured frame does not match the requested size");
            return result;
        } catch (...) {
            impl_->snapshot.active = false;
            impl_->snapshot.image = graphics::FrameImage();
            cam->set_projection_matrix(original_projection);
            throw;
        }
    }

    unsigned Viewer::validation_errors() const {
#ifdef EASY3D_HAS_VULKAN
        return device().validation_errors();
#else
        return 0;
#endif
    }

    void Viewer::poll_events() {
        ViewerBase::poll_events();
    }

    void Viewer::request_close() {
        if (window_)
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        update();
    }

    bool Viewer::should_close() const {
        return window_ && glfwWindowShouldClose(window_) != 0;
    }

    bool Viewer::confirm_close() {
        const dialog::Response response = dialog::message("Close viewer", "Close the viewer?",
                                                          dialog::Choice::yes_no, dialog::Type::question);
        return response == dialog::Response::yes;
    }

    void Viewer::request_close_confirmation() {
        close_confirmation_pending_ = true;
    }

    void Viewer::show() {
        // Showing now satisfies the deferred show, so draw_frame() must not show it again.
        reveal_pending_ = false;
        if (window_)
            glfwShowWindow(window_);
    }

    void Viewer::hide() {
        // A window hidden before its first frame must stay hidden.
        reveal_pending_ = false;
        if (window_)
            glfwHideWindow(window_);
    }

    void Viewer::exit() {
        request_close();
    }

    int Viewer::supported_sample_count(int requested) const {
        // One rule for every sample-count entry point: a request of 1 - and the
        // constructors' 0, which means the same - needs no device to answer for, and
        // anything above it becomes the largest count this backend can render with.
        // The ladder is walked instead of testing the request against the mask, whose
        // flags hold numeric counts: a request of 3 would "match" the flags of 1 and 2.
        if (requested <= 1)
            return 1;
        const unsigned available = supported_sample_mask();
        for (unsigned candidate : {64u, 32u, 16u, 8u, 4u, 2u})
            if (unsigned(requested) >= candidate && (available & candidate)) {
                if (int(candidate) != requested)
                    LOG(WARNING) << "sample count " << requested << " is not supported, using " << candidate;
                return int(candidate);
            }
        LOG(WARNING) << "sample count " << requested << " is not supported, using 1 (no multisampling)";
        return 1;
    }

    void Viewer::update() const {
        if (snapshot_update_suppressed_)
            return;
        glfwPostEmptyEvent();
    }

    void Viewer::resize(int w, int h) {
        if (w <= 0 || h <= 0)
            throw std::invalid_argument("window dimensions must be positive");
        if (!window_)
            return;
        glfwSetWindowSize(window_, w, h);
        // Window systems may apply the request asynchronously (X11 with a window
        // manager), so a frame rendered immediately after this call could use the
        // old size. Wait a bounded time for the platform to report the request.
        for (int i = 0; i < 20; ++i) {
            int ww, wh;
            glfwGetWindowSize(window_, &ww, &wh);
            if (ww == w && wh == h)
                break;
            glfwWaitEventsTimeout(0.01);
        }
    }

    void Viewer::framebuffer_size(int &w, int &h) const {
        if (window_)
            glfwGetFramebufferSize(window_, &w, &h);
        else {
            w = camera()->screen_width();
            h = camera()->screen_height();
        }
    }

    void Viewer::viewer_size(int &w, int &h) const {
        if (window_)
            glfwGetWindowSize(window_, &w, &h);
        else {
            w = width_;
            h = height_;
        }
    }

    void Viewer::position(int &pos_x, int &pos_y) const {
        if (window_)
            glfwGetWindowPos(window_, &pos_x, &pos_y);
        else
            throw std::runtime_error("viewer window doesn't exist");
    }

    void Viewer::notify_resize() {
        int w, h, fw, fh;
        viewer_size(w, h);
        framebuffer_size(fw, fh);
        if (w == resize_width_ && h == resize_height_ && fw == resize_fb_width_ && fh == resize_fb_height_)
            return;
        resize_width_ = w;
        resize_height_ = h;
        resize_fb_width_ = fw;
        resize_fb_height_ = fh;
        post_resize(w, h);
    }

    void Viewer::set_position(int x, int y) {
        if (window_)
            glfwSetWindowPos(window_, x, y);
    }

    void Viewer::set_title(const std::string &text) {
        if (text == title_)
            return;
        title_ = text;
        if (window_)
            glfwSetWindowTitle(window_, text.c_str());
#ifdef EASY3D_HAS_VULKAN
        if (impl_->window_host)
            impl_->window_host->title = text;
#endif
    }

    void Viewer::set_animation(bool enabled) {
        animation_enabled_ = enabled;
        update();
    }

    bool Viewer::is_animating() const {
        return animation_enabled_ && bool(animation_func_);
    }

    void Viewer::set_usage(const std::string &manual, const std::string &screen_hint) {
        if (manual != "default") {
            manual_ = manual;
            usage_printed_ = false;
        }
        hint_ = screen_hint;
        update();
    }

    void Viewer::print_usage() {
        if (usage_printed_)
            return;
        if (!manual_.empty()) {
            std::cout << manual_ << std::endl;
            usage_printed_ = true;
        }
    }

    void Viewer::update_frame_rate() {
        if (!show_frame_rate_)
            return;
        ++frame_rate_frames_;
        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(now - frame_rate_start_).count();
        if (elapsed < 1.0)
            return;
        std::ostringstream out;
        out << "fps: " << std::fixed << std::setprecision(0) << frame_rate_frames_ / elapsed << " ("
            << std::setprecision(1) << 1000.0 * elapsed / frame_rate_frames_ << " ms/frame)";
        framerate_ = out.str();
        frame_rate_frames_ = 0;
        frame_rate_start_ = now;
    }

    void Viewer::restore_scene_bounds() {
        Box3 box;
        for (const auto &model : models())
            box.grow(model->bounding_box());
        for (const auto &drawable : drawables())
            if (!dynamic_cast<LinesDrawable2D *>(drawable.get()))
                box.grow(drawable->bounding_box());
        if (box.is_valid())
            camera()->set_scene_bounding_box(box.min_point(), box.max_point());
    }

    bool Viewer::draw_frame() {
        if (!window_)
            return false;
        // The close question is asked here and not in the window callbacks: those run inside event
        // polling, and a modal dialog must not start there.
        if (close_confirmation_pending_) {
            close_confirmation_pending_ = false;
            if (confirm_close()) {
                exit();
                return false;
            }
        }
        // The pivot marker retires by itself; the loop wakes at least every 50 ms, so clearing
        // it here removes it on the next frame (this used to be a detached timer whose callback
        // captured the viewer and could run after its destruction).
        if (show_pivot_point_ && std::chrono::steady_clock::now() >= impl_->pivot_expires)
            show_pivot_point_ = false;
        if (callback_error_)
            std::rethrow_exception(callback_error_);
        if (should_close() || glfwGetWindowAttrib(window_, GLFW_ICONIFIED))
            return false;
        int w, h;
        framebuffer_size(w, h);
        if (w <= 0 || h <= 0)
            return false;
        make_current(window_);
        // Hidden windows may not receive size callbacks (e.g., X11 never reports
        // ConfigureNotify for unmapped windows), so poll both the logical and the
        // framebuffer size. The logical size can also lag the framebuffer by one
        // window-system round trip, so a framebuffer-only change must not cache a
        // stale logical size: the next frame then reports the settled value.
        int lw = 0, lh = 0;
        viewer_size(lw, lh);
        if (lw != width_ || lh != height_ || w != framebuffer_width_ || h != framebuffer_height_)
            callback_event_resize(lw, lh);
        if (!initialized_) {
            init();
            initialized_ = true;
        }
        if (is_animating()) {
            animation_func_(this);
            if (callback_error_)
                std::rethrow_exception(callback_error_);
            if (should_close())
                return false;
        }
        print_usage();
        if (callback_error_)
            std::rethrow_exception(callback_error_);
        if (should_close())
            return false;
        pre_draw();
        draw();
        update_frame_rate();
        post_draw();
#ifndef EASY3D_HAS_VULKAN
        glfwSwapBuffers(window_);
#endif
        // The frame is ready, so a window asked to start visible can appear now. Creating it
        // visible showed an empty white window while the device and the first frame loaded.
        if (reveal_pending_) {
            reveal_pending_ = false;
            glfwShowWindow(window_);
        }
        if (callback_error_)
            std::rethrow_exception(callback_error_);
        return true;
    }

    int Viewer::run(bool see_all) {
        try {
            if (callback_error_)
                std::rethrow_exception(callback_error_);
            if (!initialized_) {
                init();
                initialized_ = true;
            }
            if (see_all)
                fit_screen();
            // A window asked to start visible appears with its first frame, not here: an empty
            // window would show while the device and the first frame are prepared.
            return run_frames();
        } catch (const std::exception &e) {
            LOG(ERROR) << "Viewer failed: " << e.what();
            return EXIT_FAILURE;
        }
    }

    int Viewer::run_frames(unsigned max_frames) {
        try {
            if (callback_error_)
                std::rethrow_exception(callback_error_);
            return detail::run_viewer_frames(*this, max_frames, [this] {
                return is_animating() || show_frame_rate_;
            });
        } catch (const std::exception &e) {
            LOG(ERROR) << "Viewer failed: " << e.what();
            return EXIT_FAILURE;
        }
    }

    //------------------------------------------------------------------------
    // Model and drawable management
    //------------------------------------------------------------------------
    Model *Viewer::current_model() const {
        return model_idx_ < 0 || size_t(model_idx_) >= models_.size() ? nullptr : models_[model_idx_].get();
    }

    bool Viewer::set_current_model(Model *model) {
        if (!model)
            return false;
        const auto pos = std::find_if(models_.begin(), models_.end(),
                                      [model](const std::shared_ptr<Model> &m) { return m.get() == model; });
        if (pos == models_.end())
            return false;
        model_idx_ = int(pos - models_.begin());
        return true;
    }

    Model *Viewer::add_model(std::shared_ptr<Model> model, bool create, bool fit_scene) {
        make_current(window_);
        if (!model || model->empty())
            return nullptr;
        for (const auto &current : models_)
            if (model == current)
                return current.get();
        // Construct first: unsupported default coloring fails without replacing the model's existing renderer.
        auto renderer = std::make_shared<Renderer>(model.get(), create);
        model->set_renderer(renderer);
        models_.push_back(model);
        model_idx_ = int(models_.size()) - 1;
        if (fit_scene)
            fit_screen();
        return model.get();
    }

    Model *Viewer::add_model(const std::string &file_path, bool create_drawables, bool fit_scene) {
        make_current(window_);
        const std::string file_name = file_system::convert_to_native_style(file_path);
        for (const auto &m : models_) {
            if (m->name() == file_name) {
                LOG(WARNING) << "model has already been added to the viewer: " << file_name;
                return m.get();
            }
        }
        const auto ext = file_system::extension(file_name, true);
        std::shared_ptr<Model> model;
        if (ext == "ply" && io::PlyReader::num_instances(file_name, "face") > 0)
            model = SurfaceMeshIO::load(file_name);
        else if (ext == "ply" && io::PlyReader::num_instances(file_name, "edge") > 0)
            model = GraphIO::load(file_name);
        else if (ext == "obj" || ext == "off" || ext == "stl" || ext == "sm" || ext == "geojson" || ext == "trilist")
            model = SurfaceMeshIO::load(file_name);
        else if (ext == "plm" || ext == "pm" || ext == "mesh")
            model = PolyMeshIO::load(file_name);
        else if (ext == "ptx") {
            // A PTX file may store several scans; each becomes its own model.
            io::PointCloudIO_ptx serializer(file_name);
            std::shared_ptr<PointCloud> cloud;
            Model *last = nullptr;
            while ((cloud = serializer.load_next())) {
                last = add_model(cloud, create_drawables, fit_scene);
                update();
            }
            return last; // the last cloud in the file
        } else
            model = PointCloudIO::load(file_name);
        if (model) {
            model->set_name(file_name);
            return add_model(model, create_drawables, fit_scene);
        }
        return nullptr;
    }

    bool Viewer::delete_model(Model *model) {
        make_current(window_);
        auto &values = models_;
        auto found = std::find_if(values.begin(), values.end(),
                                  [model](const std::shared_ptr<Model> &p) { return p.get() == model; });
        if (found == values.end())
            return false;
        // Shortcuts carry a borrowed model pointer: drop them before the model can be destroyed.
        unbind_shortcut(model);
        values.erase(found);
        // Deleting a model must not switch the active model: only a removed last model, or the
        // removed model itself with no successor, moves the index back into range.
        if (model_idx_ >= int(models_.size()))
            model_idx_ = int(models_.size()) - 1;
        impl_->clear_drawables();
        return true;
    }

    Drawable *Viewer::add_drawable(std::shared_ptr<Drawable> drawable) {
        if (!drawable)
            return nullptr;
        for (const auto &d : drawables_)
            if (d == drawable)
                return d.get();
        drawables_.push_back(drawable);
        return drawable.get();
    }

    bool Viewer::delete_drawable(Drawable *drawable) {
        make_current(window_);
        auto &values = drawables_;
        auto found = std::find_if(values.begin(), values.end(),
                                  [drawable](const std::shared_ptr<Drawable> &p) { return p.get() == drawable; });
        if (found == values.end())
            return false;
        values.erase(found);
        impl_->clear_drawables();
        return true;
    }

    void Viewer::clear_scene() {
        make_current(window_);
        // Model-bound shortcuts would dangle once the models are gone; model-free actions survive.
        for (const auto& model : models_)
            unbind_shortcut(model.get());
        models_.clear();
        model_idx_ = -1;
        drawables_.clear();
        impl_->clear_drawables();
        impl_->overlays.clear();
        impl_->overlays_foreground = false;
        impl_->viewer_overlays.clear();
        impl_->viewer_3d_overlays.clear();
        if (window_) {
            cancel_interaction();
            update_interaction_overlays();
        }
    }

    void Viewer::fit_screen(const Model *selected) {
        Box3 box;
        if (selected)
            box.grow(selected->bounding_box());
        else {
            for (const auto &model : models_)
                box.grow(model->bounding_box());
            for (const auto &drawable : drawables_)
                if (!dynamic_cast<LinesDrawable2D *>(drawable.get()))
                    box.grow(drawable->bounding_box());
        }
        if (box.is_valid()) {
            camera()->set_scene_bounding_box(box.min_point(), box.max_point());
            camera()->show_entire_scene();
            ClippingPlane::instance()->fit_scene(camera()->scene_center(), camera()->scene_radius());
        }
    }

    //------------------------------------------------------------------------
    // File IO
    //------------------------------------------------------------------------
    bool Viewer::open() {
        const std::string title("Please choose a file");
        const std::string &default_path = file_system::append_path(resource::directory(), "data/");
        const std::vector<std::string> &filters = {
            "Surface Mesh (*.obj *.ply *.off *.stl *.sm *.geojson *.trilist)",
            "Point Cloud (*.bin *.ply *.xyz *.bxyz *.las *.laz *.vg *.bvg *.ptx)",
            "Polyhedral Mesh (*.plm *.pm *.mesh)",
            "Graph (*.ply)",
            "All Files (*.*)"};
        const std::vector<std::string> &file_names = dialog::open(title, default_path, filters, true);

        int count = 0;
        for (const auto &file_name : file_names) {
            if (add_model(file_name))
                ++count;
        }

        if (count > 0) {
            fit_screen();
            return true;
        }
        return false;
    }

    bool Viewer::save() const {
        Model *m = current_model();
        if (!m) {
            LOG(ERROR) << "no model exists";
            return false;
        }

        const std::string &title = "Please choose a file name";
        const std::vector<std::string> &filters = {"Surface Mesh (*.obj *.ply *.off *.stl *.sm)",
                                                   "Point Cloud (*.bin *.ply *.xyz *.bxyz *.las *.laz *.vg *.bvg)",
                                                   "Polyhedral Mesh (*.plm *.pm *.mesh)",
                                                   "Graph (*.ply)",
                                                   "All Files (*.*)"};

        std::string default_file_name = m->name();
        if (file_system::extension(default_file_name).empty()) // no extension?
            default_file_name += ".ply";                       // default to ply

        const bool warn_overwrite = true;
        const std::string &file_name = dialog::save(title, default_file_name, filters, warn_overwrite);
        if (file_name.empty())
            return false;

        bool saved = false;
        if (dynamic_cast<const PointCloud *>(m))
            saved = PointCloudIO::save(file_name, dynamic_cast<const PointCloud *>(m));
        else if (dynamic_cast<const SurfaceMesh *>(m))
            saved = SurfaceMeshIO::save(file_name, dynamic_cast<const SurfaceMesh *>(m));
        else if (dynamic_cast<const Graph *>(m))
            saved = GraphIO::save(file_name, dynamic_cast<const Graph *>(m));

        if (saved)
            LOG(INFO) << "file successfully saved";

        return saved;
    }

    bool Viewer::snapshot() const {
        const std::string &title = "Please choose a file name";
        std::string default_file_name("untitled.png");
        if (current_model())
            default_file_name = file_system::replace_extension(current_model()->name(), "png");
        const std::vector<std::string> &filters = {"Image Files (*.png *.jpg *.bmp *.tga)",
                                                   "All Files (*.*)"};

        const bool warn_overwrite = true;
        const std::string &file_name = dialog::save(title, default_file_name, filters, warn_overwrite);
        if (file_name.empty())
            return false;

        const std::string &ext = file_system::extension(file_name, true);
        if (ext != "png" && ext != "jpg" && ext != "bmp" && ext != "tga") {
            LOG(ERROR) << "snapshot format must be png, jpg, bmp, or tga";
            return false;
        }

        return snapshot(file_name, 1.0f, int(samples()));
    }

    void Viewer::copy_view() {
        const auto p = camera()->position();
        const auto q = camera()->orientation();
        std::ostringstream out;
        out << std::setprecision(9) << p.x << ' ' << p.y << ' ' << p.z;
        for (unsigned i = 0; i < 4; ++i)
            out << ' ' << q[i];
        glfwSetClipboardString(window(), out.str().c_str());
    }

    void Viewer::paste_view() {
        const char *text = glfwGetClipboardString(window());
        if (!text)
            return;
        std::istringstream in(text);
        vec3 p;
        quat q;
        for (unsigned i = 0; i < 3; ++i)
            if (!(in >> p[i]) || !std::isfinite(p[i]))
                return;
        float norm = 0;
        for (unsigned i = 0; i < 4; ++i) {
            if (!(in >> q[i]) || !std::isfinite(q[i]))
                return;
            norm += q[i] * q[i];
        }
        std::string extra;
        if ((in >> extra) || !std::isfinite(norm) || norm < 1e-12f)
            return;
        q.normalize();
        // I prefer to animate the view change rather than snap to it.
        Frame new_frame;
        new_frame.set_position(p);
        new_frame.set_orientation(q);
        const float duration = 0.5f;
        camera()->interpolate_to(&new_frame, duration);
        update();
    }

    //------------------------------------------------------------------------
    // Event handlers (logical window coordinates on both backends)
    //------------------------------------------------------------------------
    bool Viewer::mouse_free_move_event(int, int, int, int, int) {
        // highlight geometry primitives here
        return false;
    }

    bool Viewer::char_input_event(unsigned int) {
        //switch (codepoint) {
        //case '-':	break;
        //case 'c':	break;
        //case 'C':	break;
        //case '0':	break;
        //default:
        //	return false;
        //}
        return false;
    }

    bool Viewer::focus_event(bool) {
        return false;
    }

    void Viewer::end_gesture() {
        zoom_region_ = false;
        camera()->frame()->action_end();
        ClippingPlane::instance()->manipulator()->frame()->action_end();
    }

    void Viewer::cancel_interaction() {
        input_.reset();
        show_pivot_point_ = false;
        end_gesture();
    }

    bool Viewer::mouse_scroll_event(int, int, int, int dy) {
        camera()->frame()->action_zoom(dy, camera());
        return false;
    }

    bool Viewer::mouse_press_event(int x, int y, int button, int modifiers) {
        // The router already recorded these; assigning again keeps direct calls (for
        // example from tests or subclasses) consistent.
        input_.press_x = input_.x = x;
        input_.press_y = input_.y = y;
        input_.button = button;
        input_.press_modifiers = modifiers;
        zoom_region_ = button == BUTTON_LEFT && modifiers == MODIF_CTRL;
        camera()->frame()->action_start();
        if (modifiers == MODIF_ALT && ClippingPlane::instance()->is_enabled())
            ClippingPlane::instance()->manipulator()->frame()->action_start();
        if (input_.key == KEY_Z || modifiers == MODIF_SHIFT) {
            if (button == BUTTON_LEFT) {
                bool found = false;
                const vec3 point = point_under_pixel(x, y, found);
                camera()->set_pivot_point(found ? point : camera()->scene_center());
                show_pivot_point_ = found;
                if (found) {
                    impl_->pivot_pixel = vec2(float(x), float(y));
                    // The marker retires on its own: update_interaction_overlays() draws it only
                    // until pivot_expires. A detached timer capturing `this` could outlive the viewer.
                    impl_->pivot_expires = std::chrono::steady_clock::now() + std::chrono::seconds(10);
                    if (input_.key == KEY_Z && modifiers == 0) {
#if 1 // with animation  Do NOT delete!!!
                        camera()->interpolate_to_look_at(point);
#else // without animation  Do NOT delete!!!
                        // Apply the legacy zoom target directly on the UI thread.
                        camera()->set_position(0.1f * camera()->position() + 0.9f * point);
                        camera()->look_at(point);
#endif
                    }
                }
            } else if (button == BUTTON_RIGHT) {
                camera()->set_pivot_point(camera()->scene_center());
                show_pivot_point_ = false;
                if (input_.key == KEY_Z && modifiers == 0) {
#if 1 // with animation  Do NOT delete!!!
                    camera()->interpolate_to_fit_scene();
#else // without animation  Do NOT delete!!!
                    camera()->show_entire_scene();
#endif
                }
            }
        }
        return false;
    }

    bool Viewer::mouse_release_event(int x, int y, int button, int modifiers) {
        // The gesture mode was latched at press (see mouse_drag_event), so a modifier released
        // during the drag must not cancel the zoom; and a drag along a single axis is a region
        // too (it used to need movement in both axes).
        (void)modifiers; // the gesture mode is latched at press
        if (zoom_region_ && button == BUTTON_LEFT && (x != input_.press_x || y != input_.press_y)) {
            const ivec2 origin = interaction_origin();
            camera()->fit_screen_region(std::min(x, input_.press_x) - origin.x,
                                      std::min(y, input_.press_y) - origin.y,
                                      std::max(x, input_.press_x) - origin.x,
                                      std::max(y, input_.press_y) - origin.y);
        }
        input_.button = -1;
        input_.press_modifiers = 0;
        end_gesture();
        return false;
    }

    bool Viewer::mouse_drag_event(int x, int y, int dx, int dy, int button, int modifiers) {
        input_.x = x;
        input_.y = y;
        zoom_region_ = input_.button == BUTTON_LEFT && modifiers == MODIF_CTRL;
        // Region zoom and clipping/tool manipulation must not move the camera.
        if (modifiers == MODIF_CTRL)
            return false;
        // Camera actions are cell-local in multi-view layouts; overlays stay absolute.
        const ivec2 origin = interaction_origin();
        const int cx = x - origin.x, cy = y - origin.y;
        if (modifiers == MODIF_ALT) {
            // the clipping plane can be manipulated only when it is enabled
            if (ClippingPlane::instance()->is_enabled()) {
                auto *frame = ClippingPlane::instance()->manipulator()->frame();
                if (button == BUTTON_LEFT)
                    frame->action_rotate(cx, cy, dx, dy, camera(), ManipulatedFrame::NONE);
                else if (button == BUTTON_RIGHT)
                    frame->action_translate(cx, cy, dx, dy, camera(), ManipulatedFrame::NONE);
            }
            return false;
        }
        // axis-constrained rotation/translation of the camera
        auto axis = ManipulatedFrame::NONE;
        if (input_.key == KEY_X)
            axis = ManipulatedFrame::HORIZONTAL;
        else if (input_.key == KEY_Y)
            axis = ManipulatedFrame::VERTICAL;
        else if (input_.key == KEY_O)
            axis = ManipulatedFrame::ORTHOGONAL;
        if (button == BUTTON_LEFT)
            camera()->frame()->action_rotate(cx, cy, dx, dy, camera(), axis);
        else if (button == BUTTON_RIGHT)
            camera()->frame()->action_translate(cx, cy, dx, dy, camera(), axis);
        else if (button == BUTTON_MIDDLE && std::abs(dy) >= 1)
            camera()->frame()->action_zoom(dy > 0 ? 1 : -1, camera());
        return false;
    }

    bool Viewer::key_release_event(int key, int) {
        input_.key = -1;
        if (key == KEY_LEFT_CONTROL || key == KEY_RIGHT_CONTROL || key == KEY_LEFT_SUPER ||
            key == KEY_RIGHT_SUPER) {
            zoom_region_ = false;
        }
        return false;
    }

    bool Viewer::drop_event(const std::vector<std::string> &names) {
        unsigned count = 0;
        for (const auto &file : names)
            if (add_model(file))
                ++count;
        if (count)
            fit_screen();
        return count != 0;
    }

    bool Viewer::key_press_event(int key, int modifiers) {
        const auto command = commands_.find(Key(key));
        if (command != commands_.end()) {
            const auto binding = command->second.find(Modifier(modifiers));
            if (binding != command->second.end()) {
                // The callable may unbind itself or delete its model (which prunes the binding),
                // so keep a copy of the bound callable alive for the duration of the call.
                const Function func = binding->second.first;
                return func(this, binding->second.second);
            }
        }
        if ((key == KEY_ESCAPE && modifiers == 0) || (key == KEY_F4 && modifiers == MODIF_ALT)) {
            // Asked on the next frame, outside this key callback.
            request_close_confirmation();
        } else if (key == KEY_F1 && modifiers == 0) {
            if (!manual_.empty())
                std::cout << manual_ << '\n';
        } else if (key == KEY_F2 && modifiers == 0)
            set_animation(!animation_enabled_);
        else if ((key == KEY_LEFT || key == KEY_RIGHT) && modifiers == 0)
            // turn left/right, 1 degree each step
            camera()->frame()->action_turn((key == KEY_LEFT ? 1.0f : -1.0f) * float(M_PI / 180.0), camera());
        else if ((key == KEY_UP || key == KEY_DOWN) && modifiers == 0) {
            // move camera forward/backward
            const float step = .05f * camera()->scene_radius();
            camera()->frame()->translate(
                camera()->frame()->inverse_transform_of(vec3(0, 0, key == KEY_UP ? -step : step)));
        } else if (modifiers == MODIF_CTRL && key >= KEY_RIGHT && key <= KEY_UP) {
            // move camera left/right/up/down
            const float step = .05f * camera()->scene_radius();
            const vec3 direction = key == KEY_LEFT    ? vec3(-step, 0, 0)
                                   : key == KEY_RIGHT ? vec3(step, 0, 0)
                                   : key == KEY_UP    ? vec3(0, step, 0)
                                                           : vec3(0, -step, 0);
            camera()->frame()->translate(camera()->frame()->inverse_transform_of(direction));
        } else if (modifiers == MODIF_CTRL && (key == KEY_MINUS || key == KEY_EQUAL))
            camera()->frame()->action_zoom(key == KEY_EQUAL ? 1 : -1, camera());
        else if (key == KEY_C && modifiers == MODIF_CTRL)
            copy_view(); // copy camera
        else if (key == KEY_V && modifiers == MODIF_CTRL)
            paste_view(); // paste camera
        else if (key == KEY_O && modifiers == MODIF_CTRL)
            open();
        else if (key == KEY_S && modifiers == MODIF_CTRL)
            save();
        else if (key == KEY_S && modifiers == 0)
            snapshot();
        else if (key == KEY_F && modifiers == MODIF_CTRL) {
            show_frame_rate_ = !show_frame_rate_;
            if (show_frame_rate_) {
                frame_rate_start_ = std::chrono::steady_clock::now();
                frame_rate_frames_ = 0;
                framerate_ = "fps: -- (-- ms/frame)";
            }
            update();
        } else if (key == KEY_F && modifiers == 0)
            fit_screen();
        else if (key == KEY_C && modifiers == 0) {
            if (current_model())
                fit_screen(current_model());
        } else if (key == KEY_P && modifiers == 0)
            camera()->set_type(camera()->type() == Camera::PERSPECTIVE ? Camera::ORTHOGRAPHIC : Camera::PERSPECTIVE);
        else if (key == KEY_SPACE && modifiers == 0) {
            // Aligns camera
            Frame frame;
            frame.set_translation(camera()->pivot_point());
            camera()->frame()->align_with_frame(&frame, true);
        } else if (key == KEY_M && modifiers == 0) {
            auto *mesh = dynamic_cast<SurfaceMesh *>(current_model());
            if (mesh && mesh->renderer())
                for (const auto &d : mesh->renderer()->triangles_drawables())
                    d->set_smooth_shading(!d->smooth_shading());
        } else if (modifiers == 0 && (key == KEY_LEFT_BRACKET || key == KEY_RIGHT_BRACKET)) {
            for (const auto &m : models())
                if (m->renderer())
                    for (const auto &d : m->renderer()->lines_drawables())
                        d->set_line_width(std::max(1.0f, d->line_width() + (key == KEY_RIGHT_BRACKET ? 1 : -1)));
        } else if (modifiers == 0 && (key == KEY_MINUS || key == KEY_EQUAL)) {
            for (const auto &m : models())
                if (m->renderer())
                    for (const auto &d : m->renderer()->points_drawables())
                        d->set_point_size(std::max(1.0f, d->point_size() + (key == KEY_EQUAL ? 1 : -1)));
        } else if (modifiers == 0 && (key == KEY_COMMA || key == KEY_PERIOD)) {
            if (!models().empty()) {
                auto i = std::find_if(models().begin(), models().end(),
                                      [&](const std::shared_ptr<Model> &m) { return m.get() == current_model(); });
                const int n = int(models().size()), index = i == models().end() ? n - 1 : int(i - models().begin());
                model_idx_ = (index + n + (key == KEY_PERIOD ? 1 : -1)) % n;
                fit_screen(current_model());
            }
        } else if (key == KEY_DELETE && modifiers == 0) {
            if (current_model())
                delete_model(current_model());
        } else if (modifiers == 0 && current_model() && current_model()->renderer() &&
                   (key == KEY_E || key == KEY_V || key == KEY_B || key == KEY_L)) {
            auto *renderer = current_model()->renderer();
            Drawable *d = nullptr;
            if (key == KEY_E)
                d = renderer->get_lines_drawable("edges");
            else if (key == KEY_V)
                d = renderer->get_points_drawable("vertices");
            else if (dynamic_cast<SurfaceMesh *>(current_model())) {
                if (key == KEY_B)
                    d = renderer->get_lines_drawable("borders");
                else
                    d = renderer->get_points_drawable("locks"); // locked vertices
            }
            if (d)
                d->set_visible(!d->is_visible());
        } else if (key == KEY_D && modifiers == 0) {
            auto model = current_model();
            if (model) {
                std::ostream& output = std::cout;
                output << "----------- " << file_system::simple_name(model->name()) << " -----------\n";
                if (dynamic_cast<SurfaceMesh *>(model)) {
                    const auto m = dynamic_cast<SurfaceMesh *>(model);
                    output << "model is a surface mesh. #face: " << m->n_faces() << ", #vertex: " << m->n_vertices()
                        << ", #edge: " << m->n_edges() << std::endl;
                } else if (dynamic_cast<PointCloud *>(model)) {
                    const auto m = dynamic_cast<PointCloud *>(model);
                    output << "model is a point cloud. #vertex: " << m->n_vertices() << std::endl;
                } else if (dynamic_cast<Graph *>(model)) {
                    const auto m = dynamic_cast<Graph *>(model);
                    output << "model is a graph. #vertex: " << m->n_vertices() << ", #edge: " << m->n_edges() << std::endl;
                } else if (dynamic_cast<PolyMesh *>(model)) {
                    const auto m = dynamic_cast<PolyMesh *>(model);
                    output << "model is a polyhedral mesh. #cell: " << m->n_cells() << ", #face: " << m->n_faces()
                        << ", #vertex: " << m->n_vertices() << ", #edge: " << m->n_edges() << std::endl;
                }
                if (!model->renderer()->triangles_drawables().empty()) {
                    output << "\ttriangles drawables:\n";
                    for (const auto &d : model->renderer()->triangles_drawables())
                        output << "\t\t" << d->name() << "\n";
                }
                if (!model->renderer()->lines_drawables().empty()) {
                    output << "\tlines drawables:\n";
                    for (const auto &d : model->renderer()->lines_drawables())
                        output << "\t\t" << d->name() << "\n";
                }
                if (!model->renderer()->points_drawables().empty()) {
                    output << "\tpoints drawables:\n";
                    for (const auto &d : model->renderer()->points_drawables())
                        output << "\t\t" << d->name() << "\n";
                }
                model->property_stats(output);
            }
        } else if (modifiers == MODIF_ALT && key == KEY_C) {
            // toggle clipping plane
            auto *plane = ClippingPlane::instance();
            plane->set_enabled(!plane->is_enabled());
            plane->fit_scene(camera()->scene_center(), camera()->scene_radius());
        } else if (modifiers == MODIF_ALT && key == KEY_V) {
            // toggle clipping plane visibility
            auto *plane = ClippingPlane::instance();
            if (plane->is_enabled())
                plane->set_visible(!plane->is_visible());
        } else if (modifiers == MODIF_ALT && key == KEY_X) {
            auto *plane = ClippingPlane::instance();
            if (plane->is_enabled())
                plane->set_cross_section(!plane->cross_section());
        } else if (modifiers == 0 && key == KEY_A) {
            show_corner_axes_ = !show_corner_axes_;
        } else if (modifiers == 0 && key == KEY_R) {
            LOG(WARNING) << "shader reloading is not available with the portable render device";
        } else
            input_.key = key;
        return false;
    }
} // namespace easy3d


namespace easy3d {
    std::vector<graphics::DrawCommand> Viewer::draw_commands(
        const Camera &cam, int width, int height, std::vector<DrawSource> *sources, bool include_hidden_models) const {
        auto &drawable_renderer = impl_->drawables();
        drawable_renderer.prune();
        std::vector<graphics::DrawCommand> commands;
        const auto &planes = clipping_planes();
        // Drawable point/line sizes are logical pixels; the device rasterizes plain
        // points/lines in framebuffer pixels. Scale by the target-to-camera ratio,
        // not dpi_scaling(): it is the DPI scale only when the target is the window
        // framebuffer (live frames, picking, depth reads). A file snapshot captures
        // at output size while the camera keeps its logical size, so the ratio is
        // output/logical and keeps plain sizes in proportion; a GridViewer cell's
        // integer cell_bounds make it target-cell/logical-cell, approximately the
        // DPI scale. Impostor radii are world-space and already carry the logical
        // sizing through world_pixel_ratio().
        const float pixel_scale = cam.screen_width() > 0 ? float(width) / float(cam.screen_width()) : 1.0f;
        auto append = [&](const std::shared_ptr<Drawable> &d, uint32_t id, const std::shared_ptr<Model> &model,
                          bool selected, bool depth_bias = false) {
            if (!d->is_visible())
                return;
            auto command = drawable_renderer.command(d, id, cam, planes, selected);
            command.point_size *= pixel_scale;
            command.line_width *= pixel_scale;
#ifndef EASY3D_HAS_VULKAN
            if (command.geometry->topology() == graphics::Topology::lines &&
                command.line_style == graphics::LineStyle::plain && command.line_width <= 1) {
                command.line_width = 1;
                command.line_screen_space_width = true;
            }
#endif
            command.depth_bias = depth_bias;
            if (render_settings().transparency.enabled && !command.overlay && command.geometry &&
                command.geometry->topology() == graphics::Topology::triangles) {
                if (const auto *triangles = dynamic_cast<const TrianglesDrawable *>(d.get())) {
                    command.transparent = true;
                    command.color.w = triangles->opacity();
                }
            }
            if (sources) {
                if (sources->size() >= UINT32_MAX)
                    throw std::length_error("too many picking sources");
                id = uint32_t(sources->size());
                sources->push_back({model, d});
                command.object_id = id;
            }
            commands.push_back(std::move(command));
        };
        for (size_t i = 0; i < models_.size(); ++i) {
            const auto *renderer = models_[i]->renderer();
            if (!renderer || (!include_hidden_models && !renderer->is_visible()))
                continue;
            // Match the OpenGL viewer: surfaces are offset only while this model
            // also draws visible lines, so coplanar edges do not z-fight.
            bool has_visible_lines = false;
            for (const auto &d : renderer->lines_drawables())
                if (d->is_visible())
                    has_visible_lines = true;
            const auto append_surfaces = [&] {
                for (const auto &d : renderer->triangles_drawables())
                    append(d, uint32_t(i), models_[i], renderer->is_selected(), has_visible_lines);
            };
            const auto append_lines_and_points = [&] {
                for (const auto &d : renderer->lines_drawables())
                    append(d, uint32_t(i), models_[i], renderer->is_selected());
                for (const auto &d : renderer->points_drawables())
                    append(d, uint32_t(i), models_[i], renderer->is_selected());
            };
            // Submission order is part of each backend's output: the Vulkan device orders
            // by pipeline state, while the OpenGL path draws surfaces last.
#ifdef EASY3D_HAS_VULKAN
            append_surfaces();
            append_lines_and_points();
#else
            append_lines_and_points();
            append_surfaces();
#endif
        }
        for (size_t i = 0; i < drawables_.size(); ++i)
            append(drawables_[i], uint32_t(models_.size() + i), nullptr, false);
        // The process-wide clipping-plane guide is a portable overlay command on
        // both backends, so captures, queries, snapshots and live frames compose
        // the same frame instead of taking a native drawing path.
        const auto guide = clipping_guide_commands(cam, width, height);
        commands.insert(commands.end(), guide.begin(), guide.end());
        return commands;
    }
} // namespace easy3d

namespace easy3d {
    std::vector<graphics::DrawCommand> Viewer::overlay_commands(bool include_hud, bool include_app) const {
        std::vector<graphics::DrawCommand> result;
        // Recorded overlay viewports use host framebuffer pixels. Map them to the
        // full output image, then clip to the tile currently being rasterized.
        int fw = 0, fh = 0;
        framebuffer_size(fw, fh);
        const ivec2 output = impl_->snapshot.active ? snapshot_output_size() : ivec2(fw, fh);
        const auto append = [&](const std::vector<graphics::DrawCommand> &source) {
            for (auto command : source) {
                ivec4 v = command.viewport;
                if (v == ivec4(0) || fw <= 0 || fh <= 0)
                    v = ivec4(0, 0, output.x, output.y);
                else {
                    const int x = int(std::lround(double(v.x) * output.x / fw));
                    const int y = int(std::lround(double(v.y) * output.y / fh));
                    const int right = int(std::lround(double(v.x + v.z) * output.x / fw));
                    const int bottom = int(std::lround(double(v.y + v.w) * output.y / fh));
                    v = ivec4(x, y, right - x, bottom - y);
                }
                const ivec4 tile = overlay_tile_.z > 0 && overlay_tile_.w > 0
                                      ? overlay_tile_ : ivec4(0, 0, output.x, output.y);
                if (remap_command_to_tile(command, v, tile))
                    result.push_back(std::move(command));
            }
        };
        if (include_app && !impl_->overlays_foreground)
            append(impl_->overlays);
        if (include_hud) {
            append(impl_->viewer_3d_overlays);
            append(impl_->viewer_overlays);
        }
        if (include_app && impl_->overlays_foreground)
            append(impl_->overlays);
        return result;
    }

    std::vector<graphics::DrawCommand> Viewer::frame_commands(
        const Camera &cam, int width, int height, std::vector<DrawSource> *sources, bool include_hud) const {
        auto commands = draw_commands(cam, width, height, sources);
        const auto overlays = overlay_commands(include_hud, true);
        commands.insert(commands.end(), overlays.begin(), overlays.end());
        return commands;
    }

    void Viewer::set_overlays(std::vector<graphics::DrawCommand> commands, bool foreground) {
        for (auto &command : commands)
            command.overlay = true;
        impl_->overlays = std::move(commands);
        impl_->overlays_foreground = foreground;
        update();
    }

    void Viewer::set_hud_inset(int left, int top, int bottom) {
        left = std::max(0, left);
        top = std::max(0, top);
        bottom = std::max(0, bottom);
        // Applications call this whenever they lay out their UI, so an unchanged inset must not
        // cost a text layout.
        if (left == impl_->hud_inset_left && top == impl_->hud_inset_top && bottom == impl_->hud_inset_bottom)
            return;
        impl_->hud_inset_left = left;
        impl_->hud_inset_top = top;
        impl_->hud_inset_bottom = bottom;
        hint_dpi_ = 0; // no real DPI: the cached HUD text was placed for the old inset
    }

    void Viewer::update_hud_text(std::vector<graphics::DrawCommand> &commands) const {
        const float dpi = dpi_scaling();
        int fw = 0, fh = 0;
        framebuffer_size(fw, fh);
        const bool viewport_changed = hint_dpi_ != dpi || fw != hint_width_ ||
                                      fh != hint_height_ || rendered_show_logo_ != show_easy3d_logo_;
        const bool hint_changed =
            viewport_changed || rendered_hint_ != hint_ || rendered_show_frame_rate_ != show_frame_rate_;
        const std::string frame_rate_text = show_frame_rate_ ? framerate_ : std::string();
        const bool frame_rate_changed = viewport_changed || rendered_frame_rate_ != frame_rate_text;
        const bool changed = hint_changed || frame_rate_changed;

        if (changed) {
            if (show_easy3d_logo_ || !hint_.empty() || !frame_rate_text.empty())
                ensure_text_layout_engine();
            if (viewport_changed) {
                logo_commands_.clear();
                if (text_layout_ && show_easy3d_logo_) {
                    graphics::TextOptions options;
                    options.size = 15 * dpi;
                    options.x = impl_->hud_inset_left + 20 * dpi;
                    options.y = impl_->hud_inset_top + 22.5f * dpi;
                    logo_commands_ =
                        text_layout_->layout("Easy3D", fw, fh, options).commands;
                }
                rendered_show_logo_ = show_easy3d_logo_;
            }
            if (hint_changed) {
                hint_commands_.clear();
                if (text_layout_ && !hint_.empty()) {
                    graphics::TextOptions options;
                    options.font = 1;
                    options.size = 15 * dpi;
                    options.x = impl_->hud_inset_left + 35 * dpi;
                    options.y = impl_->hud_inset_top +
                                22.5f * (1 + int(show_frame_rate_) + int(show_easy3d_logo_)) * dpi;
                    options.color = vec4(0, 0, 1, 1);
                    hint_commands_ =
                        text_layout_->layout(hint_, fw, fh, options).commands;
                }
                rendered_hint_ = hint_;
                rendered_show_frame_rate_ = show_frame_rate_;
            }
            if (frame_rate_changed) {
                frame_rate_commands_.clear();
                if (text_layout_ && !frame_rate_text.empty()) {
                    graphics::TextOptions options;
                    options.font = 1;
                    options.size = 15 * dpi;
                    options.x = impl_->hud_inset_left + 20 * dpi;
                    options.y = impl_->hud_inset_top + 22.5f * (1 + int(show_easy3d_logo_)) * dpi;
                    frame_rate_commands_ =
                        text_layout_->layout(frame_rate_text, fw, fh, options).commands;
                }
                rendered_frame_rate_ = frame_rate_text;
            }
            hint_width_ = fw;
            hint_height_ = fh;
            hint_dpi_ = dpi;
        }

        commands = logo_commands_;
        commands.insert(commands.end(), frame_rate_commands_.begin(), frame_rate_commands_.end());
        commands.insert(commands.end(), hint_commands_.begin(), hint_commands_.end());
    }

    void Viewer::draw_corner_axes() const {
        if (!show_corner_axes_) {
            impl_->viewer_3d_overlays.clear();
            return;
        }
        if (!impl_->corner_axes_geometry) {
            // The widget is drawn in at most 100 pixels, so each part is tessellated just
            // finely enough to keep its silhouette smooth at that size (516 vertices here).
            std::vector<vec3> points, normals, colors;
            for (const auto &axis : {vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1)}) {
                shape::create_cylinder(.03f, 6, vec3(0), .5f * axis, axis, points, normals, colors);
                shape::create_cone(.06f, 8, .5f * axis, .7f * axis, axis, points, normals, colors);
            }
            shape::create_sphere(vec3(0), .06f, 8, 8, vec3(0, 1, 1), points, normals, colors);
            std::vector<graphics::Vertex> vertices(points.size());
            for (size_t i = 0; i < points.size(); ++i) {
                vertices[i].position = points[i];
                vertices[i].normal = normals[i];
                vertices[i].color = vec4(colors[i], 1);
            }
            impl_->corner_axes_geometry = std::make_shared<graphics::Geometry>(std::move(vertices));
        }
        if (impl_->corner_axes_commands.empty()) {
            graphics::DrawCommand axes;
            axes.geometry = impl_->corner_axes_geometry;
            axes.lighting = true;
            axes.material_lighting = true;
            axes.lighting_two_sides = false;
            axes.ambient = setting::material_ambient;
            axes.specular = setting::material_specular;
            axes.shininess = setting::material_shininess;
            axes.color = vec4(1);
            axes.object_id = UINT32_MAX;
            impl_->corner_axes_commands.push_back(std::move(axes));
        }
        auto &axes = impl_->corner_axes_commands.front();
        const mat4 projection = transform::ortho(-1, 1, -1, 1, -1, 1);
        const mat4 view = camera()->orientation().inverse().matrix();
        axes.model_view_projection = projection * view;
        axes.model_view = view;
        axes.model = view;
        axes.normal_matrix = mat3(view);
        axes.projection = projection;
        axes.eye = vec3(0);
        axes.light = vec3(setting::light_position);
        int w = 0, h = 0;
        framebuffer_size(w, h);
        const int size = std::max(1, std::min({static_cast<int>(100 * dpi_scaling()), w, h}));
        const int x = std::max(0, std::min(impl_->hud_inset_left, w - size));
        const int y = std::max(0, std::min(impl_->hud_inset_bottom, h - size));
        axes.viewport = ivec4(x, h - size - y, size, size);
        axes.set_depth_range(vec2(0.0f, 0.01f));
        axes.overlay = true;
        axes.overlay_depth_test = false;
        axes.overlay_independent_depth = true;
        impl_->viewer_3d_overlays = impl_->corner_axes_commands;
    }

    void Viewer::update_interaction_overlays() const {
        draw_corner_axes();
        int w = 0, h = 0;
        framebuffer_size(w, h);
        const float dpi = dpi_scaling();
        std::vector<graphics::DrawCommand> commands;
        update_hud_text(commands);
        if (show_pivot_point_ && std::chrono::steady_clock::now() < impl_->pivot_expires) {
            const float x = (impl_->pivot_pixel.x + 0.5f) * dpi, y = (impl_->pivot_pixel.y + 0.5f) * dpi;
            const float size = 10.0f * dpi;
            commands.push_back(graphics::shape::draw_lines_2d(
                {vec2(x - size, y), vec2(x + size, y), vec2(x, y - size), vec2(x, y + size)}, vec4(0, 0, 0, 1),
                w, h, dpi));
        }
        if (zoom_region_ && (input_.x != input_.press_x || input_.y != input_.press_y)) {
            const Rect rect{(input_.press_x + 0.5f) * dpi, (input_.x + 0.5f) * dpi,
                            (input_.press_y + 0.5f) * dpi, (input_.y + 0.5f) * dpi};
            commands.push_back(graphics::shape::draw_quad_filled(rect, vec4(0, 0, 1, .2f), w, h));
            commands.push_back(graphics::shape::draw_quad_wire(rect, vec4(0, 0, 1, 1), w, h, dpi));
        }
        for (auto &command : commands) {
            command.overlay = true;
            command.overlay_depth_test = command.overlay_independent_depth = false;
        }
        impl_->viewer_overlays = std::move(commands);
    }

    void Viewer::draw() const {
        int width = 0, height = 0;
        frame_size(width, height);
        try {
            validate_render_settings_for_presentation();
        } catch (const std::exception &e) {
            LOG_N_TIMES(1, WARNING) << "invalid render settings: " << e.what();
            throw;
        }
        update_interaction_overlays();
        const RenderSettings settings = presentation_render_settings();
        auto commands = frame_commands(*camera(), width, height, nullptr, !impl_->snapshot.active);
        const bool tiled = impl_->snapshot.active && overlay_tile_.z > 0 && overlay_tile_.w > 0;
        build_settings_effects(commands, *camera(), width, height, settings,
                               tiled ? overlay_tile_ : ivec4(0),
                               tiled ? snapshot_output_size() : ivec2(width, height));
        graphics::RenderOptions options;
        options.background = impl_->snapshot.active ? impl_->snapshot.background : background_color();
        options.samples = impl_->snapshot.active ? impl_->snapshot.samples : unsigned(samples());
        options.transparency = settings.transparency.enabled ? settings.transparency.method
                                                             : graphics::TransparencyMethod::sorted;
        options.peel_layers = settings.transparency.enabled ? settings.transparency.layers : 4u;
        options.readback = graphics::FrameReadback::color;
        impl_->submit(commands, options);
    }
    void Viewer::callback_event_resize(int w, int h) {
        try {
            int fw, fh;
            framebuffer_size(fw, fh);
            width_ = w;
            height_ = h;
            if (fw > 0 && fh > 0)
                resize_render_target(fw, fh);
            cancel_interaction();
            notify_resize();
        } catch (const std::exception &e) {
            if (!callback_error_)
                callback_error_ = std::current_exception();
            LOG(ERROR) << "Caught exception in event handler: " << e.what();
        }
    }
} // namespace easy3d

#ifdef EASY3D_HAS_VULKAN
namespace easy3d {
    Viewer::Viewer(int width, int height, const DeviceOptions &options)
        : window_(nullptr), width_(width), height_(height), camera_(new Camera), samples_(1),
          background_color_(setting::background_color), show_frame_rate_(false),
          show_easy3d_logo_(false), model_idx_(-1), impl_(new Impl(*this)) {
        resize_render_target(width, height);
        graphics::DeviceOptions device_options;
        device_options.validation = options.validation;
        device_options.sync_validation = options.sync_validation;
        device_options.profiling = options.profiling;
        device_options.use_native_large_points = options.use_native_large_points;
        device_options.device_name = options.device_name;
        impl_->device = graphics::create_device(device_options);
        camera()->set_type(Camera::PERSPECTIVE);
        set_default_camera_orientation(*camera());
        camera()->show_entire_scene();
    }
    void Viewer::release_device() {
        impl_->device.reset();
    }
    graphics::RenderDevice &Viewer::query_device() const {
        return *impl_->device;
    }
    void Viewer::prune_drawable_cache() const {}
    std::shared_ptr<const graphics::PointData> Viewer::point_resource(Drawable *drawable) const {
        if (!drawable || drawable->type() != Drawable::DT_POINTS)
            throw std::invalid_argument("selection requires a point drawable");
        for (const auto &model : models_)
            if (model->renderer())
                for (const auto &d : model->renderer()->points_drawables())
                    if (d.get() == drawable)
                        return impl_->drawable_renderer
                            .command(d, 0, *camera(), clipping_planes(), model->renderer()->is_selected())
                            .geometry->point_data();
        for (const auto &d : drawables_)
            if (d.get() == drawable)
                return impl_->drawable_renderer.command(d, 0, *camera(), clipping_planes()).geometry->point_data();
        throw std::invalid_argument("point drawable does not belong to this viewer");
    }
    void Viewer::init() {}
    void Viewer::pre_draw() {}
    void Viewer::post_draw() {}
    void Viewer::cleanup() {
        release_device();
    }
    Viewer::Viewer(const std::string &title,
                   const WindowOptions &window,
                   const DeviceOptions &options)
        : Viewer(std::make_shared<Window>(title, window.width, window.height, window.samples, window.full_screen,
                                          window.visible, window.resizable), options) {
        // A full-screen window shows at once: it has no frame to appear empty in, and its
        // video mode is applied when it appears.
        reveal_pending_ = window.visible && !window.full_screen;
    }
    Viewer::Viewer(std::shared_ptr<Window> host, const DeviceOptions &options)
        : window_(host->handle), width_(host->width), height_(host->height), title_(host->title), camera_(new Camera),
          samples_(1), background_color_(setting::background_color), show_frame_rate_(false),
          show_easy3d_logo_(true), model_idx_(-1), impl_(new Impl(*this)) {
        impl_->window_host = std::move(host);
        try {
            // Initialize logging (if it has not been initialized yet)
            if (!logging::is_initialized())
                logging::initialize(false, true, true, false, "default", 9);

            impl_->device = impl_->window_host->device(options);
            manual_ = default_manual;
            { // The default of 4 samples must not fail on a device without 4x MSAA: a valid
                // power of two steps down to a supported count with a warning (as OpenGL's
                // pixel-format chooser does). Malformed counts are left for set_samples() to
                // reject, and a count of 1 - like the constructor's 0 alias - is this
                // backend's "no MSAA", already supported by definition.
                const unsigned requested = impl_->window_host->samples;
                if (requested > 1 && requested <= 64 && !(requested & (requested - 1)))
                    impl_->window_host->samples = unsigned(supported_sample_count(int(requested)));
            }
            set_samples(impl_->window_host->samples);
            impl_->window_host->callbacks(this);
            int w, h;
            framebuffer_size(w, h);
            if (w > 0 && h > 0)
                resize_render_target(w, h);
            set_default_camera_orientation(*camera());
            camera()->show_entire_scene();
            VLOG(1) << "Vulkan device: " << impl_->device->name() << ", driver: "
                    << impl_->device->driver_version() << ", Samples: " << impl_->window_host->samples;
        } catch (...) {
            // A failed derived constructor destroys members before base classes.
            // Release the Vulkan surface before member-owned native-window cleanup.
            glfwSetWindowUserPointer(impl_->window_host->handle, nullptr);
            release_device();
            throw;
        }
    }
    Viewer::~Viewer() {
        // Base classes are destroyed after members. Release the surface/device now,
        // while the member-owned GLFW window (and its Metal layer on macOS) still live.
        if (window_)
            glfwSetWindowUserPointer(window_, nullptr);
        release_device();
        LOG(INFO) << "viewer terminated. Bye!";
    }
    float Viewer::dpi_scaling() const {
        if (!window_)
            return 1.0f;
        int w = 0, h = 0;
        glfwGetWindowSize(window(), &w, &h);
        return w > 0 ? float(framebuffer_width()) / w : 1.0f;
    }
    unsigned Viewer::supported_sample_mask() const {
        // The device's color MSAA counts; 1 is always present, because Vulkan has no
        // zero sample count and VK_SAMPLE_COUNT_1_BIT is what disables multisampling.
        return impl_->device ? device().supported_sample_counts() : 1u;
    }
    void Viewer::set_samples(unsigned samples) {
        // 1 means "no MSAA" (this backend has no zero sample count) and 0 is the
        // constructor's alias, so neither is accepted here; the same goes for a count
        // that is not a power of two or above 64. A well-formed count the device cannot
        // do steps down to the largest it can, like the constructor does, and samples()
        // then reports the count actually in use.
        if (!is_valid_sample_count(samples))
            throw std::invalid_argument("Vulkan viewer sample count must be a power of two from 1 to 64");
        const unsigned count = unsigned(supported_sample_count(int(samples)));
        impl_->window_host->samples = count;
        samples_ = int(count);
    }
    graphics::FrameImage Viewer::capture() const {
        return capture(samples());
    }
    graphics::FrameImage Viewer::capture(unsigned sample_count) const {
        return capture(sample_count, graphics::FrameReadback::color_depth_ids);
    }
    graphics::FrameImage Viewer::capture(unsigned sample_count, graphics::FrameReadback readback) const {
        if (!initialized_) {
            auto *host = const_cast<Viewer *>(this);
            host->init();
            host->initialized_ = true;
        }
        if (window_) {
            update_interaction_overlays();
        }
        // A count that is not a power of two from 1 to 64 is the caller's mistake and
        // throws, as on OpenGL; a well-formed count the device cannot do steps down to
        // the largest it can, because the capture itself is not a quality debate.
        if (!is_valid_sample_count(sample_count))
            throw std::invalid_argument("invalid capture sample count");
        int fw = 0, fh = 0;
        framebuffer_size(fw, fh);
        return impl_->capture(*camera(), background_color(), unsigned(supported_sample_count(int(sample_count))),
                              fw, fh, snapshot_hud_, readback);
    }
} // namespace easy3d
#else // OpenGL
namespace easy3d {

    float Viewer::dpi_scaling() const {
        return impl_->dpi_scaling;
    }
    void Viewer::set_samples(unsigned samples) {
        if (!is_valid_sample_count(samples))
            throw std::invalid_argument("viewer sample count must be a power of two from 1 to 64");
        // The GLFW window's sample count is fixed at creation; this updates the
        // count used by subsequent offscreen captures and file snapshots.
        samples_ = int(supported_sample_count(int(samples)));
    }
    Viewer::Viewer(const std::string &title,
                   const WindowOptions &window,
                   const DeviceOptions &options)
        : window_(nullptr), title_(title), samples_(0), // Liangliang: actual samples received known only after window creation
          reveal_pending_(window.visible && !window.full_screen), background_color_(setting::background_color),
          show_easy3d_logo_(true), show_pivot_point_(false), show_frame_rate_(false),
          model_idx_(-1), impl_(new Impl(*this)) {
        if (window.width <= 0 || window.height <= 0)
            throw std::invalid_argument("window dimensions must be positive");
        const int samples = window.samples;
        if (samples < 0 || (samples && !is_valid_sample_count(unsigned(samples))))
            throw std::invalid_argument("invalid viewer sample count");
        // Avoid locale-related number parsing issues.
        setlocale(LC_NUMERIC, "C");

        animation_func_ = nullptr;

        // Initialize logging (if it has not been initialized yet)
        if (!logging::is_initialized())
            logging::initialize(false, true, true, false, "default", 9);

        // create and setup window
        window_ = create_window(title, window, options);
        try {
            setup_callbacks(window_);

            // create and set up the camera
            camera_ = std::unique_ptr<Camera>(new Camera);
            camera_->set_screen_width_and_height(width_, height_);
            camera_->set_type(Camera::PERSPECTIVE);
            set_default_camera_orientation(*camera_);
            camera_->show_entire_scene();

            easy3d::connect(&camera_->frame_modified, this, &Viewer::update);

            /* Poll for events once before starting a potentially lengthy loading process.*/
            glfwPollEvents();

            manual_ = default_manual;
        } catch (...) {
            cleanup();
            throw;
        }
    }
    Viewer::Viewer(int width, int height, const DeviceOptions &options)
        : Viewer("Easy3D OffScreen Renderer", [&] {
            WindowOptions window;
            window.width = width > 0 ? width : throw std::invalid_argument("offscreen width must be positive");
            window.height = height > 0 ? height : throw std::invalid_argument("offscreen height must be positive");
            window.samples = 4;
            window.visible = false;
            return window;
        }(), options) {
        manual_.clear();
        width_ = width;
        height_ = height;
        impl_->dpi_scaling = 1.0f;
        init();
        resize(width, height);
    }
    GLFWwindow *Viewer::create_window(const std::string &title,
                                      const WindowOptions &window,
                                      const DeviceOptions &options) {
        const int samples = window.samples;
        int gl_major = options.major;
        int gl_minor = options.minor;
#if defined(__APPLE__)
        // macOS maps any OpenGL 4.x request to a 4.1 core profile. Clamp the
        // request so GLFW does not raise 65543, but keep the fallback warning.
        if (gl_major > 4 || (gl_major == 4 && gl_minor > 1)) {
            LOG_N_TIMES(1, WARNING) << "OpenGL " << gl_major << '.' << gl_minor
                                    << " context unavailable; falling back to 4.1";
            gl_major = 4;
            gl_minor = 1;
        }
#endif
        if (gl_major < 3 || (gl_major == 3 && gl_minor < 3)) {
            const std::string message = "OpenGL viewer requires OpenGL 3.3 or later (requested " +
                                        std::to_string(gl_major) + "." + std::to_string(gl_minor) + ")";
            LOG(ERROR) << message;
            throw std::invalid_argument(message);
        }
        int width = window.width;
        int height = window.height;

        // The only place the unified sample count is translated into the OpenGL dialect.
        // GLFW_SAMPLES is a *minimum*, and any positive value asks the native pixel-format
        // chooser for a real multisample buffer (a request of 1 measured a 2x context on
        // macOS), while 0 asks for none -- so "one sample means no MSAA" is a zero-sample
        // hint here. The count actually obtained is read back from GL_SAMPLES below.
        const int msaa_hint = samples > 1 ? samples : 0;

        impl_->runtime = detail::GlfwRuntime::acquire();

        // The requested version leads the ladder, so asking for 3.3 gets a 3.3 context and
        // the 4.3 default gets the context linked lists, program introspection and debug
        // messages need. Each rung is tried only if the one above it cannot be created; 4.1
        // keeps program binaries on drivers capped below 4.3, and 3.3 is the floor. macOS
        // is clamped to 4.1 above, warning as if the 4.1 rung had been reached, so its first
        // attempt already succeeds.
        std::vector<std::pair<int, int>> versions{{gl_major, gl_minor}};
        if (gl_major > 4 || (gl_major == 4 && gl_minor > 1))
            versions.emplace_back(4, 1);
        if (gl_major > 3 || (gl_major == 3 && gl_minor > 3))
            versions.emplace_back(3, 3);

        const std::string title_str = window_title(title);

        GLFWwindow *glfw_window = nullptr;
        for (size_t i = 0; i < versions.size() && !glfw_window; ++i) {
            const int major = versions[i].first, minor = versions[i].second;
            if (i > 0)
                LOG_N_TIMES(1, WARNING) << "OpenGL " << versions[i - 1].first << '.' << versions[i - 1].second
                                        << " context unavailable; falling back to " << major << '.' << minor;

            // Reset the hints, allowing viewers to have different hints.
            glfwDefaultWindowHints();

            glfwWindowHint(GLFW_SAMPLES, msaa_hint);

            glfwWindowHint(GLFW_STENCIL_BITS, options.stencil_bits);
            glfwWindowHint(GLFW_DEPTH_BITS, options.depth_bits);

            /* Request a forward compatible core profile context. Every candidate is at
               least 3.3, and the usable 3.3+ contexts on both platforms are
               forward-compatible core profiles. */
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, major);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, minor);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
            glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

            // make the whole window transparent
            //glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);

            // A requested window appears with its first frame (draw_frame()), never empty. A
            // full-screen window shows at once.
            glfwWindowHint(GLFW_VISIBLE, window.visible && window.full_screen ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_RESIZABLE, window.resizable ? GLFW_TRUE : GLFW_FALSE);

            if (window.full_screen) {
                GLFWmonitor *monitor = glfwGetPrimaryMonitor();
                const GLFWvidmode *mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
                if (mode) {
                    width = mode->width;
                    height = mode->height;
                } else
                    LOG(WARNING) << "could not query the video mode of the primary monitor";
                glfw_window = glfwCreateWindow(width, height, title_str.c_str(), monitor, impl_->runtime->opengl_share_window());
            } else {
                glfw_window = glfwCreateWindow(width, height, title_str.c_str(), nullptr, impl_->runtime->opengl_share_window());
            }
        }

        if (!glfw_window) {
            std::string error_message =
                "could not create an OpenGL " + std::to_string(gl_major) + "." + std::to_string(gl_minor) +
                " context, nor any version down to 3.3!";
            LOG(ERROR) << error_message;
            throw std::runtime_error(error_message);
        }

        const auto previous_context = glfwGetCurrentContext();
        auto close_failed_window = [previous_context](GLFWwindow *failed) {
            glfwDestroyWindow(failed);
            glfwMakeContextCurrent(previous_context);
        };
        std::unique_ptr<GLFWwindow, decltype(close_failed_window)> guard(glfw_window, close_failed_window);
        glfwSetWindowUserPointer(glfw_window, this);
        glfwSetInputMode(glfw_window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

        // Frame-rate behavior of the render loop, the OpenGL counterpart of the Vulkan present
        // mode chosen in easy3d/renderer/backends/vulkan/render_device.cpp. Read both comments
        // before changing one.
        //
        // glfwSwapInterval(1) limits the loop to the display rate: every buffer swap waits for the
        // display's vertical blank (vsync). On a 60 Hz panel the loop then runs at 60 fps, the same
        // as the Vulkan backend, with no tearing.
        //
        // glfwSwapInterval(0) runs free: no wait, so the loop goes as fast as the CPU and GPU allow,
        // far above the display rate. The extra frames are thrown away, so this costs power and heat
        // for no visible gain, and a frame-rate readout then reports the production rate, not the
        // displayed rate. The interval belongs to the current context, so the call must stay after
        // glfwMakeContextCurrent() as it is here.
        glfwMakeContextCurrent(glfw_window);
        glfwSwapInterval(1);

        // Load OpenGL and its extensions
        if (!OpenglUtil::init()) {
            LOG(ERROR) << "failed to load OpenGL and its extensions!";
            throw std::runtime_error("failed to load OpenGL and its extensions!");
        }

#ifndef NDEBUG
        opengl::setup_gl_debug_callback();
#endif

        VLOG(1) << "OpenGL vendor: " << glGetString(GL_VENDOR);
        VLOG(1) << "OpenGL renderer: " << glGetString(GL_RENDERER);
        // The DeviceOptions request, even if the loop above fell back; the next line reports
        // the context actually created.
        VLOG(1) << "OpenGL context version requested: " << gl_major << '.' << gl_minor;
        VLOG(1) << "OpenGL version received: " << glGetString(GL_VERSION);
        VLOG(1) << "GLSL version received: " << glGetString(GL_SHADING_LANGUAGE_VERSION);

        // GL_SAMPLES reports the OpenGL dialect (0 for a plain window), and samples_
        // keeps that value; the public samples() normalizes it to the unified 1.
        glGetIntegerv(GL_SAMPLES, &samples_);
        int max_num = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &max_num);

        // warn the user if the requests were not satisfied. msaa_hint == 0 is the
        // request for no MSAA, which is satisfied by the 0 samples received.
        if (msaa_hint > 0 && samples_ != msaa_hint) {
            if (samples_ == 0)
                LOG(WARNING) << "MSAA not available (samples received: " << samples_ << ", requested: " << samples << ", max support: " << max_num << ")";
            else
                LOG(WARNING) << "MSAA with " << samples_ << " samples (requested: " << samples << ", max support: " << max_num << ")";
        } else
            VLOG(1) << "samples received: " << samples_ << " (requested: " << samples << ", max support: " << max_num << ")";

        // the requested viewer size might not be satisfied, thus we query the actual size
        glfwGetWindowSize(glfw_window, &width_, &height_);
        VLOG(1) << "viewer size (width/height): " << width_ << "/" << height_;

        float xscale(0), yscale(0);
        glfwGetWindowContentScale(glfw_window, &xscale, &yscale);
        LOG_IF(xscale != yscale, ERROR) << "glfw_window content scale in X and Y directions not identical (X: " << xscale
                                        << ", Y: " << yscale << ")";
        impl_->dpi_scaling = static_cast<float>(xscale + yscale) * 0.5f;
        VLOG(1) << "DPI scaling: " << dpi_scaling();

        glfwGetFramebufferSize(glfw_window, &framebuffer_width_, &framebuffer_height_);
        impl_->runtime->attach_opengl_window(glfw_window);
        return guard.release();
    }
    template <class Callback> void Viewer::dispatch_callback(GLFWwindow *window, const Callback &callback) noexcept {
        auto *viewer = static_cast<Viewer *>(glfwGetWindowUserPointer(window));
        if (!viewer)
            return;
        try {
            glfwMakeContextCurrent(window);
            callback(*viewer);
            if (viewer->callback_error_)
                glfwSetWindowShouldClose(window, GLFW_TRUE);
        } catch (...) {
            if (!viewer->callback_error_)
                viewer->callback_error_ = std::current_exception();
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
    }
    void Viewer::setup_callbacks(GLFWwindow *window) {
        glfwSetWindowRefreshCallback(window,
                                     [](GLFWwindow *win) { dispatch_callback(win, [](Viewer &v) { v.update(); }); });
        // Camera/input coordinates are logical window units; the shared ViewerBase
        // routers own all input state and event ordering on both backends.
        glfwSetCursorPosCallback(window, [](GLFWwindow *win, double x, double y) {
            dispatch_callback(win, [&](Viewer &v) {
                v.handle_cursor_pos(int(x), int(y), detail::GlfwRuntime::modifiers(win));
            });
        });
        glfwSetMouseButtonCallback(window, [](GLFWwindow *win, int button, int action, int modifiers) {
            dispatch_callback(win, [&](Viewer &v) {
                double x, y;
                glfwGetCursorPos(win, &x, &y);
                v.handle_mouse_button(int(x), int(y), button, action, modifiers);
            });
        });
        glfwSetKeyCallback(window, [](GLFWwindow *win, int key, int, int action, int mods) {
            dispatch_callback(win, [&](Viewer &v) { v.handle_key(key, action, mods); });
        });
        glfwSetCharCallback(window, [](GLFWwindow *win, unsigned int codepoint) {
            dispatch_callback(win, [&](Viewer &v) { v.handle_character(codepoint); });
        });
        glfwSetDropCallback(window, [](GLFWwindow *win, int count, const char **filenames) {
            dispatch_callback(win, [&](Viewer &v) {
                std::vector<std::string> names(count);
                for (int i = 0; i < count; ++i)
                    names[i] = filenames[i];
                v.handle_drop(names);
            });
        });
        glfwSetScrollCallback(window, [](GLFWwindow *win, double dx, double dy) {
            dispatch_callback(win, [&](Viewer &v) {
                double x, y;
                glfwGetCursorPos(win, &x, &y);
                v.handle_scroll(int(x), int(y), dx, dy);
            });
        });
        glfwSetWindowSizeCallback(window, [](GLFWwindow *win, int w, int h) {
            dispatch_callback(win, [&](Viewer &v) { v.callback_event_resize(w, h); });
        });
        glfwSetFramebufferSizeCallback(window, [](GLFWwindow *win, int, int) {
            dispatch_callback(win, [&](Viewer &v) {
                int w, h;
                glfwGetWindowSize(win, &w, &h);
                v.callback_event_resize(w, h);
            });
        });
        glfwSetWindowFocusCallback(window, [](GLFWwindow *win, int focused) {
            dispatch_callback(win, [&](Viewer &v) { v.handle_focus(focused != 0); });
        });
        // // The close button asks the same question as the keys: clear the close flag the window
        // // system has just set, and let the next frame ask.
        // glfwSetWindowCloseCallback(window, [](GLFWwindow *win) {
        //     dispatch_callback(win, [win](Viewer &v) {
        //         glfwSetWindowShouldClose(win, GLFW_FALSE);
        //         v.request_close_confirmation();
        //     });
        // });
    }
    Viewer::~Viewer() {
        cleanup();
        LOG(INFO) << "viewer terminated. Bye!";
    }
    void Viewer::cleanup() {
        if (!window_)
            return;

        detail::OpenGLContextScope context_guard(window_);
        glfwSetWindowUserPointer(window_, nullptr);
        clear_scene();
        camera_.reset();
        impl_->corner_axes_commands.clear();
        impl_->corner_axes_geometry.reset();
        text_layout_.reset();
        impl_->drawable_renderer.reset();
        impl_->query_device.reset();
        impl_->overlays.clear();
        impl_->overlays_foreground = false;

        impl_->runtime->detach_opengl_window(window_);
        glfwDestroyWindow(window_);
        window_ = nullptr;
        context_guard.restore();
        impl_->runtime.reset();
    }
    void Viewer::init() {
        glfwMakeContextCurrent(window_);
        //// back face culling?
        //glEnable(GL_CULL_FACE);
        //glCullFace(GL_BACK); // culls only the back faces

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);

        glClearDepth(1.0f);
        glClearColor(background_color_[0], background_color_[1], background_color_[2], background_color_[3]);

        // camera is manipulated by the mouse, working in the screen coordinate system
        // (different from the viewport or framebuffer size, which are in pixel coordinates)
        if (camera_->screen_width() != width_ || camera_->screen_height() != height_)
            camera_->set_screen_width_and_height(width_, height_);
        int fw, fh;
        glfwGetFramebufferSize(window_, &fw, &fh);
        glViewport(0, 0, fw, fh);

        ensure_text_layout_engine();

        initialized_ = true;
        print_usage();
    }
    void Viewer::pre_draw() {
        glfwMakeContextCurrent(window_);
        glClearColor(background_color_[0], background_color_[1], background_color_[2], 1.0f);
        glClearDepth(1.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    }
    void Viewer::post_draw() {}

    bool Viewer::Impl::submit(const std::vector<graphics::DrawCommand> &commands,
                              const graphics::RenderOptions &options) {
        int width = 0, height = 0;
        owner.frame_size(width, height);
        if (width <= 0 || height <= 0)
            throw std::runtime_error("cannot submit a frame with an empty render target");
        auto &device = owner.query_device();
        if (snapshot.active)
            snapshot.image = device.render(uint32_t(width), uint32_t(height), commands, options);
        else
            owner.query_presentation_device().present(uint32_t(width), uint32_t(height), commands, options);
        report_dropped_fragments(device, options.transparency);
        return true;
    }

    void Viewer::prune_drawable_cache() const {
        auto &renderer = impl_->drawable_renderer;
        if (renderer)
            renderer->prune();
    }

    graphics::RenderDevice &Viewer::query_device() const {
        auto &device = impl_->query_device;
        if (!device)
            device = graphics::create_device();
        return *device;
    }

    std::shared_ptr<const graphics::PointData> Viewer::point_resource(Drawable *drawable) const {
        if (!drawable || drawable->type() != Drawable::DT_POINTS)
            throw std::invalid_argument("selection requires a point drawable");
        std::shared_ptr<Drawable> owner;
        for (const auto &model : models_)
            if (model->renderer())
                for (const auto &d : model->renderer()->points_drawables())
                    if (d.get() == drawable)
                        owner = d;
        for (const auto &d : drawables_)
            if (d.get() == drawable)
                owner = d;
        if (!owner)
            throw std::invalid_argument("point drawable does not belong to this viewer");
        QueryContext context(window_);
        auto &renderer = impl_->drawable_renderer;
        if (!renderer)
            renderer.reset(new graphics::DrawableRenderer);
        return renderer->command(owner, 0, *camera(), clipping_planes()).geometry->point_data();
    }
    unsigned Viewer::supported_sample_mask() const {
        // Offscreen multisample storage is capped by GL_MAX_SAMPLES, and reading it
        // needs a current context. Without a window only single-sample is promised.
        if (!window_)
            return 1;
        QueryContext context(window_);
        return query_device().supported_sample_counts(graphics::PointStyle::plain);
    }
    graphics::FrameImage Viewer::capture() const {
        return capture(samples());
    }
    graphics::FrameImage Viewer::capture(unsigned count) const {
        return capture(count, graphics::FrameReadback::color_depth_ids);
    }
    graphics::FrameImage Viewer::capture(unsigned count, graphics::FrameReadback readback) const {
        if (!count || count > 64 || (count & (count - 1)))
            throw std::invalid_argument("invalid capture sample count");
        QueryContext context(window_);
        auto *self = const_cast<Viewer *>(this);
        if (!initialized_) {
            self->init();
            self->initialized_ = true;
        }
        int w = 0, h = 0;
        framebuffer_size(w, h);
        if (w <= 0 || h <= 0)
            throw std::invalid_argument("unsupported capture dimensions");
        count = unsigned(supported_sample_count(int(count)));

        Camera snapshot(*camera());
        snapshot.frame()->set_pivot_point(camera()->pivot_point());
        snapshot.projection_matrix();
        snapshot.model_view_matrix();
        snapshot.set_projection_matrix(camera()->projection_matrix());
        snapshot.set_model_view_matrix(camera()->model_view_matrix());
        for (unsigned i = 0; i < 16; ++i)
            if (!std::isfinite(snapshot.model_view_projection_matrix()[i]))
                throw std::invalid_argument("nonfinite capture camera");

        // capture() stays a raw scene-command frame: it carries the viewer HUD and
        // application overlays, but none of the effects driven by RenderSettings.
        auto commands = draw_commands(snapshot, w, h);
        std::vector<DrawSource> sources;
        std::vector<graphics::DrawCommand> source_commands;
        if (render_settings().transparency.enabled) {
            if (const auto *grid_viewer = dynamic_cast<const GridViewer *>(this))
                source_commands = grid_viewer->draw_commands(snapshot, w, h, &sources);
            else
                source_commands = draw_commands(snapshot, w, h, &sources);
        }
        strip_settings_transparency(commands, sources, source_commands);
        update_interaction_overlays();
        const ivec4 saved_tile = overlay_tile_;
        overlay_tile_ = ivec4(0);
        const auto overlays = overlay_commands(snapshot_hud_, true);
        overlay_tile_ = saved_tile;
        commands.insert(commands.end(), overlays.begin(), overlays.end());

        graphics::RenderOptions options;
        options.background = background_color();
        options.samples = count;
        options.readback = readback;
        return query_device().render(uint32_t(w), uint32_t(h), commands, options);
    }
} // namespace easy3d
#endif // !EASY3D_HAS_VULKAN

namespace easy3d {
    graphics::detail::PresentationDevice &Viewer::query_presentation_device() const {
        auto *device = dynamic_cast<graphics::detail::PresentationDevice *>(&query_device());
        if (!device)
            throw std::logic_error("viewer device does not support window presentation");
        return *device;
    }

    const graphics::RenderDevice &Viewer::device() const {
        return query_device();
    }

    std::vector<std::uint32_t> Viewer::select_points(const graphics::PointSelectionRequest &request) const {
        QueryContext context(window_);
        return query_device().select_points(request);
    }

    Viewer::PickResult Viewer::pick(int x, int y) const {
        PickResult result;
        int px, py;
        if (!window_pixel(x, y, px, py))
            return result;
        int fw, fh;
        framebuffer_size(fw, fh);
        QueryContext context(window_);
        // One backend draw re-renders the visible scene with object/primitive IDs and
        // depth. Sampling the cursor pixel therefore names the nearest drawable (and
        // its triangle for meshes) without any CPU ray casting.
        // Keep commands and source mapping together for this exact synchronous draw.
        // This whole-scene query is intentionally not delegated to the Picker classes:
        // they operate on one caller-supplied model with a borrowed camera and own
        // their offscreen resources, while the viewer already owns every model,
        // drawable and the device, so it can answer in a single submission.
        std::vector<DrawSource> sources;
        const auto commands = draw_commands(*camera(), fw, fh, &sources);
        const auto sample = query_device().sample_pixel(uint32_t(fw), uint32_t(fh), commands,
                                                        uint32_t(px), uint32_t(py));
        if (sample.id.object >= sources.size() || sample.depth >= 1.0f)
            return result;
        result.model = sources[sample.id.object].model;
        result.drawable = sources[sample.id.object].drawable;
        result.primitive = sample.id.primitive;
        result.depth = sample.depth;
        result.position = pixel_to_world(px, py, result.depth);
        result.face_index = picked_face_index(dynamic_cast<SurfaceMesh *>(result.model.get()),
                                              result.drawable.get(), result.primitive);
        return result;
    }

    bool Viewer::read_scene_depth(int x, int y, const Camera &snapshot, float &depth) const {
        // x/y are framebuffer pixels; the camera carries logical screen dimensions.
        int fw = 0, fh = 0;
        framebuffer_size(fw, fh);
        QueryContext context(window_);
        const auto commands = draw_commands(snapshot, fw, fh);
        const auto pixel = query_device().sample_pixel(uint32_t(fw), uint32_t(fh), commands,
                                                       uint32_t(x), uint32_t(y));
        depth = pixel.depth;
        return pixel.id.object != UINT32_MAX;
    }
} // namespace easy3d
