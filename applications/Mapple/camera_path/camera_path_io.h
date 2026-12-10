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


#ifndef EASY3D_MAPPLE_CAMERA_PATH_IO_H
#define EASY3D_MAPPLE_CAMERA_PATH_IO_H

#include "generated_path.h"

#include <easy3d/renderer/keyframe_interpolator.h>

#include <string>
#include <vector>

namespace mapple {

    struct LoadedCameraPath {
        std::vector<GeneratedPath> generated_paths;
        CameraPath::Settings settings;
    };

    bool save_camera_path(const std::string &file_name,
                          const easy3d::KeyframeInterpolator &interpolator,
                          const std::vector<GeneratedPath> &generated_paths);

    bool read_camera_path(const std::string &file_name,
                          easy3d::KeyframeInterpolator *interpolator,
                          LoadedCameraPath &loaded);

} // namespace mapple

#endif
