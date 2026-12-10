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
#include <cmath>
#include <set>
#include <unordered_map>

#include <easy3d/algo/surface_mesh_polygonization.h>
#include <easy3d/algo/surface_mesh_enumerator.h>
#include <easy3d/algo/polygon_partition.h>
#include <easy3d/algo/tessellator.h>
#include <easy3d/core/surface_mesh_builder.h>
#include <easy3d/util/logging.h>


namespace easy3d {

    namespace {

        // A polygon with collinear vertices encloses no area. Float rounding can leave a tiny non-zero
        // Newell vector, so compare the area against the squared longest edge (a dimensionless aspect ratio).
        bool is_zero_area(const std::vector<vec3> &points) {
            if (points.size() < 3)
                return true;

            const vec3 origin = points[0];
            float max_len2 = 0.0f;
            vec3 n(0.0f);
            for (std::size_t i = 0; i < points.size(); ++i) {
                const vec3 &p = points[i];
                const vec3 &q = points[(i + 1) % points.size()];
                const vec3 e = q - p;
                max_len2 = std::max(max_len2, dot(e, e));
                n += cross(p - origin, q - origin);
            }
            if (!(max_len2 > 0.0f))
                return true;
            return 0.5f * length(n) <= 1e-6f * max_len2;
        }

        // Merges two contours of one patch that share an edge. Both contours run in the same direction, so a shared
        // edge appears in one contour and reversed in the other. The two contours must touch only along that edge,
        // and the union must enclose an area. Repeated until no such pair is left, so a planar patch ends up as one
        // face; that face follows the patch boundary and may be non-convex.
        void merge_coplanar_neighbours(std::vector<std::vector<SurfaceMesh::Vertex> > &polygons,
                                       const SurfaceMesh *mesh) {
            bool merged = true;
            while (merged) {
                merged = false;
                for (std::size_t a = 0; a < polygons.size() && !merged; ++a) {
                    const std::size_t na = polygons[a].size();
                    for (std::size_t b = a + 1; b < polygons.size() && !merged; ++b) {
                        const std::size_t nb = polygons[b].size();
                        for (std::size_t i = 0; i < na && !merged; ++i) {
                            const SurfaceMesh::Vertex u = polygons[a][i];
                            const SurfaceMesh::Vertex v = polygons[a][(i + 1) % na];
                            for (std::size_t j = 0; j < nb && !merged; ++j) {
                                if (polygons[b][j] != v || polygons[b][(j + 1) % nb] != u)
                                    continue;

                                // the union: polygon a starting at v, then the vertices of b strictly between u and v
                                std::vector<SurfaceMesh::Vertex> loop;
                                loop.reserve(na + nb - 2);
                                for (std::size_t k = 0; k < na; ++k)
                                    loop.push_back(polygons[a][(i + 1 + k) % na]);
                                for (std::size_t k = 2; k < nb; ++k)
                                    loop.push_back(polygons[b][(j + k) % nb]);

                                // the two contours must touch only along the shared edge
                                std::set<int> ids;
                                bool simple = true;
                                for (auto w: loop) {
                                    if (!ids.insert(w.idx()).second) {
                                        simple = false;
                                        break;
                                    }
                                }
                                if (!simple)
                                    continue;

                                std::vector<vec3> points;
                                points.reserve(loop.size());
                                for (auto w: loop)
                                    points.push_back(mesh->position(w));
                                if (is_zero_area(points))
                                    continue;

                                polygons[a] = loop;
                                polygons.erase(polygons.begin() + b);
                                merged = true;
                            }
                        }
                    }
                }
            }
        }

        // A vertex on the border of the model whose two border edges continue each other lies in the middle of a
        // straight border edge, so it can be left out of the boundary loop of its patch. That is only allowed
        // when each of its other edges is interior to the same patch: otherwise the vertex ends a fold, and
        // leaving it out would cut the corner of the other patch.
        bool is_straight_border_vertex(const SurfaceMesh *mesh, SurfaceMesh::FaceProperty<int> patch_id,
                                       int patch, SurfaceMesh::Vertex v, float angle_threshold) {
            vec3 dir[2];
            int num_border = 0;
            for (auto h: mesh->halfedges(v)) {
                if (mesh->is_border(mesh->edge(h))) {
                    if (num_border == 2)
                        return false;
                    dir[num_border] = mesh->position(mesh->target(h)) - mesh->position(v);
                    ++num_border;
                } else if (patch_id[mesh->face(h)] != patch ||
                           patch_id[mesh->face(mesh->opposite(h))] != patch)
                    return false;
            }
            if (num_border != 2)
                return false;

            return geom::to_degrees(geom::angle(dir[0], dir[1])) > 180.0f - angle_threshold;
        }


