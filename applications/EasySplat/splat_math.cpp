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

#include "splat_math.h"
#include "splat_timing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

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

} // namespace

float splat_math::sigmoid(float value) {
    value = easy3d::clamp(value, -80.0f, 80.0f);
    return 1.0f / (1.0f + std::exp(-value));
}

splat_math::FrameView splat_math::make_frame_view(
        int framebuffer_width, int framebuffer_height,
        const easy3d::mat4 &view, const easy3d::mat4 &projection,
        const easy3d::vec3 &camera_position) {
    FrameView frame;
    frame.width = static_cast<float>(framebuffer_width);
    frame.height = static_cast<float>(framebuffer_height);
    frame.view = view;
    frame.projection = projection;
    frame.camera_position = camera_position;
    // Distance of the near clip plane from the projection matrix. The ndc z=-1
    // plane maps to view z=-near (depth +near) for both perspective and ortho.
    const float near_denominator = projection(2, 2) + projection(3, 2);
    float near_plane = 1e-4f;
    if (std::abs(near_denominator) > 1e-9f) {
        const float candidate = (projection(2, 3) + projection(3, 3)) / near_denominator;
        if (candidate > 0.0f && !easy3d::is_nan(candidate))
            near_plane = candidate;
    }
    frame.near_plane = near_plane;
    return frame;
}

