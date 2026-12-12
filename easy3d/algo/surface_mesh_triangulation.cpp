/** \cond LICENSE
 * Copyright (C) 2020-present by Liangliang Nan <liangliang.nan@gmail.com>
 * Copyright (C) 2011-2020 the Polygon Mesh Processing Library developers.
 *
 * The code in this file is adapted from the PMP (Polygon Mesh Processing
 * Library) with modifications.
 *      https://github.com/pmp-library/pmp-library
 * The original code was distributed under a MIT-style license, see
 *      https://github.com/pmp-library/pmp-library/blob/master/LICENSE.txt
 \endcond */

#include <easy3d/algo/surface_mesh_triangulation.h>


namespace easy3d {

    namespace {
        // Two segments cross, at a point that is not an end point of both.
        bool properly_intersect(const vec2 &a, const vec2 &b, const vec2 &c, const vec2 &d) {
            auto cross2 = [](const vec2 &u, const vec2 &v) { return u.x * v.y - u.y * v.x; };
            const float d1 = cross2(b - a, c - a);
            const float d2 = cross2(b - a, d - a);
            const float d3 = cross2(d - c, a - c);
            const float d4 = cross2(d - c, b - c);
            return ((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) &&
                   ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f));
        }

        // Ray crossing test: a point of the plane of a simple polygon is inside it.
        bool inside_polygon(const vec2 &p, const std::vector<vec2> &polygon) {
            bool inside = false;
            for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
                const vec2 &a = polygon[i];
                const vec2 &b = polygon[j];
                if (((a.y > p.y) != (b.y > p.y)) &&
                    (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x))
                    inside = !inside;
            }
            return inside;
        }
    } // namespace

    SurfaceMeshTriangulation::SurfaceMeshTriangulation(SurfaceMesh *mesh) : mesh_(mesh) {
        points_ = mesh_->get_vertex_property<vec3>("v:point");
        objective_ = MIN_AREA;
    }

    //-----------------------------------------------------------------------------

    void SurfaceMeshTriangulation::triangulate(Objective o) {
        for (auto f: mesh_->faces())
            triangulate(f, o);
    }

    //-----------------------------------------------------------------------------

    void SurfaceMeshTriangulation::triangulate(SurfaceMesh::Face f, Objective o) {
        // store objective
        objective_ = o;


        // collect polygon halfedges
        SurfaceMesh::Halfedge h0 = mesh_->halfedge(f);
        halfedges_.clear();
        vertices_.clear();
        SurfaceMesh::Halfedge h = h0;
        do {
            if (!mesh_->is_manifold(mesh_->target(h))) {
                std::cerr << "[SurfaceMeshTriangulation] Non-manifold polygon\n";
                return;
            }

            halfedges_.push_back(h);
            vertices_.push_back(mesh_->target(h));
        } while ((h = mesh_->next(h)) != h0);

        // do we have at least four vertices?
        const int n = static_cast<int>(halfedges_.size());
        if (n <= 3) return;

        // a triangle of a concave face can also lie outside it, and an objective may prefer such a triangle;
        // only diagonals that stay inside the face are allowed below
        compute_valid_diagonals();

        // compute minimal triangulation by dynamic programming
        weight_.clear();
        weight_.resize(n, std::vector<float>(n, std::numeric_limits<float>::max()));
        index_.clear();
        index_.resize(n, std::vector<int>(n, 0));

        int i, j, m, k, imin;
        float w, wmin;

        // initialize 2-gons
        for (i = 0; i < n - 1; ++i) {
            weight_[i][i + 1] = 0.0;
            index_[i][i + 1] = -1;
        }

        // n-gons with n>2
        for (j = 2; j < n; ++j) {
            // for all n-gons [i,i+j]
            for (i = 0; i < n - j; ++i) {
                k = i + j;
                wmin = std::numeric_limits<float>::max();
                imin = -1;

                // find best split i < m < i+j
                for (m = i + 1; m < k; ++m) {
                    switch (objective_) {
                        case MIN_AREA:
                            w = weight_[i][m] + compute_weight(i, m, k) + weight_[m][k];
                            break;
                        case MAX_ANGLE:
                            w = std::max(weight_[i][m], std::max(compute_weight(i, m, k), weight_[m][k]));
                            break;
                        default:
                            // should never happen
                            LOG(ERROR) << "should never happen";
                            break;
                    }

                    if (w < wmin) {
                        wmin = w;
                        imin = m;
                    }
                }

                weight_[i][k] = wmin;
                index_[i][k] = imin;
            }
        }

        // the dynamic program may not find an admissible split (e.g. when every diagonal already exists
        // or the face is degenerate); indexing the halfedges with the default -1 would be out of bounds
        if (index_[0][n - 1] < 0) {
            LOG(WARNING) << "triangulation failed: no valid diagonal found for a face with " << n << " vertices";
            weight_.clear();
            index_.clear();
            valid_.clear();
            halfedges_.clear();
            vertices_.clear();
            return;
        }

        // now add triangles to mesh
        std::vector<ivec2> todo;
        todo.reserve(n);
        todo.emplace_back(ivec2(0, n - 1));
        while (!todo.empty()) {
            ivec2 tri = todo.back();
            todo.pop_back();
            int start = tri[0];
            int end = tri[1];
            if (end - start < 2)
                continue;
            int split = index_[start][end];

            insert_edge(start, split);
            insert_edge(split, end);

            todo.emplace_back(ivec2(start, split));
            todo.emplace_back(ivec2(split, end));
        }


        // clean up
        weight_.clear();
        index_.clear();
        valid_.clear();
        halfedges_.clear();
        vertices_.clear();
    }

    //-----------------------------------------------------------------------------

    void SurfaceMeshTriangulation::compute_valid_diagonals() {
        const int n = static_cast<int>(vertices_.size());
        valid_.assign(n, std::vector<bool>(n, true));
        if (n < 4)
            return;

        // the polygon of the face in its own plane
        vec3 center(0.0f);
        for (auto v : vertices_)
            center += points_[v];
        center /= static_cast<float>(n);

        float scale = 0.0f;
        vec3 normal(0.0f);
        for (int i = 0; i < n; ++i) {
            const vec3 a = points_[vertices_[i]] - center;
            const vec3 b = points_[vertices_[(i + 1) % n]] - center;
            normal += cross(a, b);
            scale = std::max(scale, length(a));
        }
        if (length(normal) < 1e-6f * scale * scale)
            return;     // a polygon without a plane has no inside to test against

        const vec3 n3 = normalize(normal);
        const vec3 axis = std::abs(n3.z) > 0.9f ? vec3(1.0f, 0.0f, 0.0f) : vec3(0.0f, 0.0f, 1.0f);
        const vec3 u = normalize(cross(axis, n3));
        const vec3 w = cross(n3, u);
        std::vector<vec2> polygon(n);
        for (int i = 0; i < n; ++i) {
            const vec3 p = points_[vertices_[i]] - center;
            polygon[i] = vec2(dot(p, u), dot(p, w));
        }

        for (int i = 0; i < n; ++i) {
            for (int j = i + 2; j < n; ++j) {
                if (i == 0 && j == n - 1)   // an edge of the polygon is always inside it
                    continue;
                bool valid = true;
                for (int k = 0; k < n && valid; ++k) {
                    const int k1 = (k + 1) % n;
                    // a segment may touch the edges at its own end points
                    if (k == i || k1 == i || k == j || k1 == j)
                        continue;
                    if (properly_intersect(polygon[i], polygon[j], polygon[k], polygon[k1]))
                        valid = false;
                }
                // a segment can also leave the face without crossing its boundary
                if (valid)
                    valid = inside_polygon((polygon[i] + polygon[j]) * 0.5f, polygon);
                valid_[i][j] = valid_[j][i] = valid;
            }
        }
    }

    //-----------------------------------------------------------------------------

    float SurfaceMeshTriangulation::compute_weight(int i, int j, int k) const {
        // the triangle must stay inside the face
        if (!valid_.empty() && (!valid_[i][j] || !valid_[j][k] || !valid_[i][k]))
            return std::numeric_limits<float>::max();

        const SurfaceMesh::Vertex a = vertices_[i];
        const SurfaceMesh::Vertex b = vertices_[j];
        const SurfaceMesh::Vertex c = vertices_[k];

        // If one of the potential edges already exists this would result in an
        // invalid triangulation. This happens for suzanne.obj. Prevent this by
        // giving infinite weight.
        if (is_edge(a, b) && is_edge(b, c) && is_edge(c, a))
            return std::numeric_limits<float>::max();

        const vec3 &pa = points_[a];
        const vec3 &pb = points_[b];
        const vec3 &pc = points_[c];

        float w = std::numeric_limits<float>::max();
        switch (objective_) {
            // compute squared triangle area
            case MIN_AREA:
                w = length2(cross(pb - pa, pc - pa));
                break;

                // compute one over minimum angle
                // or cosine of minimum angle
                // maximum cosine (which should then be minimized)
            case MAX_ANGLE:
                float cosa = dot(normalize(pb - pa), normalize(pc - pa));
                float cosb = dot(normalize(pa - pb), normalize(pc - pb));
                float cosc = dot(normalize(pa - pc), normalize(pb - pc));
                w = std::max(cosa, std::max(cosb, cosc));
                break;
        }

        return w;
    }

    //-----------------------------------------------------------------------------

    bool SurfaceMeshTriangulation::is_edge(SurfaceMesh::Vertex a, SurfaceMesh::Vertex b) const {
        return mesh_->find_halfedge(a, b).is_valid();
    }

    //-----------------------------------------------------------------------------

    bool SurfaceMeshTriangulation::insert_edge(int i, int j) {
        SurfaceMesh::Halfedge h0 = halfedges_[i];
        SurfaceMesh::Halfedge h1 = halfedges_[j];
        SurfaceMesh::Vertex v0 = vertices_[i];
        SurfaceMesh::Vertex v1 = vertices_[j];

        // does edge already exist?
        if (mesh_->find_halfedge(v0, v1).is_valid()) {
            return false;
        }

        // can we reach v1 from h0?
        {
            SurfaceMesh::Halfedge h = h0;
            do {
                h = mesh_->next(h);
                if (mesh_->target(h) == v1) {
                    mesh_->insert_edge(h0, h);
                    return true;
                }
            } while (h != h0);
        }

        // can we reach v0 from h1?
        {
            SurfaceMesh::Halfedge h = h1;
            do {
                h = mesh_->next(h);
                if (mesh_->target(h) == v0) {
                    mesh_->insert_edge(h1, h);
                    return true;
                }
            } while (h != h1);
        }

        std::cerr << "[SurfaceMeshTriangulation] This should not happen...\n";
        return false;
    }

}
