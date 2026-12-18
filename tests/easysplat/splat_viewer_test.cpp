// SPDX-License-Identifier: GPL-3.0-or-later
#include "splat_viewer.h"

#include <easy3d/util/initializer.h>
#include "test_window.h"
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace easy3d;

namespace {

void check(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}

// Remove a test file when the scope ends, including on an exception.
struct TempFile {
    explicit TempFile(const std::string &file) : path(file) {}
    ~TempFile() { std::remove(path.c_str()); }
    std::string path;
};

void copy_file(const std::string &source, const std::string &target) {
    std::ifstream input(source, std::ios::binary);
    std::ofstream output(target, std::ios::binary);
    check(bool(input) && bool(output), "cannot copy fixture " + source);
    output << input.rdbuf();
    check(output.good(), "cannot write fixture copy " + target);
}

void pump_until_loaded(SplatViewer &viewer) {
    for (int i = 0; i < 400; ++i) {
        Viewer::poll_events();
        viewer.draw_frame();
        bool found = false;
        viewer.point_under_pixel(viewer.width() / 2, viewer.height() / 2, found);
        if (found)
            return;
        glfwWaitEventsTimeout(0.01);
    }
    throw std::runtime_error("EasySplat did not finish loading a visible splat");
}

void draw_one_frame(SplatViewer &viewer) {
    for (int i = 0; i < 100; ++i) {
        Viewer::poll_events();
        if (viewer.draw_frame())
            return;
        glfwWaitEventsTimeout(0.01);
    }
    throw std::runtime_error("no EasySplat frame completed");
}

void settle_window(SplatViewer &viewer, int expected_width, int expected_height) {
    for (int i = 0; i < 300; ++i) {
        Viewer::poll_events();
        int width = 0, height = 0, fw = 0, fh = 0;
        viewer.viewer_size(width, height);
        viewer.framebuffer_size(fw, fh);
        if (width == expected_width && height == expected_height &&
            fw > 0 && fh > 0 && fw == viewer.framebuffer_width() && fh == viewer.framebuffer_height())
            return;
        glfwWaitEventsTimeout(0.01);
    }
    throw std::runtime_error("EasySplat window size did not settle");
}

void check_splat_visible(const SplatViewer &viewer, const std::string &name) {
    const graphics::FrameImage frame = viewer.capture();
    const std::size_t corner = 0;
    const std::size_t center = (std::size_t(frame.height / 2) * frame.width + frame.width / 2) * 4;
    int difference = 0;
    for (int c = 0; c < 3; ++c)
        difference += std::abs(int(frame.rgba[center + c]) - int(frame.rgba[corner + c]));
    check(frame.rgba[corner + 3] == 255, name + ": background is not opaque");
    check(difference > 20, name + ": splat is not visible against the background");
}

} // namespace

