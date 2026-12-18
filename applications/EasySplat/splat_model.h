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


#ifndef EASYSPLAT_SPLAT_MODEL_H
#define EASYSPLAT_SPLAT_MODEL_H

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <easy3d/core/types.h>
#include <easy3d/renderer/render_device.h>

/**
 * Holds all Gaussian Splatting data, preprocessing, and rendering logic.
 *
 * This includes PLY loading, covariance and spherical harmonic evaluation,
 * projection and sorting, the Gaussian splat texture, and the overlay cache.
 * The viewer only submits the overlay commands produced by update_overlay().
 */
class SplatModel {
public:
    SplatModel();

    /**
     * Load one 3D Gaussian Splatting PLY file with the Easy3D fileio PLY reader.
     *
     * Reads the standard 3DGS fields: x, y, z; f_dc_0..2; optional f_rest_*;
     * opacity; scale_0..2; rot_0..3. The spherical harmonic degree is inferred
     * from the number of f_rest_* fields (0, 1, 2 or 3).
     *
     * Returns false and sets error when the file cannot be read or has missing
     * required fields.
     */
    bool load_splat_ply(const std::string &file_name, std::string &error);

    bool empty() const { return splats_.empty(); }
    std::size_t splat_count() const { return splats_.size(); }
    int sh_degree() const { return sh_degree_; }
    const easy3d::vec3 &bounds_min() const { return bounds_min_; }
    const easy3d::vec3 &bounds_max() const { return bounds_max_; }

    /**
     * Prepare the overlay commands for the current camera and viewport.
     *
     * Returns true when commands were rebuilt and must be submitted by the
     * viewer. Returns false when the cached overlay is still valid.
     */
    bool update_overlay(int framebuffer_width, int framebuffer_height,
                        const easy3d::mat4 &view, const easy3d::mat4 &projection,
                        const easy3d::vec3 &camera_position,
                        std::vector<easy3d::graphics::DrawCommand> &commands);

private:
    /*
     * One 3D Gaussian splat in world space.
     *
     * cov stores the symmetric 3x3 world-space covariance in this order:
     * xx, xy, xz, yy, yz, zz.
     *
     * sh stores the spherical harmonic coefficients in 3DGS PLY order:
     * sh[0..2] are the DC terms for R, G, B, followed by up to 45
     * higher-order coefficients, channel-major (R then G then B).
     */
    struct Splat {
        easy3d::vec3 position;
        float opacity;
        float cov[6];
        float sh[48];
    };

    struct ProjectedSplat {
        float depth;
        float x;
        float y;
        float axis1x;
        float axis1y;
        float axis2x;
        float axis2y;
        easy3d::vec3 color;
        float opacity;
    };

    struct FrameView {
        float width;
        float height;
        easy3d::mat4 view;
        easy3d::mat4 projection;
        easy3d::vec3 camera_position;
    };

    static float sigmoid(float value);
    static bool has_prefix(const std::string &value, const std::string &prefix);

    void update_bounds();
    void invalidate_overlay();

    /// Build the radial Gaussian texture used by the splat quads.
    void build_splat_texture();

    /// Get one element of the symmetric covariance stored as xx, xy, xz, yy, yz, zz.
    float covariance_at(const float cov[6], int row, int col) const;

    /// Evaluate the spherical harmonic color for one splat and camera position.
    easy3d::vec3 evaluate_sh(const Splat &splat, const easy3d::vec3 &camera_position) const;

    bool project_splat(const Splat &splat, const FrameView &frame,
                       ProjectedSplat &projected) const;
    std::vector<easy3d::graphics::DrawCommand> build_overlay(
            int framebuffer_width, int framebuffer_height,
            const easy3d::mat4 &view, const easy3d::mat4 &projection,
            const easy3d::vec3 &camera_position);

    // Splat data.
    std::vector<Splat> splats_;
    int sh_degree_ = 0;
    easy3d::vec3 bounds_min_;
    easy3d::vec3 bounds_max_;
    std::shared_ptr<const easy3d::graphics::Image> splat_texture_;

    // Projection scratch buffer.
    std::vector<ProjectedSplat> projected_;

    // Overlay cache.
    easy3d::mat4 cached_view_;
    easy3d::mat4 cached_projection_;
    int cached_width_ = -1;
    int cached_height_ = -1;
    bool needs_rebuild_ = true;
};

#endif // EASYSPLAT_SPLAT_MODEL_H
