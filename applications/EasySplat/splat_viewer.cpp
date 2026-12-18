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


#include "splat_viewer.h"

#include <utility>
#include <vector>

#include <easy3d/renderer/camera.h>
#include <easy3d/util/dialogs.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/resource.h>

SplatViewer::SplatViewer(const std::string &title)
    : Viewer(title) {
    // set_background_color(easy3d::vec4(0.06f, 0.06f, 0.07f, 1.0f));
    set_background_color(easy3d::vec4(1.0f, 1.0f, 1.0f, 1.0f));
    set_usage("", "EasySplat: Ctrl+O open PLY, drag to orbit, wheel to zoom");

    // bind_shortcut needs a callback that takes a viewer and returns bool.
    bind_shortcut([this](easy3d::Viewer *) {
        camera()->set_scene_bounding_box(model_.bounds().min_point(), model_.bounds().max_point());
        camera()->show_entire_scene();
        return true;
    }, KEY_F);
}

bool SplatViewer::load(const std::string &file_name) {
    std::string error;
    if (!model_.load_splat_ply(file_name, error)) {
        LOG(ERROR) << "EasySplat: " << error;
        return false;
    }

    fit_camera();
    update();
    LOG(INFO) << "EasySplat: loaded " << model_.splat_count() << " splats (SH degree "
              << model_.sh_degree() << ") from " << file_name;
    return true;
}

bool SplatViewer::open() {
    const std::vector<std::string> filters = {
            "3D Gaussian Splatting PLY (*.ply)",
            "All Files (*.*)"
    };
    const std::string dir = easy3d::resource::directory() + "/data";
    const std::string file_name = easy3d::dialog::open("Open a 3D Gaussian Splatting PLY", dir, filters);
    if (file_name.empty())
        return false;
    if (!load(file_name)) {
        easy3d::dialog::message("EasySplat", "Could not load the PLY file. See the console for details.",
                                easy3d::dialog::Choice::ok, easy3d::dialog::Type::error);
        return false;
    }
    return true;
}

void SplatViewer::fit_camera() {
    if (model_.empty())
        return;
    camera()->set_scene_bounding_box(model_.bounds().min_point(), model_.bounds().max_point());
    camera()->set_view_direction(easy3d::vec3(0.0f, 0.0f, -1.0f));
    camera()->set_up_vector(easy3d::vec3(0.0f, -1.0f, 0.0f));
    camera()->show_entire_scene();
}

void SplatViewer::pre_draw() {
    Viewer::pre_draw();

    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);

    std::vector<easy3d::graphics::DrawCommand> commands;
    const bool changed = model_.update_overlay(
            fw, fh,
            camera()->model_view_matrix(),
            camera()->projection_matrix(),
            camera()->position(),
            commands);
    if (changed)
        set_overlays(std::move(commands), false);
}
