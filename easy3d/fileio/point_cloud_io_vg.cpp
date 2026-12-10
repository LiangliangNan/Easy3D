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

#include <easy3d/fileio/point_cloud_io_vg.h>

#include <fstream>
#include <limits>
#include <unordered_map>

#include <easy3d/fileio/translator.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/random.h>
#include <easy3d/util/logging.h>

/*
// file format definition
num_points: num
x  y  z
...

num_colors: num		// can be 0; if not, it must equal num_points
r g b               // all values are floating point numbers in range [0,1]
...

num_normals: num	// can be 0; if not, it must equal num_points
nx  ny  nz          // all values are floating point numbers in range [0,1]

num_groups: num		// can be 0

group_type: type    // integer: PLANE = 0, SPHERE = 1, CYLINDER = 2, CONE = 3, TORUS = 4, GENERAL = 5
num_group_parameters: NUM_GROUP_PARAMETERS      // integer: the number of parameters for this group type.
group_parameters: float[NUM_GROUP_PARAMETERS]   // NUM_GROUP_PARAMETERS values in range [0,1]. Parameters of this group.
group_label: label                              // string: the label of this group.
group_color: color (r, g, b)                    // vec3: three values in range [0,1]. The color of this group.
group_num_points: num	                        // integer: can be 0. The number of points in this group.
idx ...                                         // integers: indices of the points in this group. Total number is group_num_points.

num_children: num   // can be 0

group_type: type
num_group_parameters: NUM_GROUP_PARAMETERS
group_parameters: float[NUM_GROUP_PARAMETERS]
group_label: label
group_color: color (r, g, b)
group_num_points: num
idx ...

group_type: type
num_group_parameters: NUM_GROUP_PARAMETERS
group_parameters: float[NUM_GROUP_PARAMETERS]
group_label: label
group_color: color (r, g, b)
group_num_points: num
idx ...

...

*/



namespace easy3d {

    namespace io {

        bool PointCloudIO_vg::save_vg(const std::string& file_name, const PointCloud* cloud) {
            // open file
            std::ofstream output(file_name.c_str());
            if (output.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }
            output.precision(16);

            const std::vector<vec3>& points = cloud->points();
            auto cls = cloud->get_vertex_property<vec3>("v:color");
            auto nms = cloud->get_vertex_property<vec3>("v:normal");

            std::vector<VertexGroup> groups;
            collect_groups(cloud, groups);
            // Only the live vertices are written: the property arrays also hold deleted elements, and
            // the file would then contain points that are no longer part of the cloud.
            output << "num_points: " << cloud->n_vertices() << std::endl;

            auto trans = cloud->get_model_property<dvec3>("translation");
            if (trans) { // has translation
                for (auto v : cloud->vertices()) {
                    const vec3 &p = points[v.idx()];
                    output << p.x + trans[0].x << " " << p.y + trans[0].y << " " << p.z + trans[0].z << " ";
                }
            }
            else { // no translation
                for (auto v : cloud->vertices())
                    output << points[v.idx()] << " ";
            }
            output << std::endl;

            output << "num_colors: " << (cls ? cloud->n_vertices() : 0) << std::endl;
            if (cls) {
                const std::vector<vec3>& colors = cls.vector();
                for (auto v : cloud->vertices())
                    output << colors[v.idx()] << " ";
                output << std::endl;
            }

            output << "num_normals: " << (nms ? cloud->n_vertices() : 0) << std::endl;
            if (nms) {
                const std::vector<vec3>& normals = nms.vector();
                for (auto v : cloud->vertices())
                    output << normals[v.idx()] << " ";
                output << std::endl;
            }

            output << "num_groups: " << groups.size() << std::endl;
            for (const auto& g : groups) {
                write_ascii_group(output, g);

                // children
                const std::vector<VertexGroup>& children = g.children_;
                output << "num_children: " << children.size() << std::endl;
                for (const auto& child : children)
                    write_ascii_group(output, child);
            }

            return true;
        }

