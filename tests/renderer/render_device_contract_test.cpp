// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/renderer/render_device.h>
#include <easy3d/renderer/shape.h>

#include <cmath>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace easy3d;
using namespace easy3d::graphics;

// DrawCommand is a public aggregate, so member order is the part of its layout that
// callers can observe: inserting or moving a field silently rebinds positional aggregate
// initializers. Order alone is checked, because it is the only part that holds in every
// build configuration. Byte-exact size and offset values are not asserted: 3.0 declares
// no 2.x ABI compatibility, and MSVC's debug STL (iterator debugging) legitimately grows
// the container members and makes the struct non-standard-layout in Debug builds.
#define EASY3D_CONTRACT_BEFORE(a, b) (offsetof(DrawCommand, a) < offsetof(DrawCommand, b))
static_assert(EASY3D_CONTRACT_BEFORE(geometry, texture) &&
              EASY3D_CONTRACT_BEFORE(texture, model_view_projection) &&
              EASY3D_CONTRACT_BEFORE(model_view_projection, normal_matrix) &&
              EASY3D_CONTRACT_BEFORE(normal_matrix, color) &&
              EASY3D_CONTRACT_BEFORE(color, object_id) &&
              EASY3D_CONTRACT_BEFORE(object_id, viewport) &&
              EASY3D_CONTRACT_BEFORE(viewport, lighting) &&
              EASY3D_CONTRACT_BEFORE(lighting, material_lighting) &&
              EASY3D_CONTRACT_BEFORE(material_lighting, lighting_two_sides) &&
              EASY3D_CONTRACT_BEFORE(lighting_two_sides, distinct_back_color) &&
              EASY3D_CONTRACT_BEFORE(distinct_back_color, model) &&
              EASY3D_CONTRACT_BEFORE(model, eye) &&
              EASY3D_CONTRACT_BEFORE(eye, light) &&
              EASY3D_CONTRACT_BEFORE(light, ambient) &&
              EASY3D_CONTRACT_BEFORE(ambient, specular) &&
              EASY3D_CONTRACT_BEFORE(specular, back_color) &&
              EASY3D_CONTRACT_BEFORE(back_color, shininess) &&
              EASY3D_CONTRACT_BEFORE(shininess, overlay) &&
              EASY3D_CONTRACT_BEFORE(overlay, overlay_depth_test) &&
              EASY3D_CONTRACT_BEFORE(overlay_depth_test, overlay_independent_depth) &&
              EASY3D_CONTRACT_BEFORE(overlay_independent_depth, scene_depth_texture) &&
              EASY3D_CONTRACT_BEFORE(scene_depth_texture, transparent) &&
              EASY3D_CONTRACT_BEFORE(transparent, eye_dome_lighting) &&
              EASY3D_CONTRACT_BEFORE(eye_dome_lighting, ambient_occlusion) &&
              EASY3D_CONTRACT_BEFORE(ambient_occlusion, shadow_caster) &&
              EASY3D_CONTRACT_BEFORE(shadow_caster, shadow_background) &&
              EASY3D_CONTRACT_BEFORE(shadow_background, shadow) &&
              EASY3D_CONTRACT_BEFORE(shadow, shadow_matrix) &&
              EASY3D_CONTRACT_BEFORE(shadow_matrix, shadow_map_size) &&
              EASY3D_CONTRACT_BEFORE(shadow_map_size, clipping_planes) &&
              EASY3D_CONTRACT_BEFORE(clipping_planes, object_clipping_planes) &&
              EASY3D_CONTRACT_BEFORE(object_clipping_planes, discard_clipped_primitives) &&
              EASY3D_CONTRACT_BEFORE(discard_clipped_primitives, point_style) &&
              EASY3D_CONTRACT_BEFORE(point_style, point_size) &&
              EASY3D_CONTRACT_BEFORE(point_size, sphere_radius) &&
              EASY3D_CONTRACT_BEFORE(sphere_radius, sphere_light) &&
              EASY3D_CONTRACT_BEFORE(sphere_light, model_view) &&
              EASY3D_CONTRACT_BEFORE(model_view, projection) &&
              EASY3D_CONTRACT_BEFORE(projection, line_style) &&
              EASY3D_CONTRACT_BEFORE(line_style, line_radius) &&
              EASY3D_CONTRACT_BEFORE(line_radius, line_width) &&
              EASY3D_CONTRACT_BEFORE(line_width, line_screen_space_width) &&
              EASY3D_CONTRACT_BEFORE(line_screen_space_width, depth_bias) &&
              EASY3D_CONTRACT_BEFORE(depth_bias, depth_range_min) &&
              EASY3D_CONTRACT_BEFORE(depth_range_min, depth_range_max),
              "DrawCommand members were reordered or inserted");
