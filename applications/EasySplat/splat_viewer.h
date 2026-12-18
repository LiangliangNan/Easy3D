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


#ifndef EASYSPLAT_SPLAT_VIEWER_H
#define EASYSPLAT_SPLAT_VIEWER_H

#include <string>

#include <easy3d/viewer/viewer.h>

#include "splat_model.h"

/**
 * Easy3D viewer wrapper for EasySplat.
 *
 * SplatViewer only supplies the Easy3D Viewer, camera, file dialogs, and the
 * final overlay submission. SplatModel owns all Gaussian Splatting data,
 * preprocessing, and rendering state.
 */
class SplatViewer : public easy3d::Viewer {
public:
    explicit SplatViewer(const std::string &title = "EasySplat");

    /// Load one 3D Gaussian Splatting PLY file and fit the camera to it.
    bool load(const std::string &file_name);

    /// Open a PLY file through the native file dialog.
    bool open() override;

protected:
    void pre_draw() override;

private:
    void fit_camera();

    SplatModel model_;
};

#endif // EASYSPLAT_SPLAT_VIEWER_H
