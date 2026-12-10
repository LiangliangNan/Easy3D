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

#include <algorithm>
#include <string>
#include <vector>

#include <easy3d/renderer/renderer.h>
#include <easy3d/core/graph.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/setting.h>


namespace easy3d {

    Renderer::Renderer(Model* model, bool create)
            : visible_(true)
            , selected_(false)
    {
        model_ = model;
        if (model_ && create)
            create_default_drawables();
    }


    Renderer::~Renderer() {
        points_drawables_.clear();
        lines_drawables_.clear();
        triangles_drawables_.clear();
    }

    
    void Renderer::create_default_drawables(bool create_faces) {
        if (dynamic_cast<PointCloud *>(model_)) {;
            auto vertices = add_points_drawable("vertices");
			vertices->set_visible(setting::point_cloud_vertices_visible);
			vertices->set_color(setting::point_cloud_vertices_color);
            vertices->set_impostor_type(setting::point_cloud_vertices_impostors ? PointsDrawable::SPHERE : PointsDrawable::PLAIN);
            vertices->set_point_size(setting::point_cloud_vertices_size);
            set_default_rendering_state(dynamic_cast<PointCloud *>(model_), vertices);
        } else if (dynamic_cast<SurfaceMesh *>(model_)) {
            // faces (the caller may draw them itself, e.g. one drawable per material part)
            if (create_faces) {
                auto faces = add_triangles_drawable("faces");
                faces->set_smooth_shading(setting::surface_mesh_faces_phong_shading);
                faces->set_visible(setting::surface_mesh_faces_visible);
                faces->set_color(setting::surface_mesh_faces_color);
                faces->set_opacity(setting::surface_mesh_faces_opacity);
                set_default_rendering_state(dynamic_cast<SurfaceMesh *>(model_), faces);
            }

			// vertices
			auto vertices = add_points_drawable("vertices");
			vertices->set_visible(setting::surface_mesh_vertices_visible);
			vertices->set_uniform_coloring(setting::surface_mesh_vertices_color);
			vertices->set_impostor_type(setting::surface_mesh_vertices_imposters ? PointsDrawable::SPHERE : PointsDrawable::PLAIN);
			vertices->set_point_size(setting::surface_mesh_vertices_size);

            // edges
            auto edges = add_lines_drawable("edges");
            edges->set_visible(setting::surface_mesh_edges_visible);
            edges->set_uniform_coloring(setting::surface_mesh_edges_color);
            edges->set_impostor_type(setting::surface_mesh_edges_imposters ? LinesDrawable::CYLINDER : LinesDrawable::PLAIN);
            edges->set_line_width(setting::surface_mesh_edges_size);

            // borders
            auto borders = add_lines_drawable("borders");
            borders->set_visible(setting::surface_mesh_borders_visible);
            borders->set_uniform_coloring(setting::surface_mesh_borders_color);
            borders->set_impostor_type(setting::surface_mesh_borders_imposters ? LinesDrawable::CYLINDER : LinesDrawable::PLAIN);
            borders->set_line_width(setting::surface_mesh_borders_size);

            auto locks_prop = dynamic_cast<SurfaceMesh *>(model_)->get_vertex_property<bool>("v:locked");
            if (locks_prop) {
                auto locks = add_points_drawable("locks");
                locks->set_uniform_coloring(vec4(1, 1, 0, 1.0f));
                locks->set_impostor_type(PointsDrawable::SPHERE);
                locks->set_point_size(setting::surface_mesh_vertices_size + 5);
            }
        } else if (dynamic_cast<Graph *>(model_)) {
            // create points drawable for the edges
            auto vertices = add_points_drawable("vertices");
            vertices->set_visible(setting::graph_vertices_visible);
            vertices->set_color(setting::graph_vertices_color);
            vertices->set_impostor_type(setting::graph_vertices_imposters ? PointsDrawable::SPHERE : PointsDrawable::PLAIN);
			vertices->set_point_size(setting::graph_vertices_size);
            set_default_rendering_state(dynamic_cast<Graph *>(model_), vertices);

            // create lines drawable for the edges
            auto edges = add_lines_drawable("edges");
            edges->set_visible(setting::graph_edges_visible);
            edges->set_color(setting::graph_edges_color);
            edges->set_impostor_type(setting::graph_edges_imposters ? LinesDrawable::CYLINDER : LinesDrawable::PLAIN);
			edges->set_line_width(setting::graph_edges_size);
		} else if (dynamic_cast<PolyMesh *>(model_)) {
            // we have two faces drawables for polyhedral meshes
            if (create_faces) {
                // border faces
                auto border_faces = add_triangles_drawable("faces:border");
                border_faces->set_visible(setting::poly_mesh_faces_visible);
                border_faces->set_uniform_coloring(setting::poly_mesh_faces_color);
                border_faces->set_distinct_back_color(true);
                border_faces->set_lighting_two_sides(true);

                // interior faces
                auto interior_faces = add_triangles_drawable("faces:interior");
                interior_faces->set_visible(setting::poly_mesh_faces_visible);
                interior_faces->set_uniform_coloring(setting::triangles_drawable_backside_color);
                interior_faces->set_distinct_back_color(true);
                interior_faces->set_lighting_two_sides(true);
            }

			// vertices
			auto vertices = add_points_drawable("vertices");
			vertices->set_visible(setting::poly_mesh_vertices_visible);
			vertices->set_uniform_coloring(setting::poly_mesh_vertices_color);
			vertices->set_impostor_type(setting::poly_mesh_vertices_imposters ? PointsDrawable::SPHERE : PointsDrawable::PLAIN);
			vertices->set_point_size(setting::poly_mesh_vertices_size);

            // edges
            auto edges = add_lines_drawable("edges");
			edges->set_visible(setting::poly_mesh_edges_visible);
            edges->set_uniform_coloring(setting::poly_mesh_edges_color);
            edges->set_impostor_type(setting::poly_mesh_edges_imposters ? LinesDrawable::CYLINDER : LinesDrawable::PLAIN);
			edges->set_line_width(setting::poly_mesh_edges_size);
        }
    }


