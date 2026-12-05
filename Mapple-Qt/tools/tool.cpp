/** \cond LICENSE
 * Copyright (C) 2015 Liangliang Nan <liangliang.nan@gmail.com>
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


#include <tools/tool.h>
#include <tools/tool_manager.h>
#include <tools/canvas.h>

#include <algorithm>

#include <easy3d/algo/tessellator.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/camera.h>


namespace easy3d {

    namespace tools {

        MultiTool::~MultiTool() = default;

        void MultiTool::press(ToolButton button, int x, int y) {
            auto pos = tools_.find(button);
            if (pos != tools_.end()) {
                pos->second->press(x, y);
            }
        }

        void MultiTool::move(ToolButton button, int x, int y) {
            auto pos = tools_.find(button);
            if (pos != tools_.end()) {
                if (button == NO_BUTTON)
                    pos->second->move(x, y);
                else
                    pos->second->drag(x, y);
            }
        }

        void MultiTool::release(ToolButton button, int x, int y) {
            auto pos = tools_.find(button);
            if (pos != tools_.end()) {
                pos->second->release(x, y);
            }
        }

        void MultiTool::reset() {
            auto pos = tools_.find(LEFT_BUTTON);
            if (pos != tools_.end()) {
                pos->second->reset();
            }

            pos = tools_.find(RIGHT_BUTTON);
            if (pos != tools_.end()) {
                pos->second->reset();
            }
        }

        void MultiTool::set_tool(ToolButton button, std::unique_ptr<Tool> tool) {
            tools_[button] = std::move(tool);
        }

        Tool *MultiTool::get_tool(ToolButton button) {
            return tools_[button].get();
        }

        void MultiTool::clear_tools() {
            tools_.clear();
        }

        void MultiTool::append_rect(std::vector<graphics::DrawCommand> &commands, const Rect& rect,
                                    unsigned width, unsigned height, float pixel_scale) const {
            if (width == 0 || height == 0 || rect.width() <= 0 || rect.height() <= 0)
                return;
            const float scale = std::max(0.001f, pixel_scale);
            const Rect scaled(rect.x_min() * scale, rect.x_max() * scale,
                              rect.y_min() * scale, rect.y_max() * scale);

            // Fill first and wire last so the boundary stays visible under alpha blending.
            auto fill = graphics::shape::draw_quad_filled(scaled, vec4(1.0f, 0.0f, 0.0f, 0.2f), width, height);
            fill.object_id = UINT32_MAX;
            commands.push_back(std::move(fill));
            commands.push_back(graphics::shape::draw_quad_wire(
                    scaled, vec4(1.0f, 0.0f, 0.0f, 1.0f), width, height, std::max(1.0f, scale)));
        }


        void MultiTool::append_lasso(std::vector<graphics::DrawCommand> &commands, const Polygon2& lasso,
                                     unsigned width, unsigned height, float pixel_scale) const {
            if (width == 0 || height == 0 || lasso.size() < 3)
                return;
            const float scale = std::max(0.001f, pixel_scale);
            std::vector<vec2> points;
            points.reserve(lasso.size());
            for (const auto &p : lasso)
                points.push_back(vec2(p.x * scale, p.y * scale));

            // Tessellate in framebuffer-pixel space; the portable command carries the
            // same screen-space projection used by the other overlay factories.
            Tessellator tess;
            tess.begin_polygon(vec3(0, 0, 1));
            tess.begin_contour();
            for (const auto &p : points)
                tess.add_vertex(vec3(p.x, p.y, 0));
            tess.end_contour();
            tess.end_polygon();

            std::vector<graphics::Vertex> vertices;
            vertices.reserve(tess.vertices().size());
            for (const auto *v : tess.vertices())
                vertices.push_back({vec3(float((*v)[0]), float((*v)[1]), 0)});
            std::vector<std::uint32_t> indices;
            for (const auto &triangle : tess.elements())
                indices.insert(indices.end(), triangle.begin(), triangle.end());
            if (!vertices.empty() && !indices.empty()) {
                auto fill = graphics::shape::draw_triangles(
                        vertices, indices, graphics::screen_space_projection(width, height),
                        vec4(1.0f, 0.0f, 0.0f, 0.2f), UINT32_MAX);
                fill.overlay = true;
                commands.push_back(std::move(fill));
            }

            std::vector<vec2> segments;
            segments.reserve(points.size() * 2);
            for (std::size_t i = 0; i < points.size(); ++i) {
                segments.push_back(points[i]);
                segments.push_back(points[(i + 1) % points.size()]);
            }
            commands.push_back(graphics::shape::draw_lines_2d(
                    segments, vec4(1.0f, 0.0f, 0.0f, 1.0f), width, height, std::max(1.0f, scale)));
        }

    }

}
