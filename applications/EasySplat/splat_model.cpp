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
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <easy3d/core/point_cloud.h>
#include <easy3d/fileio/point_cloud_io.h>


SplatModel::SplatModel() {
    build_splat_texture();
}

float SplatModel::sigmoid(float value) {
    value = std::max(-80.0f, std::min(80.0f, value));
    return 1.0f / (1.0f + std::exp(-value));
}

bool SplatModel::has_prefix(const std::string &value, const std::string &prefix) {
    return value.compare(0, prefix.size(), prefix) == 0;
}

bool SplatModel::load_splat_ply(const std::string &file_name, std::string &error) {
    error.clear();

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
    const auto opacity_prop = cloud.get_vertex_property<float>("v:opacity");
    const auto scale0_prop = cloud.get_vertex_property<float>("v:scale_0");
    const auto scale1_prop = cloud.get_vertex_property<float>("v:scale_1");
    const auto scale2_prop = cloud.get_vertex_property<float>("v:scale_2");
    const auto rot0_prop = cloud.get_vertex_property<float>("v:rot_0");
    const auto rot1_prop = cloud.get_vertex_property<float>("v:rot_1");
    const auto rot2_prop = cloud.get_vertex_property<float>("v:rot_2");
    const auto rot3_prop = cloud.get_vertex_property<float>("v:rot_3");

    if (!point_prop || !dc0_prop || !dc1_prop || !dc2_prop || !opacity_prop ||
        !scale0_prop || !scale1_prop || !scale2_prop ||
        !rot0_prop || !rot1_prop || !rot2_prop || !rot3_prop) {
        error = "PLY file is missing 3D Gaussian Splatting properties";
        return false;
    }

    int rest_count = 0;
    for (const std::string &name : cloud.vertex_properties()) {
        if (has_prefix(name, "v:f_rest_")) {
            const std::string suffix = name.substr(9);
            char *end = nullptr;
            const long index = std::strtol(suffix.c_str(), &end, 10);
            if (end == suffix.c_str() || *end != '\0' || index < 0) {
                error = "invalid spherical harmonic property name: " + name;
                return false;
            }
            rest_count = std::max(rest_count, static_cast<int>(index) + 1);
        }
    }

    int degree = 0;
    int rest_per_channel = 0;
    if (rest_count == 0) {
        degree = 0;
        rest_per_channel = 0;
    } else if (rest_count == 9) {
        degree = 1;
        rest_per_channel = 3;
    } else if (rest_count == 24) {
        degree = 2;
        rest_per_channel = 8;
    } else if (rest_count == 45) {
        degree = 3;
        rest_per_channel = 15;
    } else {
        error = "unsupported number of spherical harmonic coefficients: " + std::to_string(rest_count);
        return false;
    }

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

    const std::vector<easy3d::vec3> &points = point_prop.vector();
    const std::vector<float> &dc0 = dc0_prop.vector();
    const std::vector<float> &dc1 = dc1_prop.vector();
    const std::vector<float> &dc2 = dc2_prop.vector();
    const std::vector<float> &opacities = opacity_prop.vector();
    const std::vector<float> &scale0 = scale0_prop.vector();
    const std::vector<float> &scale1 = scale1_prop.vector();
    const std::vector<float> &scale2 = scale2_prop.vector();
    const std::vector<float> &rot0 = rot0_prop.vector();
    const std::vector<float> &rot1 = rot1_prop.vector();
    const std::vector<float> &rot2 = rot2_prop.vector();
    const std::vector<float> &rot3 = rot3_prop.vector();

    std::vector<Splat> loaded;
    loaded.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        const float px = points[i].x;
        const float py = points[i].y;
        const float pz = points[i].z;
        const float psx = scale0[i];
        const float psy = scale1[i];
        const float psz = scale2[i];
        const float prw = rot0[i];
        const float prx = rot1[i];
        const float pry = rot2[i];
        const float prz = rot3[i];
        const float popacity = opacities[i];

        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz) ||
            !std::isfinite(psx) || !std::isfinite(psy) || !std::isfinite(psz) ||
            !std::isfinite(prw) || !std::isfinite(prx) || !std::isfinite(pry) ||
            !std::isfinite(prz) || !std::isfinite(popacity))
            continue;

        const float sx = std::exp(psx);
        const float sy = std::exp(psy);
        const float sz = std::exp(psz);
        if (!(sx > 0.0f) || !(sy > 0.0f) || !(sz > 0.0f) ||
            !std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz))
            continue;

        // PLY stores the quaternion as (w, x, y, z).
        float w = prw;
        float x = prx;
        float y = pry;
        float z = prz;
        const float qlen = std::sqrt(w * w + x * x + y * y + z * z);
        if (qlen < 1e-8f) {
            w = 1.0f;
            x = y = z = 0.0f;
        } else {
            const float inv = 1.0f / qlen;
            w *= inv;
            x *= inv;
            y *= inv;
            z *= inv;
        }

        // Rotation matrix from local splat space to world space.
        const float r00 = 1.0f - 2.0f * (y * y + z * z);
        const float r01 = 2.0f * (x * y - w * z);
        const float r02 = 2.0f * (x * z + w * y);
        const float r10 = 2.0f * (x * y + w * z);
        const float r11 = 1.0f - 2.0f * (x * x + z * z);
        const float r12 = 2.0f * (y * z - w * x);
        const float r20 = 2.0f * (x * z - w * y);
        const float r21 = 2.0f * (y * z + w * x);
        const float r22 = 1.0f - 2.0f * (x * x + y * y);
        const float r[3][3] = {{r00, r01, r02}, {r10, r11, r12}, {r20, r21, r22}};
        const float scale_sq[3] = {sx * sx, sy * sy, sz * sz};

        Splat splat = {};
        splat.position = easy3d::vec3(px, py, pz);

        float cov[3][3] = {};
        for (int row_index = 0; row_index < 3; ++row_index) {
            for (int col_index = row_index; col_index < 3; ++col_index) {
                float sum = 0.0f;
                for (int k = 0; k < 3; ++k)
                    sum += r[row_index][k] * r[col_index][k] * scale_sq[k];
                cov[row_index][col_index] = sum;
                cov[col_index][row_index] = sum;
            }
        }
        splat.cov[0] = cov[0][0];
        splat.cov[1] = cov[0][1];
        splat.cov[2] = cov[0][2];
        splat.cov[3] = cov[1][1];
        splat.cov[4] = cov[1][2];
        splat.cov[5] = cov[2][2];

        splat.sh[0] = dc0[i];
        splat.sh[1] = dc1[i];
        splat.sh[2] = dc2[i];
        for (int c = 0; c < 3; ++c) {
            for (int k = 0; k < rest_per_channel; ++k) {
                const std::size_t source = static_cast<std::size_t>(c * rest_per_channel + k);
                splat.sh[3 + c * 15 + k] = (*rest_data[source])[i];
            }
        }
        splat.opacity = std::min(0.99f, sigmoid(popacity));

        loaded.push_back(splat);
    }

    if (loaded.empty()) {
        error = "PLY file has no valid Gaussian splats";
        return false;
    }

    splats_.swap(loaded);
    sh_degree_ = degree;
    update_bounds();
    invalidate_overlay();
    return true;
}

