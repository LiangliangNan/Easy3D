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

#include "splat_model.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <easy3d/core/point_cloud.h>
#include <easy3d/fileio/point_cloud_io.h>
#include <easy3d/util/string.h>

namespace {

bool finite_matrix(const easy3d::mat3 &matrix) {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            if (easy3d::is_nan(matrix(r, c)))
                return false;
        }
    }
    return true;
}

int degree_from_rest_count(int rest_count) {
    if (rest_count == 0)
        return 0;
    if (rest_count == 9)
        return 1;
    if (rest_count == 24)
        return 2;
    if (rest_count == 45)
        return 3;
    return -1;
}

int coefficients_per_channel(int degree) {
    switch (degree) {
        case 0: return 0;
        case 1: return 3;
        case 2: return 8;
        case 3: return 15;
        default: return 0;
    }
}

struct ShLayout {
    int rest_count = 0;
    int degree = 0;
};

// Accept only f_rest_0 .. f_rest_N-1 with N in {0, 9, 24, 45}. A partial,
// non-contiguous, duplicated, or malformed group is an error, not a lower degree.
bool analyze_sh_properties(const std::vector<std::string> &names, ShLayout &layout,
                           std::string &error) {
    std::vector<int> indices;
    for (const std::string &name : names) {
        if (!easy3d::string::starts_with(name, "f_rest_"))
            continue;
        const std::string suffix = name.substr(7);
        errno = 0;
        char *end = nullptr;
        const long index = std::strtol(suffix.c_str(), &end, 10);
        // to_string rejects leading zeros, signs, and spaces as malformed names.
        if (suffix.empty() || errno != 0 || *end != '\0' || index < 0 || index > 1000000 ||
            std::to_string(index) != suffix) {
            error = "malformed spherical harmonic property name: " + name;
            return false;
        }
        indices.push_back(static_cast<int>(index));
    }
    if (indices.empty()) {
        layout = ShLayout();
        return true;
    }
    std::sort(indices.begin(), indices.end());
    for (std::size_t i = 1; i < indices.size(); ++i) {
        if (indices[i] == indices[i - 1]) {
            error = "duplicate spherical harmonic property f_rest_" +
                    std::to_string(indices[i]);
            return false;
        }
    }
    const int rest_count = indices.back() + 1;
    for (int i = 0; i < rest_count; ++i) {
        if (i >= static_cast<int>(indices.size()) || indices[static_cast<std::size_t>(i)] != i) {
            error = "missing spherical harmonic property f_rest_" + std::to_string(i);
            return false;
        }
    }
    const int degree = degree_from_rest_count(rest_count);
    if (degree < 0) {
        error = "unsupported number of spherical harmonic coefficients: " +
                std::to_string(rest_count) +
                " (expected 0, 9, 24, or 45 for SH degree 0-3)";
        return false;
    }
    layout.rest_count = rest_count;
    layout.degree = degree;
    return true;
}