        /*
        group_type: type    // integer: PLANE = 0, SPHERE = 1, CYLINDER = 2, CONE = 3, TORUS = 4, GENERAL = 5
        num_group_parameters: NUM_GROUP_PARAMETERS      // integer: the number of parameters for this group type.
        group_parameters: float[NUM_GROUP_PARAMETERS]   // NUM_GROUP_PARAMETERS values in range [0,1]. Parameters of this group.
        group_label: label                              // string: the label of this group.
        group_color: color (r, g, b)                    // vec3: three values in range [0,1]. The color of this group.
        group_num_points: num	                        // integer: can be 0. The number of points in this group.
        idx ...                                         // integers: indices of the points in this group. Total number is group_num_points.
        */
        void PointCloudIO_vg::write_ascii_group(std::ostream& output, const VertexGroup& g) {
            int type = g.primitive_type_;
            output << "group_type: " << type << std::endl;

            const std::vector<float>& para = get_group_parameters(g);
            output << "num_group_parameters: " << para.size() << std::endl;
            output << "group_parameters: ";
            for (const auto& v : para)
                output << v << " ";
            output << std::endl;

            std::string label = g.label_;
            output << "group_label: " << label << std::endl;

            const vec3& c = g.color_;
            output << "group_color: " << c << std::endl;

            std::size_t num_point = g.size();
            output << "group_num_points: " << num_point << std::endl;

            for (std::size_t i = 0; i < num_point; ++i)
                output << g[i] << " ";
            output << std::endl;
        }


