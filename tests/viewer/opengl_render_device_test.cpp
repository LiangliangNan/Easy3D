// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_window.h"
#include <easy3d/renderer/backends/opengl/opengl.h>
#include <easy3d/viewer/offscreen.h>
#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/render_device.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/drawable_renderer.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/drawable_lines_2D.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/util/initializer.h>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace easy3d;
using namespace easy3d::graphics;

namespace {

    void require(bool value, const char *message) {
        if (!value)
            throw std::runtime_error(message);
    }

    template<class Function>
    void rejects(Function function) {
        bool threw = false;
        try {
            function();
        } catch (const std::invalid_argument &) {
            threw = true;
        }
        require(threw, "invalid command was accepted");
    }

    DrawCommand rectangle(float x0, float y0, float x1, float y1, float z, const vec4 &color,
                          bool overlay = false, bool depth_test = false) {
        std::vector<Vertex> vertices(4);
        vertices[0].position = vec3(x0, y0, z);
        vertices[1].position = vec3(x1, y0, z);
        vertices[2].position = vec3(x1, y1, z);
        vertices[3].position = vec3(x0, y1, z);
        vertices[0].texcoord = vec2(0, 0);
        vertices[1].texcoord = vec2(1, 0);
        vertices[2].texcoord = vec2(1, 1);
        vertices[3].texcoord = vec2(0, 1);
        DrawCommand command;
        command.geometry = std::make_shared<Geometry>(std::move(vertices),
                                                     std::vector<uint32_t>{0, 1, 2, 0, 2, 3},
                                                     Topology::triangles, std::vector<uint32_t>{71, 72});
        command.color = color;
        command.overlay = overlay;
        command.overlay_depth_test = depth_test;
        return command;
    }

    size_t pixel(unsigned width, unsigned x, unsigned y) {
        return size_t(y) * width + x;
    }

    bool same_ids(const std::vector<FrameImage::Id> &a, const std::vector<FrameImage::Id> &b) {
        require(a.size() == b.size(), "picking buffer sizes differ");
        for (size_t i = 0; i < a.size(); ++i)
            require(a[i].object == b[i].object && a[i].primitive == b[i].primitive,
                    "overlay changed scene picking IDs");
        return true;
    }

    bool same_ids(const FrameImage &a, const FrameImage &b) {
        require(a.ids.size() == b.ids.size(), "picking buffer sizes differ");
        for (size_t i = 0; i < a.ids.size(); ++i)
            require(a.ids[i].object == b.ids[i].object && a.ids[i].primitive == b.ids[i].primitive,
                    "overlay changed scene picking IDs");
        return true;
    }

    void probe(const FrameImage &frame, unsigned x, unsigned y, int r, int g, int b, int a = 255) {
        const size_t offset = pixel(frame.width, x, y) * 4;
        const int expected[] = {r, g, b, a};
        for (unsigned c = 0; c < 4; ++c) {
            if (std::abs(int(frame.rgba[offset + c]) - expected[c]) > 1) {
                std::cerr << "color probe at " << x << "," << y << " channel " << c
                          << ": expected " << expected[c] << ", got " << int(frame.rgba[offset + c]) << std::endl;
                throw std::runtime_error("color probe mismatch");
            }
        }
    }

