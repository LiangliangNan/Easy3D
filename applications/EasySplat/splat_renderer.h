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

#ifndef EASYSPLAT_SPLAT_RENDERER_H
#define EASYSPLAT_SPLAT_RENDERER_H

#include <cstdint>
#include <memory>
#include <vector>

#include <easy3d/renderer/render_device.h>

#include "splat_model.h"

/**
 * Responsible for rendering a loaded SplatModel as an Easy3D overlay command.
 *
 * In gpu mode it owns the persistent SplatCloud snapshot and submits GPU splat
 * commands. In cpu_reference mode it owns the Gaussian splat texture,
 * projection scratch buffer, and CPU-built overlay geometry for tests/fallback.
 * Pure splat math is in splat_math.h.
 */
class SplatRenderer {
public:
    enum class Mode { gpu, cpu_reference };

    explicit SplatRenderer(Mode mode = Mode::gpu);

    /// Choose GPU mode when the device supports persistent GPU splats, otherwise CPU reference.
    static Mode preferred_mode(const easy3d::graphics::RenderDevice &device) {
        return device.capabilities().splat ? Mode::gpu : Mode::cpu_reference;
    }

    Mode mode() const { return mode_; }

    /**
     * Prepare overlay commands for the current camera and viewport.
     *
     * Returns true when commands changed and must be submitted by the viewer.
     * Returns false when the cached overlay is still valid.
     */
    bool update_overlay(const SplatModel &model,
                        int framebuffer_width, int framebuffer_height,
                        const easy3d::mat4 &view, const easy3d::mat4 &projection,
                        const easy3d::vec3 &camera_position,
                        std::vector<easy3d::graphics::DrawCommand> &commands);

    struct BuildTimings {
        splat_math::BuildTimings math;
        double geometry_ms = 0.0;
    };

    const BuildTimings &last_build_timings() const { return build_timings_; }

    /// Force the next update_overlay() call to rebuild commands.
    void invalidate_cache() {
        cache_valid_ = false;
        cached_model_ = nullptr;
        splat_cloud_.reset();
        cloud_model_ = nullptr;
    }

private:
    std::vector<easy3d::graphics::DrawCommand> build_overlay(
            const SplatModel &model,
            int framebuffer_width, int framebuffer_height,
            const easy3d::mat4 &view, const easy3d::mat4 &projection,
            const easy3d::vec3 &camera_position);

    /// Build the radial Gaussian texture used by the splat quads.
    void build_splat_texture();

    std::shared_ptr<const easy3d::graphics::Image> splat_texture_;
    std::vector<splat_math::ProjectedSplat> projected_;
    BuildTimings build_timings_;
    Mode mode_ = Mode::gpu;
    std::shared_ptr<const easy3d::graphics::SplatCloud> splat_cloud_;
    const SplatModel *cloud_model_ = nullptr;
    std::uint64_t cloud_data_revision_ = 0;

    // Overlay cache, keyed by model identity/revision plus view state.
    const SplatModel *cached_model_ = nullptr;
    std::uint64_t cached_revision_ = 0;
    easy3d::mat4 cached_view_;
    easy3d::mat4 cached_projection_;
    easy3d::vec3 cached_camera_position_;
    int cached_width_ = -1;
    int cached_height_ = -1;
    bool cache_valid_ = false;
};

#endif // EASYSPLAT_SPLAT_RENDERER_H
