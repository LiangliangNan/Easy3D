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


#ifndef EASY3D_TUTORIAL_SOFT_SHADOW_H
#define EASY3D_TUTORIAL_SOFT_SHADOW_H

#include <easy3d/viewer/viewer.h>

/**
 * \brief A Viewer that renders the scene with soft shadows (PCSS).
 *
 * This class renders a scene with soft shadow using the Percentage-Closer Soft Shadows
 * (PCSS) technique. It installs a RenderSettings in init() and lets the viewer apply it to
 * every frame. Compared to Tutorial_502_HardShadow, the shadow settings use positive softness
 * so the viewer's shadow pass performs blocker search and variable-size PCF filtering.
 * key_press_event() is overridden to toggle the shadow interactively.
 */

class TutorialSoftShadow : public easy3d::Viewer {
public:
    // Builds the viewer; the soft-shadow settings are installed in init().
    explicit TutorialSoftShadow(const std::string &title = "");

protected:
    // Installs the initial RenderSettings after the viewer's device is ready.
    void init() override;
    // Handles 'space' (toggle); forwards other keys to Viewer.
    bool key_press_event(int key, int modifiers) override;
};

#endif // EASY3D_TUTORIAL_SOFT_SHADOW_H
