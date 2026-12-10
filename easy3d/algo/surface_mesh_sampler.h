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


#ifndef EASY3D_ALGO_MESH_SAMPLER_H
#define EASY3D_ALGO_MESH_SAMPLER_H


#include <memory>

namespace easy3d {

    class PointCloud;
    class SurfaceMesh;

    /// \brief Sample a surface mesh (near uniformly) into a point cloud.
    /// \class SurfaceMeshSampler easy3d/algo/surface_mesh_sampler.h
    class SurfaceMeshSampler {
    public:
        /**
         * \brief Sample the surface mesh into a point cloud.
         * \details All vertices of \p mesh are always included in the point cloud; additional points are sampled
         *      from the surface so that the point cloud has \p num points in total. If \p num is not greater than
         *      the number of vertices of \p mesh, the point cloud simply contains all vertices.
         * \param mesh The surface mesh to be sampled.
         * \param num The expected number of points in the sampled point cloud. Default: 1000000.
         * \return Shared ownership of the generated point cloud, or nullptr on failure.
         */
        static std::shared_ptr<PointCloud> apply(const SurfaceMesh *mesh, int num = 1000000);
    };

} // namespace easy3d

#endif  // EASY3D_ALGO_MESH_SAMPLER_H

