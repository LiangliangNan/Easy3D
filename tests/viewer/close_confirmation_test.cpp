// SPDX-License-Identifier: GPL-3.0-or-later
// Escape and Alt + F4 ask the close question on a frame, not inside the window callback, and a
// no answer leaves the viewer running, drawing and taking input. The close button asks nothing:
// it closes the viewer at once.
#include "test_window.h"
#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/util/initializer.h>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace easy3d;

namespace {
void require(bool ok, const char *text) { if (!ok) throw std::runtime_error(text); }

// Answers the question itself and counts it: a real dialog would block a headless run.
struct CloseViewer : Viewer {
    using Viewer::Viewer;
    int asked = 0;
    bool answer = false;
    unsigned frames = 0;
    bool confirm_close() override { ++asked; return answer; }
    void post_draw() override { ++frames; }
};

// Keeps the host key callback so the test can send what the window system would send.
GLFWkeyfun host_key(GLFWwindow *w) {
    auto key = glfwSetKeyCallback(w, nullptr); glfwSetKeyCallback(w, key);
    require(key, "host key callback missing");
    return key;
}

std::shared_ptr<CloseViewer> host() {
#ifdef EASY3D_HAS_VULKAN
    TestWindow o;
    o.width = 181; o.height = 151; o.visible = false;
    auto v = std::make_shared<CloseViewer>("Close question", o.window(), o.device);
#else
    auto v = std::make_shared<CloseViewer>("Close question", window_options(181, 151, 1));
    v->hide();
#endif
    v->set_usage("");
    return v;
}

void keys() {
    auto v = host();
    GLFWwindow *w = test_window(*v);
    const auto key = host_key(w);
    require(v->run_frames(1) == 0 && v->frames > 0, "the viewer did not draw a frame");

    // Escape only records the request: the question comes on the next frame.
    key(w, ViewerBase::KEY_ESCAPE, 0, GLFW_PRESS, 0);
    require(v->asked == 0, "Escape asked inside the key callback");
    require(!v->should_close(), "Escape closed the viewer without asking");
    require(v->run_frames(1) == 0 && v->asked == 1, "Escape did not ask on the next frame");
    require(!v->should_close(), "a no answer to Escape closed the viewer");

    // Alt + F4 takes the same route.
    key(w, ViewerBase::KEY_F4, 0, GLFW_PRESS, ViewerBase::MODIF_ALT);
    require(v->asked == 1, "Alt + F4 asked inside the key callback");
    require(!v->should_close(), "Alt + F4 closed the viewer without asking");
    require(v->run_frames(1) == 0 && v->asked == 2, "Alt + F4 did not ask on the next frame");

    // After a no the viewer still draws and still takes input.
    require(!v->should_close(), "a no answer closed the viewer");
    const unsigned drawn = v->frames;
    const auto projection = v->camera()->type();
    key(w, ViewerBase::KEY_P, 0, GLFW_PRESS, 0);
    key(w, ViewerBase::KEY_P, 0, GLFW_RELEASE, 0);
    require(v->camera()->type() != projection, "input stopped working after a no answer");
    require(v->run_frames(2) == 0 && v->frames >= drawn + 2, "drawing stopped after a no answer");

    // A yes still closes it.
    v->answer = true;
    key(w, ViewerBase::KEY_ESCAPE, 0, GLFW_PRESS, 0);
    require(v->run_frames(1) == 0 && v->asked == 3 && v->should_close(),
            "a yes answer did not close the viewer");
}

void close_button() {
    auto v = host();
    GLFWwindow *w = test_window(*v);
    require(v->run_frames(1) == 0 && v->frames > 0, "the viewer did not draw a frame");
    // No close callback is installed, so GLFW sets the close flag itself: the button asks nothing.
    require(!glfwSetWindowCloseCallback(w, nullptr), "the close button asks a question");
    glfwSetWindowShouldClose(w, GLFW_TRUE);
    require(v->should_close(), "the close button did not close the viewer");
    require(v->run_frames(1) == 0 && v->asked == 0, "the close button asked a question");
}
}

int main() {
    try {
        initialize(false, false, false);
        ensure_test_glfw();
        keys();
        close_button();
        std::cout << "PASS: Escape and Alt + F4 ask on the next frame, and the close button "
                     "closes at once\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
