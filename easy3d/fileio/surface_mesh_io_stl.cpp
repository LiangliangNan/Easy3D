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

#include <cstdio>
#include <cstring>
#include <cstdint>
#include <map>
#include <fstream>
#include <cfloat>

#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/surface_mesh_builder.h>
#include <easy3d/util/logging.h>


namespace easy3d {

    /// TODO: Translator not implemented

    // \cond
	namespace io {

		// helper function
		template <typename T> bool read(FILE* in, T& t)
		{
			return fread((char*)&t, 1, sizeof(t), in) == sizeof(t);
		}


		//-----------------------------------------------------------------------------


		// helper class for STL reader
		class CompareVec
		{
		public:

			explicit CompareVec(float /*_eps*/ = FLT_MIN) {}

			bool operator()(const vec3& v0, const vec3& v1) const
			{
				// Exact lexicographic order. An epsilon band is not a strict weak ordering (|a - b| <= eps
				// is not transitive), and with FLT_MIN it only merged bit-identical points anyway.
				if (v0[0] != v1[0]) return v0[0] < v1[0];
				if (v0[1] != v1[1]) return v0[1] < v1[1];
				return v0[2] < v1[2];
			}

		private:
		};


		//-----------------------------------------------------------------------------


		bool load_stl(const std::string& file_name, SurfaceMesh* mesh)
		{
			if (!mesh) {
                LOG(ERROR) << "null mesh pointer";
				return false;
			}

            char line[100], *c;
            unsigned int i, nT;
            vec3 p;
            SurfaceMesh::Vertex v;
            std::vector<SurfaceMesh::Vertex> vertices(3);

            CompareVec comp;
			std::map<vec3, SurfaceMesh::Vertex, CompareVec>            vMap(comp);
			std::map<vec3, SurfaceMesh::Vertex, CompareVec>::iterator  vMapIt;

			// clear mesh
			mesh->clear();

            SurfaceMeshBuilder builder(mesh);
            builder.begin_surface();

			// open file (in ASCII mode)
			FILE* in = fopen(file_name.c_str(), "r");
            if (!in) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

			// determine if the file is a binary STL file
			auto is_binary = [](const std::string& file) -> bool {
				// assume it's binary stl, then file size is known from #triangles.
				// if size matches, it's really binary
				std::ifstream input(file.c_str(), std::fstream::binary);
				if (input.fail()) {
					LOG(ERROR) << "could not open file: " << file;
					return false;
				}

				// skip header
				input.seekg(80, std::ifstream::beg);
				if (input.fail()) {
					LOG(ERROR) << "file size is less than 80 bytes";
					return false;
				}

				// read number of triangles
				std::uint32_t nTriangles = 0;
				input.read((char*)&nTriangles, 4);
				if (!input) {
					LOG(ERROR) << "failed reading the number of triangles";
					return false;
				}

				// compute file size from nTriangles. The count comes from the file, so the
				// multiplication must not overflow (done in 64 bits).
				const std::uint64_t needed_size = 84ull + static_cast<std::uint64_t>(nTriangles) * 50ull; // 50 bytes per triangle face (4*12+2 bytes)

				// get actual file size
				input.seekg(0, std::fstream::beg);
				const std::streamoff begin_pos = input.tellg();
				input.seekg(0, std::fstream::end);
				const std::streamoff end_pos = input.tellg();
				input.close();
				if (begin_pos < 0 || end_pos < begin_pos) {
					LOG(ERROR) << "failed determining the file size";
					return false;
				}
				const std::uint64_t file_size = static_cast<std::uint64_t>(end_pos - begin_pos);

				// if sizes match, it is indeed binary format
				if (needed_size == file_size)
					return true;

				// NOTE: many people may forget the last two bytes, so let's make it more tolerant
				if (needed_size == (file_size + 2)) {
					LOG(ERROR) << "number of triangles in STL file does not match file size. Bytes needed: " << needed_size
						<< ", available: " << file_size << ". Trying to open it as STL binary file...";
					return true;
				}

				return false;
			};


			// parse binary STL
			if (is_binary(file_name))
			{
				// re-open file in binary mode
				fclose(in);
				in = fopen(file_name.c_str(), "rb");
				if (!in) 
					return false;

				// skip dummy header
				auto n_items = fread(line, 1, 80, in);
				assert(n_items > 0);
				if (n_items != 80) {
					LOG(ERROR) << "failed reading the file header: " << file_name;
					fclose(in);
					return false;
				}

				// read number of triangles
				if (!read(in, nT)) {
					LOG(ERROR) << "failed reading the number of triangles: " << file_name;
					fclose(in);
					return false;
				}

				// read triangles
				while (nT)
				{
					// skip triangle normal
					if (fread(line, 1, 12, in) != 12) {
						LOG(ERROR) << "unexpected end of file (truncated STL): " << file_name;
						break;
					}
					// triangle's vertices
					bool facet_ok = true;
					for (i = 0; i < 3; ++i)
					{
						if (!read(in, p)) {
							LOG(ERROR) << "unexpected end of file (truncated STL): " << file_name;
							facet_ok = false;
							break;
						}

						// has vector been referenced before?
						if ((vMapIt = vMap.find(p)) == vMap.end())
						{
							// No : add vertex and remember idx/vector mapping
							v = builder.add_vertex(p);
							vertices[i] = v;
							vMap[p] = v;
						}
						else
						{
							// Yes : get index from map
							vertices[i] = vMapIt->second;
						}
					}

					if (!facet_ok)
						break;

					// Add face only if it is not degenerated
					if ((vertices[0] != vertices[1]) &&
						(vertices[0] != vertices[2]) &&
						(vertices[1] != vertices[2]))
						builder.add_face(vertices);

					// skip attribute byte count
					if (fread(line, 1, 2, in) != 2) {
						LOG(ERROR) << "unexpected end of file (truncated STL): " << file_name;
						break;
					}
					--nT;
				}
			}


			// parse ASCII STL
			else
			{
				// parse line by line
				while (!feof(in) && fgets(line, 100, in))
				{
					// skip white-space
					for (c = line; isspace(*c) && *c != '\0'; ++c) {}

					// face begins
					if ((strncmp(c, "outer", 5) == 0) ||
						(strncmp(c, "OUTER", 5) == 0))
					{
						bool facet_ok = true;
						// read three vertices
						for (i = 0; i < 3; ++i)
						{
							// read line
							if (!fgets(line, 100, in)) {
								LOG(ERROR) << "unexpected end of file (truncated STL): " << file_name;
								facet_ok = false;
								break;
							}

							// skip white-space
							for (c = line; *c != '\0' && isspace(static_cast<unsigned char>(*c)); ++c) {}

							// read x, y, z
							if (strncmp(c, "vertex", 6) != 0 ||
								sscanf(c + 6, "%f %f %f", &p[0], &p[1], &p[2]) != 3) {
								LOG_N_TIMES(3, ERROR) << "failed reading a vertex of a facet (" << line << "). " << COUNTER;
								facet_ok = false;
								break;
							}

							// has vector been referenced before?
							if ((vMapIt = vMap.find(p)) == vMap.end())
							{
								// No : add vertex and remember idx/vector mapping
								v = builder.add_vertex(p);
								vertices[i] = v;
								vMap[p] = v;
							}
							else
							{
								// Yes : get index from map
								vertices[i] = vMapIt->second;
							}
						}

						if (!facet_ok)
							break;

						// Add face only if it is not degenerated
						if ((vertices[0] != vertices[1]) &&
							(vertices[0] != vertices[2]) &&
							(vertices[1] != vertices[2]))
							builder.add_face(vertices);
					}
				}
			}

			fclose(in);

            builder.end_surface();
			return mesh->n_faces() > 0;
		}


