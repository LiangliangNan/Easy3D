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

#include <easy3d/fileio/surface_mesh_io.h>

#include <iostream>
#include <fstream>
#include <limits>

#include <easy3d/core/surface_mesh.h>


/** ----------------------------------------------------------
 *
 * the code is adapted from Surface_mesh with modifications and
 * significant enhancement.
 *		- Surface_mesh (version 1.1)
 * The original code is available at
 * https://opensource.cit-ec.de/projects/surface_mesh
 *
 * Surface_mesh is a halfedge-based mesh data structure for
 * representing and processing 2-manifold polygonal surface
 * meshes. It is implemented in C++ and designed with an
 * emphasis on simplicity and efficiency.
 *
 *----------------------------------------------------------*/


namespace easy3d {

    namespace io {

        /// TODO: Translator not implemented

        /// Reads 'bytes' bytes into 'data'; false if the file is too short.
        static bool read_array(std::ifstream &in, const void *data, std::size_t bytes) {
            if (bytes == 0)
                return true;
            in.read(const_cast<char*>(static_cast<const char*>(data)), static_cast<std::streamsize>(bytes));
            return static_cast<bool>(in);
        }


        bool load_sm(const std::string& file_name, SurfaceMesh* mesh)
        {
            if (!mesh) {
                LOG(ERROR) << "null mesh pointer";
                return false;
            }

            // open file (in binary mode)
            std::ifstream input(file_name.c_str(), std::fstream::binary);
            if (input.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            // how many elements? The counts are uninitialized if the read fails, so they must be
            // validated before they are used to resize the mesh.
            unsigned int nv(0), ne(0), nf(0);
            if (!input.read((char*)&nv, sizeof(unsigned int)) ||
                !input.read((char*)&ne, sizeof(unsigned int)) ||
                !input.read((char*)&nf, sizeof(unsigned int))) {
                LOG(ERROR) << "failed reading the file header (truncated file): " << file_name;
                return false;
            }

            // 2 halfedges per edge; a count that would wrap is not a valid mesh
            if (ne > std::numeric_limits<unsigned int>::max() / 2) {
                LOG(ERROR) << "invalid number of edges: " << ne;
                return false;
            }
            const unsigned int nh = 2 * ne;

            // resize containers
            mesh->resize(nv, ne, nf);

            // get properties
            auto vconn = mesh->vertex_property<SurfaceMesh::VertexConnectivity>("v:connectivity");
			auto hconn = mesh->halfedge_property<SurfaceMesh::HalfedgeConnectivity>("h:connectivity");
			auto fconn = mesh->face_property<SurfaceMesh::FaceConnectivity>("f:connectivity");
			auto point = mesh->vertex_property<vec3>("v:point");

            // read properties from file
            if (!read_array(input, vconn.data(), std::size_t(nv) * sizeof(SurfaceMesh::VertexConnectivity)) ||
                !read_array(input, hconn.data(), std::size_t(nh) * sizeof(SurfaceMesh::HalfedgeConnectivity)) ||
                !read_array(input, fconn.data(), std::size_t(nf) * sizeof(SurfaceMesh::FaceConnectivity)) ||
                !read_array(input, point.data(), std::size_t(nv) * sizeof(vec3))) {
                LOG(ERROR) << "failed reading the mesh data (truncated file): " << file_name;
                return false;
            }

            bool has_colors = false;
            if (!input.read((char*)&has_colors, sizeof(bool))) {
                LOG(ERROR) << "failed reading the color flag (truncated file): " << file_name;
                return false;
            }
            if (has_colors) {
                // vertex_property() creates the property if the file has colors
                SurfaceMesh::VertexProperty<vec3> color = mesh->vertex_property<vec3>("v:color");
                if (!color || !read_array(input, color.data(), std::size_t(nv) * sizeof(vec3))) {
                    LOG(ERROR) << "failed reading the vertex colors (truncated file): " << file_name;
                    return false;
                }
            }

            return mesh->n_faces() > 0;
        }


        //-----------------------------------------------------------------------------


        bool save_sm(const std::string& file_name, const SurfaceMesh* mesh)
        {
            if (!mesh) {
                LOG(ERROR) << "null mesh pointer";
                return false;
            }

            // open file (in binary mode)
            std::ofstream output(file_name.c_str(), std::fstream::binary);
            if (output.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            // the connectivity arrays and the vertex handles include the deleted elements, so a mesh
            // with uncollected garbage would be written with the wrong counts and offsets
            if (mesh->has_garbage()) {
                LOG(ERROR) << "the mesh has uncollected garbage (call collect_garbage() before saving)";
                return false;
            }

            // how many elements?
            const unsigned int nv = mesh->n_vertices();
            const unsigned int ne = mesh->n_edges();
            const unsigned int nf = mesh->n_faces();
            const unsigned int nh = 2 * ne;

            output.write((char*)&nv, sizeof(unsigned int));
            output.write((char*)&ne, sizeof(unsigned int));
            output.write((char*)&nf, sizeof(unsigned int));

            // get properties
			auto vconn = mesh->get_vertex_property<SurfaceMesh::VertexConnectivity>("v:connectivity");
            auto hconn = mesh->get_halfedge_property<SurfaceMesh::HalfedgeConnectivity>("h:connectivity");
            auto fconn = mesh->get_face_property<SurfaceMesh::FaceConnectivity>("f:connectivity");
            auto point = mesh->get_vertex_property<vec3>("v:point");

            // write properties to file
            output.write((char*)vconn.data(), static_cast<long>(nv * sizeof(SurfaceMesh::VertexConnectivity)));
            output.write((char*)hconn.data(), static_cast<long>(nh * sizeof(SurfaceMesh::HalfedgeConnectivity)));
            output.write((char*)fconn.data(), static_cast<long>(nf * sizeof(SurfaceMesh::FaceConnectivity)));
            output.write((char*)point.data(), static_cast<long>(nv * sizeof(vec3)));

            // check for colors
            auto color = mesh->get_vertex_property<vec3>("v:color");
            bool has_colors = color;
            output.write((char*)&has_colors, sizeof(bool));
            if (has_colors)
                output.write((char*)color.data(), static_cast<long>(nv * sizeof(vec3)));

            output.flush();
            if (output.fail()) {
                LOG(ERROR) << "failed writing the file: " << file_name;
                return false;
            }

            return true;
        }

    }

}
