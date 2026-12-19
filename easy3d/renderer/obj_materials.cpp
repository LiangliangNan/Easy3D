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

#include <easy3d/renderer/obj_materials.h>
#include <easy3d/core/surface_mesh_builder.h>
#include <easy3d/renderer/buffer.h>
#include <easy3d/fileio/translator.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/texture_manager.h>
#include <easy3d/algo/tessellator.h>
#include <easy3d/util/file_system.h>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#define TINYOBJLOADER_IMPLEMENTATION
#include <3rd_party/tinyobjloader/tiny_obj_loader.h>

namespace easy3d {
    namespace {
        std::string texture_path(const std::string &name, const std::string &obj) {
            if (!name.empty() && file_system::is_absolute_path(name) && file_system::is_file(name))
                return name;
            if (!name.empty()) {
                const auto relative = file_system::join_path(file_system::parent_directory(obj), name);
                if (file_system::is_file(relative))
                    return relative;
            }
            return {};
        }
    } // namespace
    ObjMaterialMesh load_obj_materials(const std::string &file) {
        const auto absolute = file_system::absolute_path(file);

        tinyobj::ObjReaderConfig config;
        config.triangulate = false;
        config.vertex_color = false;
        tinyobj::ObjReader reader;
        if (!reader.ParseFromFile(absolute, config))
            throw std::runtime_error("could not read OBJ: " + file + ". " + reader.Error() + reader.Warning());

        const auto &attrib = reader.GetAttrib();
        const auto &shapes = reader.GetShapes();
        const auto &materials = reader.GetMaterials();

        if (attrib.vertices.empty() || shapes.empty())
            throw std::runtime_error("OBJ has no renderable surface: " + file);

        ObjMaterialMesh result;
        result.mesh = std::make_shared<SurfaceMesh>();
        result.mesh->set_name(file);
        auto &mesh = *result.mesh;
        auto uv = mesh.add_halfedge_property<vec2>("h:texcoord");
        auto color = mesh.add_face_property<vec3>("f:color", vec3(1));
        // Split incomplete-UV faces from textured parts instead of sampling dummy UVs.
        std::map<std::pair<unsigned, bool>, std::vector<SurfaceMesh::Face>> groups;
        SurfaceMeshBuilder builder(&mesh);
        builder.begin_surface();
        // Defer errors until end_surface() so the builder always completes its lifecycle.
        std::string error;
        // File > Loading's translation, stored like the plain OBJ loader stores it.
        const auto translator = Translator::instance();
        dvec3 translation(0);
        if (translator->status() == Translator::TRANSLATE_USE_FIRST_POINT && attrib.vertices.size() >= 3) {
            translation = dvec3(attrib.vertices.data());
            translator->set_translation(translation);
        } else if (translator->status() == Translator::TRANSLATE_USE_LAST_KNOWN_OFFSET)
            translation = translator->translation();
        for (std::size_t v = 0; v < attrib.vertices.size(); v += 3) {
            const float *data = attrib.vertices.data() + v;
            const vec3 point(static_cast<float>(data[0] - translation.x), static_cast<float>(data[1] - translation.y),
                             static_cast<float>(data[2] - translation.z));
            if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
                error = "non-finite vertex";
            builder.add_vertex(point);
        }
        for (std::size_t s = 0; s < shapes.size() && error.empty(); ++s) {
            const auto &shape_mesh = shapes[s].mesh;
            std::size_t index_offset = 0;
            for (std::size_t f = 0; f < shape_mesh.num_face_vertices.size() && error.empty(); ++f) {
                const std::size_t count = shape_mesh.num_face_vertices[f];
                if (count < 3) {
                    LOG_N_TIMES(3, WARNING) << "face skipped: less than 3 vertices. " << COUNTER;
                    index_offset += count;
                    continue;
                }
                if (index_offset > std::numeric_limits<std::size_t>::max() - count) {
                    error = "invalid face size";
                    break;
                }
                const int material_id = shape_mesh.material_ids[f];
                const unsigned material = (material_id >= 0) ? static_cast<unsigned>(material_id) : 0;
                if (material_id >= 0 && static_cast<std::size_t>(material_id) >= materials.size()) {
                    error = "invalid material index";
                    break;
                }
                bool complete_uv = true;
                std::vector<SurfaceMesh::Vertex> vertices;
                std::vector<vec2> coords;
                for (std::size_t j = 0; j < count; ++j) {
                    const auto &index = shape_mesh.indices[index_offset + j];
                    if (index.vertex_index < 0 ||
                        static_cast<std::size_t>(index.vertex_index) * 3 >= attrib.vertices.size()) {
                        error = "invalid position/UV index";
                        break;
                    }
                    if (index.texcoord_index >= 0 &&
                        static_cast<std::size_t>(index.texcoord_index) * 2 >= attrib.texcoords.size()) {
                        error = "invalid position/UV index";
                        break;
                    }
                    vertices.emplace_back(index.vertex_index);
                    const vec2 coord = index.texcoord_index >= 0
                                           ? vec2(attrib.texcoords.data() + index.texcoord_index * 2)
                                           : vec2(0);
                    if (!std::isfinite(coord.x) || !std::isfinite(coord.y)) {
                        error = "non-finite UV";
                        break;
                    }
                    coords.push_back(coord);
                    complete_uv = complete_uv && index.texcoord_index >= 0;
                }
                index_offset += count;
                if (!error.empty())
                    break;
                // A face that repeats a vertex cannot be added to a surface mesh. Real OBJ
                // files contain such faces; skip them with a warning instead of failing the file.
                bool duplicate = false;
                for (std::size_t j = 0; j < count && !duplicate; ++j)
                    for (std::size_t k = j + 1; k < count; ++k)
                        if (vertices[j] == vertices[k]) {
                            duplicate = true;
                            break;
                        }
                if (duplicate) {
                    LOG_N_TIMES(3, WARNING) << "face skipped: duplicate vertices. " << COUNTER;
                    continue;
                }
                const auto face = builder.add_face(vertices);
                if (!face.is_valid()) {
                    LOG_N_TIMES(3, WARNING) << "face skipped: rejected by the mesh builder. " << COUNTER;
                    continue;
                }
                // Builder may duplicate vertices; its ordered face_vertices preserves the
                // source corner order. The mesh circulator's starting corner is arbitrary.
                SurfaceMesh::Halfedge begin;
                for (auto h : mesh.halfedges(face))
                    if (mesh.target(h) == builder.face_vertices()[0]) {
                        begin = h;
                        break;
                    }
                if (!begin.is_valid()) {
                    error = "could not map OBJ face corners";
                    break;
                }
                auto h = begin;
                for (std::size_t j = 0; j < count; ++j) {
                    uv[h] = coords[j];
                    h = mesh.next(h);
                }
                if (!materials.empty() && material_id >= 0 &&
                    static_cast<std::size_t>(material_id) < materials.size())
                    color[face] = vec3(materials[material_id].diffuse);
                groups[{material, complete_uv}].push_back(face);
            }
        }
        builder.end_surface(false);
        if (!error.empty())
            throw std::runtime_error("invalid OBJ (" + error + "): " + file);
        if (translator->status() != Translator::DISABLED) {
            auto property = mesh.add_model_property<dvec3>("translation", dvec3(0, 0, 0));
            property[0] = translation;
            LOG(INFO) << "model translated by " << translation << ", stored as ModelProperty<dvec3>(\"translation\")";
        }
        mesh.update_vertex_normals();
        // The part drawables rebuild their geometry from the mesh, so each face records its part.
        auto material_part = mesh.add_face_property<int>(material_part_property(), -1);
        int index = 0;
        for (const auto &group : groups) {
            ObjMaterialMesh::Part part;
            part.name = "faces_" + std::to_string(group.first.first) + (group.first.second ? "" : "_untextured");
            if (!materials.empty() && group.first.first < materials.size()) {
                const auto &material = materials[group.first.first];
                part.diffuse = vec3(material.diffuse);
                if (group.first.second) {
                    // Prefer diffuse maps, then fall back to ambient/specular maps.
                    const std::string *maps[] = {&material.diffuse_texname, &material.ambient_texname,
                                                 &material.specular_texname};
                    for (const std::string *map : maps) {
                        part.texture_file = texture_path(*map, absolute);
                        if (!part.texture_file.empty())
                            break;
                    }
                }
            }
            for (unsigned j = 0; j < 3; ++j)
                if (!std::isfinite(part.diffuse[j]))
                    throw std::runtime_error("non-finite OBJ diffuse color: " + file);
            for (auto face : group.second)
                material_part[face] = index;
            ObjMaterialMesh::tessellate_part(mesh, index, part);
            result.parts.push_back(std::move(part));
            ++index;
        }
        return result;
    }