void SplatModel::update_bounds() {
    bounds_min_ = easy3d::vec3(std::numeric_limits<float>::max());
    bounds_max_ = easy3d::vec3(std::numeric_limits<float>::lowest());
    for (const Splat &splat : splats_) {
        const float diagonal = std::max(splat.cov[0], std::max(splat.cov[3], splat.cov[5]));
        const float extent = 3.0f * std::sqrt(std::max(0.0f, diagonal));
        for (int axis = 0; axis < 3; ++axis) {
            const float value = splat.position[axis];
            bounds_min_[axis] = std::min(bounds_min_[axis], value - extent);
            bounds_max_[axis] = std::max(bounds_max_[axis], value + extent);
        }
    }
}

void SplatModel::invalidate_overlay() {
    projected_.clear();
    projected_.reserve(splats_.size());
    cached_width_ = -1;
    cached_height_ = -1;
    needs_rebuild_ = true;
}

void SplatModel::build_splat_texture() {
    const int size = 64;
    const float edge = std::exp(-4.5f);
    std::vector<unsigned char> rgba(static_cast<std::size_t>(size) * size * 4);
    for (int y = 0; y < size; ++y) {
        const float v = ((static_cast<float>(y) + 0.5f) / static_cast<float>(size)) * 2.0f - 1.0f;
        for (int x = 0; x < size; ++x) {
            const float u = ((static_cast<float>(x) + 0.5f) / static_cast<float>(size)) * 2.0f - 1.0f;
            const float r2 = u * u + v * v;
            float alpha = 0.0f;
            if (r2 < 1.0f) {
                alpha = (std::exp(-4.5f * r2) - edge) / (1.0f - edge);
                alpha = std::max(0.0f, std::min(1.0f, alpha));
            }
            const std::size_t offset = (static_cast<std::size_t>(y) * size + x) * 4;
            rgba[offset + 0] = 255;
            rgba[offset + 1] = 255;
            rgba[offset + 2] = 255;
            rgba[offset + 3] = static_cast<unsigned char>(std::lround(alpha * 255.0f));
        }
    }
    easy3d::graphics::Sampler sampler;
    sampler.wrap = easy3d::graphics::TextureWrap::clamp_to_edge;
    sampler.filter = easy3d::graphics::TextureFilter::linear;
    splat_texture_ = std::make_shared<easy3d::graphics::Image>(
            static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size), std::move(rgba), sampler);
}