// Convert spherical harmonic coefficients to an RGB color for one view direction.
// The sign and ordering follow the original 3D Gaussian Splatting implementation.
easy3d::vec3 splat_math::evaluate_sh(const SplatData &splats, std::size_t index,
                                     int active_sh_degree, const easy3d::vec3 &camera_position) {
    const int coefficients = splats.sh_coefficients_per_channel;
    const int available_degree = coefficients >= 15 ? 3 : coefficients >= 8 ? 2 : coefficients >= 3 ? 1 : 0;
    active_sh_degree = std::min(active_sh_degree, available_degree);
    const float *sh = &splats.sh[index * static_cast<std::size_t>(splats.sh_floats_per_splat())];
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

    easy3d::vec3 direction = splats.positions[index] - camera_position;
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
        const float *rest = sh + 3 + c * coefficients;
        float value = SH_C0 * sh[c];
        if (active_sh_degree > 0) {
            value += -SH_C1 * y * rest[0] + SH_C1 * z * rest[1] - SH_C1 * x * rest[2];
            if (active_sh_degree > 1) {
                value += SH_C2[0] * xy * rest[3] +
                         SH_C2[1] * yz * rest[4] +
                         SH_C2[2] * (2.0f * zz - xx - yy) * rest[5] +
                         SH_C2[3] * xz * rest[6] +
                         SH_C2[4] * (xx - yy) * rest[7];
                if (active_sh_degree > 2) {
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
        // Match the 3DGS forward pass: clamp negatives only per splat; the
        // final composited image is clamped to [0, 1].
        rgb[c] = std::max(value + 0.5f, 0.0f);
    }
    return easy3d::vec3(rgb[0], rgb[1], rgb[2]);
}

bool splat_math::project_splat(const SplatData &splats, std::size_t index,
                               const FrameView &frame, ProjectedSplat &projected) {
    const float opacity = splats.opacities[index];
    if (!(opacity > 1e-4f) || easy3d::is_nan(opacity))
        return false;

    const easy3d::mat4 &view = frame.view;
    const easy3d::mat4 &projection = frame.projection;
    const easy3d::vec4 view_pos = view * easy3d::vec4(splats.positions[index], 1.0f);
    if (easy3d::is_nan(view_pos.x) || easy3d::is_nan(view_pos.y) || easy3d::is_nan(view_pos.z))
        return false;

    // World covariance to view covariance: W * C * W^T.
    const SymmetricCovariance &packed = splats.covariances[index];
    const easy3d::mat3 covariance(packed.xx, packed.xy, packed.xz,
                                  packed.xy, packed.yy, packed.yz,
                                  packed.xz, packed.yz, packed.zz);
    const easy3d::mat3 view_rotation(view);
    const easy3d::mat3 view_rotation_transpose(easy3d::transpose(view_rotation));
    const easy3d::mat3 view_cov = view_rotation * covariance * view_rotation_transpose;
    if (!finite_matrix(view_cov))
        return false;

    // Cull splats whose center is at or behind the near plane, like SuperSplat
    // and the reference 3DGS rasterizer. Splats that cross the camera plane
    // behind the viewer would otherwise become huge near-plane blobs.
    const float view_depth = -view_pos.z;
    if (easy3d::is_nan(view_depth) || view_depth <= frame.near_plane)
        return false;
    const float depth = view_depth;

    const easy3d::vec4 clip_pos = projection * view_pos;
    const float cx = clip_pos.x;
    const float cy = clip_pos.y;
    const float cz = clip_pos.z;
    const float cw = clip_pos.w;
    if (!(cw > 1e-6f) || easy3d::is_nan(cx) || easy3d::is_nan(cy) ||
        easy3d::is_nan(cz) || easy3d::is_nan(cw))
        return false;

    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    const float ndc_z = cz / cw;
    if (easy3d::is_nan(ndc_z))
        return false;
    const float screen_x = (ndc_x * 0.5f + 0.5f) * frame.width;
    const float screen_y = (0.5f - ndc_y * 0.5f) * frame.height;
    if (easy3d::is_nan(screen_x) || easy3d::is_nan(screen_y) || easy3d::is_nan(depth))
        return false;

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
    float a_raw = 0.0f, b = 0.0f, c_raw = 0.0f;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            const float value = view_cov(i, j);
            a_raw += jacobian[0][i] * jacobian[0][j] * value;
            b += jacobian[0][i] * jacobian[1][j] * value;
            c_raw += jacobian[1][i] * jacobian[1][j] * value;
        }
    }
    // Standard 3DGS uses a 0.3 px^2 dilation. Mip/anti-aliased scenes use
    // their 0.1 px^2 training filter and scale opacity so each splat keeps
    // its undilated mass: sqrt(det(Sigma) / det(Sigma + filter)).
    const float filter = splats.antialiased ? 0.1f : 0.3f;
    float a = a_raw + filter;
    float c = c_raw + filter;
    float aa_factor = 1.0f;
    if (splats.antialiased) {
        const float det_orig = a_raw * c_raw - b * b;
        const float det_blur = a * c - b * b;
        if (!(det_blur > 0.0f) || !std::isfinite(det_blur))
            return false;
        aa_factor = det_orig > 0.0f ? std::sqrt(std::max(0.0f, det_orig / det_blur)) : 0.0f;
        if (!(aa_factor > 0.0f) || !std::isfinite(aa_factor))
            return false;
    }

    if (easy3d::is_nan(a) || easy3d::is_nan(b) || easy3d::is_nan(c) || a <= 0.0f || c <= 0.0f)
        return false;

    const float mid = 0.5f * (a + c);
    const float half_diff = 0.5f * (a - c);
    const float disc = std::sqrt(std::max(0.0f, half_diff * half_diff + b * b));
    const float lambda1 = std::max(1e-6f, mid + disc);
    const float lambda2 = std::max(1e-6f, mid - disc);
    float radius1 = 3.0f * std::sqrt(lambda1);
    float radius2 = 3.0f * std::sqrt(lambda2);
    if (!(radius1 > 0.0f) || !(radius2 > 0.0f) ||
        easy3d::is_nan(radius1) || easy3d::is_nan(radius2))
        return false;

    // Match SuperSplat's screen-size clamp: a projected 3-sigma radius is
    // limited to 3/sqrt(8) * min(1024, min(width, height)), which clamps the
    // drawn half-extent to min(1024, min(width, height)). Extreme near-camera
    // splats then cannot extend off-screen and tint the whole frame.
    const float vmin = std::min(1024.0f, std::min(float(frame.width), float(frame.height)));
    const float max_radius_limit = 3.0f * vmin / std::sqrt(8.0f);
    const float max_radius_unclamped = std::max(radius1, radius2);
    if (!(max_radius_unclamped > 0.0f) || easy3d::is_nan(max_radius_unclamped))
        return false;
    if (max_radius_unclamped > max_radius_limit) {
        const float scale = max_radius_limit / max_radius_unclamped;
        radius1 *= scale;
        radius2 *= scale;
    }

    const float max_radius = std::max(radius1, radius2);
    if (screen_x + max_radius < 0.0f || screen_x - max_radius > frame.width ||
        screen_y + max_radius < 0.0f || screen_y - max_radius > frame.height)
        return false;

    const float theta = 0.5f * std::atan2(2.0f * b, a - c);
    const float ct = std::cos(theta);
    const float st = std::sin(theta);

    projected.depth = depth;
    projected.ndc_z = ndc_z;
    projected.center = easy3d::vec2(screen_x, screen_y);
    projected.axis1 = easy3d::vec2(ct * radius1, st * radius1);
    projected.axis2 = easy3d::vec2(-st * radius2, ct * radius2);
    projected.opacity = opacity * aa_factor;
    return true;
}

