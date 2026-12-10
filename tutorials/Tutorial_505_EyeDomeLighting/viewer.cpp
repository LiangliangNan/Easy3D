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
#include <easy3d/core/point_cloud.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/render_settings.h>

using namespace easy3d;

// The implementation is reproduced on the example page via \include in main.cpp, so we hide
// it from Doxygen's separate symbol documentation to avoid documenting it twice.
// \cond

TutorialEyeDomeLighting::TutorialEyeDomeLighting(const std::string &title) : Viewer(title) {
    // A conventional viewing setup for the bunny: y up, looking down -z, framed on the scene.
    camera()->set_up_vector(vec3(0, 1, 0));
    camera()->set_view_direction(vec3(0, 0, -1));
    camera_->show_entire_scene();

    // hint_ is shown in the viewer HUD; it tells the user which key controls the effect.
    hint_ = "Press 'space' to toggle Eye Dome Lighting";
}

void TutorialEyeDomeLighting::init() {
    Viewer::init();

    // Effects are declarative: the viewer applies these settings to every frame,
    // including file snapshots. Start with EDL visible so the depth cues are obvious.
    RenderSettings settings;
    settings.eye_dome_lighting.enabled = true;
    // Both parameters are exposed by the library: the strength scales the depth response and
    // the radius is the neighborhood (in pixels) each pixel compares its depth with.
    settings.eye_dome_lighting.strength = 1.0f;
    settings.eye_dome_lighting.radius = 2.5f;
    set_render_settings(settings);
}

// Interactive control of the effect. Returning true marks the key as handled; any key we do
// not recognize is forwarded to the base Viewer so navigation and other shortcuts still work.
bool TutorialEyeDomeLighting::key_press_event(int key, int modifiers) {
    // The toggle keys are unmodified: combinations with Ctrl/Alt/Shift belong to the base
    // viewer's shortcuts and are forwarded untouched.
    if (modifiers != 0)
        return Viewer::key_press_event(key, modifiers);
    if (key == KEY_SPACE) {
        // Replace the settings to toggle EDL, report the new state, and request a redraw.
        RenderSettings settings = render_settings();
        settings.eye_dome_lighting.enabled = !settings.eye_dome_lighting.enabled;
        set_render_settings(settings);
        std::cout << "Eye Dome Lighting "
                  << (settings.eye_dome_lighting.enabled ? "enabled" : "disabled") << std::endl;
        update();
        return true;
    } else
        return Viewer::key_press_event(key, modifiers);
}

// \endcond