    void Renderer::set_default_rendering_state(PointCloud *model, PointsDrawable *drawable) {
        assert(model);
        assert(drawable);

        // Priorities:
        //     1. per-vertex color: in "v:color";
        //     2. per-vertex texture coordinates: in "v:texcoord";
        //     3. segmentation: in "v:primitive_index";
        //     4. scalar field;
        //     5: uniform color.

        // 1. per-vertex color: in "v:color"
        auto colors = model->get_vertex_property<vec3>("v:color");
        if (colors) {
            drawable->set_property_coloring(State::VERTEX, "v:color");
            return;
        }

        // 2. per-vertex texture coordinates: in "v:texcoord"
        auto texcoord = model->get_vertex_property<vec2>("v:texcoord");
        if (texcoord) {
            drawable->set_texture_coloring(State::VERTEX, "v:texcoord");
            return;
        }

        // 3. segmentation: in "v:primitive_index"
        auto primitive_index = model->get_vertex_property<int>("v:primitive_index");
        if (primitive_index) { // model has segmentation information
            drawable->set_scalar_coloring(State::VERTEX, "v:primitive_index");
            return;
        }

        // 4. scalar field
        const auto properties = model->vertex_properties();
        for (const auto& name : properties) {
            if (model->get_vertex_property<int>(name) || model->get_vertex_property<unsigned int>(name) ||
                model->get_vertex_property<float>(name)) {
                drawable->set_scalar_coloring(State::VERTEX, name);
                return;
            }
        }

        // 5: uniform color
        drawable->set_uniform_coloring(setting::point_cloud_vertices_color);
    }


