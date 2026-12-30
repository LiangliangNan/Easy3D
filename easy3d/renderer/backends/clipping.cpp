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

#include <easy3d/renderer/backends/clipping.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/manipulated_frame.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/shape.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace easy3d {
    namespace graphics {
        std::vector<vec4> effective_clipping_planes(const std::vector<vec4> &settings_planes,
                                                    const ClippingPlane &global_plane) {
            if (!global_plane.is_enabled())
                return normalize_clipping_planes(settings_planes);
            const vec3 n = global_plane.normal(), c = global_plane.center();
            // Keep the negative-normal halfspace,
            // or a slab ending at the plane, rather than the opposite public Plane3.
            std::vector<vec4> planes{vec4(-n, dot(n, c))};
            if (global_plane.cross_section())
                planes.push_back(vec4(n, -dot(n, c) +
                                          global_plane.cross_section_width() * global_plane.scene_radius()));
            return normalize_clipping_planes(planes);
        }

        std::vector<DrawCommand> clipping_guide_commands(const Camera &cam, int width, int height) {
            const ClippingPlane &plane = *ClippingPlane::instance();
            if (!plane.is_enabled() || !plane.is_visible() || width <= 0 || height <= 0 || !plane.manipulator())
                return {};
            const float radius = plane.scene_radius();
            const std::vector<vec3> corners{vec3(-radius, -radius, 0), vec3(radius, -radius, 0),
                                            vec3(radius, radius, 0), vec3(-radius, radius, 0)};
            std::vector<Vertex> vertices;
            for (unsigned i : {0u, 1u, 2u, 0u, 2u, 3u}) {
                Vertex vertex;
                vertex.position = corners[i];
                vertices.push_back(vertex);
            }
            const mat4 mvp = cam.model_view_projection_matrix() * plane.manipulator()->frame()->matrix();
            DrawCommand fill;
            fill.geometry = std::make_shared<Geometry>(std::move(vertices));
            fill.model_view_projection = mvp;
            fill.color = plane.color();
            fill.object_id = UINT32_MAX;
            fill.overlay = fill.overlay_depth_test = true;

            const std::vector<vec3> edges{corners[0], corners[1], corners[1], corners[2],
                                          corners[2], corners[3], corners[3], corners[0]};
            auto wire = shape::draw_lines_3d(edges, std::vector<vec3>(8, vec3(1)), mvp,
                                             unsigned(width), unsigned(height));
            wire.color = plane.color();
            wire.object_id = UINT32_MAX;
            return {fill, wire};
        }

        std::vector<vec4> normalize_clipping_planes(const std::vector<vec4> &planes) {
            if (planes.size() > 2)
                throw std::invalid_argument("at most two clipping planes are supported");
            std::vector<vec4> result;
            for (const auto &p : planes) {
                for (unsigned i = 0; i < 4; ++i)
                    if (!std::isfinite(p[i]))
                        throw std::invalid_argument("non-finite clipping plane");
                const double length = std::sqrt(double(p.x) * p.x + double(p.y) * p.y + double(p.z) * p.z);
                if (length == 0)
                    throw std::invalid_argument("clipping plane normal must be nonzero");
                vec4 normalized;
                for (unsigned i = 0; i < 4; ++i) {
                    normalized[i] = float(p[i] / length);
                    if (!std::isfinite(normalized[i]))
                        throw std::invalid_argument("clipping plane normalization overflow");
                }
                result.push_back(normalized);
            }
            return result;
        }
        namespace internal {
            std::vector<ClipPlane> object_clip_planes(const DrawCommand &command) {
                std::vector<ClipPlane> result;
                if (!command.object_clipping_planes.empty()) {
                    for (const auto &p : command.object_clipping_planes)
                        result.push_back({double(p[0]), double(p[1]), double(p[2]), double(p[3])});
                    return result;
                }
                for (const auto &p : command.clipping_planes) {
                    ClipPlane local{};
                    for (unsigned col = 0; col < 4; ++col)
                        for (unsigned row = 0; row < 4; ++row)
                            local[col] += double(command.model_view(row, col)) * p[row];
                    result.push_back(local);
                }
                return result;
            }

            DrawCommand clip_draw(const DrawCommand &source) {
                DrawCommand result = source;
                if (source.overlay || (source.clipping_planes.empty() && source.object_clipping_planes.empty()))
                    return result;
                const auto &geometry = *source.geometry;
                const auto topology = geometry.topology();
                const unsigned stride = topology == Topology::triangles ? 3 : topology == Topology::lines ? 2 : 1;
                const bool analytic = (topology == Topology::points && source.point_style != PointStyle::plain) ||
                                      (topology == Topology::lines && source.line_style != LineStyle::plain);
                // Analytic surfaces retain their proxy geometry and clip actual hits in the
                // fragment shader. The optional whole-primitive policy also tests controls.
                if (analytic && !source.discard_clipped_primitives)
                    return result;
                const bool bake =
                    source.lighting && !source.material_lighting && !analytic && topology != Topology::points;
                // The clip cache keys on exactly these halfspaces, so both paths derive them here.
                const std::vector<ClipPlane> planes = object_clip_planes(source);
                auto distance = [](const Vertex &v, const std::array<double, 4> &p) {
                    return p[0] * v.position.x + p[1] * v.position.y + p[2] * v.position.z + p[3];
                };
                auto interpolate = [](const Vertex &a, const Vertex &b, double t) {
                    Vertex v;
                    for (unsigned i = 0; i < 3; ++i) {
                        v.position[i] = float((1 - t) * a.position[i] + t * b.position[i]);
                        v.normal[i] = float((1 - t) * a.normal[i] + t * b.normal[i]);
                    }
                    for (unsigned i = 0; i < 4; ++i)
                        v.color[i] = float((1 - t) * a.color[i] + t * b.color[i]);
                    for (unsigned i = 0; i < 2; ++i)
                        v.texcoord[i] = float((1 - t) * a.texcoord[i] + t * b.texcoord[i]);
                    v.highlight = a.highlight; // selection is constant within each primitive
                    return v;
                };
                const auto &indices = geometry.indices();
                const auto &source_vertices = geometry.vertices();
                const auto &primitive_ids = geometry.primitive_ids();
                const bool indexed = !indices.empty();
                const auto count = indexed ? indices.size() : source_vertices.size();
                std::vector<Vertex> vertices;
                std::vector<uint32_t> ids;
                vertices.reserve(count);
                ids.reserve(count / stride);
                // Reusing the polygon scratch buffers matters: one allocation per primitive
                // dominated the cost of dragging the plane.
                std::vector<Vertex> polygon, clipped;
                polygon.reserve(2 * stride + 4);
                clipped.reserve(2 * stride + 4);
                const vec3 bake_light = normalize(vec3(.3f, .5f, 1));
                for (size_t i = 0; i < count; i += stride) {
                    polygon.clear();
                    bool rejected = false;
                    for (unsigned j = 0; j < stride; ++j) {
                        auto v = source_vertices[indexed ? indices[i + j] : i + j];
                        if (bake) {
                            const auto n = source.normal_matrix * v.normal;
                            if (dot(n, n) > 0) {
                                const float diffuse = .2f + .8f * std::abs(dot(normalize(n), bake_light));
                                for (unsigned c = 0; c < 3; ++c)
                                    v.color[c] *= diffuse;
                            }
                        }
                        for (const auto &p : planes)
                            if (distance(v, p) < 0)
                                rejected = true;
                        polygon.push_back(v);
                    }
                    const auto id = primitive_ids.empty() ? uint32_t(i / stride) : primitive_ids[i / stride];
                    if (source.discard_clipped_primitives || stride == 1) {
                        if (!rejected) {
                            vertices.insert(vertices.end(), polygon.begin(), polygon.end());
                            ids.push_back(id);
                        }
                        continue;
                    }
                    if (stride == 2) {
                        double lo = 0, hi = 1;
                        for (const auto &p : planes) {
                            const double a = distance(polygon[0], p), b = distance(polygon[1], p);
                            if (a < 0 && b < 0) {
                                lo = 1;
                                hi = 0;
                                break;
                            }
                            if (a < 0)
                                lo = std::max(lo, a / (a - b));
                            if (b < 0)
                                hi = std::min(hi, a / (a - b));
                        }
                        if (lo <= hi) {
                            vertices.push_back(interpolate(polygon[0], polygon[1], lo));
                            vertices.push_back(interpolate(polygon[0], polygon[1], hi));
                            ids.push_back(id);
                        }
                    } else {
                        for (const auto &p : planes) {
                            if (polygon.empty())
                                break;
                            clipped.clear();
                            auto a = polygon.back();
                            auto da = distance(a, p);
                            for (const auto &b : polygon) {
                                const double db = distance(b, p);
                                if ((da < 0) != (db < 0))
                                    clipped.push_back(interpolate(a, b, da / (da - db)));
                                if (db >= 0)
                                    clipped.push_back(b);
                                a = b;
                                da = db;
                            }
                            polygon.swap(clipped);
                        }
                        for (size_t j = 1; j + 1 < polygon.size(); ++j) {
                            vertices.push_back(polygon[0]);
                            vertices.push_back(polygon[j]);
                            vertices.push_back(polygon[j + 1]);
                            ids.push_back(id);
                        }
                    }
                }
                result.geometry =
                    std::make_shared<Geometry>(std::move(vertices), std::vector<uint32_t>{}, topology, std::move(ids));
                if (bake)
                    result.lighting = false; // interpolate original vertex lighting, not newly normalized cut normals
                return result;
            }
        } // namespace internal
    } // namespace graphics
} // namespace easy3d