    void ObjMaterialMesh::tessellate_part(SurfaceMesh &mesh, int index, Part &part) {
        part.positions.clear();
        part.normals.clear();
        part.texcoords.clear();
        part.indices.clear();
        part.source_faces.clear();
        const auto material = mesh.get_face_property<int>(material_part_property());
        // Part 0 draws the whole mesh when the property is gone, so it neither disappears nor
        // draws its faces twice.
        if (!material && index != 0)
            return;
        const auto normal = mesh.get_vertex_property<vec3>("v:normal");
        const auto texcoord = mesh.get_halfedge_property<vec2>("h:texcoord");
        Tessellator tessellator;
        for (auto f : mesh.faces()) {
            if (material && material[f] != index)
                continue;
            const auto before = tessellator.elements().size();
            tessellator.begin_polygon(mesh.compute_face_normal(f));
            tessellator.set_winding_rule(Tessellator::WINDING_NONZERO);
            tessellator.begin_contour();
            for (auto h : mesh.halfedges(f)) {
                const auto v = mesh.target(h);
                Tessellator::Vertex vertex(mesh.position(v), v.idx());
                vertex.append(normal ? normal[v] : vec3(0));
                vertex.append(texcoord ? texcoord[h] : vec2(0));
                tessellator.add_vertex(vertex);
            }
            tessellator.end_contour();
            tessellator.end_polygon();
            // A degenerate face contributes no triangles; it is skipped, not an error.
            if (tessellator.elements().size() == before)
                LOG_N_TIMES(10, WARNING) << "face " << f.idx() << " produced no triangles. " << COUNTER;
            part.source_faces.insert(part.source_faces.end(), tessellator.elements().size() - before, f.idx());
        }
        // One position, normal and texture coordinate per vertex, in that order, which is how
        // the tessellator lays out the data of each vertex it holds.
        for (const auto *v : tessellator.vertices()) {
            part.positions.emplace_back(v->data());
            part.normals.emplace_back(v->data() + 3);
            part.texcoords.emplace_back(v->data() + 6);
        }
        for (const auto &triangle : tessellator.elements())
            part.indices.insert(part.indices.end(), triangle.begin(), triangle.end());
        // Without an element buffer the drawable would draw the leftover vertices as triangles.
        if (part.indices.empty()) {
            part.positions.clear();
            part.normals.clear();
            part.texcoords.clear();
        }
    }


