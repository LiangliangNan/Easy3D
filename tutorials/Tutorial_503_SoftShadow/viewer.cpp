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
#include <easy3d/core/surface_mesh.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/render_settings.h>

using namespace easy3d;

// The implementation is reproduced on the example page via \include in main.cpp, so we hide
// it from Doxygen's separate symbol documentation to avoid documenting it twice.
// \cond

TutorialSoftShadow::TutorialSoftShadow(const std::string &title) : Viewer(title) {
    // Choose a natural "walk into the room" viewpoint: y is up and we look along +z.
    camera()->set_up_vector(vec3(0, 1, 0));
    camera()->set_view_direction(vec3(0, 0, 1));

    // hint_ is shown in the viewer HUD; it tells the user which key controls the effect.
    hint_ = "Press 'space' to switch on/off shadowing";
}

void TutorialSoftShadow::init() {
    Viewer::init();

    // Effects are declarative: the viewer applies these settings to every frame,
    // including file snapshots. Positive softness selects the PCSS filter path.
    RenderSettings settings;
    settings.shadow.enabled = true;
    settings.shadow.softness = 0.5f;
    // A virtual background plane (colored like the viewer background) receives shadows,
    // so the scene casts a ground shadow even without explicit floor geometry.
    settings.shadow.virtual_background = true;
    settings.shadow.virtual_background_color = background_color();
    set_render_settings(settings);
}

// Interactive control of the effect. Returning true marks the key as handled; any key we do
// not recognize is forwarded to the base Viewer so navigation and other shortcuts still work.
bool TutorialSoftShadow::key_press_event(int key, int modifiers) {
    if (key == KEY_SPACE) {
        // Replace the settings to toggle shadowing; the viewer redraws the next frame.
        RenderSettings settings = render_settings();
        settings.shadow.enabled = !settings.shadow.enabled;
        set_render_settings(settings);
        update();
        return true;
    } else
        return Viewer::key_press_event(key, modifiers);
}

// \endcond
