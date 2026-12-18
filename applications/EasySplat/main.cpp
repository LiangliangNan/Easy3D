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


#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include <easy3d/util/initializer.h>
#include "easy3d/util/resource.h"

#include "splat_viewer.h"

int main(int argc, char **argv) {
    easy3d::initialize();

    SplatViewer viewer;
    std::string file_name = easy3d::resource::directory() + "/data/3dgs_fly.ply";
    if (argc > 1 && argv[1][0] != '\0')
        file_name = argv[1];
    if (!std::ifstream(file_name)) {
        std::cerr << "EasySplat: failed to load " << file_name << '\n';
        return EXIT_FAILURE;
    }
    viewer.load_async(file_name);

    return viewer.run(false);
}