        bool PointCloudIO_vg::load_vg(const std::string& file_name, PointCloud* cloud) {
            std::ifstream input(file_name.c_str());
            if (input.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            std::string dummy;
            std::size_t num;
            input >> dummy >> num;
            if (input.fail()) {
                LOG(ERROR) << "failed reading point number";
                return false;
            }
            if (num == 0 || num > std::numeric_limits<unsigned int>::max()) { // the count is unsigned
                LOG(ERROR) << "invalid point number (must be positive and fit in an unsigned int): " << num;
                return false;
            }

            cloud->resize(static_cast<unsigned int>(num));
            std::vector<vec3>& points = cloud->points();

            if (Translator::instance()->status() == Translator::DISABLED) {
                for (std::size_t i = 0; i < num; ++i) {
                    input >> points[i];
                    if (input.fail()) {
                        LOG(ERROR) << "failed reading the " << i << "_th point";
                        return false;
                    }
                }
            }
            else if (Translator::instance()->status() == Translator::TRANSLATE_USE_FIRST_POINT) {
                // the first point
                double x0, y0, z0;
                input >> x0 >> y0 >> z0;
                // the translation must not be taken from a failed read: it is global state
                if (input.fail()) {
                    LOG(ERROR) << "failed reading the first point: " << file_name;
                    return false;
                }
                points[0] = vec3(0, 0, 0);

                const dvec3 origin(x0, y0, z0);
                Translator::instance()->set_translation(origin);

                double x, y, z;
                for (std::size_t i = 1; i < num; ++i) {
                    input >> x >> y >> z;
                    points[i] = vec3(static_cast<float>(x - x0), static_cast<float>(y - y0), static_cast<float>(z - z0));
                    if (input.fail()) {
                        LOG(ERROR) << "failed reading the " << i << "_th point";
                        return false;
                    }
                }
                auto trans = cloud->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                trans[0] = origin;
                LOG(INFO) << "model translated w.r.t. the first vertex (" << origin
                          << "), stored as ModelProperty<dvec3>(\"translation\")";

            } else if (Translator::instance()->status() == Translator::TRANSLATE_USE_LAST_KNOWN_OFFSET) {
                const dvec3 &origin = Translator::instance()->translation();
                double x, y, z;
                for (std::size_t i = 0; i < num; ++i) {
                    input >> x >> y >> z;
                    points[i] = vec3(static_cast<float>(x - origin.x), static_cast<float>(y - origin.y), static_cast<float>(z - origin.z));
                    if (input.fail()) {
                        LOG(ERROR) << "failed reading the " << i << "_th point";
                        return false;
                    }
                }
                auto trans = cloud->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                trans[0] = origin;
                LOG(INFO) << "model translated w.r.t. last known reference point (" << origin
                          << "), stored as ModelProperty<dvec3>(\"translation\")";
            }

            input >> dummy >> num;
            if (input.fail()) {
                LOG(ERROR) << "failed reading color number";
                return false;
            }
            // the number of colors can be 0, otherwise it must be that of the points: any other value
            // leaves the block's data in the stream and every following block is then misparsed
            if (num != 0 && num != points.size()) {
                LOG(ERROR) << "the number of colors (" << num << ") does not match the number of points ("
                           << points.size() << "): " << file_name;
                return false;
            }
            if (num != 0) {
                auto cls = cloud->add_vertex_property<vec3>("v:color");
                std::vector<vec3>& colors = cls.vector();
                for (std::size_t i = 0; i < num; ++i) {
                    input >> colors[i];
                    if (input.fail()) {
                        LOG(ERROR) << "failed reading the color of the " << i << "_th point";
                        return false;
                    }
                    // in case the color values are in [0, 255], converting to [0, 1]
                    if (colors[i].x > 1.0f || colors[i].y > 1.0f || colors[i].z > 1.0f)
                        colors[i] /= 255.0f;
                }
            }

            input >> dummy >> num;
            if (input.fail()) {
                LOG(ERROR) << "failed reading normal number";
                return false;
            }
            if (num != 0 && num != points.size()) {
                LOG(ERROR) << "the number of normals (" << num << ") does not match the number of points ("
                           << points.size() << "): " << file_name;
                return false;
            }
            if (num != 0) {
                auto nms = cloud->add_vertex_property<vec3>("v:normal");
                std::vector<vec3>& normals = nms.vector();
                for (std::size_t i = 0; i < num; ++i) {
                    input >> normals[i];
                    if (input.fail()) {
                        LOG(ERROR) << "failed reading the normal of the " << i << "_th point";
                        return false;
                    }
                }
                // check if the normals are normalized
                const float len = length(normals[0]);
                LOG_IF(std::abs(1.0 - len) > epsilon<float>(), WARNING)
                                << "normals not normalized (length of the first normal vector is " << len << ")";
            }

            //////////////////////////////////////////////////////////////////////////

            std::size_t num_groups = 0;
            input >> dummy >> num_groups;
            if (input.fail()) {
                LOG(ERROR) << "failed reading vertex group number";
                return false;
            }

            for (std::size_t i = 0; i<num_groups; ++i) {
                VertexGroup g;
                if (!read_ascii_group(input, g, cloud->n_vertices()))
                    return false;
                g.primitive_index_ = static_cast<int>(i);

                if (!g.empty()) {
                    auto prim_type = cloud->vertex_property<int>("v:primitive_type", VertexGroup::UNKNOWN);
                    auto prim_index = cloud->vertex_property<int>("v:primitive_index", -1);
                    for (auto v : g) {
                        // the indices come from the file: an invalid one would index outside the
                        // point properties (a negative value as a huge size_t)
                        if (v < 0 || v >= static_cast<int>(cloud->n_vertices())) {
                            LOG_N_TIMES(3, WARNING) << "invalid point index " << v << " in a vertex group. " << COUNTER;
                            continue;
                        }
                        prim_type[PointCloud::Vertex(v)] = g.primitive_type_;
                        prim_index[PointCloud::Vertex(v)] = g.primitive_index_;
                    }
                }

                std::size_t num_children = 0;
                input >> dummy >> num_children;
                if (input.fail()) {
                    LOG(ERROR) << "failed reading children number";
                    return false;
                }
                for (std::size_t j = 0; j<num_children; ++j) {
                    VertexGroup child;
                    if (!read_ascii_group(input, child, cloud->n_vertices()))
                        return false;
                    if (!child.empty()) {
                        g.children_.push_back(child);
                    }
                }
            }

            return true;
        }


        bool PointCloudIO_vg::read_ascii_group(std::istream& input, VertexGroup& group, std::size_t num_vertices) {
            group.clear();

            std::string dummy;
            int type;
            input >> dummy >> type;
            if (input.fail()) {
                LOG_N_TIMES(3, ERROR) << "failed reading vertex group type. " << COUNTER;
                return false;
            }

            // the count comes from the file: extracting a negative value into a size_t wraps around, so
            // it would allocate (almost) SIZE_MAX floats
            long num_long = 0;
            input >> dummy >> num_long;
            if (input.fail() || num_long < 0 || num_long > 64) {
                LOG_N_TIMES(3, ERROR) << "invalid number of vertex group parameters. " << COUNTER;
                return false;
            }
            const std::size_t num = static_cast<std::size_t>(num_long);
            if (num != static_cast<std::size_t>(num_group_parameters(type))) { // the parameters must match
                LOG_N_TIMES(3, ERROR) << "the number of vertex group parameters does not match its type. " << COUNTER;
                return false;
            }
            std::vector<float> para(num);
            input >> dummy;
            float v;
            for (std::size_t i = 0; i < num; ++i) {
                input >> v;
                if (input.fail()) {
                    LOG_N_TIMES(3, ERROR) << "failed reading vertex group parameters. " << COUNTER;
                } else
                    para[i] = v;
            }

            std::string label;
            input >> dummy >> label;
            if (input.fail()) {
                LOG_N_TIMES(3, ERROR) << "failed reading vertex group label. " << COUNTER;
            }

            vec3 color;
            input >> dummy >> color;
            // in case the color values are in [0, 255], converting to [0, 1]
            if (color.x > 1.0f || color.y > 1.0f || color.z > 1.0f)
                color /= 255.0f;

            long num_points = 0;
            input >> dummy >> num_points;
            if (input.fail() || num_points < 0 || static_cast<std::size_t>(num_points) > num_vertices) {
                LOG_N_TIMES(3, ERROR) << "invalid number of points in a vertex group. " << COUNTER;
                return false;
            }

            group.primitive_type_ = type;
            assign_group_parameters(group, para);

            const std::size_t count = static_cast<std::size_t>(num_points);
            group.resize(count);
            for (std::size_t i = 0; i < count; ++i) {
                input >> group[i];
                if (input.fail()) {
                    LOG_N_TIMES(3, ERROR) << "failed reading the points in a vertex group. " << COUNTER;
                    return false;
                }
            }

            group.label_ = label;
            group.color_ = color;
            return true;
        }


        bool PointCloudIO_vg::load_bvg(const std::string& file_name, PointCloud* cloud) {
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
                LOG(ERROR) << "no point exists in file'" << file_name << "'";
                return false;
            }

            // the count comes from the file: reject it if the points block cannot possibly fit
            input.seekg(0, input.end);
            const std::streamoff file_size = input.tellg();
            input.seekg(static_cast<std::streamoff>(sizeof(int)), input.beg);
            if (file_size < static_cast<std::streamoff>(sizeof(int)) ||
                static_cast<std::uintmax_t>(num) * sizeof(vec3) >
                    static_cast<std::uintmax_t>(file_size - static_cast<std::streamoff>(sizeof(int)))) {
                LOG(ERROR) << "the file is too short for " << num << " points: " << file_name;
                return false;
            }
            cloud->resize(num);

            // read the points block
            auto points = cloud->get_vertex_property<vec3>("v:point");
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
            }

