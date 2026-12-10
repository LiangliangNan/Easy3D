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

#include <algorithm>
#include <climits>  // for USHRT_MAX

#include <easy3d/fileio/translator.h>
#include <easy3d/core/point_cloud.h>
#include <3rd_party/lastools/LASlib/inc/lasreader.hpp>
#include <3rd_party/lastools/LASlib/inc/laswriter.hpp>


namespace easy3d {


    // \cond
    namespace io {


        bool load_las(const std::string &file_name, PointCloud *cloud) {
            LASreadOpener lasreadopener;
            lasreadopener.set_file_name(file_name.c_str(), true);

            LASreader *lasreader = lasreadopener.open();
            if (!lasreader || lasreader->npoints <= 0) {
                LOG(ERROR) << "could not open file: " << file_name;
                if (lasreader)
                    lasreader->close();
                delete lasreader;
                return false;
            }

            std::size_t num = lasreader->npoints;
            LOG(INFO) << "reading " << num << " points...";

            // read the first point
            if (!lasreader->read_point()) {
                LOG(ERROR) << "failed reading point";
                lasreader->close();
                delete lasreader;
                return false;
            }

            LASpoint &p0 = lasreader->point;
            // compute the actual coordinates as double floating point values
            p0.compute_coordinates();
            double x0 = p0.coordinates[0];
            double y0 = p0.coordinates[1];
            double z0 = p0.coordinates[2];

            bool translate = false;
            double origin_x(0), origin_y(0), origin_z(0);
            if (Translator::instance()->status() == Translator::DISABLED) {
                if (x0 > 1e4 || y0 > 1e4 || z0 > 1e4)
                    LOG(WARNING) << "model has large coordinates (first point: "
                                 << x0 << " " << y0 << " " << z0
                                 << ") and some decimals may be lost. Hint: transform the model w.r.t. its first point";
            }
            else if (Translator::instance()->status() == Translator::TRANSLATE_USE_FIRST_POINT) {
                Translator::instance()->set_translation(dvec3(x0, y0, z0));
                origin_x = x0;
                origin_y = y0;
                origin_z = z0;
                translate = true;
            }
            else if (Translator::instance()->status() == Translator::TRANSLATE_USE_LAST_KNOWN_OFFSET) {
                const dvec3 &origin = Translator::instance()->translation();
                origin_x = origin.x;
                origin_y = origin.y;
                origin_z = origin.z;
                translate = true;
            }

            // In LAStools, each color channel (R, G, B) is stored using 16 bits in LAS 1.2 and LAS 1.4 formats.
            // Thus, the range of RGB values is [0, 65535] (16-bit unsigned integer). However, in some visualizations,
            // these values might be normalized to 8-bit, where the range would be [0, 255].
            // This will be handled at a later stage.
            // intensity is 16-bit: 'intensity % 255' wraps (intensity 256 gives 1), so it is scaled into
            // [0, 255] instead, which keeps the grey level monotonic
            auto gray = [](const LASpoint &pt) {
                return static_cast<float>(pt.intensity) / USHRT_MAX * 255.0f;
            };

            float max_rgb = 0.0f;
            float r = p0.have_rgb ? static_cast<float>(p0.get_R()) : gray(p0);
            float g = p0.have_rgb ? static_cast<float>(p0.get_G()) : gray(p0);
            float b = p0.have_rgb ? static_cast<float>(p0.get_B()) : gray(p0);
            max_rgb = std::max(max_rgb, r);
            max_rgb = std::max(max_rgb, g);
            max_rgb = std::max(max_rgb, b);
            auto colors = cloud->add_vertex_property<vec3>("v:color");
            auto classification = cloud->add_vertex_property<int>("v:classification");
            auto v = cloud->add_vertex(vec3(float(x0 - origin_x), float(y0 - origin_y), float(z0 - origin_z)));
            colors[v] = vec3(r, g, b);
            classification[v] = p0.classification;

            // now we read the remaining points...
            while (lasreader->read_point()) {
                LASpoint &p = lasreader->point;

                // compute the actual coordinates as double floating point values
                p.compute_coordinates();
                double x = p.coordinates[0] - origin_x;
                double y = p.coordinates[1] - origin_y;
                double z = p.coordinates[2] - origin_z;
                v = cloud->add_vertex(vec3(float(x), float(y), float(z)));

                r = p.have_rgb ? static_cast<float>(p.get_R()) : gray(p);
                g = p.have_rgb ? static_cast<float>(p.get_G()) : gray(p);
                b = p.have_rgb ? static_cast<float>(p.get_B()) : gray(p);

                colors[v] = vec3(r, g, b);
                classification[v] = p.classification;

                // the divisor below must reflect the largest value in the file, not the first point
                max_rgb = std::max(max_rgb, std::max(r, std::max(g, b)));
            }

            // now bring the colors into the right range
            float range = (max_rgb < 256) ? 255.0f : USHRT_MAX;
            for (const auto& v : cloud->vertices())
                colors[v] = colors[v] / range;

            if (translate) {
                auto trans = cloud->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                // the coordinates were shifted by the origin, not by the first point
                trans[0] = dvec3(origin_x, origin_y, origin_z);

                if (Translator::instance()->status() == Translator::TRANSLATE_USE_FIRST_POINT)
                    LOG(INFO) << "model translated w.r.t. the first vertex (" << trans[0]
                              << "), stored as ModelProperty<dvec3>(\"translation\")";
                else if (Translator::instance()->status() == Translator::TRANSLATE_USE_LAST_KNOWN_OFFSET)
                    LOG(INFO) << "model translated w.r.t. last known reference point (" << trans[0]
                              << "), stored as ModelProperty<dvec3>(\"translation\")";
            }

            lasreader->close();
            delete lasreader;
            return cloud->n_vertices() > 0;
        }