bool append_splat(splat_math::SplatData &out, int rest_count,
                  const easy3d::vec3 &position,
                  const float dc[3], const float scales[3], const float rotation[4],
                  float opacity_value, bool opacity_is_linear, const float *rest) {
    for (int i = 0; i < 3; ++i) {
        if (easy3d::is_nan(position[i]) || easy3d::is_nan(dc[i]) ||
            easy3d::is_nan(scales[i]))
            return false;
    }
    for (int i = 0; i < 4; ++i) {
        if (easy3d::is_nan(rotation[i]))
            return false;
    }
    if (easy3d::is_nan(opacity_value))
        return false;
    for (int k = 0; k < rest_count; ++k) {
        if (easy3d::is_nan(rest[k]))
            return false;
    }

    // Extreme finite log-scales can overflow exp() or the covariance products.
    constexpr float kLogScaleMin = -30.0f;
    constexpr float kLogScaleMax = 20.0f;
    const float sx = std::exp(easy3d::clamp(scales[0], kLogScaleMin, kLogScaleMax));
    const float sy = std::exp(easy3d::clamp(scales[1], kLogScaleMin, kLogScaleMax));
    const float sz = std::exp(easy3d::clamp(scales[2], kLogScaleMin, kLogScaleMax));
    if (!(sx > 0.0f) || !(sy > 0.0f) || !(sz > 0.0f) ||
        easy3d::is_nan(sx) || easy3d::is_nan(sy) || easy3d::is_nan(sz))
        return false;

    // PLY stores the quaternion as (w, x, y, z); Easy3D expects (x, y, z, w).
    easy3d::quat orientation(rotation[1], rotation[2], rotation[3], rotation[0]);
    const float qlen = orientation.length();
    if (qlen < 1e-8f || easy3d::is_nan(qlen))
        orientation = easy3d::quat();
    else
        orientation.normalize();

    const easy3d::mat3 rot = easy3d::mat3::rotation(orientation);
    const easy3d::mat3 scale_sq(
            sx * sx, 0.0f, 0.0f,
            0.0f, sy * sy, 0.0f,
            0.0f, 0.0f, sz * sz);
    const easy3d::mat3 covariance = rot * scale_sq * easy3d::transpose(rot);
    if (!finite_matrix(covariance) ||
        covariance(0, 0) < 0.0f || covariance(1, 1) < 0.0f || covariance(2, 2) < 0.0f)
        return false;

    splat_math::SymmetricCovariance packed;
    packed.xx = covariance(0, 0);
    packed.xy = covariance(0, 1);
    packed.xz = covariance(0, 2);
    packed.yy = covariance(1, 1);
    packed.yz = covariance(1, 2);
    packed.zz = covariance(2, 2);

    out.positions.push_back(position);
    out.covariances.push_back(packed);
    const float opacity = opacity_is_linear
            ? std::max(0.0f, opacity_value)
            : splat_math::sigmoid(opacity_value);
    out.opacities.push_back(std::min(0.99f, opacity));
    const std::size_t offset = out.sh.size();
    const int stride = out.sh_floats_per_splat();
    out.sh.resize(offset + static_cast<std::size_t>(stride));
    out.sh[offset + 0] = dc[0];
    out.sh[offset + 1] = dc[1];
    out.sh[offset + 2] = dc[2];
    for (int k = 0; k < rest_count; ++k)
        out.sh[offset + 3 + k] = rest[k];
    return true;
}

std::string trim_line(std::string line) {
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    return line;
}

std::string trim_spaces(const std::string &line) {
    const std::size_t first = line.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    const std::size_t last = line.find_last_not_of(" \t");
    return line.substr(first, last - first + 1);
}

// Read training-mode comments from the PLY header. Mip/anti-aliased scenes need
// the smaller screen-space filter and the opacity compensation at render time.
bool detect_ply_antialiased(const std::string &file_name, bool &antialiased) {
    antialiased = false;
    std::ifstream input(file_name, std::ios::binary);
    if (!input)
        return false;
    std::string line;
    if (!std::getline(input, line) || trim_line(line) != "ply")
        return false;
    int scanned = 0;
    while (std::getline(input, line) && scanned++ < 4096) {
        line = trim_line(line);
        if (line == "end_header")
            return true;
        if (line.rfind("comment", 0) != 0)
            continue;
        const std::string comment = trim_spaces(line.substr(7));
        if (comment == "SplatRenderMode: mip" || comment == "antialiased 1" ||
            comment == "postshot.anti_aliasing=1")
            antialiased = true;
        else if (comment == "SplatRenderMode: default" || comment == "SplatRenderMode: 2dgs" ||
                 comment == "antialiased 0" || comment == "postshot.anti_aliasing=0")
            antialiased = false;
    }
    return false;
}

struct FastPlyLayout {
    std::size_t count = 0;
    std::size_t property_count = 0;
    int x = -1, y = -1, z = -1;
    int dc[3] = {-1, -1, -1};
    int opacity = -1;
    bool opacity_is_linear = false;
    int scale[3] = {-1, -1, -1};
    int rot[4] = {-1, -1, -1, -1};
    std::vector<int> rest_indices;
    int rest_count = 0;
    int degree = 0;
    std::streamoff data_offset = 0;
    std::streamoff file_size = 0;
};