		//-----------------------------------------------------------------------------

        // currently we save in ASCII format
		bool save_stl(const std::string& file_name, const SurfaceMesh* mesh)
		{
			if (!mesh) {
				LOG(ERROR) << "null mesh pointer";
				return false;
			}

			if (!mesh->is_triangle_mesh())
			{
                LOG(ERROR) << "write_stl: not a triangle mesh!";
				return false;
			}

			// note: the mesh is const, so missing normals are computed on the fly instead of being
			// added to (and thereby modifying) the caller's model
			auto fnormals = mesh->get_face_property<vec3>("f:normal");

			std::ofstream ofs(file_name.c_str());
            if (ofs.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

			auto points = mesh->get_vertex_property<vec3>("v:point");

			ofs << "solid stl" << std::endl;
			vec3 n;
			vec3 p;

			for (auto f : mesh->faces())
			{
				n = fnormals ? fnormals[f] : mesh->compute_face_normal(f);
				ofs << "  facet normal ";
				ofs << n[0] << " " << n[1] << " " << n[2] << std::endl;
				ofs << "    outer loop" << std::endl;
				for (auto v : mesh->vertices(f))
				{
					p = points[v];
					ofs << "      vertex ";
					ofs << p[0] << " " << p[1] << " " << p[2] << std::endl;
				}
				ofs << "    endloop" << std::endl;
				ofs << "  endfacet" << std::endl;
			}
			ofs << "endsolid" << std::endl;
			ofs.close();
			return true;
		}

	} // namespace io
    // \endcond

} // namespace easy3d