    void Renderer::set_default_rendering_state(SurfaceMesh *model, TrianglesDrawable *drawable) {
        assert(model);
        assert(drawable);

        //  Priorities:
        //      1: per-face color
        //      2: per-vertex color
        //      3. per-halfedge texture coordinates
        //      4. per-vertex texture coordinates
        //      5. segmentation
        //      6. scalar field on faces
        //      7. scalar field on vertices
        //      8. uniform color

        // 1: per-face color
        auto face_colors = model->get_face_property<vec3>("f:color");
        if (face_colors) {
            drawable->set_property_coloring(State::FACE, "f:color");
            return;
        }

        // 2: per-vertex color
        auto vertex_colors = model->get_vertex_property<vec3>("v:color");
        if (vertex_colors) {
            drawable->set_property_coloring(State::VERTEX, "v:color");
            return;
        }

        // 3. per-halfedge texture coordinates
        auto halfedge_texcoords = model->get_halfedge_property<vec2>("h:texcoord");
        if (halfedge_texcoords) {
            drawable->set_texture_coloring(State::HALFEDGE, "h:texcoord");
            return;
        }

        // 4. per-vertex texture coordinates
        auto vertex_texcoords = model->get_vertex_property<vec2>("v:texcoord");
        if (vertex_texcoords) {
            drawable->set_texture_coloring(State::VERTEX, "v:texcoord");
            return;
        }

        // 5. segmentation
        auto segmentation = model->get_face_property<int>("f:chart");
        if (segmentation) {
            drawable->set_scalar_coloring(State::FACE, "f:chart");
            return;
        }

        // 6. scalar field on faces
        const auto face_properties = model->face_properties();
        for (const auto& name : face_properties) {
            if (model->get_face_property<int>(name) || model->get_face_property<unsigned int>(name) ||
                model->get_face_property<float>(name)) {
                drawable->set_scalar_coloring(State::FACE, name);
                return;
            }
        }

        // 7. scalar field on vertices
        const auto vertex_properties = model->vertex_properties();
        for (const auto& name : vertex_properties) {
            if (model->get_vertex_property<int>(name) || model->get_vertex_property<unsigned int>(name) ||
                model->get_vertex_property<float>(name)) {
                drawable->set_scalar_coloring(State::VERTEX, name);
                return;
            }
        }

        // 8. uniform color
        drawable->set_uniform_coloring(setting::surface_mesh_faces_color);
    }


    void Renderer::set_default_rendering_state(Graph *model, PointsDrawable *drawable) {
        assert(model);
        assert(drawable);

        // Priorities:
        //     1. per-vertex color: in "v:color";
        //     2. per-vertex texture coordinates: in "v:texcoord";
        //     3. scalar field;
        //     4: uniform color.

        // 1. per-vertex color: in "v:color"
        auto colors = model->get_vertex_property<vec3>("v:color");
        if (colors) {
            drawable->set_property_coloring(State::VERTEX, "v:color");
            return;
        }

        // 2. per-vertex texture coordinates: in "v:texcoord"
        auto texcoord = model->get_vertex_property<vec2>("v:texcoord");
        if (texcoord) {
            drawable->set_texture_coloring(State::VERTEX, "v:texcoord");
            return;
        }

        // 3. scalar field
        const auto properties = model->vertex_properties();
        for (const auto& name : properties) {
            if (model->get_vertex_property<int>(name) || model->get_vertex_property<unsigned int>(name) ||
                model->get_vertex_property<float>(name)) {
                drawable->set_scalar_coloring(State::VERTEX, name);
                return;
            }
        }

        // 4: uniform color
        drawable->set_uniform_coloring(setting::graph_vertices_color);
    }


    void Renderer::set_selected(bool b) {
        for (auto d : points_drawables_)
            d->set_selected(b);
        for (auto d : lines_drawables_)
            d->set_selected(b);
        for (auto d : triangles_drawables_)
            d->set_selected(b);
        selected_ = b;
    }


    void Renderer::update() {
        for (auto d : points_drawables_)
            d->update();
        for (auto d : lines_drawables_)
            d->update();
        for (auto d : triangles_drawables_)
            d->update();
    }