bool parse_fast_ply_header(const std::string &file_name, FastPlyLayout &layout,
                           std::string &error, bool &fatal) {
    fatal = false;
    std::ifstream input(file_name, std::ios::binary);
    if (!input)
        return false;
    std::string line;
    if (!std::getline(input, line))
        return false;
    if (trim_line(line) != "ply")
        return false;

    bool format_ok = false;
    bool vertex_element = false;
    bool ended = false;
    std::vector<std::string> property_names;
    while (std::getline(input, line)) {
        line = trim_line(line);
        if (line.empty())
            continue;
        if (line == "end_header") {
            ended = true;
            break;
        }
        std::istringstream stream(line);
        std::string keyword;
        stream >> keyword;
        if (keyword == "comment" || keyword == "obj_info")
            continue;
        if (keyword == "format") {
            std::string format, version;
            if (!(stream >> format >> version) || format != "binary_little_endian" || version != "1.0")
                return false;
            format_ok = true;
        } else if (keyword == "element") {
            std::string name;
            long long count = 0;
            if (!(stream >> name >> count) || count < 0)
                return false;
            if (name != "vertex" || vertex_element)
                return false;
            vertex_element = true;
            layout.count = static_cast<std::size_t>(count);
        } else if (keyword == "property") {
            if (!vertex_element)
                return false;
            std::string type, name;
            if (!(stream >> type >> name) || type != "float" || name.empty())
                return false;
            property_names.push_back(name);
        } else {
            return false;
        }
    }
    if (!format_ok || !vertex_element || !ended || property_names.empty())
        return false;

    layout.property_count = property_names.size();
    auto find_property = [&](const std::string &name) -> int {
        for (std::size_t i = 0; i < property_names.size(); ++i) {
            if (property_names[i] == name)
                return static_cast<int>(i);
        }
        return -1;
    };
    layout.x = find_property("x");
    layout.y = find_property("y");
    layout.z = find_property("z");
    layout.dc[0] = find_property("f_dc_0");
    layout.dc[1] = find_property("f_dc_1");
    layout.dc[2] = find_property("f_dc_2");
    // Some exporters (for example SuperSplat decimation output) write true
    // linear opacity that can exceed 1. When present it replaces the logit.
    layout.opacity = find_property("opacity_linear");
    if (layout.opacity >= 0)
        layout.opacity_is_linear = true;
    else
        layout.opacity = find_property("opacity");
    layout.scale[0] = find_property("scale_0");
    layout.scale[1] = find_property("scale_1");
    layout.scale[2] = find_property("scale_2");
    layout.rot[0] = find_property("rot_0");
    layout.rot[1] = find_property("rot_1");
    layout.rot[2] = find_property("rot_2");
    layout.rot[3] = find_property("rot_3");
    if (layout.x < 0 || layout.y < 0 || layout.z < 0 ||
        layout.dc[0] < 0 || layout.dc[1] < 0 || layout.dc[2] < 0 ||
        layout.opacity < 0 ||
        layout.scale[0] < 0 || layout.scale[1] < 0 || layout.scale[2] < 0 ||
        layout.rot[0] < 0 || layout.rot[1] < 0 || layout.rot[2] < 0 || layout.rot[3] < 0)
        return false;

    ShLayout sh_layout;
    if (!analyze_sh_properties(property_names, sh_layout, error)) {
        fatal = true;
        return false;
    }
    layout.degree = sh_layout.degree;
    layout.rest_count = sh_layout.rest_count;
    layout.rest_indices.resize(static_cast<std::size_t>(layout.rest_count));
    for (int i = 0; i < layout.rest_count; ++i)
        layout.rest_indices[static_cast<std::size_t>(i)] =
                find_property("f_rest_" + std::to_string(i));

    const std::streamoff data_offset = input.tellg();
    if (data_offset < 0)
        return false;
    input.seekg(0, std::ios::end);
    const std::streamoff file_size = input.tellg();
    if (file_size < data_offset)
        return false;
    const unsigned long long row_bytes = static_cast<unsigned long long>(layout.property_count) * sizeof(float);
    const unsigned long long data_bytes =
            static_cast<unsigned long long>(layout.count) * row_bytes;
    if (static_cast<unsigned long long>(file_size - data_offset) != data_bytes)
        return false;
    layout.data_offset = data_offset;
    layout.file_size = file_size;
    return true;
}

