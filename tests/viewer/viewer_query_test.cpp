#include "test_window.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines_2D.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/initializer.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>

#include "easy3d/viewer/viewer.h"
using namespace easy3d;
namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
bool near_enough(const vec3 &a, const vec3 &b, float epsilon = 1e-4f) { return distance(a, b) < epsilon; }
struct QueryViewer : Viewer {
    using Viewer::Viewer;
    using Viewer::read_scene_depth;
    unsigned frames = 0;
    void pre_draw() override { ++frames; }
    void post_draw() override { ++frames; }
};
std::shared_ptr<QueryViewer> make_host(unsigned samples, bool validation) {
#ifdef EASY3D_HAS_VULKAN
    {
        TestWindow o;
        o.width = 181;
        o.height = 151;
        o.visible = false;
        o.samples = samples;
        o.device.validation = validation;
        o.device.sync_validation = validation;
        auto v = std::make_shared<QueryViewer>("Portable camera queries", o.window(), o.device);
        v->set_usage("");
        v->camera()->set_view_direction(vec3(0, 0, -1));
        v->camera()->set_up_vector(vec3(0, 1, 0));
        return v;
    }
#else
    auto v = std::make_shared<QueryViewer>("Portable camera queries", window_options(181, 151, int(samples)));
    v->hide();
    v->set_usage("");
    v->camera()->set_view_direction(vec3(0, 0, -1));
    v->camera()->set_up_vector(vec3(0, 1, 0));
    return v;
#endif
}