    namespace {
        // Copies one vertex attribute to the kept vertices: a filled attribute is one per vertex and
        // follows them, an empty one (the scheme does not use it) stays empty.
        template <typename T>
        std::vector<T> gather(const std::vector<T> &attribute, const std::vector<int> &remap, int count) {
            std::vector<T> kept;
            if (attribute.size() != remap.size())
                return kept;
            kept.resize(std::size_t(count));
            for (std::size_t v = 0; v < remap.size(); ++v)
                if (remap[v] >= 0)
                    kept[std::size_t(remap[v])] = attribute[v];
            return kept;
        }

        // Draws nothing: a part with no triangles uploads no geometry and no attribute, so no
        // leftover buffer of the previous scheme outlives its vertices.
        void clear_part(TrianglesDrawable *drawable) {
            drawable->update_vertex_buffer({});
            drawable->update_normal_buffer({});
            drawable->update_color_buffer({});
            drawable->update_texcoord_buffer({});
            drawable->update_element_buffer({});
        }

        // Uploads one material part. The library fills the buffers the drawable's coloring scheme
        // needs for the whole mesh, and the part keeps only its own triangles: a uniform color, a
        // texture, a color property or a scalar field renders on a part as on any other mesh, and a
        // host's edit reaches it because the mesh is read again on every update.
        void rebuild_part(Model *model, Drawable *target, int index) {
            auto *mesh = dynamic_cast<SurfaceMesh *>(model);
            auto *drawable = dynamic_cast<TrianglesDrawable *>(target);
            if (!mesh || !drawable)
                return;
            if (mesh->empty()) {  // buffer::update() uploads nothing, so there is no layout to read
                clear_part(drawable);
                return;
            }
            buffer::update(mesh, drawable);

            const auto material = mesh->get_face_property<int>(material_part_property());
            // Without the part property (a command discarded model properties) part 0 draws the whole
            // mesh, so no geometry is lost and none is drawn twice.
            if (!material && index != 0) {
                clear_part(drawable);
                return;
            }
            // buffer::update() has just uploaded the layout its scheme needs, and the model face of
            // every triangle as provenance: an element buffer when the scheme shares mesh vertices,
            // otherwise one vertex per face corner.
            const auto &buffers = drawable->cpu_buffers();
            const bool indexed = !buffers.indices.empty();
            const std::size_t triangles = (indexed ? buffers.indices.size() : buffers.vertices.size()) / 3;
            if (buffers.source_faces.size() != triangles) {  // no numbering left to split the mesh with
                clear_part(drawable);
                return;
            }

            std::vector<int> remap(buffers.vertices.size(), -1);
            std::vector<unsigned int> indices;
            std::vector<int> faces;
            int next = 0;
            for (std::size_t t = 0; t < triangles; ++t) {
                const int f = buffers.source_faces[t];
                if (f < 0 || (material && material[SurfaceMesh::Face(f)] != index))
                    continue;
                for (std::size_t i = t * 3; i < t * 3 + 3; ++i) {
                    const unsigned int source = indexed ? buffers.indices[i] : static_cast<unsigned int>(i);
                    if (remap[source] < 0)
                        remap[source] = next++;
                    indices.push_back(static_cast<unsigned int>(remap[source]));
                }
                faces.push_back(f);
            }

            if (indices.empty()) {  // no face of the part is left: draw nothing
                clear_part(drawable);
                return;
            }

            const auto vertices = gather(buffers.vertices, remap, next);
            const auto normals = gather(buffers.normals, remap, next);
            const auto colors = gather(buffers.colors, remap, next);
            const auto texcoords = gather(buffers.texcoords, remap, next);
            drawable->update_vertex_buffer(vertices);
            drawable->update_normal_buffer(normals);
            drawable->update_color_buffer(colors);
            drawable->update_texcoord_buffer(texcoords);
            drawable->update_element_buffer(indices);  // clears the provenance
            drawable->set_source_faces(faces);
        }
    } // namespace