float SplatModel::covariance_at(const float cov[6], int row, int col) const {
    if (row > col)
        std::swap(row, col);
    if (row == col)
        return row == 0 ? cov[0] : (row == 1 ? cov[3] : cov[5]);
    if (row == 0 && col == 1) return cov[1];
    if (row == 0 && col == 2) return cov[2];
    return cov[4];
}

// Convert spherical harmonic coefficients to an RGB color for one view direction.
// The sign and ordering follow the original 3D Gaussian Splatting implementation.
easy3d::vec3 SplatModel::evaluate_sh(const Splat &splat, const easy3d::vec3 &camera_position) const {
    constexpr float SH_C0 = 0.28209479177387814f;
    constexpr float SH_C1 = 0.4886025119029199f;
    constexpr float SH_C2[5] = {
            1.0925484305920792f,
            -1.0925484305920792f,
            0.31539156525252005f,
            -1.0925484305920792f,
            0.5462742152960396f
    };
    constexpr float SH_C3[7] = {
            -0.5900435899266435f,
            2.890611442640554f,
            -0.4570457994644658f,
            0.3731763325901154f,
            -0.4570457994644658f,
            1.445305721320277f,
            -0.5900435899266435f
    };

    easy3d::vec3 direction = splat.position - camera_position;
    const float length = direction.length();
    if (length > 1e-8f)
        direction /= length;
    else
        direction = easy3d::vec3(0.0f, 0.0f, 1.0f);

    const float x = direction.x;
    const float y = direction.y;
    const float z = direction.z;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float yz = y * z;
    const float xz = x * z;

    float rgb[3];
    for (int c = 0; c < 3; ++c) {
        const float *rest = &splat.sh[3 + c * 15];
        float value = SH_C0 * splat.sh[c];
        if (sh_degree_ > 0) {
            value += -SH_C1 * y * rest[0] + SH_C1 * z * rest[1] - SH_C1 * x * rest[2];
            if (sh_degree_ > 1) {
                value += SH_C2[0] * xy * rest[3] +
                         SH_C2[1] * yz * rest[4] +
                         SH_C2[2] * (2.0f * zz - xx - yy) * rest[5] +
                         SH_C2[3] * xz * rest[6] +
                         SH_C2[4] * (xx - yy) * rest[7];
                if (sh_degree_ > 2) {
                    value += SH_C3[0] * y * (3.0f * xx - yy) * rest[8] +
                             SH_C3[1] * xy * z * rest[9] +
                             SH_C3[2] * y * (4.0f * zz - xx - yy) * rest[10] +
                             SH_C3[3] * z * (2.0f * zz - 3.0f * xx - 3.0f * yy) * rest[11] +
                             SH_C3[4] * x * (4.0f * zz - xx - yy) * rest[12] +
                             SH_C3[5] * z * (xx - yy) * rest[13] +
                             SH_C3[6] * x * (xx - 3.0f * yy) * rest[14];
                }
            }
        }
        rgb[c] = std::max(0.0f, std::min(1.0f, value + 0.5f));
    }
    return easy3d::vec3(rgb[0], rgb[1], rgb[2]);
}

