// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef EASY3D_TESTS_TEST_WINDOW_H
#define EASY3D_TESTS_TEST_WINDOW_H

#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/transform.h>


namespace easy3d {
namespace detail {
// Declared as `class` in viewer_base.h, where the friend declaration and its forward
// declaration spell the class-key; matching it here avoids MSVC C4099.
class TestWindowAccess {
public:
    static GLFWwindow* window(const ViewerBase& viewer) {
        return viewer.window();
    }
};
}
inline GLFWwindow* test_window(const ViewerBase& viewer) {
    return detail::TestWindowAccess::window(viewer);
}
}

#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#include <cmath>
#include <stdexcept>

namespace easy3d {
// The vendored GLFW is a private dependency of easy3d_viewer, so a test that calls GLFW
// itself links its own copy of the static library. On Windows that copy was never
// initialized and every public GLFW function returns without touching the window
// (_GLFW_REQUIRE_INIT_OR_RETURN), so glfwSetKeyCallback(window, nullptr) hands back a null
// host callback, glfwMakeContextCurrent() keeps the library's context current, and the
// synthetic input driven from the callbacks faults. Initializing the local copy makes these
// calls work on the window the library created; the two modules register separate window
// classes, so this is safe and is the same workaround Tutorial_202_Viewer_imgui applies.
// Linux and macOS resolve GLFW to one instance.
inline void ensure_test_glfw() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (!glfwInit())
        throw std::runtime_error("glfwInit failed for the test executable's GLFW copy");
#endif
}
}

namespace easy3d {
// WindowOptions carries default member initializers, which makes it a
// non-aggregate in C++11: a test cannot write {171, 129, 4} for it. This helper
// builds one, keeping the old constructor's argument order so a converted call
// site reads the same as before.
inline WindowOptions window_options(int width, int height, int samples = 1, bool full_screen = false,
                                   bool visible = true, bool resizable = true) {
    WindowOptions window;
    window.width = width;
    window.height = height;
    window.samples = samples;
    window.full_screen = full_screen;
    window.visible = visible;
    window.resizable = resizable;
    return window;
}

// Mouse hooks and pick() take logical window coordinates. Find the first logical pixel
// that the captured frame reports as a scene hit and report the framebuffer texel the
// GPU samples. The captured frame and pick() use the same scene ID/depth pass on both
// backends, and overlays leave IDs and depth unchanged.
inline bool first_scene_pixel(const Viewer& viewer, const graphics::FrameImage& frame,
                              int& px, int& py, size_t& texel) {
    const int fw = int(frame.width), fh = int(frame.height);
    if (fw <= 0 || fh <= 0 || frame.ids.size() != size_t(fw) * fh || frame.depth.size() != frame.ids.size())
        throw std::runtime_error("pick frame has no picking data");
    const int w = viewer.width(), h = viewer.height();
    if (w <= 0 || h <= 0)
        return false;
    for (int ly = 0; ly < h; ++ly)
        for (int lx = 0; lx < w; ++lx) {
            const int sx = transform::pixel_index(lx, w, fw);
            const int sy = transform::pixel_index(ly, h, fh);
            const size_t id = size_t(sy) * fw + sx;
            if (frame.ids[id].object == UINT32_MAX || frame.depth[id] >= 1.0f)
                continue;
            px = lx; py = ly; texel = id;
            return true;
        }
    return false;
}
}

#ifdef EASY3D_HAS_VULKAN   // The helpers below pass Vulkan device options to the viewer
namespace easy3d {

// Window and device settings of a test. The viewer constructors take WindowOptions
// plus DeviceOptions for the configured backend, so window() hands out the portable
// half and full_screen stays false everywhere a TestWindow is used.
struct TestWindow {
    TestWindow() { ensure_test_glfw(); }
    int width = 800, height = 600, samples = 1;
    bool visible = true, resizable = true;
    WindowOptions window() const {
        WindowOptions result;
        result.width = width;
        result.height = height;
        result.samples = samples;
        result.visible = visible;
        result.resizable = resizable;
        return result;
    }
    DeviceOptions device;
};

// Single-view tests need both the framebuffer callback and camera resize to settle
// before a capture. Logical window-size acknowledgement alone is asynchronous. The
// camera carries logical window dimensions on both backends (Batch 46); the framebuffer
// is the physical target, so the two are checked against their respective sizes.
inline void set_size(Viewer& v, const TestWindow& w) {
    int old_width, old_height, old_fw, old_fh;
    v.viewer_size(old_width, old_height); v.framebuffer_size(old_fw, old_fh);
    if (old_width<=0 || old_height<=0 || old_fw<=0 || old_fh<=0)
        throw std::runtime_error("initial test window has no framebuffer");
    const int expected_fw=int(std::lround(double(w.width)*old_fw/old_width));
    const int expected_fh=int(std::lround(double(w.height)*old_fh/old_height));
    v.resize(w.width, w.height);
    for (int i = 0; i < 300; ++i) {
        Viewer::poll_events();
        int width, height, fw, fh;
        v.viewer_size(width, height); v.framebuffer_size(fw, fh);
        if (width==w.width && height==w.height && std::abs(fw-expected_fw)<=1 && std::abs(fh-expected_fh)<=1 &&
            v.camera()->screen_width()==width && v.camera()->screen_height()==height) return;
        glfwWaitEventsTimeout(.01);
    }
    throw std::runtime_error("test window/framebuffer/camera resize did not settle");
}

// Pixel comparisons control their camera explicitly. Keep the original visible
// tutorial and its synthetic hover/keys, but ignore OS mouse-button and wheel
// events at the window level so unrelated desktop navigation cannot move the
// camera. Hover is unaffected, and tests still inject events through the saved
// host callbacks.
inline void block_navigation_input(Viewer& v) {
    if (GLFWwindow* window = easy3d::test_window(v)) {
        glfwSetMouseButtonCallback(window, [](GLFWwindow*, int, int, int) {});
        glfwSetScrollCallback(window, [](GLFWwindow*, double, double) {});
    }
}
}
#endif   // EASY3D_HAS_VULKAN

#endif
