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

#include "glfw_runtime.h"
#include <easy3d/util/logging.h>
#ifdef EASY3D_HAS_VULKAN
#include <easy3d/renderer/backends/vulkan/loader.h>
#endif
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#include <algorithm>
#include <stdexcept>

#ifndef EASY3D_HAS_VULKAN
#include <easy3d/renderer/backends/opengl/opengl.h>
#if defined(__APPLE__)
#include <OpenGL/OpenGL.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#if defined(EASY3D_OPENGL_X11)
#include <GL/glx.h>
#endif
#if defined(EASY3D_OPENGL_WAYLAND)
#include <EGL/egl.h>
#endif
#endif
#endif

namespace easy3d {
namespace detail {

#ifndef EASY3D_HAS_VULKAN
struct OpenGLContextScope::State {
    GLFWwindow *previous = nullptr;
    bool unchanged = false;
#if defined(__APPLE__)
    CGLContextObj context = nullptr;
#elif defined(_WIN32)
    HGLRC context = nullptr;
    HDC dc = nullptr;
#else
#if defined(EASY3D_OPENGL_X11)
    Display *display = nullptr;
    GLXDrawable drawable = 0;
    GLXContext context = nullptr;
#endif
#if defined(EASY3D_OPENGL_WAYLAND)
    EGLDisplay egl_display = EGL_NO_DISPLAY;
    EGLSurface egl_draw_surface = EGL_NO_SURFACE;
    EGLSurface egl_read_surface = EGL_NO_SURFACE;
    EGLContext egl_context = EGL_NO_CONTEXT;
#endif
#endif
};

OpenGLContextScope::OpenGLContextScope(GLFWwindow *window) : state_(new State) {
#if defined(__APPLE__)
    state_->context = CGLGetCurrentContext();
#elif defined(_WIN32)
    state_->context = wglGetCurrentContext();
    state_->dc = wglGetCurrentDC();
#else
#if defined(EASY3D_OPENGL_X11)
    state_->display = glXGetCurrentDisplay();
    state_->drawable = glXGetCurrentDrawable();
    state_->context = glXGetCurrentContext();
#endif
#if defined(EASY3D_OPENGL_WAYLAND)
#if defined(EASY3D_OPENGL_X11)
    if (!state_->context)
#endif
    {
        state_->egl_display = eglGetCurrentDisplay();
        state_->egl_draw_surface = eglGetCurrentSurface(EGL_DRAW);
        state_->egl_read_surface = eglGetCurrentSurface(EGL_READ);
        state_->egl_context = eglGetCurrentContext();
    }
#endif
#if !defined(EASY3D_OPENGL_X11) && !defined(EASY3D_OPENGL_WAYLAND)
    state_->previous = glfwGetCurrentContext();
#endif
#endif
    glfwMakeContextCurrent(window);
#if defined(__APPLE__)
    state_->unchanged = CGLGetCurrentContext() == state_->context;
#elif defined(_WIN32)
    state_->unchanged = wglGetCurrentContext() == state_->context &&
                        wglGetCurrentDC() == state_->dc;
#else
#if defined(EASY3D_OPENGL_X11)
    if (state_->context)
        state_->unchanged = glXGetCurrentContext() == state_->context &&
                            glXGetCurrentDrawable() == state_->drawable &&
                            glXGetCurrentDisplay() == state_->display;
#endif
#if defined(EASY3D_OPENGL_WAYLAND)
    if (!state_->unchanged && state_->egl_context != EGL_NO_CONTEXT)
        state_->unchanged = eglGetCurrentContext() == state_->egl_context &&
                            eglGetCurrentDisplay() == state_->egl_display &&
                            eglGetCurrentSurface(EGL_DRAW) == state_->egl_draw_surface &&
                            eglGetCurrentSurface(EGL_READ) == state_->egl_read_surface;
#endif
#if !defined(EASY3D_OPENGL_X11) && !defined(EASY3D_OPENGL_WAYLAND)
    state_->unchanged = state_->previous == window;
#endif
#endif
}

OpenGLContextScope::~OpenGLContextScope() {
    restore();
}

void OpenGLContextScope::restore() {
    if (!state_)
        return;
    if (state_->unchanged) {
        delete state_;
        state_ = nullptr;
        return;
    }
    // Clear this GLFW copy's TLS before restoring natively; otherwise a later
    // activation could clear the caller's context while believing ours is current.
    glfwMakeContextCurrent(nullptr);
#if defined(__APPLE__)
    CGLSetCurrentContext(state_->context);
#elif defined(_WIN32)
    if (state_->context)
        wglMakeCurrent(state_->dc, state_->context);
#else
#if defined(EASY3D_OPENGL_X11)
    if (state_->context)
        glXMakeCurrent(state_->display, state_->drawable, state_->context);
#endif
#if defined(EASY3D_OPENGL_WAYLAND)
    if (state_->egl_context)
        eglMakeCurrent(state_->egl_display, state_->egl_draw_surface, state_->egl_read_surface,
                       state_->egl_context);
#endif
#if !defined(EASY3D_OPENGL_X11) && !defined(EASY3D_OPENGL_WAYLAND)
    glfwMakeContextCurrent(state_->previous);
#endif
#endif
    delete state_;
    state_ = nullptr;
}
#endif