enum class FastResult { unsupported, success, failure };

FastResult load_fast_ply(const std::string &file_name, const SplatModel::LoadOptions &options,
                         splat_math::SplatData &loaded, int &degree,
                         std::size_t &skipped, std::string &error) {
    FastPlyLayout layout;
    bool fatal = false;
    if (!parse_fast_ply_header(file_name, layout, error, fatal)) {
        if (fatal)
            return FastResult::failure;
        return FastResult::unsupported;
    }
    if (layout.count == 0) {
        error = "PLY file has no vertices: " + file_name;
        return FastResult::failure;
    }

    const std::size_t estimated = SplatModel::estimated_memory_bytes(layout.count, layout.degree);
    if (options.memory_budget_bytes > 0 && estimated > options.memory_budget_bytes) {
        error = "PLY splat memory (" + std::to_string(estimated) +
                " bytes) exceeds memory budget (" +
                std::to_string(options.memory_budget_bytes) + " bytes)";
        return FastResult::failure;
    }

    degree = layout.degree;
    loaded.clear();
    loaded.sh_coefficients_per_channel = coefficients_per_channel(degree);
    loaded.positions.reserve(layout.count);
    loaded.covariances.reserve(layout.count);
    loaded.opacities.reserve(layout.count);
    loaded.sh.reserve(layout.count * static_cast<std::size_t>(loaded.sh_floats_per_splat()));
    skipped = 0;

    std::ifstream input(file_name, std::ios::binary);
    if (!input) {
        error = "cannot read PLY file: " + file_name;
        return FastResult::failure;
    }
    input.seekg(layout.data_offset);

    const auto report = [&](std::size_t done) -> bool {
        if (options.progress)
            options.progress(done, layout.count);
        if (options.cancelled && options.cancelled()) {
            error = "load cancelled";
            return false;
        }
        return true;
    };

    constexpr std::size_t kBatchRows = 16384;
    std::vector<float> buffer(kBatchRows * layout.property_count);
    std::size_t done = 0;
    while (done < layout.count) {
        if (!report(done))
            return FastResult::failure;
        const std::size_t batch = std::min(kBatchRows, layout.count - done);
        const std::size_t values = batch * layout.property_count;
        input.read(reinterpret_cast<char *>(buffer.data()),
                   static_cast<std::streamsize>(values * sizeof(float)));
        if (static_cast<std::size_t>(input.gcount()) != values * sizeof(float)) {
            error = "PLY file is truncated or corrupt: " + file_name;
            return FastResult::failure;
        }
        for (std::size_t row_index = 0; row_index < batch; ++row_index) {
            const float *row = buffer.data() + row_index * layout.property_count;
            const easy3d::vec3 position(row[layout.x], row[layout.y], row[layout.z]);
            const float dc[3] = {row[layout.dc[0]], row[layout.dc[1]], row[layout.dc[2]]};
            const float scales[3] = {
                    row[layout.scale[0]], row[layout.scale[1]], row[layout.scale[2]]};
            const float rotation[4] = {
                    row[layout.rot[0]], row[layout.rot[1]],
                    row[layout.rot[2]], row[layout.rot[3]]};
            float rest[45];
            for (int k = 0; k < layout.rest_count; ++k)
                rest[k] = row[layout.rest_indices[static_cast<std::size_t>(k)]];
            if (append_splat(loaded, layout.rest_count, position, dc, scales, rotation,
                             row[layout.opacity], layout.opacity_is_linear, rest))
                continue;
            ++skipped;
        }
        done += batch;
    }
    if (!report(layout.count))
        return FastResult::failure;
    if (loaded.empty()) {
        error = "PLY file has no valid Gaussian splats";
        return FastResult::failure;
    }
    return FastResult::success;
}

