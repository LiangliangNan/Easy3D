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


#ifndef EASY3D_TUTORIAL_TRANSPARENCY_H
#define EASY3D_TUTORIAL_TRANSPARENCY_H

#include <easy3d/viewer/viewer.h>

/**
 * \brief A Viewer that renders a surface mesh with order-independent transparency.
 *
 * This class demonstrates switching between the OIT methods of Easy3D at runtime through
 * RenderSettings; 'space' cycles through disabled / Average Color Blending / Depth Peeling /
 * Per Pixel Linked Lists, and 'up'/'down' change the surface opacity. The viewer applies the
 * settings to every frame, so no technique object or draw() override is needed.
 */

class TutorialTransparency : public easy3d::Viewer {
public:
    // Builds the viewer; the initial settings are installed in init().
    explicit TutorialTransparency(const std::string &title = "");

protected:
    // Installs the initial RenderSettings after the viewer's device is ready.
    void init() override;
    // Handles 'space' (cycle technique) and 'up'/'down' (opacity); forwards other keys to Viewer.
    bool key_press_event(int key, int modifiers) override;

private:
    int method_;              //!< Active method index — 0: disabled; 1: ACB; 2: peeling; 3: linked lists.
    std::string hint_string_; //!< Common prefix of the usage text; the method name is appended on each switch.
};

#endif // EASY3D_TUTORIAL_TRANSPARENCY_H
