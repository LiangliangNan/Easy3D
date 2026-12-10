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

#include <easy3d/core/surface_mesh.h>
#include <easy3d/algo/surface_mesh_ambient_occlusion.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/state.h>
#include <easy3d/util/logging.h>


using namespace easy3d;

// The implementation is reproduced on the example page via \include in main.cpp, so we hide
// it from Doxygen's separate symbol documentation to avoid documenting it twice.
// \cond

TutorialAmbientOcclusion::TutorialAmbientOcclusion(const std::string &title) : Viewer(title) {
    // Look from a viewpoint so the effect is better perceived
    camera()->set_view_direction(vec3(-1, -1, -1));
    baked_ = false;

    // hint_ is shown in the viewer HUD; it tells the user which keys control the effect.
    hint_ = "Press 'space' to switch on/off ambient occlusion\n"
            "Press 'up/down' to increase/decrease the radius\n"
            "Press 'b' to bake ambient occlusion into vertex colors";
}

void TutorialAmbientOcclusion::init() {
    Viewer::init();

    // Effects are declarative: the viewer applies these settings to every frame,
    // including file snapshots. Start with AO visible so the depth cues are obvious.
    RenderSettings settings;
    settings.ambient_occlusion.enabled = true;
    set_render_settings(settings);
}

// Interactive control of the effect. Returning true marks the key as handled; any key we do
// not recognize is forwarded to the base Viewer so navigation and other shortcuts still work.
bool TutorialAmbientOcclusion::key_press_event(int key, int modifiers) {
    if (key == KEY_SPACE) {
        // Replace the settings to toggle the effect; the viewer redraws the next frame.
        RenderSettings settings = render_settings();
        settings.ambient_occlusion.enabled = !settings.ambient_occlusion.enabled;
        set_render_settings(settings);
        update();
        return true;
    } else if (key == KEY_DOWN || key == KEY_UP) {
        // Tune the sampling radius in the settings (finer with 'down', broader with 'up').
        RenderSettings settings = render_settings();
        if (settings.ambient_occlusion.enabled) {
            const float delta = key == KEY_UP ? 0.01f : -0.01f;
            settings.ambient_occlusion.radius_ratio = std::min(0.3f, std::max(
                    0.01f, settings.ambient_occlusion.radius_ratio + delta));
            set_render_settings(settings);
            std::cout << "radius ratio: " << settings.ambient_occlusion.radius_ratio << std::endl;
            update();
        }
        return true;
    } else if (key == KEY_B) {
        // Bake ambient occlusion into vertex colors. The baked term is view independent:
        // rotating the camera does not change it, which is what figures need. The
        // screen-space effect is switched off while the baked term is shown.
        auto mesh = dynamic_cast<SurfaceMesh *>(current_model());
        if (!mesh) {
            LOG(INFO) << "the current model is not a surface mesh";
            return true;
        }
        auto drawable = mesh->renderer()->get_triangles_drawable("faces");
        RenderSettings settings = render_settings();
        if (!baked_) {
            if (!mesh->is_triangle_mesh()) {
                mesh->triangulate();
                LOG(WARNING) << "input is not a triangle mesh (triangulated for baking AO)";
            }

            auto ao = SurfaceMeshAmbientOcclusion::bake(mesh);
            SurfaceMeshAmbientOcclusion::colorize(mesh, ao, vec3(0.8f));
            if (drawable) {
                drawable->set_property_coloring(State::VERTEX, "v:ao_color");
                drawable->update();
            }
            baked_ = true;
            settings.ambient_occlusion.enabled = false;
        } else {
            if (drawable) {
                drawable->set_uniform_coloring(vec4(1.0f, 1.0f, 1.0f, 1.0f));
                drawable->update();
            }
            baked_ = false;
            settings.ambient_occlusion.enabled = true;
            LOG(INFO) << "removed the baked ambient occlusion";
        }
        set_render_settings(settings);
        update();
        return true;
    } else
        return Viewer::key_press_event(key, modifiers);
}

// \endcond