            //////////////////////////////////////////////////////////////////////////

            int num_groups = 0;
            if (!input.read((char*)&num_groups, sizeof(int)) || num_groups < 0) {
                LOG(ERROR) << "failed reading the vertex group number: " << file_name;
                return false;
            }
            for (int i = 0; i<num_groups; ++i) {
                VertexGroup g;
                if (!read_binary_group(input, g, cloud->n_vertices()))
                    return false;
                g.primitive_index_ = i;

                if (!g.empty()) {
                    auto prim_type = cloud->vertex_property<int>("v:primitive_type", VertexGroup::UNKNOWN);
                    auto prim_index = cloud->vertex_property<int>("v:primitive_index", -1);
                    for (auto v : g) {
                        // the indices come from the file: an invalid one would index outside the
                        // point properties (a negative value as a huge size_t)
                        if (v < 0 || v >= static_cast<int>(cloud->n_vertices())) {
                            LOG_N_TIMES(3, WARNING) << "invalid point index " << v << " in a vertex group. " << COUNTER;
                            continue;
                        }
                        prim_type[PointCloud::Vertex(v)] = g.primitive_type_;
                        prim_index[PointCloud::Vertex(v)] = g.primitive_index_;
                    }
                }

                int num_children = 0;
                if (!input.read((char*)&num_children, sizeof(int)) || num_children < 0) {
                    LOG(ERROR) << "failed reading the children number: " << file_name;
                    return false;
                }
                for (int j = 0; j<num_children; ++j) {
                    VertexGroup child;
                    if (!read_binary_group(input, child, cloud->n_vertices()))
                        return false;
                    if (!child.empty()) {
                        g.children_.push_back(child);
                    }
                }
            }