    void ObjMaterialMesh::create_drawables() const {
        if (!mesh || !mesh->renderer())
            throw std::logic_error("attach OBJ mesh to a renderer before creating material drawables");
        auto &renderer = *mesh->renderer();
        // One part draws the whole surface, so it takes the standard name of the face drawable.
        const bool whole_surface = parts.size() == 1;
        for (const auto &part : parts) {
            const std::string name = whole_surface ? "faces" : part.name;
            for (const auto &existing : renderer.triangles_drawables())
                if (existing->name() == name)
                    throw std::logic_error("OBJ material drawable already exists: " + name);
        }
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto &part = parts[i];
            auto d = renderer.add_triangles_drawable(whole_surface ? "faces" : part.name);
            const int index = int(i);
            d->set_smooth_shading(false);
            d->set_distinct_back_color(false);
            // The imported color and texture stay the drawable's scheme until the host chooses
            // another one, so the first fill below already builds the buffers they need.
            d->set_uniform_coloring(vec4(part.diffuse, 1));
            if (!part.texture_file.empty()) {
                auto texture = TextureManager::request(part.texture_file, Texture::REPEAT);
                if (texture)
                    d->set_texture_coloring(State::HALFEDGE, "h:texcoord", texture.get());
            }
            // Update from the mesh rather than keeping the imported triangles, so a host's edit and
            // the drawable's coloring scheme both reach the part.
            d->set_update_func([index](Model *model, Drawable *target) { rebuild_part(model, target, index); });
            rebuild_part(mesh.get(), d, index);
        }
    }
} // namespace easy3d
