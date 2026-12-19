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

#include <easy3d/fileio/surface_mesh_io.h>

#include <cmath>
#include <fstream>

#include <easy3d/fileio/translator.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/surface_mesh_builder.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>

// Easy3D uses tinyobjloader, which is robust and handles multi-material files.
#define TINYOBJLOADER_IMPLEMENTATION
#define TINYOBJLOADER_USE_DOUBLE // use double
#include <3rd_party/tinyobjloader/tiny_obj_loader.h>

namespace easy3d {

    namespace io {


        bool load_obj(const std::string &file_name, SurfaceMesh *mesh) {
            if (!mesh) {
                LOG(ERROR) << "null mesh pointer";
                return false;
            }

            if (!file_system::is_file(file_name)) {
                LOG(ERROR) << "file does not exist: " << file_system::simple_name(file_name);
                return false;
            }

            tinyobj::ObjReaderConfig config;
            config.triangulate = false;
            config.vertex_color = false;
            tinyobj::ObjReader reader;
            if (!reader.ParseFromFile(file_name, config)) {
                LOG(ERROR) << "failed parsing file: " + file_name + ". " << reader.Error() << reader.Warning();
                return false;
            }

            // --------------------- collect the data ------------------------

            const std::vector<tinyobj::shape_t> &shapes = reader.GetShapes();
            if (shapes.empty()) {
                LOG(WARNING) << "file contains no shape";
                return false;
            }
            const tinyobj::attrib_t &attrib = reader.GetAttrib();
            const std::vector<tinyobj::material_t> &materials = reader.GetMaterials();

            std::vector<vec2> texcoords;
            for (std::size_t v = 0; v < attrib.texcoords.size(); v += 2)
                texcoords.emplace_back(vec2(attrib.texcoords.data() + v));

            // ------------------------ build the mesh ------------------------

            mesh->clear();

            SurfaceMeshBuilder builder(mesh);
            builder.begin_surface();

            // add vertices
            const Translator::Status status = Translator::instance()->status();
            if (status == Translator::DISABLED) {
                for (std::size_t v = 0; v < attrib.vertices.size(); v += 3)
                    builder.add_vertex(vec3(attrib.vertices.data() + v));
            } else if (status == Translator::TRANSLATE_USE_FIRST_POINT && attrib.vertices.size() >= 3) {
                const dvec3 origin = dvec3(attrib.vertices.data());
                builder.add_vertex(vec3(0, 0, 0));
                for (std::size_t v = 3; v < attrib.vertices.size(); v += 3) {
                    const double *data = attrib.vertices.data() + v;
                    builder.add_vertex(vec3(static_cast<float>(data[0] - origin.x), static_cast<float>(data[1] - origin.y), static_cast<float>(data[2] - origin.z)));
                }
                auto trans = mesh->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                trans[0] = origin;
                LOG(INFO) << "model translated w.r.t. the first vertex (" << origin << "), stored as ModelProperty<dvec3>(\"translation\")";
            } else if (status == Translator::TRANSLATE_USE_LAST_KNOWN_OFFSET) {
                const dvec3 &origin = Translator::instance()->translation();
                builder.add_vertex(vec3(0, 0, 0));
                for (std::size_t v = 3; v < attrib.vertices.size(); v += 3) {
                    const double *data = attrib.vertices.data() + v;
                    builder.add_vertex(vec3(static_cast<float>(data[0] - origin.x), static_cast<float>(data[1] - origin.y), static_cast<float>(data[2] - origin.z)));
                }
                auto trans = mesh->add_model_property<dvec3>("translation", dvec3(0, 0, 0));
                trans[0] = origin;
                LOG(INFO) << "model translated w.r.t. last known reference point (" << origin << "), stored as ModelProperty<dvec3>(\"translation\")";
            }

            // has per vertex color
            if (attrib.colors.size() == attrib.vertices.size()) {
                auto colors = mesh->add_vertex_property<vec3>("v:color");
                for (unsigned int v = 0; v < mesh->n_vertices(); ++v)
                    colors[SurfaceMesh::Vertex(v)] = vec3(attrib.colors.data() + v * 3);
            }

            // create texture coordinate property if texture coordinates present
            SurfaceMesh::HalfedgeProperty<vec2> prop_texcoords;
            if (!texcoords.empty())
                prop_texcoords = mesh->add_halfedge_property<vec2>("h:texcoord");

            auto find_face_halfedge = [](SurfaceMesh *mesh, SurfaceMesh::Face face,
                                         SurfaceMesh::Vertex v) -> SurfaceMesh::Halfedge {
                for (auto h : mesh->halfedges(face)) {
                    if (mesh->target(h) == v)
                        return h;
                }
                LOG_N_TIMES(3, ERROR) << "failed to find halfedge pointing to " << v << " in face " << face << ". " << COUNTER;
                return SurfaceMesh::Halfedge();
            };

            // invalid faces are also kept, to ensure correct face indices
            std::vector<SurfaceMesh::Face> faces;
            for (size_t i = 0; i < shapes.size(); i++) {
                std::size_t index_offset = 0;
                LOG_IF(shapes[i].mesh.num_face_vertices.size() != shapes[i].mesh.material_ids.size(), ERROR) << "shapes[i].mesh.num_face_vertices.size() != shapes[i].mesh.material_ids.size()";
                LOG_IF(shapes[i].mesh.num_face_vertices.size() != shapes[i].mesh.smoothing_group_ids.size(), ERROR) << "shapes[i].mesh.num_face_vertices.size() != shapes[i].mesh.smoothing_group_ids.size()";

                for (std::size_t face_idx = 0; face_idx < shapes[i].mesh.num_face_vertices.size(); ++face_idx) {
                    std::size_t face_size = shapes[i].mesh.num_face_vertices[face_idx];

                    std::vector<SurfaceMesh::Vertex> vertices;
                    std::vector<int> texcoord_ids;
                    for (std::size_t v = 0; v < face_size; v++) {
                        const tinyobj::index_t &face = shapes[i].mesh.indices[index_offset + v];
                        vertices.emplace_back(face.vertex_index);
                        if (prop_texcoords)
                            texcoord_ids.emplace_back(face.texcoord_index);
                    }

                    SurfaceMesh::Face face = builder.add_face(vertices);
                    faces.push_back(face);
                    // A face without texture indices has texcoord_index == -1 for its vertices, and a
                    // malformed file can carry any index: both would read outside 'texcoords'.
                    if (prop_texcoords && face.is_valid() && texcoord_ids.size() == vertices.size()) {
                        auto begin = find_face_halfedge(mesh, face, builder.face_vertices()[0]);
                        if (begin.is_valid()) {
                            auto cur = begin;
                            std::size_t idx = 0;
                            do {
                                const int tid = texcoord_ids[idx++];
                                if (tid >= 0 && static_cast<std::size_t>(tid) < texcoords.size())
                                    prop_texcoords[cur] = texcoords[tid];
                                cur = mesh->next(cur);
                            } while (cur != begin);
                        }
                    }

                    index_offset += face_size;
                }
            }

            builder.end_surface();

            // now the material
            if (!materials.empty()) {
                auto face_color = mesh->add_face_property<vec3>("f:color");
                int face_idx = 0;
                for (std::size_t i = 0; i < shapes.size(); i++) {
                    for (std::size_t f = 0; f < shapes[i].mesh.num_face_vertices.size(); f++) {
                        auto face = faces[face_idx];
                        if (face.is_valid()) {
                            // material_ids[] is -1 when a face has no material (e.g., no 'usemtl' was
                            // given), and it can be out of range on a malformed file
                            const int material_id = shapes[i].mesh.material_ids[f];
                            if (material_id >= 0 && static_cast<std::size_t>(material_id) < materials.size())
                                face_color[face] = vec3(materials[material_id].diffuse);
                        }
                        ++face_idx;
                    }
                }

                for (const auto &mat : materials) {
                    LOG_IF(!mat.ambient_texname.empty(), WARNING) << "ambient texture ignored: " << mat.ambient_texname;
                    LOG_IF(!mat.diffuse_texname.empty(), WARNING) << "diffuse texture ignored: " << mat.diffuse_texname;
                    LOG_IF(!mat.specular_texname.empty(), WARNING) << "specular texture ignored: " << mat.specular_texname;
                }
            }

            return mesh->n_faces() > 0;
        }
    }
}