bool SplatModel::update_overlay(int framebuffer_width, int framebuffer_height,
                                const easy3d::mat4 &view, const easy3d::mat4 &projection,
                                const easy3d::vec3 &camera_position,
                                std::vector<easy3d::graphics::DrawCommand> &commands) {
    commands.clear();

    if (framebuffer_width <= 0 || framebuffer_height <= 0)
        return false;

    if (splats_.empty()) {
        if (!needs_rebuild_)
            return false;
        needs_rebuild_ = false;
        return true;
    }

    if (!needs_rebuild_ && framebuffer_width == cached_width_ &&
        framebuffer_height == cached_height_ &&
        view == cached_view_ && projection == cached_projection_)
        return false;

    cached_view_ = view;
    cached_projection_ = projection;
    cached_width_ = framebuffer_width;
    cached_height_ = framebuffer_height;
    needs_rebuild_ = false;

    commands = build_overlay(framebuffer_width, framebuffer_height, view, projection, camera_position);
    return true;
}

bool SplatModel::project_splat(const Splat &splat, const FrameView &frame,
                               ProjectedSplat &projected) const {
    const easy3d::mat4 &view = frame.view;
    const easy3d::mat4 &projection = frame.projection;
    const float p[3] = {splat.position.x, splat.position.y, splat.position.z};
    const float vx = view(0, 0) * p[0] + view(0, 1) * p[1] +
                     view(0, 2) * p[2] + view(0, 3);
    const float vy = view(1, 0) * p[0] + view(1, 1) * p[1] +
                     view(1, 2) * p[2] + view(1, 3);
    const float vz = view(2, 0) * p[0] + view(2, 1) * p[1] +
                     view(2, 2) * p[2] + view(2, 3);

    const float cx = projection(0, 0) * vx + projection(0, 1) * vy +
                     projection(0, 2) * vz + projection(0, 3);
    const float cy = projection(1, 0) * vx + projection(1, 1) * vy +
                     projection(1, 2) * vz + projection(1, 3);
    const float cw = projection(3, 0) * vx + projection(3, 1) * vy +
                     projection(3, 2) * vz + projection(3, 3);
    if (!(cw > 1e-6f) || !std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cw))
        return false;

    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    const float screen_x = (ndc_x * 0.5f + 0.5f) * frame.width;
    const float screen_y = (0.5f - ndc_y * 0.5f) * frame.height;

    // World covariance to view covariance: W * C * W^T.
    float world_cov[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            world_cov[r][c] = covariance_at(splat.cov, r, c);

    float temp[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            temp[r][c] = view(r, 0) * world_cov[0][c] +
                         view(r, 1) * world_cov[1][c] +
                         view(r, 2) * world_cov[2][c];
        }
    }
    float view_cov[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            view_cov[r][c] = temp[r][0] * view(c, 0) +
                             temp[r][1] * view(c, 1) +
                             temp[r][2] * view(c, 2);
        }
    }

    // Screen-space Jacobian of the projection at the splat center, in pixels.
    const float inv_w2 = 1.0f / (cw * cw);
    const float sx_scale = 0.5f * frame.width;
    const float sy_scale = -0.5f * frame.height;
    float jacobian[2][3];
    for (int k = 0; k < 3; ++k) {
        const float dx = (projection(0, k) * cw - cx * projection(3, k)) * inv_w2;
        const float dy = (projection(1, k) * cw - cy * projection(3, k)) * inv_w2;
        jacobian[0][k] = sx_scale * dx;
        jacobian[1][k] = sy_scale * dy;
    }

    // 2D covariance in framebuffer pixels: J * Sigma_view * J^T.
    float a = 0.0f, b = 0.0f, c = 0.0f;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            const float value = view_cov[i][j];
            a += jacobian[0][i] * jacobian[0][j] * value;
            b += jacobian[0][i] * jacobian[1][j] * value;
            c += jacobian[1][i] * jacobian[1][j] * value;
        }
    }
    // Low-pass filter used by 3D Gaussian Splatting to keep tiny splats visible.
    a += 0.3f;
    c += 0.3f;

    if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c) || a <= 0.0f || c <= 0.0f)
        return false;

    const float mid = 0.5f * (a + c);
    const float half_diff = 0.5f * (a - c);
    const float disc = std::sqrt(std::max(0.0f, half_diff * half_diff + b * b));
    const float lambda1 = std::max(1e-6f, mid + disc);
    const float lambda2 = std::max(1e-6f, mid - disc);
    const float radius1 = 3.0f * std::sqrt(lambda1);
    const float radius2 = 3.0f * std::sqrt(lambda2);
    if (!std::isfinite(radius1) || !std::isfinite(radius2))
        return false;

    const float max_radius = std::max(radius1, radius2);
    if (screen_x + max_radius < 0.0f || screen_x - max_radius > frame.width ||
        screen_y + max_radius < 0.0f || screen_y - max_radius > frame.height)
        return false;

    const float theta = 0.5f * std::atan2(2.0f * b, a - c);
    const float ct = std::cos(theta);
    const float st = std::sin(theta);

    projected.depth = -vz;
    projected.x = screen_x;
    projected.y = screen_y;
    projected.axis1x = ct * radius1;
    projected.axis1y = st * radius1;
    projected.axis2x = -st * radius2;
    projected.axis2y = ct * radius2;
    projected.color = evaluate_sh(splat, frame.camera_position);
    projected.opacity = splat.opacity;
    return true;
}