int main() {
    try {
        initialize(false, false, false);
        easy3d::ensure_test_glfw();
        const std::string temp_ply = std::string(EASYSPLAT_REFERENCE_DIR) + "/easysplat_viewer_test.ply";
        const std::string temp_view = std::string(EASYSPLAT_REFERENCE_DIR) + "/easysplat_viewer_test.txt";
        // The guards are declared before the viewer so the view file is removed after
        // the viewer destructor saves it, even when a check throws.
        TempFile ply_guard(temp_ply);
        TempFile view_guard(temp_view);
        std::remove(temp_view.c_str());
        copy_file(EASYSPLAT_REFERENCE_DIR "/sh3.ply", temp_ply);

        SplatViewer viewer("EasySplat viewer test");
        GLFWwindow *window = easy3d::test_window(viewer);
        check(window != nullptr, "EasySplat test window was not created");
        auto key = glfwSetKeyCallback(window, nullptr);
        glfwSetKeyCallback(window, key);
        const auto press = [&](int code) {
            key(window, code, 0, GLFW_PRESS, 0);
        };

        // Shortcuts must work before a scene is loaded.
        press(Viewer::KEY_1);
        press(Viewer::KEY_4);
        press(Viewer::KEY_F);
        press(Viewer::KEY_B);
        press(Viewer::KEY_B);
        const graphics::FrameImage empty = viewer.capture();
        check(empty.width > 0 && empty.height > 0, "empty viewer has no frame");

        viewer.load_async(temp_ply);
        pump_until_loaded(viewer);
        check_splat_visible(viewer, "async load");

        // B toggles the background, and the SH-degree keys change the image.
        press(Viewer::KEY_B);
        const graphics::FrameImage dark = viewer.capture();
        check(dark.rgba[0] < 40 && dark.rgba[1] < 40 && dark.rgba[2] < 40,
              "B did not select the dark background");
        press(Viewer::KEY_B);
        const graphics::FrameImage light = viewer.capture();
        check(light.rgba[0] > 200 && light.rgba[1] > 200 && light.rgba[2] > 200,
              "B did not restore the white background");

        const std::size_t center = (std::size_t(light.height / 2) * light.width + light.width / 2) * 4;
        press(Viewer::KEY_1);
        draw_one_frame(viewer);
        const graphics::FrameImage sh0 = viewer.capture();
        press(Viewer::KEY_4);
        draw_one_frame(viewer);
        const graphics::FrameImage sh3 = viewer.capture();
        int color_difference = 0;
        for (int c = 0; c < 3; ++c)
            color_difference += std::abs(int(sh0.rgba[center + c]) - int(sh3.rgba[center + c]));
        check(color_difference > 5, "1-4 keys did not change the SH degree image");

        // F fits the splats again after the camera was moved away.
        const vec3 displaced = viewer.camera()->position() + vec3(4.0f, 3.0f, 5.0f);
        viewer.camera()->set_position(displaced);
        viewer.camera()->set_view_direction(-displaced);
        press(Viewer::KEY_F);
        draw_one_frame(viewer);
        check((viewer.camera()->position() - displaced).norm() > 1e-3f,
              "F did not refit the camera");
        pump_until_loaded(viewer);
        check_splat_visible(viewer, "after F");

        // Window-level HiDPI resize keeps the framebuffer and splat consistent.
        viewer.resize(320, 240);
        settle_window(viewer, 320, 240);
        viewer.draw_frame();
        int fw = 0, fh = 0;
        viewer.framebuffer_size(fw, fh);
        check(viewer.width() == 320 && viewer.height() == 240,
              "resize did not update logical window size");
        check(fw == viewer.framebuffer_width() && fh == viewer.framebuffer_height() &&
              fw > 0 && fh > 0,
              "resize/HiDPI framebuffer size is inconsistent");
        const graphics::FrameImage resized = viewer.capture();
        check(resized.width == std::uint32_t(fw) && resized.height == std::uint32_t(fh),
              "resized capture has wrong dimensions");
        bool found = false;
        viewer.point_under_pixel(viewer.width() / 2, viewer.height() / 2, found);
        check(found, "splat is not visible after resize/HiDPI change");
        check_splat_visible(viewer, "resized");

        // Hide/show and iconify/restore must not leave a stale or empty frame.
        viewer.hide();
        Viewer::poll_events();
        viewer.show();
        settle_window(viewer, 320, 240);
        viewer.draw_frame();
        check(viewer.framebuffer_width() > 0 && viewer.framebuffer_height() > 0,
              "hide/show lost the framebuffer");
        check_splat_visible(viewer, "after hide/show");

        glfwIconifyWindow(window);
        Viewer::poll_events();
        glfwRestoreWindow(window);
        settle_window(viewer, 320, 240);
        viewer.draw_frame();
        check(viewer.framebuffer_width() > 0 && viewer.framebuffer_height() > 0,
              "minimize/restore lost the framebuffer");
        bool restored_found = false;
        viewer.point_under_pixel(viewer.width() / 2, viewer.height() / 2, restored_found);
        check(restored_found, "splat is not visible after minimize/restore");

        viewer.request_close();
        viewer.draw_frame();
        std::cout << "PASS: EasySplat viewer shortcuts, async load, HiDPI resize, hide/show, minimize/restore\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: EasySplat viewer: " << e.what() << '\n';
        return 1;
    }
}
