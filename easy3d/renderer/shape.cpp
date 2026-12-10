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

#include <easy3d/renderer/shape.h>
#include <cmath>
namespace easy3d { namespace shape {
        void create_grid(int x_steps, int y_steps, std::vector<vec3> &points, float depth, float scale) {
            // Horizontal lines
            float x = scale * 0.5f * static_cast<float>(x_steps - 1);
            float y = -scale * 0.5f * static_cast<float>(y_steps - 1);
            for (int i = 0; i < y_steps; i++) {
                points.emplace_back(vec3(-x, y, depth));
                points.emplace_back(vec3(x, y, depth));
                y += scale;
            }

            // Vertical lines
            x = -scale * 0.5f * (float) (x_steps - 1);
            y = scale * 0.5f * (float) (y_steps - 1);
            for (int i = 0; i < x_steps; i++) {
                points.emplace_back(vec3(x, -y, depth));
                points.emplace_back(vec3(x, y, depth));
                x += scale;
            }
        }


        void create_box(std::vector<vec3> &points, std::vector<vec3> &colors, bool abstracted) {
            points.clear();
            colors.clear();

            const float min_coord = -0.5f;
            const float max_coord = 0.5f;
            vec3 red(1, 0, 0), green(0, 1, 0), blue(0, 0, 1);

            std::vector<vec3> vts = {
                    vec3(min_coord, min_coord, min_coord), // 0
                    vec3(max_coord, min_coord, min_coord), // 1
                    vec3(max_coord, max_coord, min_coord), // 2
                    vec3(min_coord, max_coord, min_coord), // 3
                    vec3(min_coord, min_coord, max_coord), // 4
                    vec3(max_coord, min_coord, max_coord), // 5
                    vec3(max_coord, max_coord, max_coord), // 6
                    vec3(min_coord, max_coord, max_coord)  // 7
            };

            if (abstracted) {
                const float ratio = 0.2f;
                points = {
                        vts[0], vts[0] + red * ratio, vts[1], vts[1] - red * ratio, vts[1], vts[1] + green * ratio,
                        vts[2], vts[2] - green * ratio, vts[2], vts[2] - red * ratio, vts[3], vts[3] + red * ratio,
                        vts[3], vts[3] - green * ratio, vts[0], vts[0] + green * ratio, vts[4], vts[4] + red * ratio,
                        vts[5], vts[5] - red * ratio, vts[5], vts[5] + green * ratio, vts[6], vts[6] - green * ratio,
                        vts[6], vts[6] - red * ratio, vts[7], vts[7] + red * ratio, vts[7], vts[7] - green * ratio,
                        vts[4], vts[4] + green * ratio, vts[0], vts[0] + blue * ratio, vts[1], vts[1] + blue * ratio,
                        vts[2], vts[2] + blue * ratio, vts[3], vts[3] + blue * ratio, vts[4], vts[4] - blue * ratio,
                        vts[5], vts[5] - blue * ratio, vts[6], vts[6] - blue * ratio, vts[7], vts[7] - blue * ratio
                };
                colors = {
                        red, red, red, red, green, green, green, green, red, red, red, red, green, green, green, green,
                        red, red, red, red, green, green, green, green, red, red, red, red, green, green, green, green,
                        blue, blue, blue, blue, blue, blue, blue, blue, blue, blue, blue, blue, blue, blue, blue, blue
                };
            } else {
                points = {
                        vts[0], vts[1], vts[1], vts[2], vts[2], vts[3], vts[3], vts[0],
                        vts[4], vts[5], vts[5], vts[6], vts[6], vts[7], vts[7], vts[4],
                        vts[0], vts[4], vts[1], vts[5], vts[2], vts[6], vts[3], vts[7]
                };
                colors = {
                        red, red, green, green, red, red, green, green,
                        red, red, green, green, red, red, green, green,
                        blue, blue, blue, blue, blue, blue, blue, blue
                };
            }
        }