bool load_point_cloud_ply(const std::string &file_name, const SplatModel::LoadOptions &options,
                          splat_math::SplatData &loaded, int &degree,
                          std::size_t &skipped, std::string &error) {
    easy3d::PointCloud cloud;
    if (!easy3d::io::load_ply(file_name, &cloud)) {
        error = "cannot read PLY file: " + file_name;
        return false;
    }

    const std::size_t count = cloud.n_vertices();
    if (count == 0) {
        error = "PLY file has no vertices: " + file_name;
        return false;
    }

    using FloatProperty = easy3d::PointCloud::VertexProperty<float>;

    const auto point_prop = cloud.get_vertex_property<easy3d::vec3>("v:point");
    const auto dc0_prop = cloud.get_vertex_property<float>("v:f_dc_0");
    const auto dc1_prop = cloud.get_vertex_property<float>("v:f_dc_1");
    const auto dc2_prop = cloud.get_vertex_property<float>("v:f_dc_2");
    FloatProperty opacity_linear_prop = cloud.get_vertex_property<float>("v:opacity_linear");
    const bool opacity_is_linear = static_cast<bool>(opacity_linear_prop);
    const FloatProperty opacity_prop = opacity_is_linear
            ? FloatProperty() : cloud.get_vertex_property<float>("v:opacity");
    const auto scale0_prop = cloud.get_vertex_property<float>("v:scale_0");
    const auto scale1_prop = cloud.get_vertex_property<float>("v:scale_1");
    const auto scale2_prop = cloud.get_vertex_property<float>("v:scale_2");
    const auto rot0_prop = cloud.get_vertex_property<float>("v:rot_0");
    const auto rot1_prop = cloud.get_vertex_property<float>("v:rot_1");
    const auto rot2_prop = cloud.get_vertex_property<float>("v:rot_2");
    const auto rot3_prop = cloud.get_vertex_property<float>("v:rot_3");

    if (!point_prop || !dc0_prop || !dc1_prop || !dc2_prop ||
        (!opacity_is_linear && !opacity_prop) ||
        !scale0_prop || !scale1_prop || !scale2_prop ||
        !rot0_prop || !rot1_prop || !rot2_prop || !rot3_prop) {
        error = "PLY file is missing 3D Gaussian Splatting properties";
        return false;
    }

    std::vector<std::string> sh_names;
    for (const std::string &name : cloud.vertex_properties()) {
        if (easy3d::string::starts_with(name, "v:f_rest_"))
            sh_names.push_back(name.substr(2));
    }
    ShLayout sh_layout;
    if (!analyze_sh_properties(sh_names, sh_layout, error))
        return false;
    const int rest_count = sh_layout.rest_count;
    degree = sh_layout.degree;

    std::vector<const std::vector<float> *> rest_data;
    rest_data.reserve(static_cast<std::size_t>(rest_count));
    for (int i = 0; i < rest_count; ++i) {
        const FloatProperty prop =
                cloud.get_vertex_property<float>("v:f_rest_" + std::to_string(i));
        if (!prop) {
            error = "missing spherical harmonic property f_rest_" + std::to_string(i);
            return false;
        }
        rest_data.push_back(&prop.vector());
    }

    const std::size_t estimated = SplatModel::estimated_memory_bytes(count, degree);
    if (options.memory_budget_bytes > 0 && estimated > options.memory_budget_bytes) {
        error = "PLY splat memory (" + std::to_string(estimated) +
                " bytes) exceeds memory budget (" +
                std::to_string(options.memory_budget_bytes) + " bytes)";
        return false;
    }

    loaded.clear();
    loaded.sh_coefficients_per_channel = coefficients_per_channel(degree);
    loaded.positions.reserve(count);
    loaded.covariances.reserve(count);
    loaded.opacities.reserve(count);
    loaded.sh.reserve(count * static_cast<std::size_t>(loaded.sh_floats_per_splat()));
    skipped = 0;

    const std::vector<easy3d::vec3> &points = point_prop.vector();
    const std::vector<float> &dc0 = dc0_prop.vector();
    const std::vector<float> &dc1 = dc1_prop.vector();
    const std::vector<float> &dc2 = dc2_prop.vector();
    const std::vector<float> &opacities = opacity_is_linear
            ? opacity_linear_prop.vector() : opacity_prop.vector();
    const std::vector<float> &scale0 = scale0_prop.vector();
    const std::vector<float> &scale1 = scale1_prop.vector();
    const std::vector<float> &scale2 = scale2_prop.vector();
    const std::vector<float> &rot0 = rot0_prop.vector();
    const std::vector<float> &rot1 = rot1_prop.vector();
    const std::vector<float> &rot2 = rot2_prop.vector();
    const std::vector<float> &rot3 = rot3_prop.vector();

    for (std::size_t i = 0; i < count; ++i) {
        if ((i & 4095u) == 0) {
            if (options.progress)
                options.progress(i, count);
            if (options.cancelled && options.cancelled()) {
                error = "load cancelled";
                return false;
            }
        }
        const float dc[3] = {dc0[i], dc1[i], dc2[i]};
        const float scales[3] = {scale0[i], scale1[i], scale2[i]};
        const float rotation[4] = {rot0[i], rot1[i], rot2[i], rot3[i]};
        float rest[45];
        for (int k = 0; k < rest_count; ++k)
            rest[k] = (*(rest_data[static_cast<std::size_t>(k)]))[i];
        if (!append_splat(loaded, rest_count, points[i], dc, scales, rotation,
                          opacities[i], opacity_is_linear, rest))
            ++skipped;
    }
    if (options.progress)
        options.progress(count, count);
    if (options.cancelled && options.cancelled()) {
        error = "load cancelled";
        return false;
    }
    if (loaded.empty()) {
        error = "PLY file has no valid Gaussian splats";
        return false;
    }
    return true;
}

} // namespace

