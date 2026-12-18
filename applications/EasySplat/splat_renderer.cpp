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

#include "splat_renderer.h"
#include "splat_timing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

SplatRenderer::SplatRenderer(Mode mode) : mode_(mode) {
    if (mode_ == Mode::cpu_reference)
        build_splat_texture();
}

namespace {

std::shared_ptr<const easy3d::graphics::SplatCloud> make_splat_cloud(const SplatModel &model) {
    const splat_math::SplatData &data = model.data();
    std::vector<easy3d::graphics::SplatCovariance> covariances;
    covariances.reserve(data.covariances.size());
    for (const splat_math::SymmetricCovariance &source : data.covariances) {
        easy3d::graphics::SplatCovariance target;
        target.xx = source.xx;
        target.xy = source.xy;
        target.xz = source.xz;
        target.yy = source.yy;
        target.yz = source.yz;
        target.zz = source.zz;
        covariances.push_back(target);
    }
    return std::make_shared<easy3d::graphics::SplatCloud>(
            data.positions, std::move(covariances), data.opacities, data.sh,
            data.sh_coefficients_per_channel, data.antialiased);
}

} // namespace

void SplatRenderer::build_splat_texture() {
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

bool SplatRenderer::update_overlay(const SplatModel &model,
                                   int framebuffer_width, int framebuffer_height,
                                   const easy3d::mat4 &view, const easy3d::mat4 &projection,
                                   const easy3d::vec3 &camera_position,
                                   std::vector<easy3d::graphics::DrawCommand> &commands) {
    commands.clear();

    if (framebuffer_width <= 0 || framebuffer_height <= 0)
        return false;

    const std::uint64_t revision = model.revision();
    if (model.empty()) {
        if (cache_valid_ && cached_model_ == &model && revision == cached_revision_)
            return false;
        cached_model_ = &model;
        cached_revision_ = revision;
        cache_valid_ = true;
        build_timings_ = BuildTimings();
        return true;
    }

    if (cache_valid_ && cached_model_ == &model && revision == cached_revision_ &&
        framebuffer_width == cached_width_ &&
        framebuffer_height == cached_height_ &&
        view == cached_view_ && projection == cached_projection_ &&
        camera_position == cached_camera_position_)
        return false;

    cached_model_ = &model;
    cached_revision_ = revision;
    cached_view_ = view;
    cached_projection_ = projection;
    cached_camera_position_ = camera_position;
    cached_width_ = framebuffer_width;
    cached_height_ = framebuffer_height;
    cache_valid_ = true;

    if (mode_ == Mode::gpu) {
        using Clock = std::chrono::steady_clock;
        build_timings_ = BuildTimings();
        if (!splat_cloud_ || cloud_model_ != &model ||
            cloud_data_revision_ != model.data_revision()) {
            const auto start = Clock::now();
            splat_cloud_ = make_splat_cloud(model);
            cloud_model_ = &model;
            cloud_data_revision_ = model.data_revision();
            build_timings_.geometry_ms = splat_timing::elapsed_ms(start, Clock::now());
        }
        easy3d::graphics::DrawCommand command;
        command.splats = splat_cloud_;
        command.color = easy3d::vec4(1.0f);
        command.overlay = true;
        // Splat centers test scene depth, but splats never write depth or picking IDs.
        command.overlay_depth_test = true;
        command.splat_view = view;
        command.splat_projection = projection;
        command.splat_camera_position = camera_position;
        command.splat_near_plane = splat_math::make_frame_view(
                framebuffer_width, framebuffer_height, view, projection, camera_position).near_plane;
        command.splat_sh_degree = model.active_sh_degree();
        commands.push_back(std::move(command));
        return true;
    }

    commands = build_overlay(model, framebuffer_width, framebuffer_height,
                             view, projection, camera_position);
    return true;
}

std::vector<easy3d::graphics::DrawCommand> SplatRenderer::build_overlay(
        const SplatModel &model,
        int framebuffer_width, int framebuffer_height,
        const easy3d::mat4 &view, const easy3d::mat4 &projection,
        const easy3d::vec3 &camera_position) {
    build_timings_ = BuildTimings();
    if (!splat_texture_)
        return {};

    const splat_math::FrameView frame = splat_math::make_frame_view(
            framebuffer_width, framebuffer_height, view, projection, camera_position);
    splat_math::project_splats(model.data(), frame, model.active_sh_degree(),
                               projected_, build_timings_.math);

    if (projected_.empty())
        return {};

    using Clock = std::chrono::steady_clock;
    const auto geometry_start = Clock::now();

    std::vector<easy3d::graphics::Vertex> vertices;
    std::vector<std::uint32_t> indices;
    vertices.reserve(projected_.size() * 4);
    indices.reserve(projected_.size() * 6);

    const auto add_vertex = [&](const easy3d::vec2 &position, float z, float u, float v,
                                const easy3d::vec4 &color) {
        easy3d::graphics::Vertex vertex;
        vertex.position = easy3d::vec3(position.x, position.y, z);
        vertex.color = color;
        vertex.texcoord = easy3d::vec2(u, v);
        vertices.push_back(vertex);
    };

    for (const splat_math::ProjectedSplat &splat : projected_) {
        if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) - 4)
            break;
        const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
        const easy3d::vec4 color(splat.color.x, splat.color.y, splat.color.z, splat.opacity);

        const easy3d::vec2 p0 = splat.center - splat.axis1 - splat.axis2;
        const easy3d::vec2 p1 = splat.center + splat.axis1 - splat.axis2;
        const easy3d::vec2 p2 = splat.center + splat.axis1 + splat.axis2;
        const easy3d::vec2 p3 = splat.center - splat.axis1 + splat.axis2;

        add_vertex(p0, splat.ndc_z, 0.0f, 0.0f, color);
        add_vertex(p1, splat.ndc_z, 1.0f, 0.0f, color);
        add_vertex(p2, splat.ndc_z, 1.0f, 1.0f, color);
        add_vertex(p3, splat.ndc_z, 0.0f, 1.0f, color);

        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        indices.push_back(base + 0);
        indices.push_back(base + 2);
        indices.push_back(base + 3);
    }

    build_timings_.geometry_ms = splat_timing::elapsed_ms(geometry_start, Clock::now());

    auto geometry = std::make_shared<easy3d::graphics::Geometry>(
            std::move(vertices), std::move(indices), easy3d::graphics::Topology::triangles);

    easy3d::graphics::DrawCommand command;
    command.geometry = std::move(geometry);
    command.texture = splat_texture_;
    command.color = easy3d::vec4(1.0f);
    command.overlay = true;
    // Test splat centers against scene depth, but never write depth or picking IDs.
    command.overlay_depth_test = true;
    command.model_view_projection = easy3d::graphics::screen_space_projection(
            static_cast<std::uint32_t>(framebuffer_width),
            static_cast<std::uint32_t>(framebuffer_height));

    std::vector<easy3d::graphics::DrawCommand> commands;
    commands.push_back(std::move(command));
    return commands;
}