bool splat_math::pick_splat(const SplatData &splats, const FrameView &frame,
                            const easy3d::vec2 &pixel, float &depth_01) {
    if (splats.empty() || !(frame.width > 0.0f) || !(frame.height > 0.0f) ||
        !std::isfinite(pixel.x) || !std::isfinite(pixel.y) ||
        pixel.x < 0.0f || pixel.y < 0.0f || pixel.x >= frame.width || pixel.y >= frame.height)
        return false;
    const float edge = std::exp(-4.5f);
    const float min_alpha = 1.0f / 255.0f;
    const float pixel_scale = std::max(0.5f * frame.width * std::abs(frame.projection(0, 0)),
                                       0.5f * frame.height * std::abs(frame.projection(1, 1)));
    const float vmin = std::min(1024.0f, std::min(frame.width, frame.height));
    const float max_radius = 3.0f * vmin / std::sqrt(8.0f) + 2.0f;
    bool found = false;
    float best_depth = 0.0f;
    float best_ndc_z = 0.0f;
    for (std::size_t i = 0; i < splats.size(); ++i) {
        const easy3d::vec3 &position = splats.positions[i];
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
            continue;
        const easy3d::vec4 view_pos = frame.view * easy3d::vec4(position, 1.0f);
        const float view_depth = -view_pos.z;
        if (!std::isfinite(view_depth) || view_depth <= frame.near_plane)
            continue;
        const easy3d::vec4 clip = frame.projection * view_pos;
        if (!(clip.w > 1e-6f) || !std::isfinite(clip.x) || !std::isfinite(clip.y))
            continue;
        const float screen_x = (clip.x / clip.w * 0.5f + 0.5f) * frame.width;
        const float screen_y = (0.5f - clip.y / clip.w * 0.5f) * frame.height;
        const SymmetricCovariance &cov = splats.covariances[i];
        const float trace = cov.xx + cov.yy + cov.zz;
        if (!std::isfinite(trace) || trace < 0.0f)
            continue;
        const float radius_bound = std::min(
                max_radius, pixel_scale * 3.0f * std::sqrt(trace) / clip.w + 2.0f);
        if (std::abs(pixel.x - screen_x) > radius_bound || std::abs(pixel.y - screen_y) > radius_bound)
            continue;

        ProjectedSplat projected;
        if (!project_splat(splats, i, frame, projected))
            continue;
        if (found && projected.depth >= best_depth)
            continue;
        const float dx = pixel.x - projected.center.x;
        const float dy = pixel.y - projected.center.y;
        const float axis1_len2 = easy3d::dot(projected.axis1, projected.axis1);
        const float axis2_len2 = easy3d::dot(projected.axis2, projected.axis2);
        if (!(axis1_len2 > 1e-12f) || !(axis2_len2 > 1e-12f))
            continue;
        const float u = (dx * projected.axis1.x + dy * projected.axis1.y) / axis1_len2;
        const float v = (dx * projected.axis2.x + dy * projected.axis2.y) / axis2_len2;
        const float r2 = u * u + v * v;
        if (!(r2 < 1.0f))
            continue;
        const float alpha = projected.opacity * (std::exp(-4.5f * r2) - edge) / (1.0f - edge);
        if (!(alpha >= min_alpha))
            continue;
        best_depth = projected.depth;
        best_ndc_z = projected.ndc_z;
        found = true;
    }
    if (!found)
        return false;
    depth_01 = best_ndc_z * 0.5f + 0.5f;
    return std::isfinite(depth_01) && depth_01 >= 0.0f && depth_01 <= 1.0f;
}

void splat_math::project_splats(const SplatData &splats,
                                const FrameView &frame, int active_sh_degree,
                                std::vector<ProjectedSplat> &projected,
                                BuildTimings &timings) {
    using Clock = std::chrono::steady_clock;
    timings = BuildTimings();
    projected.clear();
    if (projected.capacity() < splats.size())
        projected.reserve(splats.size());

    const auto projection_start = Clock::now();
    for (std::size_t i = 0; i < splats.size(); ++i) {
        ProjectedSplat item;
        if (project_splat(splats, i, frame, item)) {
            item.id = static_cast<std::uint32_t>(i);
            projected.push_back(item);
        }
    }
    timings.projection_ms = splat_timing::elapsed_ms(projection_start, Clock::now());

    if (projected.empty())
        return;

    const auto sh_start = Clock::now();
    for (ProjectedSplat &item : projected)
        item.color = evaluate_sh(splats, item.id, active_sh_degree, frame.camera_position);
    timings.sh_ms = splat_timing::elapsed_ms(sh_start, Clock::now());

    // CPU depth sort: far splats first, near splats last. Equal depths use the
    // original splat index as a deterministic tie-break.
    const auto sort_start = Clock::now();
    std::sort(projected.begin(), projected.end(),
              [](const ProjectedSplat &lhs, const ProjectedSplat &rhs) {
                  if (lhs.depth != rhs.depth)
                      return lhs.depth > rhs.depth;
                  return lhs.id < rhs.id;
              });
    timings.sort_ms = splat_timing::elapsed_ms(sort_start, Clock::now());
}