std::vector<easy3d::graphics::DrawCommand> SplatModel::build_overlay(
        int framebuffer_width, int framebuffer_height,
        const easy3d::mat4 &view, const easy3d::mat4 &projection,
        const easy3d::vec3 &camera_position) {
    projected_.clear();
    if (!splat_texture_)
        return {};

    FrameView frame;
    frame.width = static_cast<float>(framebuffer_width);
    frame.height = static_cast<float>(framebuffer_height);
    frame.view = view;
    frame.projection = projection;
    frame.camera_position = camera_position;

    for (const Splat &splat : splats_) {
        ProjectedSplat projected;
        if (project_splat(splat, frame, projected))
            projected_.push_back(projected);
    }

    if (projected_.empty())
        return {};

    // CPU depth sort: far splats first, near splats last.
    std::sort(projected_.begin(), projected_.end(),
              [](const ProjectedSplat &lhs, const ProjectedSplat &rhs) {
                  return lhs.depth > rhs.depth;
              });

    std::vector<easy3d::graphics::Vertex> vertices;
    std::vector<std::uint32_t> indices;
    vertices.reserve(projected_.size() * 4);
    indices.reserve(projected_.size() * 6);

    const auto add_vertex = [&](float x, float y, float u, float v,
                                const easy3d::vec4 &color) {
        easy3d::graphics::Vertex vertex;
        vertex.position = easy3d::vec3(x, y, 0.0f);
        vertex.color = color;
        vertex.texcoord = easy3d::vec2(u, v);
        vertices.push_back(vertex);
    };

    for (const ProjectedSplat &splat : projected_) {
        if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) - 4)
            break;
        const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
        const easy3d::vec4 color(splat.color.x, splat.color.y, splat.color.z, splat.opacity);

        const float x0 = splat.x - splat.axis1x - splat.axis2x;
        const float y0 = splat.y - splat.axis1y - splat.axis2y;
        const float x1 = splat.x + splat.axis1x - splat.axis2x;
        const float y1 = splat.y + splat.axis1y - splat.axis2y;
        const float x2 = splat.x + splat.axis1x + splat.axis2x;
        const float y2 = splat.y + splat.axis1y + splat.axis2y;
        const float x3 = splat.x - splat.axis1x + splat.axis2x;
        const float y3 = splat.y - splat.axis1y + splat.axis2y;

        add_vertex(x0, y0, 0.0f, 0.0f, color);
        add_vertex(x1, y1, 1.0f, 0.0f, color);
        add_vertex(x2, y2, 1.0f, 1.0f, color);
        add_vertex(x3, y3, 0.0f, 1.0f, color);

        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        indices.push_back(base + 0);
        indices.push_back(base + 2);
        indices.push_back(base + 3);
    }

    auto geometry = std::make_shared<easy3d::graphics::Geometry>(
            std::move(vertices), std::move(indices), easy3d::graphics::Topology::triangles);

    easy3d::graphics::DrawCommand command;
    command.geometry = std::move(geometry);
    command.texture = splat_texture_;
    command.color = easy3d::vec4(1.0f);
    command.overlay = true;
    command.model_view_projection = easy3d::graphics::screen_space_projection(
            static_cast<std::uint32_t>(framebuffer_width),
            static_cast<std::uint32_t>(framebuffer_height));

    std::vector<easy3d::graphics::DrawCommand> commands;
    commands.push_back(std::move(command));
    return commands;
}