    PointsDrawable* Renderer::get_points_drawable(const std::string& name, bool warning_not_found) const {
        for (auto d : points_drawables_) {
            if (d->name() == name)
                return d.get();
        }
        LOG_IF(warning_not_found, WARNING) << "the requested drawable '" << name << "' does not exist (or not created)";
        return nullptr;
    }


    LinesDrawable* Renderer::get_lines_drawable(const std::string& name, bool warning_not_found) const {
        for (auto d : lines_drawables_) {
            if (d->name() == name)
                return d.get();
        }
        LOG_IF(warning_not_found, WARNING) << "the requested drawable '" << name << "' does not exist (or not created)";
        return nullptr;
    }


    TrianglesDrawable* Renderer::get_triangles_drawable(const std::string &name, bool warning_not_found) const {
        for (auto d : triangles_drawables_) {
            if (d->name() == name)
                return d.get();
        }
        LOG_IF(warning_not_found, WARNING) << "the requested drawable '" << name << "' does not exist (or not created)";
        return nullptr;
    }


    PointsDrawable* Renderer::add_points_drawable(const std::string& name) {
        for (auto d : points_drawables_) {
            if (d->name() == name) {
                LOG(ERROR) << "drawable already exists: " << name;
                return d.get();
            }
        }
        auto d = std::make_shared<PointsDrawable>(name);
        d->set_model(model_);
        points_drawables_.push_back(d);
        return d.get();
    }


    LinesDrawable* Renderer::add_lines_drawable(const std::string& name) {
        for (auto d : lines_drawables_) {
            if (d->name() == name) {
                LOG(ERROR) << "drawable already exists: " << name;
                return d.get();
            }
        }
        auto d = std::make_shared<LinesDrawable>(name);
        d->set_model(model_);
        lines_drawables_.push_back(d);

        // for PolyMesh, we want to completely discard vertices in the vertex buffer.
        if (dynamic_cast<PolyMesh*>(model_))
            d->set_plane_clip_discard_primitive(true);

        return d.get();
    }


    TrianglesDrawable* Renderer::add_triangles_drawable(const std::string& name) {
        for (auto d : triangles_drawables_) {
            if (d->name() == name) {
                LOG(ERROR) << "drawable already exists: " << name;
                return d.get();
            }
        }
        auto d = std::make_shared<TrianglesDrawable>(name);
        d->set_model(model_);
        triangles_drawables_.push_back(d);

        // for PolyMesh, we want to completely discard vertices in the vertex buffer.
        if (dynamic_cast<PolyMesh*>(model_))
            d->set_plane_clip_discard_primitive(true);

        return d.get();
    }


    int Renderer::remove_empty_triangles_drawables(bool keep_if_all_empty) {
        if (triangles_drawables_.size() < 2)  // a single drawable is never a leftover part
            return 0;
        // The mesh may have changed since the last draw, so realize every drawable from the model now;
        // cpu_buffers() then describes the geometry as it is, not as it was at the last draw.
        for (const auto &d : triangles_drawables_)
            d->update();
        std::vector<std::string> empty;
        bool any_has_geometry = false;
        for (const auto &d : triangles_drawables_) {
            const auto &buffers = d->cpu_buffers();
            if (buffers.vertices.empty() && buffers.indices.empty())
                empty.push_back(d->name());
            else
                any_has_geometry = true;
        }
        if (empty.empty() || (keep_if_all_empty && !any_has_geometry))
            return 0;

        for (const auto &name : empty)
            triangles_drawables_.erase(
                    std::remove_if(triangles_drawables_.begin(), triangles_drawables_.end(),
                                   [&name](const std::shared_ptr<TrianglesDrawable> &d) { return d->name() == name; }),
                    triangles_drawables_.end());
        // The one drawable that is left draws the whole surface, so it takes the name and the color the
        // library gives the surface drawable. Its own color came from one material part only.
        if (triangles_drawables_.size() == 1) {
            triangles_drawables_.front()->set_name("faces");
            triangles_drawables_.front()->set_uniform_coloring(setting::surface_mesh_faces_color);
        }
        return int(empty.size());
    }

}
