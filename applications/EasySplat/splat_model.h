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
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <easy3d/core/types.h>

#include "splat_math.h"

/**
 * Owns loaded Gaussian Splatting data and CPU-side model state.
 *
 * PLY loading, validation, bounds, and active SH degree live here. Pure
 * projection and SH math are in splat_math.h; overlay commands and rendering
 * state are in SplatRenderer.
 */
class SplatModel {
public:
    struct LoadOptions {
        using ProgressCallback = std::function<void(std::size_t done, std::size_t total)>;
        using CancelCallback = std::function<bool()>;

        explicit LoadOptions(std::size_t memory_budget = 4ull * 1024ull * 1024ull * 1024ull)
            : memory_budget_bytes(memory_budget) {}

        /// Called while loading with the number of rows processed and total rows.
        ProgressCallback progress;
        /// Return true to cancel loading. The previous model remains unchanged.
        CancelCallback cancelled;
        /// Maximum compact model memory in bytes; 0 disables the limit.
        std::size_t memory_budget_bytes;
    };

    SplatModel();
    SplatModel(SplatModel &&) = default;
    SplatModel &operator=(SplatModel &&) = default;

    /**
     * Load one 3D Gaussian Splatting PLY file with the Easy3D fileio PLY reader.
     *
     * Reads the standard 3DGS fields: x, y, z; f_dc_0..2; optional f_rest_*;
     * opacity (logit) or opacity_linear (true opacity, used when present);
     * scale_0..2; rot_0..3. The spherical harmonic degree is inferred from the
     * number of f_rest_* fields (0, 1, 2 or 3).
     *
     * Standard binary little-endian all-float PLY files use a direct streaming
     * path that avoids a temporary PointCloud. Other layouts fall back to the
     * Easy3D PLY reader.
     *
     * Returns false and sets error when the file cannot be read, loading is
     * cancelled, the memory budget is exceeded, or no valid splats remain. A
     * failed or cancelled reload leaves the previous model unchanged.
     */
    bool load_splat_ply(const std::string &file_name, std::string &error);
    bool load_splat_ply(const std::string &file_name, std::string &error, const LoadOptions &options);

    bool empty() const { return data_.empty(); }
    std::size_t splat_count() const { return data_.size(); }
    std::size_t skipped_splat_count() const { return skipped_splat_count_; }
    int sh_degree() const { return sh_degree_; }
    int active_sh_degree() const { return active_sh_degree_; }
    /// True when the PLY header asks for mip/anti-aliased opacity compensation.
    bool antialiased() const { return data_.antialiased; }
    std::uint64_t revision() const { return revision_; }
    /// Increments only when loaded splat data changes, not on SH degree changes.
    std::uint64_t data_revision() const { return data_revision_; }

    /// Set the SH degree used for display. Values are clamped to [0, sh_degree()].
    void set_sh_degree(int degree);

    const easy3d::Box3 &bounds() const { return bounds_; }
    const splat_math::SplatData &data() const { return data_; }

    /// Estimated compact storage bytes for count splats of the given SH degree.
    static std::size_t estimated_memory_bytes(std::size_t count, int sh_degree);

    /// Current compact model storage bytes (vector sizes, excluding spare capacity).
    std::size_t memory_usage_bytes() const;

private:
    void update_bounds(const splat_math::SplatData &data);

    splat_math::SplatData data_;
    int sh_degree_ = 0;
    int active_sh_degree_ = 0;
    std::size_t skipped_splat_count_ = 0;
    std::uint64_t revision_ = 0;
    std::uint64_t data_revision_ = 0;
    easy3d::Box3 bounds_;
};

#endif // EASYSPLAT_SPLAT_MODEL_H