        // -------------------------------------------------------------------------------------------
        // A patch with holes is divided by cuts instead of a convex partition (this follows PlaneMerger of
        // PolyFit). A cut joins a vertex of the outer boundary to a vertex of a hole, so a hole is opened
        // without a new vertex, and two pieces that meet along a cut have no straight corner there.
        // -------------------------------------------------------------------------------------------

        typedef std::vector<SurfaceMesh::Vertex> Contour;

        // A closed loop of the boundary of a patch, projected into the patch plane.
        struct RegionLoop {
            Contour vertices;
            Polygon2 points;
        };

        // A cut from a vertex of the outer loop to a vertex of a hole.
        struct Bridge {
            std::size_t outer;
            std::size_t hole;
            double length;
        };


        // true if the segment from 'p' to 'q' continues one of the two boundary edges at 'p' (index 'i' in the
        // loop). Such a cut would leave a straight corner at 'p', which the cuts must avoid.
        bool continues_boundary(const vec2 &p, const vec2 &q, const Polygon2 &loop, std::size_t i,
                                float angle_threshold) {
            const vec2 dir = q - p;
            if (!(dot(dir, dir) > 0.0f))
                return true;

            // the cosine is close to 1 (or to -1) when the two directions are nearly parallel (or opposite), so
            // the same test covers a small turn and a straight continuation
            const double aligned = std::cos(geom::to_radians(angle_threshold));
            const std::size_t num = loop.size();
            const vec2 edges[2] = {loop[(i + num - 1) % num] - p, loop[(i + 1) % num] - p};
            for (const auto &e : edges) {
                if (!(dot(e, e) > 0.0f))
                    continue;
                if (std::abs(geom::cos_angle(dir, e)) > aligned)
                    return true;
            }
            return false;
        }


        // Builds the loop: outer vertex 'o_from' -> outer chain -> 'o_to' -> cut to hole vertex 'h_from' ->
        // hole chain -> 'h_to' -> cut back to 'o_from'.
        void build_piece(const RegionLoop &outer, std::size_t o_from, std::size_t o_to,
                         const RegionLoop &hole, std::size_t h_from, std::size_t h_to, Contour &piece) {
            piece.clear();

            piece.push_back(outer.vertices[o_from]);
            for (std::size_t i = o_from; i != o_to;) {
                i = (i + 1) % outer.vertices.size();
                piece.push_back(outer.vertices[i]);
            }

            piece.push_back(hole.vertices[h_from]);
            for (std::size_t j = h_from; j != h_to;) {
                j = (j + 1) % hole.vertices.size();
                piece.push_back(hole.vertices[j]);
            }
        }


        // Checks a piece and makes it counter-clockwise, i.e., in the direction of the patch normal. A repeated
        // vertex makes is_simple() fail, because it repeats a position.
        bool make_piece(const Contour &piece, const Plane3 &plane, const SurfaceMesh *mesh,
                        Contour &result, Polygon2 &points) {
            if (piece.size() < 3)
                return false;

            points.clear();
            for (auto v: piece)
                points.push_back(plane.to_2d(mesh->position(v)));
            if (!points.is_simple())
                return false;

            if (points.is_clockwise()) {
                std::reverse(points.begin(), points.end());
                result.assign(piece.rbegin(), piece.rend());
            } else
                result = piece;
            return true;
        }