namespace easy3d {

    namespace io {


        bool save_obj(const std::string &file_name, const SurfaceMesh *mesh) {
            if (!mesh) {
                LOG(ERROR) << "null mesh pointer";
                return false;
            }

            // the indices written below are element handles: the faces of a mesh with uncollected
            // garbage would refer to vertices that are not written
            if (mesh->has_garbage()) {
                LOG(ERROR) << "the mesh has uncollected garbage (call collect_garbage() before saving)";
                return false;
            }

            // Positions are the geometry itself, so a non-finite one cannot be skipped: the save
            // fails instead of writing a file that no reader can use.
            auto points = mesh->get_vertex_property<vec3>("v:point");
            for (auto vit = mesh->vertices_begin(); vit != mesh->vertices_end(); ++vit) {
                const vec3 &p = points[*vit];
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
                    LOG(ERROR) << "the mesh has a vertex with a non-finite position: not saved";
                    return false;
                }
            }

            std::ofstream out(file_name.c_str());
            if (out.fail()) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            // comment
            out << "# OBJ exported from Easy3D (liangliang.nan@gmail.com)\n";

            // vertices
            auto trans = mesh->get_model_property<dvec3>("translation");
            if (trans) { // has translation
                const dvec3 &origin = trans[0];
                for (auto vit = mesh->vertices_begin(); vit != mesh->vertices_end(); ++vit) {
                    const vec3 &p = points[*vit];
                    out << "v " << p.x + origin.x << " " << p.y + origin.y << " " << p.z + origin.z << "\n";
                }
            } else { // no translation
                for (auto vit = mesh->vertices_begin(); vit != mesh->vertices_end(); ++vit)
                    out << "v " << points[*vit] << "\n";
            }

