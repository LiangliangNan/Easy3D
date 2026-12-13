// SPDX-License-Identifier: GPL-3.0-or-later
// Every way of closing the viewer asks the close question, and it asks it on a frame, not inside
// the window callback: Escape, Alt + F4 and the window's close button. A no answer leaves the
// viewer running, drawing and taking input.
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

// Keeps the host callbacks so the test can send what the window system would send.
struct Events {
    GLFWwindow *window;
    GLFWkeyfun key;
    GLFWwindowclosefun close;
    explicit Events(GLFWwindow *w) : window(w) {
        ensure_test_glfw();
        key = glfwSetKeyCallback(w, nullptr); glfwSetKeyCallback(w, key);
        close = glfwSetWindowCloseCallback(w, nullptr); glfwSetWindowCloseCallback(w, close);
        require(key && close, "host callbacks missing");
    }
};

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

void close_paths() {
    auto v = host();
    Events e(test_window(*v));
    require(v->run_frames(1) == 0 && v->frames > 0, "the viewer did not draw a frame");

    // Escape only records the request: the question comes on the next frame.
    e.key(e.window, ViewerBase::KEY_ESCAPE, 0, GLFW_PRESS, 0);
    require(v->asked == 0, "Escape asked inside the key callback");
    require(!v->should_close(), "Escape closed the viewer without asking");
    require(v->run_frames(1) == 0 && v->asked == 1, "Escape did not ask on the next frame");
    require(!v->should_close(), "a no answer to Escape closed the viewer");

    // Alt + F4 takes the same route.
    e.key(e.window, ViewerBase::KEY_F4, 0, GLFW_PRESS, ViewerBase::MODIF_ALT);
    require(v->asked == 1, "Alt + F4 asked inside the key callback");
    require(!v->should_close(), "Alt + F4 closed the viewer without asking");
    require(v->run_frames(1) == 0 && v->asked == 2, "Alt + F4 did not ask on the next frame");
    require(!v->should_close(), "a no answer to Alt + F4 closed the viewer");

    // The close button: its callback clears the window system flag, and the frame asks.
    e.close(e.window);
    require(!v->should_close(), "the close button closed the viewer before the question");
    require(v->asked == 2, "the close button asked inside the callback");
    require(v->run_frames(1) == 0 && v->asked == 3, "the close button did not ask on the next frame");

    // After a no the viewer still draws and still takes input.
    require(!v->should_close(), "a no answer to the close button closed the viewer");
    const unsigned drawn = v->frames;
    const auto projection = v->camera()->type();
    e.key(e.window, ViewerBase::KEY_P, 0, GLFW_PRESS, 0);
    e.key(e.window, ViewerBase::KEY_P, 0, GLFW_RELEASE, 0);
    require(v->camera()->type() != projection, "input stopped working after a no answer");
    require(v->run_frames(2) == 0 && v->frames >= drawn + 2, "drawing stopped after a no answer");

    // A yes still closes it, from the close button like from the keys.
    v->answer = true;
    e.close(e.window);
    require(v->run_frames(1) == 0 && v->asked == 4 && v->should_close(),
            "a yes answer did not close the viewer");
}
}

int main() {
    try {
        initialize(false, false, false);
        close_paths();
        std::cout << "PASS: the close question is deferred and covers Escape, Alt + F4 and the "
                     "close button\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