        GlfwRuntime::GlfwRuntime(bool require_vulkan) {
#ifdef EASY3D_HAS_VULKAN
            // GLFW snapshots this loader hint at initialization. Prepare it even when
            // an OpenGL host opens first; missing Vulkan must still allow OpenGL use.
            try {
                loader_ = graphics::internal::VulkanLoader::open();
            } catch (const std::runtime_error &e) {
                vulkan_error_ = e.what();
            }
            if (require_vulkan && !loader_)
                throw std::runtime_error(vulkan_error_);
            glfwInitVulkanLoader(loader_ ? loader_->get_instance_proc_addr() : nullptr);
#else
            vulkan_error_ = "Vulkan window support was not built";
            if (require_vulkan)
                throw std::runtime_error(vulkan_error_);
#endif
            glfwSetErrorCallback([](int error, const char *description) {
                LOG(ERROR) << "GLFW error " << error << ": " << description;
            });
            if (!glfwInit()) {
                glfwTerminate();
#ifdef EASY3D_HAS_VULKAN
                glfwInitVulkanLoader(nullptr);
#endif
                throw std::runtime_error("GLFW initialization failed (a desktop display is required)");
            }
        }
        void GlfwRuntime::poll_events() {
            glfwPollEvents();
        }
        int GlfwRuntime::modifiers(GLFWwindow *window) {
            int result = 0;
            if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) || glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT))
                result |= GLFW_MOD_SHIFT;
            if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) || glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL))
                result |= GLFW_MOD_CONTROL;
            if (glfwGetKey(window, GLFW_KEY_LEFT_ALT) || glfwGetKey(window, GLFW_KEY_RIGHT_ALT))
                result |= GLFW_MOD_ALT;
            if (glfwGetKey(window, GLFW_KEY_LEFT_SUPER) || glfwGetKey(window, GLFW_KEY_RIGHT_SUPER))
                result |= GLFW_MOD_SUPER;
            return result;
        }
        GlfwRuntime::~GlfwRuntime() {
            glfwTerminate();
#ifdef EASY3D_HAS_VULKAN
            glfwInitVulkanLoader(nullptr);
#endif
        }
        std::shared_ptr<GlfwRuntime> GlfwRuntime::acquire(bool require_vulkan) {
            static std::weak_ptr<GlfwRuntime> current;
            auto runtime = current.lock();
            if (!runtime) {
                runtime = std::shared_ptr<GlfwRuntime>(new GlfwRuntime(require_vulkan));
                current = runtime;
            }
            if (require_vulkan && !runtime->loader_)
                throw std::runtime_error(runtime->vulkan_error_);
            return runtime;
        }
        GLFWwindow *GlfwRuntime::opengl_share_window() const {
            return opengl_windows_.empty() ? nullptr : opengl_windows_.front();
        }
        void GlfwRuntime::attach_opengl_window(GLFWwindow *window) {
            opengl_windows_.push_back(window);
        }
        void GlfwRuntime::detach_opengl_window(GLFWwindow *window) {
            opengl_windows_.erase(std::remove(opengl_windows_.begin(), opengl_windows_.end(), window),
                                  opengl_windows_.end());
        }
    } // namespace detail
} // namespace easy3d
