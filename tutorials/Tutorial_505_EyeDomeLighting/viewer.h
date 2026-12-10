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


#ifndef EASY3D_TUTORIAL_EYE_DOME_LIGHTING_H
#define EASY3D_TUTORIAL_EYE_DOME_LIGHTING_H

#include <easy3d/viewer/viewer.h>

/**
 * \brief A Viewer that renders a point cloud with Eye Dome Lighting (EDL).
 *
 * This class renders a point cloud without normal information and uses the Eye Dome Lighting
 * technique to improve depth perception. It enables the effect through RenderSettings in
 * init() and lets the viewer apply it to every frame. key_press_event() is overridden to
 * toggle the setting interactively.
 */

class TutorialEyeDomeLighting : public easy3d::Viewer {
public:
    // Builds the viewer; the EDL setting is installed in init().
    explicit TutorialEyeDomeLighting(const std::string &title = "");

protected:
    // Installs the initial RenderSettings after the viewer's device is ready.
    void init() override;
    // Handles 'space' (toggle); forwards other keys to Viewer.
    bool key_press_event(int key, int modifiers) override;
};

#endif // EASY3D_TUTORIAL_EYE_DOME_LIGHTING_H
