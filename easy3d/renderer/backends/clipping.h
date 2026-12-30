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


#ifndef EASY3D_RENDERER_BACKENDS_CLIPPING_H
#define EASY3D_RENDERER_BACKENDS_CLIPPING_H

#include <easy3d/renderer/render_device.h>
#include <array>
#include <vector>
namespace easy3d {
    class Camera;
    class ClippingPlane;

    namespace graphics {
        // Resolve the scene halfspaces once for every host: an enabled process-wide clipping
        // plane overrides the normalized RenderSettings planes, while the guide itself remains
        // an overlay. The returned planes are normalized and safe to attach to draw commands.
        std::vector<vec4> effective_clipping_planes(const std::vector<vec4> &settings_planes,
                                                    const ClippingPlane &global_plane);
        // Portable guide for the process-wide clipping plane. Used by both backends so
        // snapshots, captures, queries and live frames compose the same command stream.
        std::vector<DrawCommand> clipping_guide_commands(const Camera &cam, int width, int height);
        namespace internal {
            // A halfspace in the geometry's own space, kept in the double precision the CPU clip
            // arithmetic uses so that a cache key can compare it without losing a bit.
            using ClipPlane = std::array<double, 4>;
            // The halfspaces exactly as clip_draw() tests them: the camera-free object-space ones
            // when the scene host supplied them, otherwise the view-space ones pulled back through
            // model_view. The clip cache keys on these, so both must derive them alike.
            std::vector<ClipPlane> object_clip_planes(const DrawCommand &command);
            DrawCommand clip_draw(const DrawCommand &command);
        }
    } // namespace graphics
} // namespace easy3d
#endif
