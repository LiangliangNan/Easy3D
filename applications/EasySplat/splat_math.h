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

#ifndef EASYSPLAT_SPLAT_MATH_H
#define EASYSPLAT_SPLAT_MATH_H

#include <cstdint>
#include <vector>

#include <easy3d/core/types.h>

namespace splat_math {

/*
 * Symmetric 3x3 world-space covariance stored as its six unique entries.
 */
struct SymmetricCovariance {
    float xx = 0.0f, xy = 0.0f, xz = 0.0f;
    float yy = 0.0f, yz = 0.0f, zz = 0.0f;
};

/*
 * Compact structure-of-arrays splat storage.
 *
 * positions, covariances, and opacities have one entry per valid splat.
 * sh stores 3 + 3 * sh_coefficients_per_channel floats per splat: RGB DC
 * terms followed by the higher-order coefficients in 3DGS PLY channel-major
 * order (R, then G, then B), with no padding for unused SH degrees.
 */
struct SplatData {
    std::vector<easy3d::vec3> positions;
    std::vector<SymmetricCovariance> covariances;
    std::vector<float> opacities;
    std::vector<float> sh;
    int sh_coefficients_per_channel = 0;
    /// True for mip/anti-aliased-trained PLY files; adds the matching opacity compensation.
    bool antialiased = false;

    std::size_t size() const { return positions.size(); }
    bool empty() const { return positions.empty(); }
    int sh_floats_per_splat() const { return 3 + 3 * sh_coefficients_per_channel; }
    void clear() {
        positions.clear();
        covariances.clear();
        opacities.clear();
        sh.clear();
        sh_coefficients_per_channel = 0;
        antialiased = false;
    }
};

struct ProjectedSplat {
    std::uint32_t id;
    float depth;
    float ndc_z;
    easy3d::vec2 center;
    easy3d::vec2 axis1;
    easy3d::vec2 axis2;
    easy3d::vec3 color;
    float opacity;
};

struct FrameView {
    float width;
    float height;
    float near_plane;
    easy3d::mat4 view;
    easy3d::mat4 projection;
    easy3d::vec3 camera_position;
};

struct BuildTimings {
    double projection_ms = 0.0;
    double sh_ms = 0.0;
    double sort_ms = 0.0;
};

float sigmoid(float value);

FrameView make_frame_view(int framebuffer_width, int framebuffer_height,
                          const easy3d::mat4 &view, const easy3d::mat4 &projection,
                          const easy3d::vec3 &camera_position);

easy3d::vec3 evaluate_sh(const SplatData &splats, std::size_t index,
                         int active_sh_degree, const easy3d::vec3 &camera_position);

bool project_splat(const SplatData &splats, std::size_t index,
                   const FrameView &frame, ProjectedSplat &projected);

/// Project visible splats, evaluate their SH colors, and sort far to near.
void project_splats(const SplatData &splats, const FrameView &frame,
                    int active_sh_degree, std::vector<ProjectedSplat> &projected,
                    BuildTimings &timings);

/// Pick the frontmost visible splat at a framebuffer pixel.
/// Pixel coordinates use a top-left origin with pixel centers at (i + 0.5).
/// Returns true and sets depth_01 to the normalized depth in [0, 1] when a
/// splat covers the pixel with visible alpha.
bool pick_splat(const SplatData &splats, const FrameView &frame,
                const easy3d::vec2 &pixel, float &depth_01);

} // namespace splat_math

#endif // EASYSPLAT_SPLAT_MATH_H