        // Divides one region into polygons without holes. Each hole is opened by two cuts between the outer
        // loop and the hole, which makes two pieces and removes one hole. The function is called again for
        // the two pieces, until no hole is left.
        bool divide_region(const RegionLoop &outer, const std::vector<RegionLoop> &holes,
                           const Plane3 &plane, const SurfaceMesh *mesh, std::vector<Contour> &pieces,
                           float angle_threshold) {
            if (holes.empty()) {
                pieces.push_back(outer.vertices);
                return true;
            }

            const RegionLoop &hole = holes.front();

            // a cut that continues a boundary edge would leave a straight corner
            std::vector<Bridge> bridges;
            for (std::size_t i = 0; i < outer.points.size(); ++i)
                for (std::size_t j = 0; j < hole.points.size(); ++j) {
                    if (continues_boundary(outer.points[i], hole.points[j], outer.points, i, angle_threshold) ||
                        continues_boundary(hole.points[j], outer.points[i], hole.points, j, angle_threshold))
                        continue;
                    Bridge bridge;
                    bridge.outer = i;
                    bridge.hole = j;
                    bridge.length = length(hole.points[j] - outer.points[i]);
                    bridges.push_back(bridge);
                }
            if (bridges.size() < 2)
                return false;

            std::sort(bridges.begin(), bridges.end(), [](const Bridge &a, const Bridge &b) {
                if (a.length != b.length)
                    return a.length < b.length;
                if (a.outer != b.outer)
                    return a.outer < b.outer;
                return a.hole < b.hole;
            });
            const std::size_t num_bridges = std::min<std::size_t>(bridges.size(), 64);

            for (std::size_t a = 0; a < num_bridges; ++a) {
                const Bridge &first = bridges[a];
                for (std::size_t b = a + 1; b < num_bridges; ++b) {
                    const Bridge &second = bridges[b];
                    if (first.outer == second.outer || first.hole == second.hole)
                        continue;

                    Contour piece_a, piece_b;
                    build_piece(outer, first.outer, second.outer, hole, second.hole, first.hole, piece_a);
                    build_piece(outer, second.outer, first.outer, hole, first.hole, second.hole, piece_b);

                    RegionLoop loop_a, loop_b;
                    if (!make_piece(piece_a, plane, mesh, loop_a.vertices, loop_a.points))
                        continue;
                    if (!make_piece(piece_b, plane, mesh, loop_b.vertices, loop_b.points))
                        continue;

                    // every other hole must lie inside one of the two pieces
                    std::vector<RegionLoop> holes_a, holes_b;
                    bool ok = true;
                    for (std::size_t k = 1; k < holes.size() && ok; ++k) {
                        if (loop_a.points.contains(holes[k].points.front()))
                            holes_a.push_back(holes[k]);
                        else if (loop_b.points.contains(holes[k].points.front()))
                            holes_b.push_back(holes[k]);
                        else
                            ok = false;
                    }
                    if (!ok)
                        continue;

                    std::vector<Contour> pieces_a, pieces_b;
                    if (!divide_region(loop_a, holes_a, plane, mesh, pieces_a, angle_threshold))
                        continue;
                    if (!divide_region(loop_b, holes_b, plane, mesh, pieces_b, angle_threshold))
                        continue;

                    for (const auto &piece : pieces_a)
                        pieces.push_back(piece);
                    for (const auto &piece : pieces_b)
                        pieces.push_back(piece);
                    return true;
                }
            }
            return false;
        }


        // Divides one planar patch into polygons without holes. Returns false if a cut cannot be found, and the
        // caller then normalizes the patch boundaries with the CSG operators.
        bool cut_holes(const SurfaceMesh *mesh, const Plane3 &plane, const std::vector<Contour> &outers,
                       const std::vector<Contour> &hole_contours, float angle_threshold,
                       std::vector<Contour> &pieces) {
            std::vector<RegionLoop> hole_loops(hole_contours.size());
            for (std::size_t i = 0; i < hole_contours.size(); ++i) {
                hole_loops[i].vertices = hole_contours[i];
                for (auto v: hole_contours[i])
                    hole_loops[i].points.push_back(plane.to_2d(mesh->position(v)));
            }

            pieces.clear();
            for (const auto &contour : outers) {
                RegionLoop outer;
                outer.vertices = contour;
                for (auto v: contour)
                    outer.points.push_back(plane.to_2d(mesh->position(v)));

                std::vector<RegionLoop> holes;   // the holes of this outer loop
                for (const auto &hole : hole_loops) {
                    if (outer.points.contains(hole.points.front()))
                        holes.push_back(hole);
                }

                if (holes.empty()) {
                    pieces.push_back(outer.vertices);
                    continue;
                }

                std::vector<Contour> found;
                if (!divide_region(outer, holes, plane, mesh, found, angle_threshold))
                    return false;

                // the pieces must cover the region (measured on the patch plane)
                double expected = outer.points.area();
                for (const auto &hole : holes)
                    expected -= hole.points.area();
                double actual = 0.0;
                for (const auto &piece : found) {
                    Polygon2 points;
                    for (auto v: piece)
                        points.push_back(plane.to_2d(mesh->position(v)));
                    actual += points.area();
                }
                if (std::abs(actual - expected) > 1e-4 * std::max(1.0, std::abs(expected)))
                    return false;

                pieces.insert(pieces.end(), found.begin(), found.end());
            }
            return !pieces.empty();
        }

    }


