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

#include <easy3d/renderer/render_device.h>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace easy3d {
    namespace graphics {
        void DrawCommand::set_depth_range(const vec2 &range) {
            const auto encode = [](float value) -> std::uint16_t {
                if (!(value >= 0.0f && value <= 1.0f))
                    return 0x8000;
                return static_cast<std::uint16_t>(std::lround(value * 32767.0f));
            };
            depth_range_min = encode(range.x);
            depth_range_max = encode(range.y);
        }

        vec2 DrawCommand::depth_range() const {
            const auto decode = [](std::uint16_t value) -> float {
                return value == 0x8000 ? std::numeric_limits<float>::quiet_NaN()
                                       : float(value) / 32767.0f;
            };
            return vec2(decode(depth_range_min), decode(depth_range_max));
        }

        PointData::PointData(std::vector<vec3> positions, std::vector<uint32_t> ids, uint32_t count)
            : positions_(std::move(positions)), source_ids_(std::move(ids)), source_count_(count) {
            if (positions_.size() > UINT32_MAX)
                throw std::invalid_argument("too many point positions");
            if (source_ids_.empty()) {
                source_ids_.resize(positions_.size());
                for (size_t i = 0; i < positions_.size(); ++i)
                    source_ids_[i] = uint32_t(i);
            }
            if (source_ids_.size() != positions_.size())
                throw std::invalid_argument("one source ID is required per point");
            if (!source_count_)
                source_count_ = uint32_t(positions_.size());
            for (auto id : source_ids_)
                if (id >= source_count_)
                    throw std::invalid_argument("point source ID outside source slots");
        }
        Geometry::Geometry(std::vector<Vertex> vertices,
                           std::vector<std::uint32_t> indices,
                           Topology topology,
                           std::vector<std::uint32_t> ids,
                           std::shared_ptr<const PointData> points)
            : vertices_(std::move(vertices)), indices_(std::move(indices)), topology_(topology),
              primitive_ids_(std::move(ids)) {
            if (topology != Topology::triangles && topology != Topology::lines && topology != Topology::points)
                throw std::invalid_argument("unknown primitive topology");
            const auto count = indices_.empty() ? vertices_.size() : indices_.size();
            const unsigned size = topology == Topology::triangles ? 3 : topology == Topology::lines ? 2 : 1;
            if (count % size || count > std::numeric_limits<std::uint32_t>::max())
                throw std::invalid_argument("invalid primitive element count: " + std::to_string(count) +
                                            " elements for topology " + std::to_string(int(topology)));
            if (!primitive_ids_.empty() && primitive_ids_.size() != count / size)
                throw std::invalid_argument("one ID is required per primitive");
            for (auto index : indices_)
                if (index >= vertices_.size())
                    throw std::out_of_range("geometry index out of range");
            for (const auto &v : vertices_) {
                for (int i = 0; i < 3; ++i) {
                    if (!std::isfinite(v.position[i]) && (topology != Topology::points || !points))
                        throw std::invalid_argument("non-finite vertex");
                    if (!std::isfinite(v.normal[i]))
                        throw std::invalid_argument("non-finite vertex normal");
                }
                for (int i = 0; i < 4; ++i)
                    if (!std::isfinite(v.color[i]) || !std::isfinite(v.highlight[i]))
                        throw std::invalid_argument("non-finite color/highlight");
                if (v.highlight.w < 0 || v.highlight.w > 1)
                    throw std::invalid_argument("highlight strength must be in [0,1]");
                for (int i = 0; i < 2; ++i)
                    if (!std::isfinite(v.texcoord[i]))
                        throw std::invalid_argument("non-finite texture coordinate");
            }
            for (auto id : primitive_ids_)
                if (id == UINT32_MAX)
                    throw std::invalid_argument("UINT32_MAX is reserved for background");
            if (topology_ == Topology::points) {
                if (points) {
                    if (points->positions().size() != count)
                        throw std::invalid_argument("point resource count does not match geometry");
                    for (size_t i = 0; i < count; ++i) {
                        const auto index = indices_.empty() ? uint32_t(i) : indices_[i];
                        const auto &position = points->positions()[i];
                        const auto &vertex = vertices_[index].position;
                        bool matches = true;
                        for (int axis = 0; axis < 3; ++axis)
                            matches &= position[axis] == vertex[axis] ||
                                       (!std::isfinite(position[axis]) && !std::isfinite(vertex[axis]));
                        if (!matches)
                            throw std::invalid_argument("point resource does not match point geometry");
                    }
                    point_data_ = std::move(points);
                } else {
                    if (vertices_.size() > UINT32_MAX)
                        throw std::invalid_argument("too many point source slots");
                    std::vector<vec3> positions;
                    std::vector<uint32_t> sources;
                    positions.reserve(count);
                    sources.reserve(count);
                    for (size_t i = 0; i < count; ++i) {
                        const auto index = indices_.empty() ? uint32_t(i) : indices_[i];
                        positions.push_back(vertices_[index].position);
                        sources.push_back(index);
                    }
                    point_data_ = std::make_shared<PointData>(std::move(positions), std::move(sources),
                                                              uint32_t(vertices_.size()));
                }
            } else if (points)
                throw std::invalid_argument("point resources require point geometry");
        }
        mat4 screen_space_projection(std::uint32_t width, std::uint32_t height) {
            if (!width || !height)
                throw std::invalid_argument("screen-space projection requires positive dimensions");
            mat4 result = mat4::identity();
            result(0, 0) = 2.0f / width;
            result(1, 1) = -2.0f / height;
            result(0, 3) = -1;
            result(1, 3) = 1;
            return result;
        }
        SplatCloud::SplatCloud(std::vector<vec3> positions,
                               std::vector<SplatCovariance> covariances,
                               std::vector<float> opacities,
                               std::vector<float> sh,
                               int sh_coefficients_per_channel,
                               bool antialiased)
            : positions_(std::move(positions)),
              covariances_(std::move(covariances)),
              opacities_(std::move(opacities)),
              sh_(std::move(sh)),
              sh_coefficients_per_channel_(sh_coefficients_per_channel),
              antialiased_(antialiased) {
            if (sh_coefficients_per_channel != 0 && sh_coefficients_per_channel != 3 &&
                sh_coefficients_per_channel != 8 && sh_coefficients_per_channel != 15)
                throw std::invalid_argument("invalid splat SH coefficient count");
            if (positions_.empty() || covariances_.size() != positions_.size() ||
                opacities_.size() != positions_.size())
                throw std::invalid_argument("splat arrays must be non-empty and have matching sizes");
            if (positions_.size() > std::numeric_limits<std::uint32_t>::max())
                throw std::invalid_argument("splat count exceeds 32-bit indexing");
            const std::size_t stride = static_cast<std::size_t>(sh_floats_per_splat());
            if (positions_.size() > std::numeric_limits<std::size_t>::max() / stride ||
                sh_.size() != positions_.size() * stride)
                throw std::invalid_argument("splat SH data does not match splat count and SH degree");
        }

        Image::Image(std::uint32_t width, std::uint32_t height, std::vector<unsigned char> rgba, Sampler sampler)
            : width_(width), height_(height), rgba_(std::move(rgba)), sampler_(sampler) {
            if ((sampler.wrap != TextureWrap::clamp_to_edge && sampler.wrap != TextureWrap::repeat) ||
                (sampler.filter != TextureFilter::nearest && sampler.filter != TextureFilter::linear))
                throw std::invalid_argument("invalid texture sampler");
            if (!width || !height || std::uint64_t(width) * height > std::numeric_limits<std::size_t>::max() / 4 ||
                rgba_.size() != std::uint64_t(width) * height * 4)
                throw std::invalid_argument("invalid RGBA8 image dimensions or storage");
        }

        ScenePixel RenderDevice::sample_pixel(std::uint32_t width,
                                              std::uint32_t height,
                                              const std::vector<DrawCommand> &commands,
                                              std::uint32_t x,
                                              std::uint32_t y) {
            if (x >= width || y >= height)
                throw std::out_of_range("scene sample pixel is outside the target");
            const SceneSample sample = sample_region(width, height, commands, x, y, 1, 1, true);
            ScenePixel result;
            if (!sample.ids.empty())
                result.id = sample.ids[0];
            if (!sample.depth.empty())
                result.depth = sample.depth[0];
            return result;
        }

        std::vector<FrameImage::Id> RenderDevice::sample_ids(std::uint32_t width,
                                                             std::uint32_t height,
                                                             const std::vector<DrawCommand> &commands,
                                                             std::uint32_t x,
                                                             std::uint32_t y,
                                                             std::uint32_t region_width,
                                                             std::uint32_t region_height) {
            return sample_region(width, height, commands, x, y, region_width, region_height, false).ids;
        }
    } // namespace graphics
} // namespace easy3d