            // normals
            // An optional property is written only when all its values are usable. A zero or
            // non-finite value means the data was never computed, so saving it would store a
            // property that no one can use.
            auto normals = mesh->get_vertex_property<vec3>("v:normal");
            bool with_normals = static_cast<bool>(normals);
            if (with_normals) {
                for (auto vit = mesh->vertices_begin(); vit != mesh->vertices_end(); ++vit) {
                    const vec3 &n = normals[*vit];
                    if (!std::isfinite(n.x) || !std::isfinite(n.y) || !std::isfinite(n.z) || n.length() == 0.0f) {
                        with_normals = false;
                        break;
                    }
                }
                if (!with_normals)
                    LOG(WARNING) << "vertex normals are empty, zero, or not finite: not written";
            }
            if (with_normals) {
                for (auto vit = mesh->vertices_begin(); vit != mesh->vertices_end(); ++vit)
                    out << "vn " << normals[*vit] << "\n";
            }

            // optionally texture coordinates
            // Texture coordinates that are all (0, 0) or not finite were never set: they are not
            // written, and the faces then carry no texture index.
            bool with_tex_coord = false;
            auto tex_coord = mesh->get_halfedge_property<vec2>("h:texcoord");
            if (tex_coord) {
                bool any_used = false, all_finite = true;
                for (auto hit = mesh->halfedges_begin(); hit != mesh->halfedges_end(); ++hit) {
                    const vec2 &tex = tex_coord[*hit];
                    if (!std::isfinite(tex.x) || !std::isfinite(tex.y)) {
                        all_finite = false;
                        break;
                    }
                    if (tex.x != 0.0f || tex.y != 0.0f)
                        any_used = true;
                }
                with_tex_coord = all_finite && any_used;
                if (!with_tex_coord)
                    LOG(WARNING) << "texture coordinates are all zero or not finite: not written";
            }
            if (with_tex_coord) {
                for (auto hit = mesh->halfedges_begin(); hit != mesh->halfedges_end(); ++hit)
                    out << "vt " << tex_coord[*hit] << "\n";
            }

            // faces
            for (auto fit = mesh->faces_begin(); fit != mesh->faces_end(); ++fit) {
                out << "f ";
                auto fvit = mesh->vertices(*fit), fvend = fvit;
                auto fhit = mesh->halfedges(*fit);
                do {
                    // Only the indices that were actually written may appear: a "v/vt" form without
                    // any "vt" line, or a normal index without any "vn" line, is invalid (and this
                    // reader resolves the second component as a texture coordinate).
                    out << (*fvit).idx() + 1;
                    if (with_tex_coord)
                        out << "/" << (*fhit).idx() + 1;
                    else if (with_normals)
                        out << "/"; // no texture coordinate, but a normal index follows
                    if (with_normals)
                        out << "/" << (*fvit).idx() + 1; // one normal per vertex, written in vertex order
                    if (with_tex_coord)
                        ++fhit;
                    out << " ";
                } while (++fvit != fvend);
                out << "\n";
            }

            return true;
        }


    } // namespace io

} // namespace easy3d