        void create_circle(int slices, std::vector<vec3> &points, std::vector<unsigned int> &indices) {
            points.clear();
            indices.clear();

            // Compute vertex position of the body
            const auto step_theta = static_cast<float>(2.0 * M_PI / slices);
            for (int i = 0; i < slices; ++i) {
                const float angle = static_cast<float>(i) * step_theta;
                const float x = std::cos(angle);
                const float y = std::sin(angle);
                points.emplace_back(vec3(x, y, 0.f));

                indices.push_back(i);
                indices.push_back((i + 1) % slices);
            }
        }


        void create_sphere(
                const vec3 &center, double radius, int slices, int stacks, const vec3 &color,
                std::vector<vec3> &points, std::vector<vec3> &normals, std::vector<vec3> &colors) {
            create_checker_sphere(center, radius, slices, stacks, 1, color, color, points, normals, colors);
        }


        void create_checker_sphere(
                const vec3 &center, double radius, int slices, int stacks, int checker_size,
                const vec3 &color1, const vec3 &color2,
                std::vector<vec3> &points, std::vector<vec3> &normals, std::vector<vec3> &colors) {
            for (int u = 0; u < slices; u += 1) {
                double theta1 = u * 2.0 * M_PI / slices;
                double theta2 = (u + 1) * 2.0 * M_PI / slices;
                for (int v = 0; v < stacks; v++) {
                    double phi1 = v * M_PI / stacks - M_PI / 2.0;
                    double phi2 = (v + 1) * M_PI / stacks - M_PI / 2.0;

                    double x11 = radius * std::cos(theta1) * std::cos(phi1);
                    double y11 = radius * std::sin(theta1) * std::cos(phi1);
                    double z11 = radius * std::sin(phi1);

                    double x12 = radius * std::cos(theta1) * std::cos(phi2);
                    double y12 = radius * std::sin(theta1) * std::cos(phi2);
                    double z12 = radius * std::sin(phi2);

                    double x21 = radius * std::cos(theta2) * std::cos(phi1);
                    double y21 = radius * std::sin(theta2) * std::cos(phi1);
                    double z21 = radius * std::sin(phi1);

                    double x22 = radius * std::cos(theta2) * std::cos(phi2);
                    double y22 = radius * std::sin(theta2) * std::cos(phi2);
                    double z22 = radius * std::sin(phi2);

                    // we generate triangle fans, but the renderer accept triangles only.
                    // so we collect vertices first, then we split the fan to triangles.
                    std::vector<vec3> fan;
                    fan.emplace_back(vec3(static_cast<float>(x11), static_cast<float>(y11), static_cast<float>(z11)));
                    if (v != 0)
                        fan.emplace_back(vec3(static_cast<float>(x21), static_cast<float>(y21), static_cast<float>(z21)));
                    fan.emplace_back(vec3(static_cast<float>(x22), static_cast<float>(y22), static_cast<float>(z22)));
                    if (v != stacks - 1)
                        fan.emplace_back(vec3(static_cast<float>(x12), static_cast<float>(y12), static_cast<float>(z12)));

                    int toggle = ((u / checker_size) ^ (v / checker_size)) & 1;
                    vec3 color = toggle ? color1 : color2;
                    if (fan.size() == 4) { // a quad
                        points.push_back(fan[0] + center);
                        normals.push_back(normalize(fan[0]));
                        points.push_back(fan[1] + center);
                        normals.push_back(normalize(fan[1]));
                        points.push_back(fan[2] + center);
                        normals.push_back(normalize(fan[2]));
                        points.push_back(fan[0] + center);
                        normals.push_back(normalize(fan[0]));
                        points.push_back(fan[2] + center);
                        normals.push_back(normalize(fan[2]));
                        points.push_back(fan[3] + center);
                        normals.push_back(normalize(fan[3]));
                        colors.insert(colors.end(), 6, color);
                    } else { // a triangle
                        for (const auto &p : fan) {
                            points.push_back(p + center);
                            normals.push_back(normalize(p));
                            colors.push_back(color);
                        }
                    }
                }
            }
        }