SplatModel::SplatModel() {
    update_bounds(data_);
}

std::size_t SplatModel::estimated_memory_bytes(std::size_t count, int sh_degree) {
    const int degree = easy3d::clamp(sh_degree, 0, 3);
    const std::size_t stride = static_cast<std::size_t>(3 + 3 * coefficients_per_channel(degree));
    const std::size_t per_splat = sizeof(easy3d::vec3) + sizeof(splat_math::SymmetricCovariance) +
                                  sizeof(float) + stride * sizeof(float);
    if (count > std::numeric_limits<std::size_t>::max() / per_splat)
        return std::numeric_limits<std::size_t>::max();
    return count * per_splat;
}

std::size_t SplatModel::memory_usage_bytes() const {
    return data_.positions.size() * sizeof(easy3d::vec3) +
           data_.covariances.size() * sizeof(splat_math::SymmetricCovariance) +
           data_.opacities.size() * sizeof(float) +
           data_.sh.size() * sizeof(float);
}

bool SplatModel::load_splat_ply(const std::string &file_name, std::string &error) {
    return load_splat_ply(file_name, error, LoadOptions());
}

bool SplatModel::load_splat_ply(const std::string &file_name, std::string &error,
                                const LoadOptions &options) {
    error.clear();
    splat_math::SplatData loaded;
    int degree = 0;
    std::size_t skipped = 0;

    FastResult fast = load_fast_ply(file_name, options, loaded, degree, skipped, error);
    if (fast == FastResult::failure)
        return false;
    if (fast == FastResult::unsupported) {
        if (!load_point_cloud_ply(file_name, options, loaded, degree, skipped, error))
            return false;
    }

    if (loaded.empty()) {
        if (error.empty())
            error = "PLY file has no valid Gaussian splats";
        return false;
    }

    bool antialiased = false;
    detect_ply_antialiased(file_name, antialiased);
    loaded.antialiased = antialiased;
    data_ = std::move(loaded);
    skipped_splat_count_ = skipped;
    sh_degree_ = degree;
    active_sh_degree_ = degree;
    ++revision_;
    ++data_revision_;
    update_bounds(data_);
    return true;
}

