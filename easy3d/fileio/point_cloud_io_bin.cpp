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

#include <easy3d/fileio/point_cloud_io.h>

#include <fstream>

#include <easy3d/fileio/translator.h>
#include <easy3d/core/point_cloud.h>


namespace easy3d {


	namespace io {


		// three blocks storing points, colors (optional), and normals (optional)
		bool load_bin(const std::string& file_name, PointCloud* cloud) {
			std::ifstream input(file_name.c_str(), std::fstream::binary);
			if (input.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
				return false;
			}

            int num = 0;
            if (!input.read((char*)(&num), sizeof(int))) {
                LOG(ERROR) << "failed reading the point number: " << file_name;
                return false;
            }
            if (num <= 0) {
				LOG(ERROR) << "no point exists in file: " << file_name;
				return false;
			}
            // the count comes from the file: reject it if the points block cannot possibly fit
            input.seekg(0, input.end);
            const std::streamoff file_size = input.tellg();
            input.seekg(sizeof(int), input.beg);
            const std::streamoff block_size = file_size - static_cast<std::streamoff>(sizeof(int));
            if (file_size < 0 || block_size < 0 ||
                static_cast<std::uintmax_t>(num) * sizeof(vec3) > static_cast<std::uintmax_t>(block_size)) {
                LOG(ERROR) << "the file is too short for " << num << " points: " << file_name;
                return false;
            }
            cloud->resize(num);

			// read the points block
			auto points = cloud->vertex_property<vec3>("v:point");
            if (!input.read((char*)points.data(), static_cast<long>(num * sizeof(vec3)))) {
                LOG(ERROR) << "failed reading the points: " << file_name;
                return false;
            }

            if (Translator::instance()->status() == Translator::TRANSLATE_USE_FIRST_POINT) {
                auto& positions = points.vector();

                // the first point
                const vec3 p0 = positions[0];
                const dvec3 origin(p0.data());
                Translator::instance()->set_translation(origin);

                for (auto& p : positions)
                    p -= p0;

                auto trans = cloud->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                trans[0] = origin;
                LOG(INFO) << "model translated w.r.t. the first vertex (" << origin
                          << "), stored as ModelProperty<dvec3>(\"translation\")";
            } else if (Translator::instance()->status() == Translator::TRANSLATE_USE_LAST_KNOWN_OFFSET) {
                const dvec3 &origin = Translator::instance()->translation();
                auto& pts = cloud->get_vertex_property<vec3>("v:point").vector();
                for (auto& p: pts) {
                    p.x -= static_cast<float>(origin.x);
                    p.y -= static_cast<float>(origin.y);
                    p.z -= static_cast<float>(origin.z);
                }

                auto trans = cloud->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                trans[0] = origin;
                LOG(INFO) << "model translated w.r.t. last known reference point (" << origin
                          << "), stored as ModelProperty<dvec3>(\"translation\")";
            }

            // read the colors block if it exists (the file may end after the points)
            if (input.read((char*)(&num), sizeof(int)) && num != 0) {
                // a second, independent count: reading num colors into the point-sized array
                // overflows it when it is larger
                if (num != static_cast<int>(cloud->n_vertices())) {
                    LOG(ERROR) << "the number of colors (" << num << ") does not match the number of points ("
                               << cloud->n_vertices() << "): " << file_name;
                    return false;
                }
                auto colors = cloud->add_vertex_property<vec3>("v:color");
                if (!input.read((char*)colors.data(), static_cast<long>(num * sizeof(vec3)))) {
                    LOG(ERROR) << "failed reading the colors: " << file_name;
                    return false;
                }
            }

            // read the normals block if it exists
            if (input.read((char*)(&num), sizeof(int)) && num != 0) {
                if (num != static_cast<int>(cloud->n_vertices())) {
                    LOG(ERROR) << "the number of normals (" << num << ") does not match the number of points ("
                               << cloud->n_vertices() << "): " << file_name;
                    return false;
                }
                auto normals = cloud->add_vertex_property<vec3>("v:normal");
                if (!input.read((char*)normals.data(), static_cast<long>(num * sizeof(vec3)))) {
                    LOG(ERROR) << "failed reading the normals: " << file_name;
                    return false;
                }
                // check if the normals are normalized
                const float len = length(normals[PointCloud::Vertex(0)]);
                LOG_IF(std::abs(1.0 - len) > epsilon<float>(), WARNING)
                                << "normals not normalized (length of the first normal vector is " << len << ")";
            }

			return cloud->n_vertices() > 0;
		}


		bool save_bin(const std::string& file_name, const PointCloud* cloud) {
			// open file
			std::ofstream output(file_name.c_str(), std::fstream::binary);
			if (output.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
				return false;
			}

            int num = static_cast<int>(cloud->n_vertices());

			// write the points block
			auto points = cloud->get_vertex_property<vec3>("v:point");
            output.write((char*)&num, sizeof(int));

            auto trans = cloud->get_model_property<dvec3>("translation");
            if (trans) { // has translation
                const dvec3& origin = trans[0];
                for (auto v : cloud->vertices()) {
                    const vec3& p = points[v];
                    for (unsigned short i=0; i<3; ++i) {
                        const auto value = static_cast<float>(p[i] + origin[i]);
                        output.write((char *)&value, sizeof(float));
                    }
                }
            }
            else { // no translation: write the live vertices (the arrays also hold deleted ones)
                for (auto v : cloud->vertices()) {
                    const vec3& p = points[v];
                    output.write((char *)p.data(), sizeof(vec3));
                }
            }

			auto colors = cloud->get_vertex_property<vec3>("v:color");
            if (colors) {
                output.write((char *) &num, sizeof(int));
                for (auto v : cloud->vertices())
                    output.write((char *)colors[v].data(), sizeof(vec3));
            } else {
                int num_colors = 0;
                output.write((char *) &num_colors, sizeof(int));
            }

			auto normals = cloud->get_vertex_property<vec3>("v:normal");
            if (normals) {
                output.write((char *) &num, sizeof(int));
                for (auto v : cloud->vertices())
                    output.write((char *)normals[v].data(), sizeof(vec3));
            } else {
                int num_normals = 0;
                output.write((char *) &num_normals, sizeof(int));
            }

            output.flush();
            if (output.fail()) {
                LOG(ERROR) << "failed writing the file: " << file_name;
                return false;
            }

			return true;
		}

	} // namespace io

} // namespace easy3d