    void exercise(RenderDevice &device) {
        require(device.backend() == Backend::opengl, "OpenGL backend missing");
        require(!device.name().empty(), "OpenGL device name missing");
        require(!device.driver_version().empty(), "OpenGL driver version missing");
        require((device.supported_sample_counts() & 1) != 0, "single-sample count missing");

        RenderOptions blank_options;
        blank_options.background = vec4(.1f, .2f, .3f, .4f);
        const FrameImage blank = device.render(17, 13, {}, blank_options);
        require(blank.width == 17 && blank.height == 13, "empty frame dimensions differ");
        require(blank.rgba.size() == 17 * 13 * 4 && blank.depth.size() == 17 * 13 && blank.ids.size() == 17 * 13,
                "empty frame readback sizes differ");
        probe(blank, 8, 6, 26, 51, 77, 102);
        require(blank.depth[pixel(17, 8, 6)] == 1, "empty scene depth was not cleared");
        require(blank.ids[pixel(17, 8, 6)].object == UINT32_MAX &&
                blank.ids[pixel(17, 8, 6)].primitive == UINT32_MAX, "empty scene IDs were not cleared");
        RenderOptions color_only_options;
        color_only_options.background = vec4(.1f, .2f, .3f, .4f);
        color_only_options.samples = 1;
        color_only_options.transparency = TransparencyMethod::sorted;
        color_only_options.peel_layers = 4;
        color_only_options.readback = FrameReadback::color;
        const FrameImage color_only = device.render(17, 13, {}, color_only_options);
        require(color_only.depth.empty() && color_only.ids.empty(),
                "color-only readback copied scene data");
        require(color_only.rgba == blank.rgba, "color-only readback changed color pixels");

        RenderOptions black;
        black.background = vec4(0);
        auto scene = rectangle(-1, -1, 1, 1, 0, vec4(0, 0, 1, 1));
        scene.object_id = 13;
        const FrameImage frame = device.render(65, 65, {scene}, black);
        probe(frame, 10, 10, 0, 0, 255);
        probe(frame, 54, 54, 0, 0, 255);
        require(frame.ids[pixel(65, 32, 32)].object == 13 &&
                frame.ids[pixel(65, 32, 32)].primitive == 71, "triangle picking ID mismatch");
        require(std::abs(frame.depth[pixel(65, 32, 32)] - .5f) < 1e-6f, "OpenGL clip depth was converted twice");

        auto left = rectangle(-1, -1, 1, 1, 0, vec4(1, 0, 0, 1));
        left.object_id = 14;
        left.viewport = ivec4(0, 0, 32, 32);
        auto right = rectangle(-1, -1, 1, 1, 0, vec4(0, 0, 1, 1));
        right.object_id = 15;
        right.viewport = ivec4(32, 0, 32, 32);
        const auto full_width_overlay = graphics::shape::draw_quad_filled(Rect(0, 64, 0, 16), vec4(0, 1, 0, 1), 64, 32);
        const auto adjacent_overlay = device.render(64, 32, {left, right, full_width_overlay}, black);
        probe(adjacent_overlay, 8, 8, 0, 255, 0);
        probe(adjacent_overlay, 56, 8, 0, 255, 0);
        probe(adjacent_overlay, 8, 24, 255, 0, 0);
        probe(adjacent_overlay, 56, 24, 0, 0, 255);

        auto reordered = rectangle(-1, -1, 1, 1, 0, vec4(0, 0, 1, 1));
        reordered.object_id = 13;
        reordered.geometry = std::make_shared<Geometry>(scene.geometry->vertices(),
                                                       std::vector<uint32_t>{2, 1, 0, 3, 2, 0},
                                                       Topology::triangles, std::vector<uint32_t>{71, 72});
        const FrameImage reordered_frame = device.render(65, 65, {reordered}, black);
        unsigned first_triangle = 0, second_triangle = 0;
        for (const auto &id : reordered_frame.ids) {
            first_triangle += id.primitive == 71;
            second_triangle += id.primitive == 72;
        }
        require(first_triangle > 0 && second_triangle > 0, "indexed geometry lost exact primitive IDs");

        auto image = std::make_shared<Image>(2, 2, std::vector<unsigned char>{
                0, 255, 0, 255, 0, 255, 0, 255,
                255, 0, 0, 255, 255, 0, 0, 255});
        auto textured = rectangle(-1, -1, 1, 1, 0, vec4(1));
        textured.texture = image;
        const FrameImage texture_frame = device.render(65, 65, {textured}, black);
        probe(texture_frame, 32, 54, 255, 0, 0);
        probe(texture_frame, 32, 10, 0, 255, 0);

        const auto image_quad = graphics::shape::draw_quad_textured(Rect(0, 64, 0, 64), image, 65, 65);
        RenderOptions overlay_options;
        overlay_options.background = vec4(0);
        overlay_options.readback = FrameReadback::color;
        const FrameImage overlay_frame = device.render(65, 65, {image_quad}, overlay_options);
        probe(overlay_frame, 32, 54, 255, 0, 0);
        probe(overlay_frame, 32, 10, 0, 255, 0);
        require(overlay_frame.depth.empty() && overlay_frame.ids.empty(),
                "textured overlay options did not select color-only readback");

        auto hidden = rectangle(-1, -1, 1, 1, .5f, vec4(1, 0, 0, .5f), true, true);
        hidden.object_id = 99;
        auto visible = rectangle(-1, -1, 1, 1, -.5f, vec4(1, 0, 0, .5f), true, true);
        visible.object_id = 99;
        const FrameImage hidden_frame = device.render(65, 65, {hidden, scene}, black);
        probe(hidden_frame, 32, 32, 0, 0, 255);
        require(same_ids(hidden_frame, frame) && hidden_frame.depth == frame.depth,
                "depth annotation changed scene picking/depth");
        const FrameImage visible_frame = device.render(65, 65, {visible, scene}, black);
        probe(visible_frame, 32, 32, 128, 0, 128);
        require(same_ids(visible_frame, frame) && visible_frame.depth == frame.depth,
                "visible annotation changed scene picking/depth");
        auto flat = rectangle(-1, -1, 1, 1, 1, vec4(0, 1, 0, 1), true);
        probe(device.render(65, 65, {flat, visible, scene}, black), 32, 32, 0, 255, 0);
        auto highlighted = rectangle(-1, -1, 1, 1, 1, vec4(0, 1, 0, 1), true);
        auto highlighted_vertices = highlighted.geometry->vertices();
        for (auto &vertex : highlighted_vertices)
            vertex.highlight = vec4(1, 0, 0, 1);
        highlighted.geometry = std::make_shared<Geometry>(std::move(highlighted_vertices),
                                                         highlighted.geometry->indices(), Topology::triangles);
        probe(device.render(65, 65, {highlighted, scene}, black), 32, 32, 0, 255, 0);

        auto hud_far = rectangle(-1, -1, 1, 1, .5f, vec4(1, 0, 0, 1), true);
        hud_far.overlay_independent_depth = true;
        auto hud_near = rectangle(-1, -1, 1, 1, -.5f, vec4(0, 1, 0, 1), true);
        hud_near.overlay_independent_depth = true;
        for (unsigned samples : {1u, 4u}) {
            if (!(device.supported_sample_counts() & samples))
                continue;
            const FrameImage hud_frame = [&]{ RenderOptions o; o.background=vec4(0); o.samples=samples; return device.render(65, 65, {hud_far, hud_near, scene}, o); }();
            const FrameImage hud_reversed = [&]{ RenderOptions o; o.background=vec4(0); o.samples=samples; return device.render(65, 65, {hud_near, hud_far, scene}, o); }();
            probe(hud_frame, 32, 32, 0, 255, 0);
            require(hud_reversed.rgba == hud_frame.rgba, "independent HUD ignored nearest-surface depth");
            require(same_ids(hud_frame, frame) && hud_frame.depth == frame.depth,
                    "independent HUD changed scene picking or depth");
            probe([&]{ RenderOptions o; o.background=vec4(0); o.samples=samples; return device.render(65, 65, {flat, hud_near, hud_far, scene}, o); }(), 32, 32, 0, 255, 0);
        }

        auto farther = rectangle(-1, -1, 1, 1, .5f, vec4(0, 0, 1, 1));
        farther.object_id = 21;
        farther.transparent = true;
        auto nearer = rectangle(-1, -1, 1, 1, -.5f, vec4(1, 0, 0, .5f));
        nearer.object_id = 22;
        nearer.transparent = true;
        const FrameImage sorted = device.render(65, 65, {nearer, farther}, black);
        probe(sorted, 32, 32, 128, 0, 128);
        require(sorted.ids[pixel(65, 32, 32)].object == 22, "nearest transparent surface was not pickable");

        auto ranged_farther = farther;
        ranged_farther.set_depth_range(vec2(.6f, .8f));
        auto ranged_nearer = nearer;
        ranged_nearer.set_depth_range(vec2(0, .2f));
        const FrameImage range_sorted = device.render(65, 65, {ranged_nearer, ranged_farther}, black);
        probe(range_sorted, 32, 32, 128, 0, 128);
        require(range_sorted.ids[pixel(65, 32, 32)].object == 22,
                "transparent sorting ignored mapped depth ranges");

        Vertex point;
        point.position = vec3(0);
        DrawCommand points;
        points.geometry = std::make_shared<Geometry>(std::vector<Vertex>{point}, std::vector<uint32_t>{0},
                                                    Topology::points, std::vector<uint32_t>{87});
        points.object_id = 33;
        points.point_size = 12;
        points.color = vec4(1, 0, 0, 1);
        const FrameImage point_frame = device.render(64, 48, {points}, black);
        unsigned hits = 0;
        for (const auto &id : point_frame.ids) {
            if (id.object == 33) {
                ++hits;
                require(id.primitive == 87, "expanded point lost its primitive ID");
            }
        }
        require(hits == 144, "plain point is not an exact framebuffer-pixel square");

        auto ranged_point = points;
        ranged_point.point_style = PointStyle::sphere;
        ranged_point.sphere_radius = .5f;
        const FrameImage unscaled_impostor = device.render(64, 48, {ranged_point}, black);
        ranged_point.set_depth_range(vec2(.4f, .6f));
        const FrameImage impostor_depth = device.render(64, 48, {ranged_point}, black);
        probe(impostor_depth, 32, 24, 255, 0, 0);
        const float expected_depth = .4f + .2f * unscaled_impostor.depth[pixel(64, 32, 24)];
        // Portable depth endpoints are quantized to 15 bits.
        const float depth_tolerance = 2.0f / 32767.0f;
        if (std::abs(impostor_depth.depth[pixel(64, 32, 24)] - expected_depth) >= depth_tolerance) {
            std::ostringstream message;
            message << "analytic impostor ignored the command depth range: got "
                    << impostor_depth.depth[pixel(64, 32, 24)] << ", expected " << expected_depth
                    << " from unscaled depth " << unscaled_impostor.depth[pixel(64, 32, 24)];
            require(false, message.str().c_str());
        }

        if (device.supported_sample_counts() & 4) {
            auto msaa_scene = rectangle(-.8f, -.8f, .8f, .8f, 0, vec4(0, 0, 1, 1));
            msaa_scene.object_id = 13;
            const FrameImage msaa_reference = device.render(65, 65, {msaa_scene}, black);
            const FrameImage msaa = [&]{ RenderOptions o; o.background=vec4(0); o.samples=4; return device.render(65, 65, {msaa_scene}, o); }();
            unsigned partial = 0;
            for (size_t i = 0; i < msaa.ids.size(); ++i) {
                require(msaa.ids[i].object == msaa_reference.ids[i].object &&
                        msaa.ids[i].primitive == msaa_reference.ids[i].primitive, "MSAA changed picking IDs");
                require(std::abs(msaa.depth[i] - msaa_reference.depth[i]) < 1e-6f, "MSAA changed center depth");
                partial += msaa.rgba[4 * i + 2] > 0 && msaa.rgba[4 * i + 2] < 255;
            }
            require(partial > 0, "MSAA resolve has no partial edge coverage");
        }

        auto tile = rectangle(-1, -1, 1, 1, 0, vec4(1));
        tile.object_id = 44;
        tile.viewport = ivec4(2, 3, 4, 5);
        const FrameImage tiled = device.render(16, 16, {tile}, black);
        unsigned tile_hits = 0;
        for (const auto &id : tiled.ids)
            tile_hits += id.object == 44;
        require(tile_hits == 20, "top-left viewport/scissor conversion mismatch");
        require(tiled.ids[pixel(16, 2, 3)].object == 44 && tiled.ids[pixel(16, 14, 14)].object == UINT32_MAX,
                "top-left viewport origin mismatch");
        const auto region = device.sample_ids(16, 16, {tile}, 2, 3, 4, 5);
        require(region.size() == 20, "ID region size mismatch");
        for (unsigned y = 0; y < 5; ++y)
            for (unsigned x = 0; x < 4; ++x)
                require(region[y * 4 + x].object == tiled.ids[pixel(16, x + 2, y + 3)].object,
                        "ID region rows are not top-first");
        const ScenePixel center = device.sample_pixel(16, 16, {tile}, 3, 4);
        require(center.id.object == 44 && center.id.primitive == 72 && std::abs(center.depth - .5f) < 1e-6f,
                "single-pixel scene query mismatch");
        DrawCommand excluded_overlay;
        excluded_overlay.overlay = true;
        const ScenePixel scene_query = device.sample_pixel(16, 16, {tile, excluded_overlay}, 3, 4);
        require(scene_query.id.object == 44 && std::abs(scene_query.depth - .5f) < 1e-6f,
                "pixel query validated or rendered an excluded overlay");

        std::vector<Vertex> transparent_vertices;
        std::vector<uint32_t> transparent_ids;
        constexpr int grid = 64;
        for (int y = 0; y < grid; ++y) {
            for (int x = 0; x < grid; ++x) {
                const float x0 = 2.0f * x / grid - 1.0f, x1 = 2.0f * (x + 1) / grid - 1.0f;
                const float y0 = 2.0f * y / grid - 1.0f, y1 = 2.0f * (y + 1) / grid - 1.0f;
                const vec3 corners[] = {vec3(x0, y0, .5f), vec3(x1, y0, .5f),
                                        vec3(x1, y1, .5f), vec3(x0, y1, .5f)};
                for (unsigned index : {0u, 1u, 2u, 0u, 2u, 3u}) {
                    Vertex vertex;
                    vertex.position = corners[index];
                    transparent_vertices.push_back(vertex);
                }
                transparent_ids.push_back(uint32_t(transparent_ids.size()));
                transparent_ids.push_back(uint32_t(transparent_ids.size()));
            }
        }
        for (unsigned index : {0u, 1u, 2u, 0u, 2u, 3u}) {
            Vertex vertex;
            const vec3 corners[] = {vec3(-1, -1, -.5f), vec3(1, -1, -.5f),
                                    vec3(1, 1, -.5f), vec3(-1, 1, -.5f)};
            vertex.position = corners[index];
            transparent_vertices.push_back(vertex);
        }
        transparent_ids.push_back(8192);
        transparent_ids.push_back(8193);
        DrawCommand transparent_query;
        transparent_query.geometry = std::make_shared<Geometry>(std::move(transparent_vertices),
                                                                std::vector<uint32_t>{}, Topology::triangles,
                                                                std::move(transparent_ids));
        transparent_query.object_id = 91;
        transparent_query.transparent = true;
        transparent_query.color = vec4(1, 0, 0, .5f);
        const ScenePixel transparent_center = device.sample_pixel(16, 16, {transparent_query}, 8, 8);
        require(transparent_center.id.object == 91 && transparent_center.id.primitive >= 8192 &&
                std::abs(transparent_center.depth - .25f) < 1e-6f,
                "transparent scene query did not retain the nearest primitive");
        const auto transparent_region = device.sample_ids(16, 16, {transparent_query}, 8, 8, 1, 1);
        require(transparent_region.size() == 1 && transparent_region[0].object == 91 &&
                transparent_region[0].primitive >= 8192,
                "transparent ID region query did not retain the nearest primitive");

        const auto scene_region = device.sample_ids(16, 16, {tile, excluded_overlay}, 2, 3, 4, 5);
        same_ids(scene_region, region);

        PointSelectionRequest selection;
        selection.width = selection.height = 100;
        selection.polygon = {{10, 10}, {90, 10}, {90, 90}, {10, 90}};
        selection.points = std::make_shared<PointData>(std::vector<vec3>{
                vec3(-.8f, .8f, 0), vec3(.8f, .8f, 0), vec3(.8f, -.8f, 0), vec3(-.8f, -.8f, 0), vec3(2, 0, 0)});
        selection.words = {0x15u};
        auto selected = device.select_points(selection);
        require(selected[0] == 0x1fu, "point lasso selection/padding mismatch");
        auto empty_words = selection;
        empty_words.words.clear();
        require(device.select_points(empty_words) == std::vector<uint32_t>{0x0fu},
                "empty selection bitset did not start from zero");
        const auto uploads = device.point_upload_count();
        require(device.select_points(selection) == selected && device.point_upload_count() == uploads,
                "point selection re-uploaded an unchanged snapshot");
        selection.words = selected;
        selection.deselect = true;
        require(device.select_points(selection)[0] == 0x10u, "point lasso deselection mismatch");

        auto cached_drawable = std::make_shared<PointsDrawable>("cached highlights");
        cached_drawable->update_vertex_buffer({vec3(0), vec3(1, 0, 0)});
        require(cached_drawable->num_vertices() == 2 && cached_drawable->num_indices() == 0,
                "highlight fixture has unexpected geometry counts");
        DrawableRenderer encoder;
        Camera camera;
        cached_drawable->update_highlight_mask({.25f, .25f});
        require(std::abs(encoder.command(cached_drawable, 0, camera, {}).geometry->vertices()[0].highlight.w - .25f) < 1e-6f,
                "initial highlight mask was not encoded");
        cached_drawable->update_highlight_mask({.75f, .75f});
        require(std::abs(encoder.command(cached_drawable, 0, camera, {}).geometry->vertices()[0].highlight.w - .75f) < 1e-6f,
                "highlight strength edit reused stale geometry");
        cached_drawable->update_highlight_mask({});
        require(encoder.command(cached_drawable, 0, camera, {}).geometry->vertices()[0].highlight.w == 0,
                "clearing the highlight mask reused stale geometry");

        auto deferred = std::make_shared<TrianglesDrawable>("deferred geometry contract");
        deferred->update_vertex_buffer({vec3(0), vec3(1, 0, 0), vec3(0, 1, 0)}, true);
        deferred->update_color_buffer({vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1)}, true);
        deferred->update_normal_buffer({vec3(0, 0, 1), vec3(0, 0, 1), vec3(0, 0, 1)}, true);
        deferred->update_texcoord_buffer({vec2(0), vec2(1, 0), vec2(0, 1)}, true);
        deferred->update_element_buffer({0, 1, 2});
        deferred->set_coloring_method(State::COLOR_PROPERTY);
        deferred->set_smooth_shading(true); // keeps the indexed topology in the portable geometry
        require(deferred->num_vertices() == 3 && deferred->num_indices() == 3,
                "deferred geometry counters disagree with pending buffers");
        const auto deferred_command = encoder.command(deferred, 0, camera, {});
        require(deferred_command.geometry && deferred_command.geometry->vertices().size() == 3 &&
                deferred_command.geometry->indices().size() == 3 &&
                deferred_command.geometry->vertices()[1].color == vec4(0, 1, 0, 1) &&
                deferred->buffer_data().texcoords[1] == vec2(1, 0),
                "deferred dynamic buffers were not encoded portably");
        deferred->update_element_buffer({});
        require(deferred->num_indices() == 0, "disabling indices retained stale geometry");