void check(unsigned samples, bool validation) {
    auto v = make_host(samples, validation);
    auto front = std::make_shared<TrianglesDrawable>("front");
    v->add_drawable(front);
    front->update_vertex_buffer({vec3(-1, -1, .2f), vec3(1, -1, .2f), vec3(0, 1, .2f)});
    front->set_lighting(false);
    front->set_uniform_coloring(vec4(.8f, .2f, .1f, 1));
    auto back = std::make_shared<TrianglesDrawable>("back");
    v->add_drawable(back);
    back->update_vertex_buffer({vec3(-1, -1, -.3f), vec3(1, -1, -.3f), vec3(0, 1, -.3f)});
    back->set_lighting(false);
    back->set_uniform_coloring(vec4(0, 0, 1, 1));
    v->fit_screen();
    for (auto type : {Camera::PERSPECTIVE, Camera::ORTHOGRAPHIC}) {
        v->camera()->set_type(type);
        for (auto p : {vec3(.1f, .15f, .2f), vec3(-.2f, -.3f, -.3f), vec3(10, 10, 0)})
            require(near_enough(v->window_to_world(v->world_to_window(p)), p, 2e-3f), "projection round trip failed");
        int fw, fh;
        v->framebuffer_size(fw, fh);
        for (int px : {0, fw / 2, fw - 1}) for (int py : {0, fh / 2, fh - 1}) {
            for (float depth : {0.f, .5f, 1.f}) {
                const auto world = v->pixel_to_world(px, py, depth);
                require(near_enough(v->world_to_pixel(world), vec3(px + .5f, py + .5f, depth), 2e-3f),
                        "framebuffer conversion lost the pixel center");
                const auto window = v->world_to_window(world);
                require(near_enough(window, vec3((px + .5f) * v->width() / fw,
                                                (py + .5f) * v->height() / fh, depth), 2e-3f),
                        "window and framebuffer conversions disagree on DPI");
            }
        }
        const int x = v->width() / 2, y = v->height() / 2;
        // Camera and viewer share one checked projection; their conventions must agree.
        for (auto p : {vec3(.1f, .15f, .2f), vec3(-.2f, -.3f, -.3f)}) {
            require(near_enough(v->camera()->projected_coordinates_of(p), v->world_to_window(p), 1e-5f),
                    "camera and viewer projection disagree");
            const auto w = v->world_to_window(p);
            require(near_enough(v->camera()->unprojected_coordinates_of(w), v->window_to_world(w), 1e-4f),
                    "camera and viewer unprojection disagree");
        }
        vec3 orig, dir;
        v->camera()->convert_click_to_line(x, y, orig, dir);
        for (float depth : {0.f, .5f}) {
            const auto on_ray = v->camera()->unprojected_coordinates_of(vec3(float(x), float(y), depth));
            require(distance(on_ray, orig + dir * dot(on_ray - orig, dir)) < 1e-4f,
                    "click ray does not pass through the unprojected pixel");
        }
        const mat4 original = v->camera()->model_view_projection_matrix();
        // Deliberately query before the first frame, with hostile GL state.
        bool found = false;
        const auto hit = v->point_under_pixel(x, y, found);
        require(found && std::abs(hit.z - .2f) < 2e-4f, "fresh query lost foreground depth");
        const auto projected = v->world_to_window(hit);
        const float expected_x = float((std::floor(double(x) * fw / v->width()) + .5) * v->width() / fw);
        const float expected_y = float((std::floor(double(y) * fh / v->height()) + .5) * v->height() / fh);
        require(std::abs(projected.x - expected_x) < 1e-3f && std::abs(projected.y - expected_y) < 1e-3f,
                "query missed HiDPI framebuffer pixel center");
        require(v->frames == 0, "query ran frame callbacks");
        for (unsigned i = 0; i < 16; ++i)
            require(original[i] == v->camera()->model_view_projection_matrix()[i], "query changed camera matrices");
        front->set_visible(false);
        const auto pfar = v->point_under_pixel(x, y, found);
        require(found && std::abs(pfar.z + .3f) < 2e-4f, "query ignored drawable visibility");
        front->set_visible(true);
        v->point_under_pixel(0, 0, found);
        require(!found, "background returned a point");
        v->point_under_pixel(-1, y, found);
        require(!found, "negative coordinate returned a point");
        v->point_under_pixel(v->width(), y, found);
        require(!found, "outside coordinate returned a point");
        auto sphere = std::make_shared<PointsDrawable>("sphere");
        v->add_drawable(sphere);
        sphere->update_vertex_buffer({vec3(0, 0, .5f)});
        sphere->set_impostor_type(PointsDrawable::SPHERE);
        sphere->set_point_size(24);
        const auto surface = v->point_under_pixel(x, y, found);
        require(found && surface.z > .5f, "sphere query lost analytic surface depth");
        sphere->update_vertex_buffer({vec3(3, 3, .5f)});
        require(near_enough(v->point_under_pixel(x, y, found), hit) && found, "query used stale point geometry");
        v->delete_drawable(sphere.get());
        auto hud = std::make_shared<LinesDrawable2D>("hud");
        v->add_drawable(hud);
        hud->update_vertex_buffer({vec2(0, 0), vec2(float(v->width()), float(v->height()))}, v->width(), v->height());
        require(near_enough(v->point_under_pixel(x, y, found), hit) && found, "HUD obscured scene query");
        v->delete_drawable(hud.get());
    }
    // Custom matrices must survive the temporary framebuffer-sized Camera copy.
    const auto projection = v->camera()->projection_matrix();
    auto shifted = projection;
    shifted(0, 3) += .15f;
    shifted(1, 3) -= .1f;
    v->camera()->set_projection_matrix(shifted);
    bool custom_found = false;
    const auto custom_hit = v->point_under_pixel(v->width() / 2, v->height() / 2, custom_found);
    require(custom_found && std::abs(custom_hit.z - .2f) < 2e-4f, "query discarded custom camera matrices");
    const auto custom_window = v->world_to_window(custom_hit);
    require(std::abs(custom_window.x - v->width() / 2) < 1 && std::abs(custom_window.y - v->height() / 2) < 1,
            "query unprojected a different projection");
    v->camera()->set_projection_matrix(mat4(0.0f));
    bool singular = false;
    try {
        v->window_to_world(vec3(0));
    } catch (const std::invalid_argument &) {
        singular = true;
    }
    require(singular, "singular camera accepted");
    v->camera()->set_projection_matrix(projection);
    glfwSetWindowSize(test_window(*v), 203, 163);
    v->poll_events();
    bool resized = false;
    const auto resized_hit = v->point_under_pixel(v->width() / 2, v->height() / 2, resized);
    require(resized && std::abs(resized_hit.z - .2f) < 2e-4f, "query failed after logical/framebuffer resize");
    for (float scaling : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity(), std::numeric_limits<float>::max()})
        require(!v->snapshot("invalid-query-snapshot.png", scaling, 1, 0),
                "snapshot accepted invalid or overflowing scaling");
    require(!v->snapshot("invalid-query-snapshot.png", 1, 1, 3),
            "snapshot accepted an invalid background mode");
    require(v->snapshot("portable-query.png", 1, 4, 0), "snapshot after query failed");
    int w, h, c;
    std::vector<unsigned char> rgba;
    require(ImageIO::load("portable-query.png", rgba, w, h, c, 4, false), "query snapshot missing");
    const size_t center = (size_t(h / 2) * w + w / 2) * 4;
    require(std::abs(int(rgba[center]) - 204) <= 2 && std::abs(int(rgba[center + 1]) - 51) <= 2,
            "query damaged subsequent shader bindings/depth");
    require(v->frames == 0 && v->draw_frame() && v->frames == 2, "query advanced frame state or broke later rendering");
    bool rejected = false;
    try {
        v->world_to_window(vec3(std::numeric_limits<float>::quiet_NaN(), 0, 0));
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected, "nonfinite projection accepted");
    v->clear_scene();
    bool found = true;
    v->point_under_pixel(v->width() / 2, v->height() / 2, found);
    require(!found, "cleared scene returned stale depth");
    float depth = 0;
    require(!v->read_scene_depth(v->framebuffer_width() / 2, v->framebuffer_height() / 2,
                                 *v->camera(), depth) && depth == 1.0f,
            "scene depth query reported a background hit");
    auto *plane = ClippingPlane::instance();
    const bool enabled = plane->is_enabled(), visible = plane->is_visible();
    plane->fit_scene(vec3(0), 1);
    plane->set_enabled(true);
    plane->set_visible(true);
    v->point_under_pixel(v->width() / 2, v->height() / 2, found);
    plane->set_enabled(enabled);
    plane->set_visible(visible);
    require(!found, "clipping-plane guide returned a scene point");
    require(v->validation_errors() == 0, "query reported Vulkan validation errors");
}
} // namespace
int main(int argc, char **argv) {
    try {
        initialize(false, true, false);
        bool validation = false;
        for (int i = 1; i < argc; ++i)
            if (std::string(argv[i]) == "--validation")
                validation = true;
        check(1, validation);
        check(4, validation);
        std::cout << "Portable viewer camera queries passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
