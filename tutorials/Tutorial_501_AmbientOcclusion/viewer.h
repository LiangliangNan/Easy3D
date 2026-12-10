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


#ifndef EASY3D_TUTORIAL_AMBIENT_OCCLUSION_H
#define EASY3D_TUTORIAL_AMBIENT_OCCLUSION_H

#include <easy3d/viewer/viewer.h>

/**
 * \brief A Viewer that renders the scene with screen-space ambient occlusion.
 *
 * This class illustrates the portable way to enable a rendering effect in Easy3D:
 * derive from Viewer, install a RenderSettings in init(), and let the viewer apply it
 * to every frame. key_press_event() is overridden to let the user toggle the effect
 * and tune its radius interactively by replacing the settings.
 */

class TutorialAmbientOcclusion : public easy3d::Viewer {
public:
    // Builds the viewer; the ambient-occlusion settings are installed in init().
    explicit TutorialAmbientOcclusion(const std::string &title = "");

protected:
    // Installs the initial RenderSettings after the viewer's device is ready.
    void init() override;
    // Handles 'space' (toggle), 'up'/'down' (radius), and 'b' (bake); forwards other keys to Viewer.
    bool key_press_event(int key, int modifiers) override;

private:
    bool baked_; //!< Whether the mesh currently shows the baked (vertex-color) occlusion instead.
};

#endif // EASY3D_TUTORIAL_AMBIENT_OCCLUSION_H