        GLint viewport[4], scissor_box[4];
        GLfloat clear_color[4];
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_SCISSOR_BOX, scissor_box);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_color);
        glViewport(7, 9, 11, 13);
        glScissor(23, 29, 31, 37);
        glEnable(GL_SCISSOR_TEST);
        glClearColor(.25f, .5f, .75f, 1);
        glEnable(GL_BLEND);
        glPolygonOffset(2, 3);
        glColorMaski(0, GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
        GLuint pack_buffer = 0;
        glGenBuffers(1, &pack_buffer);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack_buffer);
        glBufferData(GL_PIXEL_PACK_BUFFER, 31 * 27 * 4, nullptr, GL_STREAM_READ);
        device.render(31, 27, {scene}, black);
        GLint restored_viewport[4], restored_scissor[4];
        GLfloat restored_clear[4];
        GLfloat restored_offset[2];
        GLboolean restored_mask[4];
        GLint restored_pack = 0;
        glGetIntegerv(GL_VIEWPORT, restored_viewport);
        glGetIntegerv(GL_SCISSOR_BOX, restored_scissor);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, restored_clear);
        glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &restored_offset[0]);
        glGetFloatv(GL_POLYGON_OFFSET_UNITS, &restored_offset[1]);
        glGetBooleani_v(GL_COLOR_WRITEMASK, 0, restored_mask);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &restored_pack);
        for (unsigned i = 0; i < 4; ++i) {
            require(restored_viewport[i] == (i == 2 ? 11 : i == 3 ? 13 : i == 0 ? 7 : 9),
                    "device did not restore caller viewport");
            require(std::abs(restored_clear[i] - (i == 0 ? .25f : i == 1 ? .5f : i == 2 ? .75f : 1)) < 1e-6f,
                    "device did not restore caller clear color");
        }
        require(glIsEnabled(GL_BLEND), "device did not restore caller blend state");
        require(glIsEnabled(GL_SCISSOR_TEST) && restored_scissor[0] == 23 && restored_scissor[1] == 29 &&
                restored_scissor[2] == 31 && restored_scissor[3] == 37,
                "device did not restore caller scissor state");
        require(restored_offset[0] == 2 && restored_offset[1] == 3, "device did not restore polygon offset");
        require(restored_mask[0] == GL_FALSE && restored_mask[1] == GL_TRUE && restored_mask[2] == GL_FALSE &&
                restored_mask[3] == GL_TRUE, "device did not restore indexed color masks");
        require(restored_pack == GLint(pack_buffer), "device did not restore caller pixel-pack buffer");
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glDeleteBuffers(1, &pack_buffer);
        glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glPolygonOffset(0, 0);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glScissor(scissor_box[0], scissor_box[1], scissor_box[2], scissor_box[3]);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);

        auto unsupported = points;
        unsupported.point_style = PointStyle::sphere;
        unsupported.sphere_radius = 0;
        rejects([&] { device.render(32, 32, {unsupported}, RenderOptions{}); });
        auto conflicting = visible;
        conflicting.overlay_independent_depth = true;
        rejects([&] { device.render(32, 32, {conflicting}, RenderOptions{}); });
        // Average-color transparency falls back to sorted when the device cannot
        // blend into floating-point color targets. The capability is verified by a
        // one-time execution probe, so drivers that perform the blend without
        // advertising an extension (e.g. Apple's GL 4.1 stack) keep true
        // average-color output. An empty scene is pixel-exact either way, so this
        // checks that the fallback path does not perturb the background.
        RenderOptions average_options;
        average_options.background = vec4(0);
        average_options.transparency = TransparencyMethod::average;
        RenderOptions sorted_options;
        sorted_options.background = vec4(0);
        sorted_options.transparency = TransparencyMethod::sorted;
        const auto average_fallback = device.render(32, 32, {}, average_options);
        const auto sorted_reference = device.render(32, 32, {}, sorted_options);
        require(average_fallback.rgba == sorted_reference.rgba,
                "average-color path did not leave the empty-scene background unchanged");
        require(device.validation_errors() == 0, "rejected commands were reported as backend validation errors");
        require(device.oit_dropped_fragments() == 0, "unsupported OIT reported dropped fragments");
        // Public present() was removed; windowed presentation is host-only.
        // Keep a render coverage check for multi-viewport output.
        auto presented = rectangle(-1, -1, 1, 1, 0, vec4(1, 0, 0, 1));
        presented.viewport = ivec4(0, 0, 16, 32);
        auto presented_right = rectangle(-1, -1, 1, 1, 0, vec4(0, 1, 0, 1));
        presented_right.viewport = ivec4(16, 0, 16, 32);
        const auto presented_frame = device.render(32, 32, {presented, presented_right}, black);
        probe(presented_frame, 8, 16, 255, 0, 0);
        probe(presented_frame, 24, 16, 0, 255, 0);

        auto edl_near = rectangle(-1, -1, 0, 1, -.8f, vec4(.8f, .8f, .8f, 1));
        auto edl_far = rectangle(0, -1, 1, 1, .6f, vec4(.8f, .8f, .8f, 1));
        const std::vector<DrawCommand> edl_scene{edl_near, edl_far};
        const auto unshaded_frame = device.render(64, 48, edl_scene, black);
        const auto shaded_frame = device.render(64, 48, {graphics::shape::draw_eye_dome_lighting(64, 48, .1f, 100.0f), edl_near, edl_far}, black);
        const size_t edl_pixel = pixel(64, 30, 24) * 4;
        require(unshaded_frame.rgba[edl_pixel] > 200 && shaded_frame.rgba[edl_pixel] > 20 &&
                        shaded_frame.rgba[edl_pixel] < unshaded_frame.rgba[edl_pixel] - 20 &&
                        shaded_frame.rgba[edl_pixel + 3] == 255,
                "EDL effect did not receive the presented scene depth");
        require(glGetError() == GL_NO_ERROR, "OpenGL device leaked a GL error");
    }

    void exercise_screen_line_refresh() {
        LinesDrawable2D lines("refreshing screen lines");
        int calls = 0;
        lines.set_update_func([&calls](Model *, Drawable *target) {
            ++calls;
            auto *screen_lines = static_cast<LinesDrawable2D *>(target);
            screen_lines->update_vertex_buffer({vec2(0, 0), vec2(20, float(calls))}, 64, 48);
        });
        // The removed native draw() used to realize pending buffers. The portable
        // contract realizes them on buffer_data(), which is also what the renderer
        // uses before encoding a command.
        lines.update();
        const auto first_size = lines.buffer_data().vertices.size();
        require(calls == 1 && first_size == 2,
                "screen lines skipped lazy callback realization");
        lines.update();
        const auto second_y = lines.buffer_data().vertices[0].y;
        require(calls == 2 && std::abs(second_y - 1.0f) < 1e-6f,
                "screen lines ignored a pending callback refresh");
    }

    void exercise_default_depth(RenderDevice &device) {
        std::vector<Vertex> vertices(4);
        vertices[0].position = vec3(-1, -1, 0);
        vertices[1].position = vec3(1, -1, 0);
        vertices[2].position = vec3(1, 1, 0);
        vertices[3].position = vec3(-1, 1, 0);
        DrawCommand scene;
        scene.geometry = std::make_shared<Geometry>(std::move(vertices), std::vector<uint32_t>{0, 1, 2, 0, 2, 3});
        scene.color = vec4(1, 0, 0, 1);
        RenderOptions msaa;
        msaa.background = vec4(0);
        msaa.samples = 4;
        const auto frame = device.render(32, 32, {scene}, msaa);
        require(std::abs(frame.depth[pixel(32, 16, 16)] - .5f) < 1e-6f,
                "MSAA scene render produced incorrect depth");
    }

} // namespace

int main() {
    try {
        graphics::RenderDeviceOptions validation;
        validation.validation = true;
        rejects([&] { create_device(validation); });
        graphics::RenderDeviceOptions synchronization;
        synchronization.sync_validation = true;
        rejects([&] { create_device(synchronization); });
        graphics::RenderDeviceOptions profiling;
        profiling.profiling = true;
        rejects([&] { create_device(profiling); });
        graphics::RenderDeviceOptions selection;
        selection.device_name = "required device";
        rejects([&] { create_device(selection); });

        initialize(false, false, false);
        OffScreen host(64, 48);
        auto device = create_device();
        exercise(*device);
        exercise_screen_line_refresh();
        if (device->supported_sample_counts() & 4) {
            exercise_default_depth(*device);
        }
        std::cout << "PASS: OpenGL RenderDevice capture, overlays, transparency, MSAA, picking, selection, EDL and state isolation\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
