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

#include "viewer.h"
#include <algorithm>
#include <easy3d/core/model.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/render_settings.h>

using namespace easy3d;

namespace {

    // Method indices match the old tutorial cycle: 0 disabled, 1 average, 2 peeling,
    // 3 linked lists. Only indices 1-3 map to a RenderSettings transparency method.
    graphics::TransparencyMethod method_from_index(int method) {
        switch (method) {
            case 1: return graphics::TransparencyMethod::average;
            case 3: return graphics::TransparencyMethod::linked_lists;
            default: return graphics::TransparencyMethod::peeling;
        }
    }

    const char *method_name(int method) {
        switch (method) {
            case 0: return "NULL (transparency disabled)";
            case 1: return "Average Color Blending";
            case 2: return "Depth Peeling";
            case 3: return "Per Pixel Linked Lists OIT";
            default: return "unknown";
        }
    }

    bool method_supported(const Viewer &viewer, int method) {
        if (method == 0)
            return true;
        const auto wanted = method_from_index(method);
        const auto &supported = viewer.device().capabilities().transparency_methods;
        return std::find(supported.begin(), supported.end(), wanted) != supported.end();
    }

} // namespace

// The implementation is reproduced on the example page via \include in main.cpp, so we hide
// it from Doxygen's separate symbol documentation to avoid documenting it twice.
// \cond

TutorialTransparency::TutorialTransparency(const std::string &title) : Viewer(title) {
    // Start with depth peeling: good quality on every rendering device (unlike linked lists,
    // which need atomic counters and storage buffers).
    method_ = 2;
    // The usage/help text is the same for every method except for the trailing method name;
    // keep the common part so each switch only appends the new name.
    hint_string_ =
        "Press 'space' to switch between different transparency techniques\n" "Press 'up/down' to increase/decrease the transparency\n\nMethod: ";
    Viewer::set_usage("default", hint_string_ + method_name(method_));
}

void TutorialTransparency::init() {
    Viewer::init();

    // Effects are declarative: the viewer applies these settings to every frame,
    // including file snapshots.
    RenderSettings settings;
    settings.transparency.enabled = true;
    settings.transparency.method = method_from_index(method_);
    set_render_settings(settings);
}

// Interactive control: 'space' cycles the method, 'up'/'down' change the opacity.
// Returning true marks the key as handled; unrecognized keys go to the base Viewer so
// navigation and other shortcuts still work.
bool TutorialTransparency::key_press_event(int key, int modifiers) {
    // The effect keys are unmodified: combinations with Ctrl/Alt/Shift belong to the base
    // viewer's shortcuts and are forwarded untouched.
    if (modifiers != 0)
        return Viewer::key_press_event(key, modifiers);
    if (key == KEY_SPACE) {
        // Cycle through the four states: 0 disabled, 1 average, 2 peeling, 3 linked lists.
        const int previous = method_;
        method_ = (method_ + 1) % 4;
        if (!method_supported(*this, method_)) {
            std::cerr << method_name(method_) << " is not supported by this rendering device" << std::endl;
            method_ = previous;
            return true;
        }

        RenderSettings settings = render_settings();
        settings.transparency.enabled = method_ != 0;
        if (method_ != 0)
            settings.transparency.method = method_from_index(method_);
        set_usage("default", hint_string_ + method_name(method_));
        std::cout << "Method: " << method_name(method_) << std::endl;
        set_render_settings(settings);
        update();
        return true;
    } else if (key == KEY_DOWN || key == KEY_UP) {
        // Change the surface opacity, clamped to a small positive value or full opacity.
        auto *model = current_model();
        auto *renderer = model ? model->renderer() : nullptr;
        auto faces = renderer ? renderer->get_triangles_drawable("faces") : nullptr;
        if (faces) {
            const float delta = key == KEY_UP ? 0.1f : -0.1f;
            faces->set_opacity(std::min(1.0f, std::max(0.1f, faces->opacity() + delta)));
            std::cout << "opacity: " << faces->opacity() << std::endl;
            update();
        }
        return true;
    } else
        return Viewer::key_press_event(key, modifiers);
}

// \endcond