        void create_cylinder(double radius, int slices, const vec3 &s, const vec3 &t, const vec3 &color,
                             std::vector<vec3> &points, std::vector<vec3> &normals, std::vector<vec3> &colors) {
            // find a vector perpendicular to the direction
            const vec3 offset = t - s;
            const vec3 axis = normalize(offset);
            vec3 perp = geom::orthogonal(axis);
            perp.normalize();
            const vec3 p = s + perp * radius;
            const double angle_interval = 2.0 * M_PI / slices;
            for (int i = 0; i < slices; ++i) {
                double angle_a = i * angle_interval;
                double angle_b = (i + 1) * angle_interval;
                // the rotation axis is just the direction (i.e., passing through the original)
                const vec3 a = s + mat4::rotation(axis, static_cast<float>(angle_a)) * (p - s);
                const vec3 b = s + mat4::rotation(axis, static_cast<float>(angle_b)) * (p - s);
                const vec3 c = a + offset;
                const vec3 d = b + offset;
                const vec3 na = normalize(a - s);
                const vec3 nb = normalize(b - s);
                const vec3 nc = normalize(c - t);
                const vec3 nd = normalize(d - t);
                // triangle 1
                points.push_back(a);
                normals.push_back(na);
                colors.push_back(color);
                points.push_back(b);
                normals.push_back(nb);
                colors.push_back(color);
                points.push_back(c);
                normals.push_back(nc);
                colors.push_back(color);
                // triangle 2
                points.push_back(b);
                normals.push_back(nb);
                colors.push_back(color);
                points.push_back(d);
                normals.push_back(nd);
                colors.push_back(color);
                points.push_back(c);
                normals.push_back(nc);
                colors.push_back(color);
            }
        }


        void create_cone(double radius, int slices, const vec3 &s, const vec3 &t, const vec3 &color,
                         std::vector<vec3> &points, std::vector<vec3> &normals, std::vector<vec3> &colors) {
            // find a vector perpendicular to the direction
            const vec3 offset = t - s;
            const vec3 axis = normalize(offset);
            vec3 perp = geom::orthogonal(axis);
            perp.normalize();
            const vec3 p = s + perp * radius;
            const double angle_interval = 2.0 * M_PI / slices;
            for (int i = 0; i < slices; ++i) {
                double angle_a = i * angle_interval;
                double angle_b = (i + 1) * angle_interval;
                // the rotation axis is just the direction (i.e., passing through the original)
                const vec3 a = s + mat4::rotation(axis, static_cast<float>(angle_a)) * (p - s);
                const vec3 b = s + mat4::rotation(axis, static_cast<float>(angle_b)) * (p - s);
                const vec3 c = t;

                // na
                vec3 dir = a - t;
                dir.normalize();
                vec3 na = t + dir * dot(s - t, dir) - s;
                na.normalize();

                // nb
                dir = b - t;
                dir.normalize();
                vec3 nb = t + dir * dot(s - t, dir) - s;
                nb.normalize();

                // nc
                vec3 nc = cross(a - t, b - t);
                nc.normalize();

                points.push_back(a);
                normals.push_back(na);
                colors.push_back(color);
                points.push_back(b);
                normals.push_back(nb);
                colors.push_back(color);
                points.push_back(c);
                normals.push_back(nc);
                colors.push_back(color);
            }
        }


