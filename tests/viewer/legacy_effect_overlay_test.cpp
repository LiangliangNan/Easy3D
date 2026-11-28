// SPDX-License-Identifier: GPL-3.0-or-later
// The overlay presentation state is per frame: frame drivers reset it, device
// presenters mark it, and native presenters only read it. This regression
// covers a draw() override that bypasses Viewer::draw() and AO/EDL wrappers
// whose composite overwrites the framebuffer after Viewer::draw() returns.
#include <iostream>

#include <tests/viewer/test_window.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/renderer/ambient_occlusion.h>
#include <easy3d/renderer/eye_dome_lighting.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/util/initializer.h>
#include <array>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace easy3d;

namespace {
void require(bool ok, const char* text) {
    if (!ok)
        throw std::runtime_error(text);
}

struct EffectViewer : Viewer {
    using Viewer::Viewer;
    ~EffectViewer() override { ao_.reset(); edl_.reset(); }

    bool presented() const { return overlays_presented(); }

    void use_portable() { mode_ = Mode::portable; }
    void use_replacement_draw() { mode_ = Mode::replacement; }
    void use_edl() {
        ao_.reset();
        edl_.reset(new EyeDomeLighting(camera()));
        mode_ = Mode::edl;
    }
    void use_ao() {
        edl_.reset();
        ao_.reset(new AmbientOcclusion(camera()));
        mode_ = Mode::ao;
    }

    void draw() const override {
        switch (mode_) {
        case Mode::replacement:
            // Mapple's legacy transparency pass draws the scene itself and never
            // calls Viewer::draw().
            break;
        case Mode::edl:
            edl_->begin();
            Viewer::draw();
            edl_->end();
            break;
        case Mode::ao:
            ao_->begin(models());
            Viewer::draw();
            ao_->end();
            break;
        case Mode::portable:
        default:
            Viewer::draw();
            break;
        }
    }

private:
    enum class Mode { portable, replacement, edl, ao };
    Mode mode_ = Mode::portable;
    std::unique_ptr<EyeDomeLighting> edl_;
    std::unique_ptr<AmbientOcclusion> ao_;
};

std::array<unsigned char, 4> snapshot_pixel(const EffectViewer& viewer, const char* file) {
    require(viewer.snapshot(file, 1.0f, 1, 0, false), "legacy effect overlay snapshot failed");
    std::vector<unsigned char> rgba;
    int width = 0, height = 0, channels = 0;
    require(ImageIO::load(file, rgba, width, height, channels, 4, false), "legacy effect overlay snapshot unreadable");
    require(width > 0 && height > 0 && rgba.size() == size_t(width) * height * 4,
            "legacy effect overlay snapshot dimensions differ");
    const auto *pixel = &rgba[4 * (size_t(height / 2) * width + width / 2)];
    return {pixel[0], pixel[1], pixel[2], pixel[3]};
}

void require_red_overlay(const EffectViewer& viewer, const char* file) {
    const auto pixel = snapshot_pixel(viewer, file);
    require(pixel[0] > 250 && pixel[1] < 5 && pixel[2] < 5,
            "legacy effect composite discarded the application overlay");
}

void require_depth_overlay(const EffectViewer& viewer, const char* file) {
    const auto pixel = snapshot_pixel(viewer, file);
    require(pixel[0] == pixel[1] && pixel[1] == pixel[2] && pixel[0] > 0 && pixel[0] < 250,
            "legacy effect deferred overlay lost its scene-depth preview");
}
}

int main() {
    try {
        initialize(false, false, false);
        EffectViewer viewer("Legacy effect overlays", window_options(320, 240, 1, false, false, true));
        viewer.set_usage("");
        viewer.camera()->set_view_direction(vec3(0, 0, -1));
        viewer.camera()->set_up_vector(vec3(0, 1, 0));
        viewer.camera()->set_type(Camera::ORTHOGRAPHIC);
        viewer.camera()->set_scene_bounding_box(vec3(-1), vec3(1));
        viewer.camera()->show_entire_scene();

        auto mesh = std::make_shared<SurfaceMesh>();
        const auto a = mesh->add_vertex(vec3(-1, -1, 0));
        const auto b = mesh->add_vertex(vec3(1, -1, 0));
        const auto c = mesh->add_vertex(vec3(0, 1, 0));
        require(mesh->add_triangle(a, b, c).is_valid(), "cannot create scene fixture");
        require(viewer.add_model(mesh), "cannot add scene fixture");

        const auto ui = graphics::shape::draw_quad_filled(
                Rect(0, viewer.framebuffer_width(), 0, viewer.framebuffer_height()),
                vec4(1, 0, 0, 1), viewer.framebuffer_width(), viewer.framebuffer_height());
        viewer.set_overlays({ui}, true);

        viewer.use_portable();
        viewer.draw_frame();
        require(viewer.presented(), "portable frame did not submit overlays through RenderDevice");
        require_red_overlay(viewer, "legacy-effect-portable.png");

        viewer.use_replacement_draw();
        viewer.draw_frame();
        require(!viewer.presented(), "replacement draw inherited a stale presented-overlays flag");
        require_red_overlay(viewer, "legacy-effect-replacement.png");

        viewer.use_edl();
        viewer.draw_frame();
        require(!viewer.presented(), "legacy EDL composite claimed overlay presentation");
        require_red_overlay(viewer, "legacy-effect-edl.png");

        viewer.use_ao();
        viewer.draw_frame();
        require(!viewer.presented(), "legacy AO composite claimed overlay presentation");
        require_red_overlay(viewer, "legacy-effect-ao.png");

        auto settings = viewer.render_settings();
        settings.eye_dome_lighting = true;
        viewer.set_render_settings(settings);
        viewer.use_edl();
        require_red_overlay(viewer, "legacy-effect-combined-edl.png");
        settings.eye_dome_lighting = false;
        viewer.set_render_settings(settings);

        viewer.set_overlays({graphics::shape::draw_depth_texture(
                Rect(0, viewer.framebuffer_width(), 0, viewer.framebuffer_height()),
                viewer.framebuffer_width(), viewer.framebuffer_height())}, true);
        require_depth_overlay(viewer, "legacy-effect-depth.png");

        viewer.set_overlays({ui}, false);
        require_red_overlay(viewer, "legacy-effect-background.png");

        require(viewer.validation_errors() == 0, "legacy effect overlay routing generated validation errors");
        std::cout << "PASS: legacy effects preserve application overlays\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