void SplatModel::set_sh_degree(int degree) {
    degree = easy3d::clamp(degree, 0, sh_degree_);
    if (degree == active_sh_degree_)
        return;
    active_sh_degree_ = degree;
    ++revision_;
}

void SplatModel::update_bounds(const splat_math::SplatData &data) {
    if (data.empty()) {
        bounds_ = easy3d::Box3(easy3d::vec3(-1.0f), easy3d::vec3(1.0f));
        return;
    }

    // Frame opaque splats only. Transparent splats and tiny haze splats are
    // often far outside the visible scene and must not expand the fit box.
    // Fall back to all splats if no opaque splat exists.
    constexpr float kMinOpaqueOpacity = 0.05f;
    const std::size_t count = data.size();
    std::vector<float> mins[3];
    std::vector<float> maxs[3];
    for (int axis = 0; axis < 3; ++axis) {
        mins[axis].reserve(count);
        maxs[axis].reserve(count);
    }
    float global_min[3];
    float global_max[3];

    // Per-axis 3-sigma boxes. For larger scenes use 0.5/99.5 percentiles so a
    // few extreme splats do not make camera fitting unusable.
    const auto collect = [&](bool opaque_only) -> std::size_t {
        for (int axis = 0; axis < 3; ++axis) {
            mins[axis].clear();
            maxs[axis].clear();
            global_min[axis] = std::numeric_limits<float>::max();
            global_max[axis] = -std::numeric_limits<float>::max();
        }
        std::size_t used = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (opaque_only && !(data.opacities[i] >= kMinOpaqueOpacity))
                continue;
            ++used;
            const easy3d::vec3 &position = data.positions[i];
            const splat_math::SymmetricCovariance &cov = data.covariances[i];
            const float diag[3] = {cov.xx, cov.yy, cov.zz};
            for (int axis = 0; axis < 3; ++axis) {
                const float extent = 3.0f * std::sqrt(std::max(0.0f, diag[axis]));
                const float lo = position[axis] - extent;
                const float hi = position[axis] + extent;
                mins[axis].push_back(lo);
                maxs[axis].push_back(hi);
                global_min[axis] = std::min(global_min[axis], lo);
                global_max[axis] = std::max(global_max[axis], hi);
            }
        }
        return used;
    };

    if (collect(true) == 0)
        collect(false);

    const std::size_t used = mins[0].size();
    float lo[3], hi[3];
    if (used >= 256) {
        const std::size_t low_index = static_cast<std::size_t>(std::floor(static_cast<double>(used) * 0.005));
        const std::size_t high_index = std::min(
                used - 1, static_cast<std::size_t>(std::ceil(static_cast<double>(used) * 0.995)) - 1);
        for (int axis = 0; axis < 3; ++axis) {
            std::nth_element(mins[axis].begin(), mins[axis].begin() + low_index, mins[axis].end());
            std::nth_element(maxs[axis].begin(), maxs[axis].begin() + high_index, maxs[axis].end());
            lo[axis] = mins[axis][low_index];
            hi[axis] = maxs[axis][high_index];
            if (!(hi[axis] >= lo[axis]) || easy3d::is_nan(lo[axis]) || easy3d::is_nan(hi[axis])) {
                lo[axis] = global_min[axis];
                hi[axis] = global_max[axis];
            }
        }
    } else {
        for (int axis = 0; axis < 3; ++axis) {
            lo[axis] = global_min[axis];
            hi[axis] = global_max[axis];
        }
    }

    if (easy3d::is_nan(lo[0]) || easy3d::is_nan(lo[1]) || easy3d::is_nan(lo[2]) ||
        easy3d::is_nan(hi[0]) || easy3d::is_nan(hi[1]) || easy3d::is_nan(hi[2])) {
        bounds_ = easy3d::Box3(easy3d::vec3(-1.0f), easy3d::vec3(1.0f));
        return;
    }
    bounds_ = easy3d::Box3(easy3d::vec3(lo[0], lo[1], lo[2]), easy3d::vec3(hi[0], hi[1], hi[2]));
}