        bool save_las(const std::string &file_name, const PointCloud *cloud) {
            if (!cloud) {
                LOG(ERROR) << "null input point cloud pointer";
                return false;
            }

            auto normals = cloud->get_vertex_property<vec3>("v:normal");
            if (normals)
                LOG(ERROR) << "normals discarded when saving to LAS or LAZ format (future release may support).";

            LASwriteOpener laswriteopener;
            laswriteopener.set_file_name(file_name.c_str());

            // check output
            if (!laswriteopener.active()) {
                LOG(ERROR) << "could not save file";
                return false;
            }

            auto points = cloud->get_vertex_property<vec3>("v:point");
            const Box3 &box = cloud->bounding_box();
            const vec3 center = box.center();
            auto trans = cloud->get_model_property<dvec3>("translation");
            LOG(INFO) << "saving " << cloud->n_vertices() << " points...";

            // init header
            // to set a 'accurate enough' scale factor, I follow the suggestion here:
            // saves the cloud with a very high relative accuracy (= scaling) of 10^-9 multiplied by the
            // cloud bounding-box dimension (10^-9 because the integer saved in LAS files is coded on 32
            // bits which roughly corresponds to +/-2.10^9). http://www.danielgm.net/cc/forum/viewtopic.php?t=1103
            LASheader lasheader;
            //optimal scale (for accuracy) --> 1e-9 because the maximum integer is roughly +/-2e+9
            lasheader.x_scale_factor = 1.0e-9 * std::max<double>(box.range(0), DBL_EPSILON);
            lasheader.y_scale_factor = 1.0e-9 * std::max<double>(box.range(1), DBL_EPSILON);
            lasheader.z_scale_factor = 1.0e-9 * std::max<double>(box.range(2), DBL_EPSILON);
            lasheader.x_offset = trans ? center.x + trans[0].x : center.x;    // box.x_min(); should also work
            lasheader.y_offset = trans ? center.y + trans[0].y : center.y;    // box.y_min(); should also work
            lasheader.z_offset = trans ? center.z + trans[0].z : center.z;    // box.z_min(); should also work

            LOG(INFO) << "scale factor: "
                      << lasheader.x_scale_factor << " "
                      << lasheader.y_scale_factor << " "
                      << lasheader.z_scale_factor;
            LOG(INFO) << "offset: " <<
                      lasheader.x_offset << " " <<
                      lasheader.y_offset << " " <<
                      lasheader.z_offset;

            // we need a new LAS point type for adding RGB
            PointCloud::VertexProperty<vec3> colors = cloud->get_vertex_property<vec3>("v:color");
            if (colors) {
                lasheader.point_data_format = 3;
                lasheader.point_data_record_length = 34;  // 28 + 6
            } else {
                lasheader.point_data_format = 1;
                lasheader.point_data_record_length = 28;
            }

            // init point
            LASpoint laspoint;
            laspoint.init(&lasheader, lasheader.point_data_format, lasheader.point_data_record_length, nullptr);

            // open laswriter
            LASwriter *laswriter = laswriteopener.open(&lasheader);
            if (!laswriter) {
                LOG(ERROR) << "could not save file";
                return false;
            }

            double x0(0), y0(0), z0(0);
            if (trans) {    // has translation
                x0 = trans[0].x;
                y0 = trans[0].y;
                z0 = trans[0].z;
            }

            // write points
            if (colors) {
                for (auto v : cloud->vertices()) {
                    const vec3 &p = points[v];
                    laspoint.coordinates[0] = p[0] + x0;
                    laspoint.coordinates[1] = p[1] + y0;
                    laspoint.coordinates[2] = p[2] + z0;

                    // populate the point
                    laspoint.compute_XYZ();

                    const vec3 &c = colors[v];
                    laspoint.set_R(static_cast<unsigned short>(c[0] * USHRT_MAX));
                    laspoint.set_G(static_cast<unsigned short>(c[1] * USHRT_MAX));
                    laspoint.set_B(static_cast<unsigned short>(c[2] * USHRT_MAX));

                    laspoint.set_gps_time(0.0006 * v.idx());

                    // write the point
                    laswriter->write_point(&laspoint);

                    // add it to the inventory
                    laswriter->update_inventory(&laspoint);
                }
            } else {
                // if the model doesn't have color, I store the height values as the intensity
                const float ht = box.range(2);
                const bool has_height = ht > 0.0f; // a planar cloud has no height range
                for (auto v : cloud->vertices()) {
                    const vec3 &p = points[v];
                    laspoint.coordinates[0] = p[0] + x0;
                    laspoint.coordinates[1] = p[1] + y0;
                    laspoint.coordinates[2] = p[2] + z0;

                    // populate the point
                    laspoint.compute_XYZ();
                    laspoint.set_intensity(has_height ? static_cast<unsigned short>((p[2] - box.min_coord(2)) / ht * 255) : 0);
                    laspoint.set_gps_time(0.0006 * v.idx());

                    // write the point
                    laswriter->write_point(&laspoint);

                    // add it to the inventory
                    laswriter->update_inventory(&laspoint);
                }
            }

            // update the header
            laswriter->update_header(&lasheader, TRUE);

            // close the writer
            I64 total_bytes = laswriter->close();
            LOG(INFO) << total_bytes << " bytes for " << laswriter->npoints << " points";
            const I64 num_points = laswriter->npoints; // must be read before the object is deleted
            delete laswriter;

            return num_points > 0;
        }

    }
    // \endcond
}