            return true;
        }


        bool PointCloudIO_vg::save_bvg(const std::string& file_name, const PointCloud* cloud) {
            // open file
            std::ofstream output(file_name.c_str(), std::fstream::binary);
            if (output.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            const std::vector<vec3>& points = cloud->points();
            auto cls = cloud->get_vertex_property<vec3>("v:color");
            auto nms = cloud->get_vertex_property<vec3>("v:normal");

            // write the points block. The counts are stored as int, and the blocks below are written
            // through the live vertices (the property arrays also hold deleted elements).
            if (points.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
                LOG(ERROR) << "too many points to store in a binary file: " << points.size();
                return false;
            }
            const int num = static_cast<int>(points.size());
            output.write((char*)&num, sizeof(int));

            auto trans = cloud->get_model_property<dvec3>("translation");
            if (trans) { // has translation
                const dvec3& origin = trans[0];
                for (auto v : cloud->vertices()) {
                    const vec3& p = points[v.idx()];
                    for (unsigned short i=0; i<3; ++i) {
                        auto value = static_cast<float>(p[i] + origin[i]);
                        output.write((char *)&value, sizeof(float));
                    }
                }
            }
            else {
                for (auto v : cloud->vertices())
                    output.write((char *)points[v.idx()].data(), sizeof(vec3));
            }

            if (cls) {
                const std::vector<vec3>& colors = cls.vector();
                output.write((char*)&num, sizeof(int));
                for (auto v : cloud->vertices())
                    output.write((char *)colors[v.idx()].data(), sizeof(vec3));
            }
            else {
                int dummy = 0;
                output.write((char*)&dummy, sizeof(int));
            }

            if (nms) {
                const std::vector<vec3>& normals = nms.vector();
                output.write((char*)&num, sizeof(int));
                for (auto v : cloud->vertices())
                    output.write((char *)normals[v.idx()].data(), sizeof(vec3));
            }
            else {
                int dummy = 0;
                output.write((char*)&dummy, sizeof(int));
            }

            //////////////////////////////////////////////////////////////////////////

            std::vector<VertexGroup> groups;
            collect_groups(cloud, groups);
            const int num_groups = static_cast<int>(groups.size());
            output.write((char*)&num_groups, sizeof(int));

            for (int i = 0; i < num_groups; ++i) {
                const VertexGroup& g = groups[static_cast<std::size_t>(i)];
                write_binary_group(output, g);

                // children
                const std::vector<VertexGroup>& children = g.children_;
                const int chld_num = static_cast<int>(children.size());
                output.write((char*)&chld_num, sizeof(int));
                for (int j = 0; j < chld_num; ++j)
                    write_binary_group(output, children[static_cast<std::size_t>(j)]);
            }

            output.flush();
            if (output.fail()) {
                LOG(ERROR) << "failed writing the file: " << file_name;
                return false;
            }
            return true;
        }


        // for binary file format, no string stuff except labels. we add size info before each label
        bool PointCloudIO_vg::read_binary_group(std::istream& input, VertexGroup& group, std::size_t num_vertices) {
            group.clear();

            int type = VertexGroup::UNKNOWN;
            if (!input.read((char*)&type, sizeof(int))) {
                LOG_N_TIMES(3, ERROR) << "failed reading vertex group type. " << COUNTER;
                return false;
            }

            // every count below comes from the file and is used to allocate memory: a negative value
            // would become a huge size_t
            int num = 0;
            if (!input.read((char*)&num, sizeof(int)) || num < 0 || num > 64) {
                LOG_N_TIMES(3, ERROR) << "invalid number of vertex group parameters. " << COUNTER;
                return false;
            }
            if (num != num_group_parameters(type)) { // the parameters must match the group type
                LOG_N_TIMES(3, ERROR) << "the number of vertex group parameters does not match its type. " << COUNTER;
                return false;
            }

            std::vector<float> para(static_cast<std::size_t>(num));
            if (!para.empty() && !input.read((char*)para.data(), static_cast<long>(num * sizeof(float)))) {
                LOG_N_TIMES(3, ERROR) << "failed reading vertex group parameters. " << COUNTER;
                return false;
            }

            group.primitive_type_ = type;
            assign_group_parameters(group, para);

            //////////////////////////////////////////////////////////////////////////
            int label_size = 0;
            if (!input.read((char*)&label_size, sizeof(int)) || label_size < 0 || label_size > (1 << 20)) {
                LOG_N_TIMES(3, ERROR) << "invalid vertex group label size. " << COUNTER;
                return false;
            }
            std::vector<char> label(static_cast<std::size_t>(label_size));
            if (!label.empty() && !input.read(label.data(), static_cast<std::streamsize>(label_size))) {
                LOG_N_TIMES(3, ERROR) << "failed reading vertex group label. " << COUNTER;
                return false;
            }
            group.label_ = std::string(label.begin(), label.end());
            //////////////////////////////////////////////////////////////////////////

            vec3 color;
            if (!input.read((char*)color.data(), 3 * sizeof(float))) {
                LOG_N_TIMES(3, ERROR) << "failed reading vertex group color. " << COUNTER;
                return false;
            }
            group.color_ = color;

            int num_points = 0;
            if (!input.read((char*)&num_points, sizeof(int)) || num_points < 0 ||
                static_cast<std::size_t>(num_points) > num_vertices) {
                LOG_N_TIMES(3, ERROR) << "invalid number of points in a vertex group. " << COUNTER;
                return false;
            }
            group.resize(static_cast<std::size_t>(num_points));
            if (num_points > 0 && !input.read((char*)group.data(), static_cast<long>(num_points * sizeof(int)))) {
                LOG_N_TIMES(3, ERROR) << "failed reading the points in a vertex group. " << COUNTER;
                return false;
            }
            return true;
        }


        // for binary file format, no string stuff except labels. we add size info before each label
        void PointCloudIO_vg::write_binary_group(std::ostream& output, const VertexGroup& g) {
            int type = g.primitive_type_;
            output.write((char*)&type, sizeof(int));

            int num = num_group_parameters(type);
            output.write((char*)&num, sizeof(int));

            const std::vector<float>& para = get_group_parameters(g);
            output.write((char*)para.data(), static_cast<long>(sizeof(float) * num));

            //////////////////////////////////////////////////////////////////////////
            std::string label = g.label_;
            int label_size = static_cast<int>(label.size());
            output.write((char*)&label_size, sizeof(int));
            output.write(label.data(), label_size);
            //////////////////////////////////////////////////////////////////////////

            const vec3& c = g.color_;
            output.write((char*)c.data(), sizeof(float) * 3);

            const int num_point = static_cast<int>(g.size());
            output.write((char*)&num_point, sizeof(int));
            output.write((char*)g.data(), static_cast<long>(num_point * sizeof(int)));
        }


		int PointCloudIO_vg::num_group_parameters(int type) {
            switch (type)
            {
            case VertexGroup::PLANE:
                return 4;
            case VertexGroup::CYLINDER:
                LOG(WARNING) << "not implemented for CYLINDER";
                return 0;
            case VertexGroup::SPHERE:
                LOG(WARNING)  << "not implemented for SPHERE";
                return 0;
            case VertexGroup::CONE:
                LOG(WARNING)  << "not implemented for CONE";
                return 0;
            case VertexGroup::TORUS:
                LOG(WARNING)  << "not implemented for TORUS";
                return 0;
            case VertexGroup::GENERAL:
                LOG(WARNING)  << "not implemented for GENERAL";
                return 0;
            default:
                LOG(ERROR)  << "should not reach hear: unknown primitive type";
                return 0;
            }
        }


        std::vector<float> PointCloudIO_vg::get_group_parameters(const VertexGroup& group) {
            int num = num_group_parameters(group.primitive_type_);
            std::vector<float> para(num);

            switch (group.primitive_type_)
            {
            case VertexGroup::PLANE: {
//                VertexGroupPlane* g = dynamic_cast<VertexGroupPlane*>(group);
//                para[0] = static_cast<float>(g->plane().a());
//                para[1] = static_cast<float>(g->plane().b());
//                para[2] = static_cast<float>(g->plane().c());
//                para[3] = static_cast<float>(g->plane().d());
                return para;
            }
            case VertexGroup::CYLINDER:
                LOG(WARNING) << "not implemented for CYLINDER";
                return para;
            case VertexGroup::SPHERE:
                LOG(WARNING)  << "not implemented for SPHERE";
                return para;
            case VertexGroup::CONE:
                LOG(WARNING)  << "not implemented for CONE";
                return para;
            case VertexGroup::TORUS:
                LOG(WARNING)  << "not implemented for TORUS";
                return para;
            case VertexGroup::GENERAL:
                LOG(WARNING)  << "not implemented for GENERAL";
                return para;
            }

            return para;
        }


        void PointCloudIO_vg::assign_group_parameters(VertexGroup& group, std::vector<float>& para) {
            int num = num_group_parameters(group.primitive_type_);
            assert(para.size() == num);

            switch (group.primitive_type_)
            {
            case VertexGroup::PLANE: {
//                VertexGroupPlane* g = dynamic_cast<VertexGroupPlane*>(group);
//                g->set_plane(Plane3(para[0], para[1], para[2], para[3]));
                return;
            }
            case VertexGroup::CYLINDER:
                LOG(WARNING) << "not implemented for CYLINDER";
                return;
            case VertexGroup::SPHERE:
                LOG(WARNING)  << "not implemented for SPHERE";
                return;
            case VertexGroup::CONE:
                LOG(WARNING)  << "not implemented for CONE";
                return;
            case VertexGroup::TORUS:
                LOG(WARNING)  << "not implemented for TORUS";
                return;
            case VertexGroup::GENERAL:
                LOG(WARNING)  << "not implemented for GENERAL";
                return;
            }
        }


        void PointCloudIO_vg::collect_groups(const PointCloud* cloud, std::vector<VertexGroup>& groups) {
            auto primitive_type = cloud->get_vertex_property<int>("v:primitive_type");
            auto primitive_index = cloud->get_vertex_property<int>("v:primitive_index");

            // get_vertex_property() returns an invalid property if it does not exist, and indexing an
            // invalid property dereferences a null pointer: a cloud without segmentation has no groups
            if (!primitive_type || !primitive_index) {
                groups.clear();
                return;
            }

            // each type has a number of groups; primitive type may not be continuous, e.g., 1, 2, 5, 6
            std::unordered_map<int, std::unordered_map<int, VertexGroup> > temp_groups;    // groups[primitive type][primitive index]
            for (auto v : cloud->vertices()) {
                int type = primitive_type[v];
                int index = primitive_index[v];
                if (index >= 0)
                    temp_groups[type][index].push_back(v.idx());
            }

            groups.clear();

            int index = 0;
            for (const auto& type_groups : temp_groups) {
                const int type = type_groups.first;
                for (const auto& index_group : type_groups.second) {
                    groups.push_back(index_group.second);
                    VertexGroup& g = groups.back();
                    g.primitive_type_ = type;
                    g.primitive_index_ = index;
                    ++index;
                }
            }

            // assign each vertex group a distinct color
            for (std::size_t i = 0; i<groups.size(); ++i) {
                VertexGroup& g = groups[i];
                g.color_ = color_from_index(i);
                g.label_ = "group_" + std::to_string(i);
             }

            // sort the vertex groups according to the number of points (not necessary but useful)
            struct VertexGroupCmpDecreasing {
                bool operator()(const VertexGroup& g0, const VertexGroup& g1) const {
                    return g0.size() > g1.size();
                }
            };
            std::sort(groups.begin(), groups.end(), VertexGroupCmpDecreasing());
        }

    } // namespace io

} // namespace easy3d