        void create_torus(double major_radius, double minor_radius, int major_slices, int minor_slices,
                          std::vector<vec3> &points, std::vector<vec3> &normals) {
            bool flip = false;
            const double twopi = 2.0 * M_PI;
            for (int i = 0; i < minor_slices; i++) {
                // QUAD STRIPs;
                std::vector<vec3> tmp_pts, tmp_nms;
                for (int j = 0; j <= major_slices; j++) {
                    for (int k = 1; k >= 0; k--) {
                        double s = (i + k) % minor_slices + 0.5;
                        double t = j % major_slices;

                        // Calculate point on surface
                        double x = (major_radius + minor_radius * std::cos(s * twopi / minor_slices)) *
                                std::cos(t * twopi / major_slices);
                        double y = minor_radius * std::sin(s * twopi / minor_slices);
                        double z = (major_radius + minor_radius * cos(s * twopi / minor_slices)) *
                                std::sin(t * twopi / major_slices);

                        // Calculate surface normal
                        double nx = x - major_radius * std::cos(t * twopi / major_slices);
                        double ny = y;
                        double nz = z - major_radius * std::sin(t * twopi / major_slices);
                        vec3 n(static_cast<float>(nx), static_cast<float>(ny), static_cast<float>(nz));
                        n.normalize();

                        tmp_pts.emplace_back(vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)));
                        tmp_nms.push_back(n);

                        if (tmp_pts.size() <= 3) {
                            points.emplace_back(vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)));
                            normals.push_back(n);
                        } else {
                            points.emplace_back(vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)));
                            normals.push_back(n);
                            if (flip) {
                                points.push_back(tmp_pts[tmp_pts.size() - 3]);
                                normals.push_back(tmp_nms[tmp_nms.size() - 3]);
                                points.push_back(tmp_pts[tmp_pts.size() - 2]);
                                normals.push_back(tmp_nms[tmp_nms.size() - 2]);
                            } else {
                                points.push_back(tmp_pts[tmp_pts.size() - 2]);
                                normals.push_back(tmp_nms[tmp_nms.size() - 2]);
                                points.push_back(tmp_pts[tmp_pts.size() - 3]);
                                normals.push_back(tmp_nms[tmp_nms.size() - 3]);
                            }
                            flip = !flip;
                        }
                    }
                }
                flip = !flip;
            }
        }


        void create_camera(std::vector<vec3> &points, float width, float fov, float hw_ratio) {
            const float halfWidth = width * 0.5f;
            const float halfHeight = halfWidth * hw_ratio;
            const auto dist = static_cast<float>(halfHeight / std::tan(fov * 0.5));

            const float arrowHeight = 2.0f * halfHeight;
            const float baseHeight = 1.2f * halfHeight;
            const float arrowHalfWidth = 0.5f * halfWidth;
            const float baseHalfWidth = 0.3f * halfWidth;

            //--------------
            // Frustum outline
            //--------------
            const vec3 c(0.0f, 0.0f, 0.0f);
            const vec3 p0(-halfWidth, -halfHeight, -dist);
            const vec3 p1(halfWidth, -halfHeight, -dist);
            const vec3 p2(halfWidth, halfHeight, -dist);
            const vec3 p3(-halfWidth, halfHeight, -dist);
            points.push_back(p0);
            points.push_back(p1);
            points.push_back(p1);
            points.push_back(p2);
            points.push_back(p2);
            points.push_back(p3);
            points.push_back(p3);
            points.push_back(p0);
            points.push_back(c);
            points.push_back(p0);
            points.push_back(c);
            points.push_back(p1);
            points.push_back(c);
            points.push_back(p2);
            points.push_back(c);
            points.push_back(p3);

            //------------------
            // Up arrow
            //------------------

            // Base - QUAD
            const vec3 r0(-baseHalfWidth, halfHeight, -dist);
            const vec3 r1(baseHalfWidth, halfHeight, -dist);
            const vec3 r2(baseHalfWidth, baseHeight, -dist);
            const vec3 r3(-baseHalfWidth, baseHeight, -dist);
            points.push_back(r0);
            points.push_back(r1);
            points.push_back(r1);
            points.push_back(r2);
            points.push_back(r2);
            points.push_back(r3);
            points.push_back(r3);
            points.push_back(r0);

            // Arrow - TRIANGLE
            const vec3 a0(0.0f, arrowHeight, -dist);
            const vec3 a1(-arrowHalfWidth, baseHeight, -dist);
            const vec3 a2(arrowHalfWidth, baseHeight, -dist);
            points.push_back(a0);
            points.push_back(a1);
            points.push_back(a1);
            points.push_back(a2);
            points.push_back(a2);
            points.push_back(a0);
        }


        void create_camera(std::vector<vec3> &points, std::vector<unsigned int> &indices, float width, float fov,
                           float hw_ratio) {
            const float halfWidth = width * 0.5f;
            const float halfHeight = halfWidth * hw_ratio;
            const auto dist = static_cast<float>(halfHeight / std::tan(fov * 0.5));

            const float arrowHeight = 2.0f * halfHeight;
            const float baseHeight = 1.2f * halfHeight;
            const float arrowHalfWidth = 0.5f * halfWidth;
            const float baseHalfWidth = 0.3f * halfWidth;

            //--------------
            // Frustum outline
            //--------------
            const vec3 c(0.0f, 0.0f, 0.0f);
            const vec3 p0(-halfWidth, -halfHeight, -dist);
            const vec3 p1(halfWidth, -halfHeight, -dist);
            const vec3 p2(halfWidth, halfHeight, -dist);
            const vec3 p3(-halfWidth, halfHeight, -dist);

            points.push_back(c);
            points.push_back(p0);
            points.push_back(p1);
            points.push_back(p2);
            points.push_back(p3);

            //------------------
            // Up arrow
            //------------------

            // Base - QUAD
            const vec3 r0(-baseHalfWidth, halfHeight, -dist);
            const vec3 r1(baseHalfWidth, halfHeight, -dist);
            const vec3 r2(baseHalfWidth, baseHeight, -dist);
            const vec3 r3(-baseHalfWidth, baseHeight, -dist);

            points.push_back(r0);
            points.push_back(r1);
            points.push_back(r2);
            points.push_back(r3);

            // Arrow - TRIANGLE
            const vec3 a0(0.0f, arrowHeight, -dist);
            const vec3 a1(-arrowHalfWidth, baseHeight, -dist);
            const vec3 a2(arrowHalfWidth, baseHeight, -dist);

            points.push_back(a0);
            points.push_back(a1);
            points.push_back(a2);

            indices.insert(indices.end(), {0, 1, 2});
            indices.insert(indices.end(), {0, 2, 3});
            indices.insert(indices.end(), {0, 3, 4});
            indices.insert(indices.end(), {0, 4, 1});

            indices.insert(indices.end(), {5, 6, 7});
            indices.insert(indices.end(), {5, 7, 8});

            indices.insert(indices.end(), {9, 10, 11});
        }
    }

} // namespace easy3d