    void SurfaceMeshPolygonization::apply(SurfaceMesh *mesh, float angle_threshold) {
        if (!mesh)
            return;

        int orig_faces = static_cast<int>(mesh->n_faces());
        int num_reduced(0);
        do {
            int prev_faces = static_cast<int>(mesh->n_faces());
            internal_apply(mesh, angle_threshold);
            num_reduced = prev_faces - static_cast<int>(mesh->n_faces());
        } while (num_reduced > 0);

        int current_faces = static_cast<int>(mesh->n_faces());
        if (current_faces < orig_faces)
            LOG(INFO) << orig_faces << " faces merged into " << current_faces;
    }


    // splits a planar patch (outer boundaries and holes) into convex polygons. The patch boundaries are first
    // normalized with the CSG operators (tessellator.h), because PolygonPartition requires simple contours
    // without self-intersections or overlaps.
    std::vector<SurfaceMeshPolygonization::Contour>
    SurfaceMeshPolygonization::split_complex_contour(
            const std::vector<Contour> &outer_polys,
            const std::vector<Contour> &hole_polys,
            const vec3 &normal,
            const SurfaceMesh *mesh,
            SurfaceMeshBuilder &builder,
            const std::vector<SurfaceMesh::Vertex> &vertex_map) const
    {
        if (outer_polys.empty() || outer_polys.front().empty())
            return {};

        // Resolve self-intersections/overlaps and obtain simple contours. The patch material is on the left of
        // the outer boundaries, so the positive winding rule extracts exactly the patch interior.
        Tessellator tessellator;
        tessellator.set_boundary_only(true);
        tessellator.begin_polygon(normal);
        tessellator.set_winding_rule(Tessellator::WINDING_POSITIVE);
        auto add_contour = [&](const Contour &con) {
            tessellator.begin_contour();
            for (auto v: con)
                tessellator.add_vertex(mesh->position(v), v.idx());
            tessellator.end_contour();
        };
        for (const auto &poly : outer_polys)
            add_contour(poly);
        for (const auto &poly : hole_polys)
            add_contour(poly);
        tessellator.end_polygon();

        const auto &vertices = tessellator.vertices();
        const auto &elements = tessellator.elements();
        if (elements.empty())
            return {};

        // Build the shared vertex pool for PolygonPartition. Vertices of the input mesh are mapped to their
        // corresponding builder vertices; vertices created at intersections are added to the builder.
        const Plane3 plane(mesh->position(outer_polys.front().front()), normal);

        std::vector<vec2> points;
        std::vector<SurfaceMesh::Vertex> point_vertices;
        std::unordered_map<std::size_t, std::size_t> point_index;       // tessellator vertex -> pool index
        std::unordered_map<int, std::size_t> original_point_index;      // input vertex index -> pool index
        std::unordered_map<std::size_t, SurfaceMesh::Vertex> new_vertices;

        auto pool_index = [&](std::size_t i) -> std::size_t {
            auto it = point_index.find(i);
            if (it != point_index.end())
                return it->second;

            const auto *tv = vertices[i];
            const vec3 p(static_cast<float>((*tv)[0]), static_cast<float>((*tv)[1]),
                         static_cast<float>((*tv)[2]));

            std::size_t idx;
            if (tv->index >= 0) {
                // the same input vertex can appear in several contours
                auto original = original_point_index.find(tv->index);
                if (original != original_point_index.end())
                    return original->second;
                idx = points.size();
                points.push_back(plane.to_2d(p));
                point_vertices.push_back(vertex_map[tv->index]);
                original_point_index[tv->index] = idx;
            }
            else {
                auto created = new_vertices.find(i);
                SurfaceMesh::Vertex v;
                if (created != new_vertices.end())
                    v = created->second;
                else {
                    v = builder.add_vertex(p);
                    new_vertices[i] = v;
                }
                idx = points.size();
                points.push_back(plane.to_2d(p));
                point_vertices.push_back(v);
            }

            point_index[i] = idx;
            return idx;
        };

        std::vector<PolygonPartition::Polygon> polygons;    // counter-clockwise
        std::vector<PolygonPartition::Polygon> holes;       // clockwise

        for (const auto &element : elements) {
            if (element.size() < 3)
                continue;

            PolygonPartition::Polygon poly;
            poly.reserve(element.size());
            for (auto i : element)
                poly.push_back(pool_index(i));

            // The tessellator returns outer boundaries in counter-clockwise and holes in clockwise order.
            double twice_area = 0.0;
            for (std::size_t k = 0; k < poly.size(); ++k) {
                const vec2 &a = points[poly[k]];
                const vec2 &b = points[poly[(k + 1) % poly.size()]];
                twice_area += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
            }
            if (twice_area > 0.0)
                polygons.push_back(poly);
            else if (twice_area < 0.0)
                holes.push_back(poly);
        }

        if (polygons.empty())
            return {};

        std::vector<PolygonPartition::Polygon> parts;
        if (!PolygonPartition::apply(points, polygons, holes, parts)) {
            LOG(WARNING) << "failed to perform convex partition of a complex polygon (the patch's faces are kept)";
#ifndef NDEBUG
            for (const auto &poly : polygons)
                LOG(WARNING) << "polygon: " << poly;
            for (const auto &hole : holes)
                LOG(WARNING) << "hole: " << hole;
#endif
            return {};
        }

        std::vector<Contour> result;
        result.reserve(parts.size());
        for (const auto &part : parts) {
            // A normalized boundary can touch itself at a vertex, and the partition then returns a part that
            // repeats that vertex (a pinch point). Split it into simple cycles sharing the pinch vertex, because
            // the builder rejects a polygon with a repeated vertex. The cycles cover the same area.
            std::vector<std::size_t> cycle;
            std::unordered_map<std::size_t, std::size_t> in_cycle;   // pool point -> position in cycle
            auto emit = [&](std::size_t from) {
                if (cycle.size() - from < 3)
                    return;
                // The partition can return zero-area slivers when the patch boundary has collinear vertices.
                std::vector<vec3> pts;
                pts.reserve(cycle.size() - from);
                for (std::size_t k = from; k < cycle.size(); ++k)
                    pts.push_back(vec3(points[cycle[k]].x, points[cycle[k]].y, 0.0f));
                if (is_zero_area(pts))
                    return;
                Contour ct;
                ct.reserve(pts.size());
                for (std::size_t k = from; k < cycle.size(); ++k)
                    ct.push_back(point_vertices[cycle[k]]);
                result.push_back(ct);
            };
            for (auto id : part) {
                auto it = in_cycle.find(id);
                if (it != in_cycle.end()) {
                    emit(it->second);
                    for (std::size_t k = it->second + 1; k < cycle.size(); ++k)
                        in_cycle.erase(cycle[k]);
                    cycle.resize(it->second + 1);   // keep the repeated point as the start of the next cycle
                } else {
                    in_cycle[id] = cycle.size();
                    cycle.push_back(id);
                }
            }
            emit(0);
        }
        return result;
    }


