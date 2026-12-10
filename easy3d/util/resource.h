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


#ifndef EASY3D_UTIL_RESOURCE_H
#define EASY3D_UTIL_RESOURCE_H

#include <easy3d/core/types.h>
#include <easy3d/util/export.h>


namespace easy3d {


    /// \brief Resources used in Easy3D.
    /// \namespace easy3d::resource
    namespace resource {

        /// \brief Selects the resource directory (containing color maps, shaders, textures, fonts, etc.).
        /// \details \c Easy3D_RESOURCE_DIR is the default value, which is the directory coming with the Easy3D
        ///     distribution. The supplied directory is selected only if it contains the required resource
        ///     subdirectories; an invalid directory leaves the current selection unchanged.
        /// \param resource_dir Candidate resource directory.
        void initialize(const std::string& resource_dir = Easy3D_RESOURCE_DIR);

        /// \brief Get the selected resource directory.
        /// \details If the selected path is invalid, searches the directory of the executable and then up
        ///          to five directories above it, trying a "resources" and a "Resources" sub-directory in
        ///          each. The capital R is what a macOS application bundle uses for an application's files,
        ///          i.e. "MyApp.app/Contents/Resources". If no location contains valid resources, logs an
        ///          error and returns the current working directory.
        /// \return A resource directory path.
        std::string directory();


        /// The vertices of a bunny model.
        /// \see bunny_indices
        extern EASY3D_UTIL_EXPORT const std::vector<vec3>           bunny_vertices;
        /// The triangle faces of a bunny model. Each consecutive 3 values denote the vertex indices of a triangle.
        /// \see bunny_vertices
        extern EASY3D_UTIL_EXPORT const std::vector<unsigned int>   bunny_indices;

    } // namespace resource

} // namespace easy3d


#endif // EASY3D_UTIL_RESOURCE_H
