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


#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include <easy3d/util/initializer.h>
#include "easy3d/util/resource.h"

#include "splat_viewer.h"

namespace {

void print_usage(const char *program) {
    std::cout << "Usage: " << program << " [scene.ply] [options]\n"
              << "Options:\n"
              << "  --camera x y z   camera position\n"
              << "  --target x y z   point to look at (default: scene center)\n"
              << "  --up x y z       camera up vector (default: 0 -1 0)\n"
              << "  --fov degrees    vertical field of view in degrees (1-179)\n"
              << "  -h, --help       show this help\n"
              << "The last camera view is saved next to the scene as <scene>.txt and restored on the next open.\n"
              << "Giving any camera option uses the default fit plus those options, not the saved view.\n";
}

bool parse_float(const char *text, float &value) {
    if (!text || *text == '\0')
        return false;
    errno = 0;
    char *end = nullptr;
    const float parsed = std::strtof(text, &end);
    if (errno != 0 || end == text || *end != '\0' || !std::isfinite(parsed))
        return false;
    value = parsed;
    return true;
}

bool parse_vec3(int argc, char **argv, int &index, easy3d::vec3 &value) {
    if (index + 3 >= argc)
        return false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!parse_float(argv[index + 1], x) || !parse_float(argv[index + 2], y) ||
        !parse_float(argv[index + 3], z))
        return false;
    value = easy3d::vec3(x, y, z);
    index += 3;
    return true;
}

} // namespace

int main(int argc, char **argv) {
    easy3d::initialize();
    std::string file_name = easy3d::resource::directory() + "/data/3dgs_fly.ply";
    bool has_scene_argument = false;
    SplatCameraOptions camera_options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return EXIT_SUCCESS;
        }
        if (arg == "--camera") {
            if (!parse_vec3(argc, argv, i, camera_options.position)) {
                std::cerr << "EasySplat: --camera needs three finite numbers\n";
                return EXIT_FAILURE;
            }
            camera_options.has_position = true;
        } else if (arg == "--target") {
            if (!parse_vec3(argc, argv, i, camera_options.target)) {
                std::cerr << "EasySplat: --target needs three finite numbers\n";
                return EXIT_FAILURE;
            }
            camera_options.has_target = true;
        } else if (arg == "--up") {
            if (!parse_vec3(argc, argv, i, camera_options.up)) {
                std::cerr << "EasySplat: --up needs three finite numbers\n";
                return EXIT_FAILURE;
            }
            if (camera_options.up.length2() < 1e-12f) {
                std::cerr << "EasySplat: --up must not be the zero vector\n";
                return EXIT_FAILURE;
            }
            camera_options.has_up = true;
        } else if (arg == "--fov") {
            if (i + 1 >= argc || !parse_float(argv[i + 1], camera_options.fov_degrees) ||
                !(camera_options.fov_degrees >= 1.0f && camera_options.fov_degrees <= 179.0f)) {
                std::cerr << "EasySplat: --fov needs one number between 1 and 179 degrees\n";
                return EXIT_FAILURE;
            }
            ++i;
            camera_options.has_fov = true;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "EasySplat: unknown option " << arg << '\n';
            print_usage(argv[0]);
            return EXIT_FAILURE;
        } else {
            if (has_scene_argument) {
                std::cerr << "EasySplat: more than one scene file was given\n";
                return EXIT_FAILURE;
            }
            file_name = arg;
            has_scene_argument = true;
        }
    }

    if (camera_options.has_position && camera_options.has_target &&
        (camera_options.target - camera_options.position).length2() < 1e-12f) {
        std::cerr << "EasySplat: --camera and --target must be different points\n";
        return EXIT_FAILURE;
    }

    if (!std::ifstream(file_name)) {
        std::cerr << "EasySplat: failed to load " << file_name << '\n';
        return EXIT_FAILURE;
    }

    SplatViewer viewer;
    viewer.set_startup_camera(camera_options);
    viewer.load_async(file_name);

    return viewer.run(false);
}