    void SurfaceMeshPolygonization::internal_apply(SurfaceMesh *mesh, float angle_threshold) {
        SurfaceMesh model = *mesh;

        // Degenerate faces enclose no area (a zero-length edge or a zero-area collinear polygon). Remove them
        // before the planar partition, which cannot merge them and would report them on every pass.
        std::vector<SurfaceMesh::Face> degenerate_faces;
        for (auto f: model.faces()) {
            if (model.is_degenerate(f))
                degenerate_faces.push_back(f);
        }
        for (auto f: degenerate_faces)
            model.delete_face(f);

        const std::string partition_name = "f:planar_partition";
        auto patch_id = model.get_face_property<int>(partition_name);
        if (!patch_id)
            patch_id = model.add_face_property<int>(partition_name, -1);
        else {
            for (auto f: model.faces())
                patch_id[f] = -1;
        }

        const int num = SurfaceMeshEnumerator::enumerate_planar_components(&model, patch_id, angle_threshold);

        // the faces of each planar patch, and the faces that do not belong to any patch (degenerate components)
        std::vector< std::vector<SurfaceMesh::Face> > patch_faces(num);
        std::vector<SurfaceMesh::Face> unassigned_faces;
        for (auto f: model.faces()) {
            int id = patch_id[f];
            if (id >= 0)
                patch_faces[id].push_back(f);
            else
                unassigned_faces.push_back(f);
        }

        // for each planar patch, find all its boundary halfedges
        std::vector<std::set<SurfaceMesh::Halfedge> > boundary_edges(num);
        for (auto e: model.edges()) {
            if (model.is_border(e)) {
                auto h = model.halfedge(e, 0);
                if (model.is_border(h))
                    h = model.opposite(h);
                int id = patch_id[model.face(h)];
                if (id >= 0)    // unassigned faces are kept unchanged, so they contribute no boundary
                    boundary_edges[id].insert(h);
            } else {
                auto f0 = model.face(e, 0);
                auto f1 = model.face(e, 1);
                int id0 = patch_id[f0];
                int id1 = patch_id[f1];
                if (id0 != id1) {
                    if (id0 >= 0)
                        boundary_edges[id0].insert(model.halfedge(e, 0));
                    if (id1 >= 0)
                        boundary_edges[id1].insert(model.halfedge(e, 1));
                }
            }
        }

        // for each planar patch, determine its face normal
        std::vector<vec3> patch_normals(num, vec3(0, 0, 0));
        auto face_normals = model.get_face_property<vec3>("f:normal");
        if (!face_normals) {
            model.update_face_normals();
            face_normals = model.get_face_property<vec3>("f:normal");
        }
        for (auto f: model.faces()) {
            int id = patch_id[f];
            if (id >= 0)
                patch_normals[id] += face_normals[f];
        }
        for (auto& n : patch_normals)
            n.normalize();

        mesh->clear();
        SurfaceMeshBuilder builder(mesh);
        builder.begin_surface();

        // map the vertices of the input mesh to the vertices of the rebuilt mesh. The new indices cannot be
        // assumed to coincide with the old ones (the input mesh may contain deleted/isolated vertices).
        std::vector<SurfaceMesh::Vertex> vertex_map(model.vertices_size());
        for (auto v: model.vertices())
            vertex_map[v.idx()] = builder.add_vertex(model.position(v));

        auto remap = [&vertex_map](const Contour &poly) {
            Contour result;
            result.reserve(poly.size());
            for (auto v: poly)
                result.push_back(vertex_map[v.idx()]);
            return result;
        };

        auto is_valid_polygon = [](const Contour &poly) {
            if (poly.size() < 3)
                return false;
            for (std::size_t i = 0; i < poly.size(); ++i) {
                if (poly[i] == poly[(i + 1) % poly.size()])
                    return false;
            }
            return true;
        };

        // keep the original faces of a patch when the patch cannot be merged
        auto add_original_faces = [&](const std::vector<SurfaceMesh::Face>& faces) {
            for (auto f: faces) {
                Contour poly;
                for (auto v: model.vertices(f))
                    poly.push_back(v);
                if (!is_valid_polygon(poly)) {
                    LOG_N_TIMES(3, WARNING) << "skipping an invalid face. " << COUNTER;
                    continue;
                }
                if (!builder.add_face(remap(poly)).is_valid())
                    LOG_N_TIMES(3, WARNING) << "failed to add a face to the surface mesh. " << COUNTER;
            }
        };

        add_original_faces(unassigned_faces);

        for (int patch_idx = 0; patch_idx < num; ++patch_idx) {
            auto &edges = boundary_edges[patch_idx]; // contains all the boundaries edges of a planar patch
            const auto &loops = extract_boundary_loop(&model, patch_id, patch_idx, edges);

            std::vector<Loop> outers;   // boundary loops enclosing patch material
            std::vector<Loop> holes;    // boundary loops enclosing holes
            if (loops.empty() || !classify(&model, loops, patch_normals[patch_idx], outers, holes)) {
                // the patch cannot be merged into polygons without holes; keep its faces unchanged
                add_original_faces(patch_faces[patch_idx]);
                continue;
            }

            std::vector<Contour> outer_polys;
            outer_polys.reserve(outers.size());
            bool valid = true;
            for (const auto& loop : outers) {
                Contour poly;
                poly.reserve(loop.size());
                for (auto h: loop)
                    poly.push_back(model.target(h));
                if (!is_valid_polygon(poly)) {
                    valid = false;
                    break;
                }
                outer_polys.push_back(poly);
            }
            if (!valid) {
                add_original_faces(patch_faces[patch_idx]);
                continue;
            }

            std::vector<Contour> hole_polys;
            hole_polys.reserve(holes.size());
            for (const auto& hs: holes) {
                Contour hole_poly;
                hole_poly.reserve(hs.size());
                for (auto h: hs)
                    hole_poly.push_back(model.target(h));
                if (!is_valid_polygon(hole_poly)) {
                    valid = false;
                    break;
                }
                hole_polys.push_back(hole_poly);
            }
            if (!valid) {
                add_original_faces(patch_faces[patch_idx]);
                continue;
            }

            // A straight border vertex lies in the middle of a straight border edge of this patch, so it is
            // left out of the contours. It is on the border of no other patch (see is_straight_border_vertex),
            // so the faces stay connected.
            auto drop_straight_border_vertices = [&](std::vector<Contour> &contours) {
                for (auto &contour : contours) {
                    Contour kept;
                    kept.reserve(contour.size());
                    for (auto v: contour) {
                        if (!is_straight_border_vertex(&model, patch_id, patch_idx, v, angle_threshold))
                            kept.push_back(v);
                    }
                    if (kept.size() >= 3)
                        contour = kept;
                }
            };
            drop_straight_border_vertices(outer_polys);
            drop_straight_border_vertices(hole_polys);

            // PolygonPartition requires simple contours, and the builder rejects a polygon with a repeated
            // vertex. A loop that revisits a position through different vertices, or crosses or touches itself,
            // is therefore normalized by the CSG operators, like every patch with holes. The projected loops are
            // kept because the partition works in the patch plane.
            const Plane3 plane(model.position(outer_polys.front().front()), patch_normals[patch_idx]);
            bool outers_simple = true;
            for (std::size_t i = 0; i < outer_polys.size() && outers_simple; ++i) {
                Polygon2 projected;
                projected.reserve(outer_polys[i].size());
                for (auto v: outer_polys[i])
                    projected.push_back(plane.to_2d(model.position(v)));
                outers_simple = projected.is_simple();
            }

            std::vector<Contour> polygons;
            if (outers_simple && holes.empty()) {
                // One simple outer loop of a patch is one face: the patch contour itself, as in PlaneMerger of
                // PolyFit. A convex partition would split the loop, and the parts must then be joined again;
                // that join fails where the parts touch along more than one edge.
                for (const auto& poly : outer_polys)
                    polygons.push_back(remap(poly));
            } else if (outers_simple) {
                // A patch with holes: each hole is opened by two cuts between its boundary and the outer
                // boundary (PlaneMerger of PolyFit). No vertex is created, and two pieces that meet along a cut
                // have no straight corner there.
                if (cut_holes(&model, plane, outer_polys, hole_polys, angle_threshold, polygons)) {
                    for (auto& poly : polygons)
                        poly = remap(poly);
                } else
                    polygons.clear();   // normalize the boundaries below
            }

            if (polygons.empty()) {
                polygons = split_complex_contour(outer_polys, hole_polys, patch_normals[patch_idx],
                                                 &model, builder, vertex_map);
                if (polygons.empty()) {
                    add_original_faces(patch_faces[patch_idx]);
                    continue;
                }
            }

            // Parts of one patch that share an edge end up as one face, so a planar patch holds one face per
            // connected part. The convex partition separates the parts only where the union would touch itself,
            // for example around a hole.
            // The polygons hold vertices of the mesh that is being built (the CSG fallback can add vertices), so
            // their positions must be read from it and not from the input mesh `model`.
            merge_coplanar_neighbours(polygons, mesh);

            for (const auto& ct : polygons) {
                if (!builder.add_face(ct).is_valid())
                    LOG_N_TIMES(3, WARNING) << "failed to add a face to the surface mesh. " << COUNTER;
            }
        }
        builder.end_surface(false);

        merge_colinear_edges(mesh, angle_threshold);
    }