#undef EASY3D_CONTRACT_BEFORE

namespace {

    void require(bool value, const char *message) {
        if (!value)
            throw std::runtime_error(message);
    }

    template<class Function>
    void rejects(Function function) {
        bool rejected = false;
        try {
            function();
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected, "invalid factory input was accepted");
    }

    class RecordingDevice final : public RenderDevice {
    public:
        Backend backend() const override { return Backend::opengl; }
        const std::string &name() const override { return name_; }
        graphics::DeviceCapabilities capabilities() const override { return {}; }
        const std::string &driver_version() const override { return driver_; }
        std::uint32_t supported_sample_counts(PointStyle) const override { return 1; }
        std::uint32_t supported_sample_counts(LineStyle) const override { return 1; }

        FrameImage render(std::uint32_t width,
                          std::uint32_t height,
                          const std::vector<DrawCommand> &,
                          const RenderOptions &options) override {
            this->background = options.background;
            this->samples = options.samples;
            this->transparency = options.transparency;
            this->peel_layers = options.peel_layers;
            this->readback = options.readback;
            FrameImage frame;
            frame.width = width;
            frame.height = height;
            return frame;
        }

        ScenePixel sample_pixel(std::uint32_t, std::uint32_t, const std::vector<DrawCommand> &,
                                std::uint32_t, std::uint32_t) override {
            return {};
        }

        std::vector<FrameImage::Id> sample_ids(std::uint32_t, std::uint32_t,
                                               const std::vector<DrawCommand> &, std::uint32_t,
                                               std::uint32_t, std::uint32_t, std::uint32_t) override {
            return {};
        }

        unsigned validation_errors() const override { return 0; }
        std::vector<std::uint32_t> select_points(const PointSelectionRequest &request) override {
            return request.words;
        }
        std::uint64_t point_upload_count() const override { return 0; }
        std::uint32_t oit_dropped_fragments() const override { return 0; }

        vec4 background = vec4(0);
        unsigned samples = 0;
        TransparencyMethod transparency = TransparencyMethod::sorted;
        unsigned peel_layers = 0;
        FrameReadback readback = FrameReadback::color;

    private:
        std::string name_ = "RecordingDevice";
        std::string driver_ = "contract-test";
    };

    void test_render_options() {
        RecordingDevice device;
        RenderDevice &api = device;
        RenderOptions options;
        require(options.background == vec4(1) && options.samples == 1 &&
                options.transparency == TransparencyMethod::sorted && options.peel_layers == 4 &&
                options.readback == FrameReadback::color_depth_ids,
                "render option defaults differ from the frozen contract");

        options.background = vec4(.1f, .2f, .3f, .4f);
        options.samples = 4;
        options.transparency = TransparencyMethod::peeling;
        options.peel_layers = 9;
        options.readback = FrameReadback::color;
        const FrameImage frame = api.render(31, 17, {}, options);
        require(frame.width == 31 && frame.height == 17, "options overload changed frame dimensions");
        require(device.background == options.background && device.samples == options.samples &&
                device.transparency == options.transparency && device.peel_layers == options.peel_layers &&
                device.readback == options.readback,
                "options overload did not forward every field");
        require(api.backend() == Backend::opengl && api.capabilities().transparency_methods.empty(),
                "backend and capability queries did not reach the device");
        const FrameImage default_options_frame = api.render(31, 17, {}, {});
        require(default_options_frame.width == 31 && device.background == vec4(1),
                "empty render options did not use the documented defaults");
    }