#include <limits>
#include <stdexcept>
namespace easy3d { namespace graphics { namespace shape {
namespace {
void quad(std::vector<graphics::Vertex>& vertices, const vec2& a, const vec2& b,
          const vec2& c, const vec2& d) {
    for (const auto& p : {a,b,c,a,c,d}) {
        graphics::Vertex v; v.position=vec3(p.x,p.y,0); vertices.push_back(v);
    }
}
graphics::DrawCommand command(std::vector<graphics::Vertex> vertices, const vec4& color,
                              unsigned width, unsigned height) {
    graphics::DrawCommand result;
    result.geometry=std::make_shared<graphics::Geometry>(std::move(vertices));
    result.color=color;
    result.overlay=true;
    result.model_view_projection=graphics::screen_space_projection(width,height);
    return result;
}
}

graphics::DrawCommand draw_triangles(const std::vector<graphics::Vertex>& vertices,
                                     const std::vector<uint32_t>& indices,
                                     const mat4& mvp,
                                     const vec4& color,
                                     uint32_t object_id) {
    graphics::DrawCommand result;
    result.geometry = std::make_shared<graphics::Geometry>(vertices, indices);
    result.model_view_projection = mvp;
    result.color = color;
    result.object_id = object_id;
    return result;
}

graphics::DrawCommand draw_quad_textured(const Rect& rect,
                                         const std::shared_ptr<const graphics::Image>& texture,
                                         unsigned width,
                                         unsigned height,
                                         const vec4& color) {
    if (!texture)
        throw std::invalid_argument("textured quad requires an image");

    std::vector<graphics::Vertex> vertices(4);
    const vec3 points[] = {vec3(rect.x_min(), rect.y_min(), 0), vec3(rect.x_max(), rect.y_min(), 0),
                           vec3(rect.x_max(), rect.y_max(), 0), vec3(rect.x_min(), rect.y_max(), 0)};
    const vec2 uv[] = {vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 1)};
    for (unsigned i = 0; i < 4; ++i) {
        vertices[i].position = points[i];
        vertices[i].texcoord = uv[i];
    }