    bool SurfaceMeshPolygonization::classify(const SurfaceMesh *mesh, const std::vector<Loop>& loops,
                                             const vec3& normal, std::vector<Loop>& outers,
                                             std::vector<Loop>& holes) const {
        outers.clear();
        holes.clear();

        for (const auto& loop : loops) {
            if (loop.size() < 3)
                return false;

            // The boundary halfedges are oriented with the patch material on their left. Thus, seen from the
            // patch normal, outer boundaries are counter-clockwise (positive area) and holes clockwise (negative).
            const vec3 origin = mesh->position(mesh->target(loop[0]));
            double twice_area = 0.0;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const vec3& p = mesh->position(mesh->target(loop[i]));
                const vec3& q = mesh->position(mesh->target(loop[(i + 1) % loop.size()]));
                twice_area += static_cast<double>(dot(cross(p - origin, q - origin), normal));
            }
            const double area = 0.5 * twice_area;
            if (!(area > 0.0) && !(area < 0.0))    // zero or NaN: cannot classify reliably
                return false;

            if (area > 0.0)
                outers.push_back(loop);
            else
                holes.push_back(loop);
        }

        return !outers.empty();
    }


    std::vector<SurfaceMeshPolygonization::Loop>
    SurfaceMeshPolygonization::extract_boundary_loop(const SurfaceMesh *mesh,
                                                     SurfaceMesh::FaceProperty<int> patch_id,
                                                     int comp_id,
                                                     std::set<SurfaceMesh::Halfedge> &boundary_edges) const {
        std::vector<Loop> loops;
        while (!boundary_edges.empty()) {
            SurfaceMesh::Halfedge start = *boundary_edges.begin();
            assert(patch_id[mesh->face(start)] == comp_id);

            Loop loop;
            loop.push_back(start);
            boundary_edges.erase(start);

            SurfaceMesh::Halfedge cur = start;
            do {
                SurfaceMesh::Halfedge next = mesh->next(cur);
                if (mesh->is_border(mesh->opposite(next))) {
                    cur = next;
                    if (cur != start) {
                        loop.push_back(cur);
                        boundary_edges.erase(cur);
                    }
                } else {
                    SurfaceMesh::Halfedge test = mesh->opposite(next);
                    auto f = mesh->face(test);
                    auto id = patch_id[f];
                    if (id != comp_id) {
                        cur = next;
                        if (cur != start) {
                            loop.push_back(cur);
                            boundary_edges.erase(cur);
                        }
                    } else
                        cur = test;
                }
            } while (cur != start);

            loops.push_back(loop);
        }
        return loops;
    }


    void SurfaceMeshPolygonization::merge_colinear_edges(SurfaceMesh *mesh, float angle_threshold) {
        if (!mesh)
            return;

        auto to_vector = [](SurfaceMesh *m, SurfaceMesh::Halfedge h) -> vec3 {
            return m->position(m->target(h)) - m->position(m->source(h));
        };

        std::vector<SurfaceMesh::Vertex> vertices;
        for (auto v: mesh->vertices()) {
            if (mesh->valence(v) != 2)
                continue;

            SurfaceMesh::Halfedge h1 = mesh->out_halfedge(v);
            SurfaceMesh::Halfedge h2 = mesh->prev(h1);
            vec3 v1 = to_vector(mesh, h1);
            v1.normalize();
            vec3 v2 = to_vector(mesh, h2);
            v2.normalize();
            auto angle = geom::angle(v1, v2); // in [-pi, pi]
            angle = geom::to_degrees(std::abs(angle));
            if (std::abs(angle) < angle_threshold) {
                // Do not merge if a face sharing this vertex would collapse to a zero-area sliver: the
                // operation cannot be undone, and a degenerate face would break the manifold output.
                bool safe = true;
                std::set<SurfaceMesh::Face> incident;
                for (auto h: mesh->halfedges(v)) {
                    if (mesh->face(h).is_valid())
                        incident.insert(mesh->face(h));
                }
                for (auto f: incident) {
                    std::vector<vec3> pts;
                    for (auto vv: mesh->vertices(f)) {
                        if (vv != v)
                            pts.push_back(mesh->position(vv));
                    }
                    if (is_zero_area(pts)) {
                        safe = false;
                        break;
                    }
                }
                if (safe)
                    vertices.push_back(v);
            }
        }

        for (auto v: vertices)
            mesh->join_edges(v);

        if (!vertices.empty())
            mesh->collect_garbage();
    }
}