    void test_value_defaults() {
        const DeviceOptions device;
        require(!device.validation && !device.sync_validation && !device.profiling &&
                device.device_name.empty() && device.use_native_large_points,
                "device option defaults differ from the frozen contract");
        const graphics::DeviceCapabilities capabilities;
        require(!capabilities.shadow && !capabilities.ambient_occlusion && !capabilities.eye_dome_lighting &&
                capabilities.transparency_methods.empty() && !capabilities.native_large_points,
                "capability defaults differ from the frozen contract");
        require(Backend::opengl != Backend::vulkan, "backend vocabulary is not distinct");
        const DrawCommand command;
        require(command.depth_range() == vec2(0, 1), "draw command default depth range is not [0,1]");
    }

    void test_scene_factory() {
        std::vector<Vertex> vertices(3);
        vertices[0].position = vec3(-1, -1, 0);
        vertices[1].position = vec3(1, -1, 0);
        vertices[2].position = vec3(0, 1, 0);
        const mat4 transform = mat4::translation(vec3(2, 3, 4));
        const DrawCommand command = graphics::shape::draw_triangles(vertices, {}, transform, vec4(.2f, .4f, .6f, 1), 23);
        require(command.geometry && command.geometry->topology() == Topology::triangles &&
                command.geometry->vertices().size() == 3 && command.geometry->indices().empty(),
                "scene triangle factory lost geometry");
        require(command.model_view_projection == transform && command.color == vec4(.2f, .4f, .6f, 1) &&
                command.object_id == 23 && !command.overlay,
                "scene triangle factory changed command state");

        const DrawCommand indexed = graphics::shape::draw_triangles(vertices, {2, 1, 0});
        require(indexed.geometry->indices() == std::vector<std::uint32_t>({2, 1, 0}),
                "scene triangle factory lost indices");
        rejects([&] { graphics::shape::draw_triangles(std::vector<Vertex>(2)); });
    }

    void test_overlay_factories() {
        const auto texture = std::make_shared<Image>(2, 1, std::vector<unsigned char>{
                0, 255, 0, 255, 0, 255, 0, 255});
        const Rect rect(2, 10, 3, 7);
        const DrawCommand textured = graphics::shape::draw_quad_textured(rect, texture, 32, 16, vec4(.5f, 1, 1, 1));
        require(textured.texture == texture && textured.overlay && !textured.overlay_depth_test,
                "textured quad factory changed overlay state");
        require(textured.geometry && textured.geometry->topology() == Topology::triangles &&
                textured.geometry->indices() == std::vector<std::uint32_t>({0, 1, 2, 0, 2, 3}),
                "textured quad factory lost triangle geometry");
        require(textured.geometry->vertices()[0].position == vec3(2, 3, 0) &&
                textured.geometry->vertices()[0].texcoord == vec2(0, 0) &&
                textured.geometry->vertices()[2].texcoord == vec2(1, 1),
                "textured quad factory changed top-left coordinates or UVs");
        const vec4 top_left = textured.model_view_projection * vec4(2, 3, 0, 1);
        const vec4 bottom_right = textured.model_view_projection * vec4(10, 7, 0, 1);
        require(std::abs(top_left.x + .875f) < 1e-6f && std::abs(top_left.y - .625f) < 1e-6f &&
                std::abs(bottom_right.x - -.375f) < 1e-6f && std::abs(bottom_right.y - .125f) < 1e-6f,
                "textured quad factory changed screen-space projection");
        rejects([&] { graphics::shape::draw_quad_textured(rect, {}, 32, 16); });
        rejects([&] { graphics::shape::draw_quad_textured(rect, texture, 0, 16); });

        const DrawCommand filled = graphics::shape::draw_quad_filled(rect, vec4(1, 0, 0, 1), 32, 16);
        require(filled.overlay && !filled.texture, "filled quad factory changed overlay state");
        const DrawCommand lines = graphics::shape::draw_lines_2d({vec2(1, 2), vec2(3, 4)}, vec4(1), 32, 16, 2);
        require(lines.overlay && lines.geometry->vertices().size() == 6,
                "screen-line factory did not produce an overlay ribbon");
        const DrawCommand box = graphics::shape::draw_box_wire(mat4::identity(), 32, 16);
        require(box.overlay && box.overlay_depth_test, "3D overlay factory lost depth-tested state");
    }

} // namespace

int main() {
    try {
        test_render_options();
        test_value_defaults();
        test_scene_factory();
        test_overlay_factories();
        std::cout << "PASS: portable device options and command factories\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
