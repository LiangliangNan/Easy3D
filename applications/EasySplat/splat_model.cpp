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
#include <easy3d/util/string.h>


SplatModel::SplatModel() {
    build_splat_texture();
}

float SplatModel::sigmoid(float value) {
    value = easy3d::clamp(value, -80.0f, 80.0f);
    return 1.0f / (1.0f + std::exp(-value));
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
        if (easy3d::string::starts_with(name, "v:f_rest_")) {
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

        if (easy3d::is_nan(px) || easy3d::is_nan(py) || easy3d::is_nan(pz) ||
            easy3d::is_nan(psx) || easy3d::is_nan(psy) || easy3d::is_nan(psz) ||
            easy3d::is_nan(prw) || easy3d::is_nan(prx) || easy3d::is_nan(pry) ||
            easy3d::is_nan(prz) || easy3d::is_nan(popacity))
            continue;

        const float sx = std::exp(psx);
        const float sy = std::exp(psy);
        const float sz = std::exp(psz);
        if (!(sx > 0.0f) || !(sy > 0.0f) || !(sz > 0.0f) ||
            easy3d::is_nan(sx) || easy3d::is_nan(sy) || easy3d::is_nan(sz))
            continue;

        // PLY stores the quaternion as (w, x, y, z); Easy3D expects (x, y, z, w).
        easy3d::quat orientation(prx, pry, prz, prw);
        if (orientation.length() < 1e-8f)
            orientation = easy3d::quat();
        else
            orientation.normalize();

        const easy3d::mat3 rotation = easy3d::mat3::rotation(orientation);
        const easy3d::mat3 scale_sq(
                sx * sx, 0.0f, 0.0f,
                0.0f, sy * sy, 0.0f,
                0.0f, 0.0f, sz * sz);
        const easy3d::mat3 rotation_transpose(easy3d::transpose(rotation));

        Splat splat = {};
        splat.position = easy3d::vec3(px, py, pz);
        splat.cov = rotation * scale_sq * rotation_transpose;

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
    bounds_.clear();
    for (const Splat &splat : splats_) {
        const float diagonal = std::max(splat.cov(0, 0), std::max(splat.cov(1, 1), splat.cov(2, 2)));
        const float extent = 3.0f * std::sqrt(std::max(0.0f, diagonal));
        const easy3d::vec3 offset(extent, extent, extent);
        bounds_.grow(splat.position - offset);
        bounds_.grow(splat.position + offset);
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
                alpha = easy3d::clamp(alpha, 0.0f, 1.0f);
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
    if (direction.length() > 1e-8f)
        direction.normalize();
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
        rgb[c] = easy3d::clamp(value + 0.5f, 0.0f, 1.0f);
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
    const easy3d::vec4 view_pos = view * easy3d::vec4(splat.position, 1.0f);
    const easy3d::vec4 clip_pos = projection * view_pos;
    const float cx = clip_pos.x;
    const float cy = clip_pos.y;
    const float cw = clip_pos.w;
    if (!(cw > 1e-6f) || easy3d::is_nan(cx) || easy3d::is_nan(cy) || easy3d::is_nan(cw))
        return false;

    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    const float screen_x = (ndc_x * 0.5f + 0.5f) * frame.width;
    const float screen_y = (0.5f - ndc_y * 0.5f) * frame.height;

    // World covariance to view covariance: W * C * W^T.
    const easy3d::mat3 view_rotation(view);
    const easy3d::mat3 view_rotation_transpose(easy3d::transpose(view_rotation));
    const easy3d::mat3 view_cov = view_rotation * splat.cov * view_rotation_transpose;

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
            const float value = view_cov(i, j);
            a += jacobian[0][i] * jacobian[0][j] * value;
            b += jacobian[0][i] * jacobian[1][j] * value;
            c += jacobian[1][i] * jacobian[1][j] * value;
        }
    }
    // Low-pass filter used by 3D Gaussian Splatting to keep tiny splats visible.
    a += 0.3f;
    c += 0.3f;

    if (easy3d::is_nan(a) || easy3d::is_nan(b) || easy3d::is_nan(c) || a <= 0.0f || c <= 0.0f)
        return false;

    const float mid = 0.5f * (a + c);
    const float half_diff = 0.5f * (a - c);
    const float disc = std::sqrt(std::max(0.0f, half_diff * half_diff + b * b));
    const float lambda1 = std::max(1e-6f, mid + disc);
    const float lambda2 = std::max(1e-6f, mid - disc);
    const float radius1 = 3.0f * std::sqrt(lambda1);
    const float radius2 = 3.0f * std::sqrt(lambda2);
    if (easy3d::is_nan(radius1) || easy3d::is_nan(radius2))
        return false;

    const float max_radius = std::max(radius1, radius2);
    if (screen_x + max_radius < 0.0f || screen_x - max_radius > frame.width ||
        screen_y + max_radius < 0.0f || screen_y - max_radius > frame.height)
        return false;

    const float theta = 0.5f * std::atan2(2.0f * b, a - c);
    const float ct = std::cos(theta);
    const float st = std::sin(theta);

    projected.depth = -view_pos.z;
    projected.center = easy3d::vec2(screen_x, screen_y);
    projected.axis1 = easy3d::vec2(ct * radius1, st * radius1);
    projected.axis2 = easy3d::vec2(-st * radius2, ct * radius2);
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

    const auto add_vertex = [&](const easy3d::vec2 &position, float u, float v,
                                const easy3d::vec4 &color) {
        easy3d::graphics::Vertex vertex;
        vertex.position = easy3d::vec3(position.x, position.y, 0.0f);
        vertex.color = color;
        vertex.texcoord = easy3d::vec2(u, v);
        vertices.push_back(vertex);
    };

    for (const ProjectedSplat &splat : projected_) {
        if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) - 4)
            break;
        const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
        const easy3d::vec4 color(splat.color.x, splat.color.y, splat.color.z, splat.opacity);

        const easy3d::vec2 p0 = splat.center - splat.axis1 - splat.axis2;
        const easy3d::vec2 p1 = splat.center + splat.axis1 - splat.axis2;
        const easy3d::vec2 p2 = splat.center + splat.axis1 + splat.axis2;
        const easy3d::vec2 p3 = splat.center - splat.axis1 + splat.axis2;

        add_vertex(p0, 0.0f, 0.0f, color);
        add_vertex(p1, 1.0f, 0.0f, color);
        add_vertex(p2, 1.0f, 1.0f, color);
        add_vertex(p3, 0.0f, 1.0f, color);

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
