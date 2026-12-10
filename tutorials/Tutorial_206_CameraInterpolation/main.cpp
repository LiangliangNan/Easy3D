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
#include <easy3d/util/resource.h>
#include <easy3d/util/initializer.h>

#include "easy3d/core/model.h"
#include "easy3d/renderer/drawable_triangles.h"
#include "easy3d/renderer/renderer.h"

/**
 * \page tutorial_206 Tutorial 206: Camera Path Interpolation
 * This example shows how to
 *      - create an exploration path using the keyframe interpolator,
 *      - play the path as an animation.
 *
 * The base Viewer does not own a KeyframeInterpolator: the subclass in viewer.cpp creates one bound
 * to the camera's frame, records the current view as a keyframe on 'k', starts/stops the timer-driven
 * playback on 'space', clears the path on 'd', and draws the path and keyframe cameras.
 *
 * \include{lineno} Tutorial_206_CameraInterpolation/main.cpp
 * The header file of the class:
 * \include{lineno} Tutorial_206_CameraInterpolation/viewer.h
 * The source file of the class:
 * \include{lineno} Tutorial_206_CameraInterpolation/viewer.cpp
 *
 * \see KeyframeInterpolator, Camera, Frame, Viewer, \ref tutorial_205
 */

using namespace easy3d;

int main(int argc, char **argv) {
    // Bootstrap Easy3D (logging, resource directory, ...). Must come first.
    initialize();

    // A simple model to fly around.
    const std::string &file_name = resource::directory() + "/data/sphere.obj";

    // Create the viewer subclass that adds keyframe/animation shortcuts.
    TutorialCameraInterpolation viewer(EXAMPLE_TITLE);

    // Add the model to the viewer.
    auto model = viewer.add_model(file_name);
    // Show the in uniform color.
    if (model)
        model->renderer()->get_triangles_drawable("faces")->set_coloring_method(State::UNIFORM_COLOR);

    // Enter the interactive render loop; returns only when the window is closed.
    return viewer.run();
}