    graphics::DrawCommand result;
    result.geometry = std::make_shared<graphics::Geometry>(
        vertices, std::vector<uint32_t>{0, 1, 2, 0, 2, 3});
    result.texture = std::move(texture);
    result.color = color;
    result.overlay = true;
    result.model_view_projection = graphics::screen_space_projection(width, height);
    return result;
}

graphics::DrawCommand draw_quad_filled(const Rect& rect,const vec4& color,unsigned width,unsigned height) {
    std::vector<graphics::Vertex> vertices;
    quad(vertices,vec2(rect.x_min(),rect.y_min()),vec2(rect.x_max(),rect.y_min()),
                  vec2(rect.x_max(),rect.y_max()),vec2(rect.x_min(),rect.y_max()));
    return command(std::move(vertices),color,width,height);
}
graphics::DrawCommand draw_depth_texture(const Rect& rect,unsigned width,unsigned height) {
    std::vector<graphics::Vertex> vertices(4);
    const vec3 points[]={vec3(rect.x_min(),rect.y_min(),0),vec3(rect.x_max(),rect.y_min(),0),
                         vec3(rect.x_max(),rect.y_max(),0),vec3(rect.x_min(),rect.y_max(),0)};
    const vec2 uv[]={vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,1)};
    for (unsigned i=0;i<4;++i) {vertices[i].position=points[i];vertices[i].texcoord=uv[i];}
    graphics::DrawCommand result;result.geometry=std::make_shared<graphics::Geometry>(vertices,std::vector<uint32_t>{0,1,2,0,2,3});
    result.overlay=result.scene_depth_texture=true;
    result.model_view_projection=graphics::screen_space_projection(width,height);
    return result;
}
graphics::DrawCommand draw_eye_dome_lighting(unsigned width,unsigned height,
                                             float z_near,float z_far,
                                             float radius,float strength) {
    if (!width || !height || !std::isfinite(z_near) || !std::isfinite(z_far) ||
        z_near <= 0 || z_far <= z_near)
        throw std::invalid_argument("eye-dome lighting requires positive dimensions and a positive near/far pair");
    if (!std::isfinite(radius) || radius <= 0)
        throw std::invalid_argument("eye-dome lighting requires a positive, finite sampling radius");
    if (!std::isfinite(strength) || strength < 0)
        throw std::invalid_argument("eye-dome lighting requires a nonnegative, finite strength");
    std::vector<graphics::Vertex> vertices(4);
    const vec3 points[]={vec3(0,0,0),vec3(float(width),0,0),
                         vec3(float(width),float(height),0),vec3(0,float(height),0)};
    const vec2 uv[]={vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,1)};
    for (unsigned i=0;i<4;++i) {vertices[i].position=points[i];vertices[i].texcoord=uv[i];}
    graphics::DrawCommand result;
    result.geometry=std::make_shared<graphics::Geometry>(vertices,std::vector<uint32_t>{0,1,2,0,2,3});
    // The sample that still holds the device's scene depth clear value carries no geometry; the
    // device tells the pass that value, so the command only carries the depth range and the two
    // parameters (sampling radius in pixels, response strength), which the backends validate.
    result.color=vec4(z_near,z_far,radius,strength);
    result.overlay=result.eye_dome_lighting=true;
    result.model_view_projection=graphics::screen_space_projection(width,height);
    return result;
}
graphics::DrawCommand draw_ambient_occlusion(unsigned width,unsigned height,
                                             float radius,float bias,float intensity,const mat4& projection) {
    if (!width || !height || !std::isfinite(radius) || radius <= 0 ||
        !std::isfinite(bias) || bias < 0)
        throw std::invalid_argument("ambient occlusion requires positive dimensions, a positive radius and a non-negative bias");
    if (!std::isfinite(intensity) || intensity < 0 || intensity > 1)
        throw std::invalid_argument("ambient occlusion intensity must be in [0, 1]");
    for (unsigned col=0;col<4;++col)
        for (unsigned row=0;row<4;++row)
            if (!std::isfinite(projection(row,col)))
                throw std::invalid_argument("ambient occlusion requires a finite projection");
    std::vector<graphics::Vertex> vertices(4);
    const vec3 points[]={vec3(0,0,0),vec3(float(width),0,0),
                         vec3(float(width),float(height),0),vec3(0,float(height),0)};
    const vec2 uv[]={vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,1)};
    for (unsigned i=0;i<4;++i) {vertices[i].position=points[i];vertices[i].texcoord=uv[i];}
    graphics::DrawCommand result;
    result.geometry=std::make_shared<graphics::Geometry>(vertices,std::vector<uint32_t>{0,1,2,0,2,3});
    result.color=vec4(radius,bias,intensity,1);
    result.projection=projection;
    result.overlay=result.ambient_occlusion=true;
    result.model_view_projection=graphics::screen_space_projection(width,height);
    return result;
}
graphics::DrawCommand draw_shadow(unsigned width,unsigned height,const mat4& shadow_matrix,
                                  float darkness,float softness,float light_near,float light_far,
                                  unsigned shadow_map_size) {
    if (!width || !height || !shadow_map_size)
        throw std::invalid_argument("shadow requires positive dimensions and shadow map size");
    if (!std::isfinite(darkness) || darkness < 0 || darkness > 1)
        throw std::invalid_argument("shadow darkness must be in [0, 1]");
    if (!std::isfinite(softness) || softness < 0)
        throw std::invalid_argument("shadow softness must be finite and non-negative");
    if (!std::isfinite(light_near) || !std::isfinite(light_far) || light_near <= 0 || light_far <= light_near)
        throw std::invalid_argument("shadow requires a positive light near/far range");
    for (unsigned col=0;col<4;++col)
        for (unsigned row=0;row<4;++row)
            if (!std::isfinite(shadow_matrix(row,col)))
                throw std::invalid_argument("shadow requires a finite matrix");
    std::vector<graphics::Vertex> vertices(4);
    const vec3 points[]={vec3(0,0,0),vec3(float(width),0,0),
                         vec3(float(width),float(height),0),vec3(0,float(height),0)};
    const vec2 uv[]={vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,1)};
    for (unsigned i=0;i<4;++i) {vertices[i].position=points[i];vertices[i].texcoord=uv[i];}
    graphics::DrawCommand result;
    result.geometry=std::make_shared<graphics::Geometry>(vertices,std::vector<uint32_t>{0,1,2,0,2,3});
    result.color=vec4(darkness,softness,light_near,light_far);
    result.shadow=true;
    result.shadow_matrix=shadow_matrix;
    result.shadow_map_size=shadow_map_size;
    result.overlay=true;
    result.model_view_projection=graphics::screen_space_projection(width,height);
    return result;
}
graphics::DrawCommand draw_lines_2d(const std::vector<vec2>& segments,const vec4& color,
                                   unsigned width,unsigned height,float line_width) {
    if (segments.size()%2 || !std::isfinite(line_width) || line_width<=0)
        throw std::invalid_argument("screen lines require pairs of endpoints and a positive finite width");
    std::vector<graphics::Vertex> vertices;
    for (size_t i=0;i<segments.size();i+=2) {
        const auto delta=segments[i+1]-segments[i];
        const float length=delta.norm();
        if (!std::isfinite(length)) throw std::invalid_argument("non-finite screen line");
        if (!length) continue;
        // The offset is half the width in the same pixel space as the endpoints, so the
        // width must use that space too (framebuffer pixels for a framebuffer-space call).
        const vec2 offset=vec2(-delta.y,delta.x)*(line_width*.5f/length);
        quad(vertices,segments[i]-offset,segments[i+1]-offset,segments[i+1]+offset,segments[i]+offset);
    }
    return command(std::move(vertices),color,width,height);
}
graphics::DrawCommand draw_quad_wire(const Rect& r,const vec4& color,unsigned width,unsigned height,float line_width) {
    const vec2 a(r.x_min(),r.y_min()),b(r.x_max(),r.y_min()),c(r.x_max(),r.y_max()),d(r.x_min(),r.y_max());
    return draw_lines_2d({a,b,b,c,c,d,d,a},color,width,height,line_width);
}
graphics::DrawCommand draw_lines_3d(const std::vector<vec3>& points,const std::vector<vec3>& colors,
                                   const mat4& mvp,unsigned width,unsigned height,float line_width) {
    if (!width || !height || !std::isfinite(line_width) || line_width<=0)
        throw std::invalid_argument("box guide requires a positive viewport and finite line width");
    if (points.size()%2 || colors.size()!=points.size())
        throw std::invalid_argument("3D lines require endpoint/color pairs");
    std::vector<graphics::Vertex> vertices;
    for (size_t i=0;i<points.size();i+=2) {
        vec4 a=mvp*vec4(points[i],1),b=mvp*vec4(points[i+1],1);
        for (unsigned c=0;c<4;++c) if (!std::isfinite(a[c]) || !std::isfinite(b[c]))
            throw std::invalid_argument("non-finite box guide transform");
        bool visible=true;
        // Clip before dividing by w, including segments crossing the near/eye
        // planes. Ribbons keep linearly interpolated screen-space surface depth.
        for (unsigned axis=0;axis<3 && visible;++axis) for (float sign:{-1.0f,1.0f}) {
            const float da=a.w+sign*a[axis],db=b.w+sign*b[axis];
            if (da<0 && db<0) {visible=false;break;}
            if ((da<0)!=(db<0)) {
                const auto p=a+(b-a)*(da/(da-db));
                if (da<0) a=p;else b=p;
            }
        }
        if (!visible || a.w<=1e-8f || b.w<=1e-8f) continue;
        const vec3 p=a.xyz()/a.w,q=b.xyz()/b.w;
        const vec2 delta((q.x-p.x)*width*.5f,(q.y-p.y)*height*.5f);
        const float length=delta.norm();
        if (length<=1e-6f) continue;
        const vec2 offset=vec2(-delta.y,delta.x)*(line_width*.5f/length);
        const vec3 d(2*offset.x/width,2*offset.y/height,0);
        for (const auto& point:{p-d,q-d,q+d,p-d,q+d,p+d}) {
            graphics::Vertex v;v.position=point;
            // Keep a coplanar guide visible despite projection/depth rounding.
            // This only offsets the annotation, never scene depth or picking.
            v.position.z=std::max(-1.0f,v.position.z-4*std::numeric_limits<float>::epsilon());
            v.color=vec4(colors[i],1);vertices.push_back(v);
        }
    }
    graphics::DrawCommand result;
    result.geometry=std::make_shared<graphics::Geometry>(std::move(vertices));
    result.overlay=result.overlay_depth_test=true;
    return result;
}
graphics::DrawCommand draw_sphere_big_circles(const mat4& mvp, const mat4& transform,
                                              unsigned width, unsigned height, float line_width, bool axes) {
    std::vector<vec3> circle, points, colors;
    std::vector<unsigned int> indices;
    easy3d::shape::create_circle(50, circle, indices);
    const mat4 rotations[] = {mat4::identity(),
                              mat4::rotation(vec3(1, 0, 0), static_cast<float>(M_PI * .5)),
                              mat4::rotation(vec3(0, 1, 0), static_cast<float>(M_PI * .5))};
    const vec3 circle_colors[] = {vec3(0, 0, 1), vec3(0, 1, 0), vec3(1, 0, 0)};
    for (int c = 0; c < 3; ++c) {
        for (size_t i = 0; i < indices.size(); ++i) {
            points.push_back(rotations[c] * circle[indices[i]]);
            colors.push_back(circle_colors[c]);
        }
    }
    if (axes) {
        for (int axis = 0; axis < 3; ++axis) {
            const vec3 color(axis == 0, axis == 1, axis == 2);
            points.emplace_back(vec3(axis == 0 ? -1 : 0, axis == 1 ? -1 : 0, axis == 2 ? -1 : 0));
            points.emplace_back(vec3(axis == 0 ? 1 : 0, axis == 1 ? 1 : 0, axis == 2 ? 1 : 0));
            colors.push_back(color);
            colors.push_back(color);
        }
    }
    return draw_lines_3d(points, colors, mvp * transform, width, height, line_width);
}
graphics::DrawCommand draw_box_wire(const mat4& mvp,unsigned width,unsigned height,float line_width,bool abstracted) {
    std::vector<vec3> points,colors;
    easy3d::shape::create_box(points,colors,abstracted);
    return draw_lines_3d(points,colors,mvp,width,height,line_width);
}
} } }
