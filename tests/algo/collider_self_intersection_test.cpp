// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/algo/collider.h>
#include <easy3d/core/surface_mesh.h>

#include <cmath>
#include <set>
#include <utility>
#include <vector>

using namespace easy3d;

namespace {

    typedef std::vector<std::pair<SurfaceMesh::Face, SurfaceMesh::Face> > Pairs;

    SurfaceMesh::Face add_triangle(SurfaceMesh &mesh, const vec3 &a, const vec3 &b, const vec3 &c) {
        return mesh.add_triangle(mesh.add_vertex(a), mesh.add_vertex(b), mesh.add_vertex(c));
    }

    bool share_a_vertex(const SurfaceMesh &mesh, SurfaceMesh::Face f0, SurfaceMesh::Face f1) {
        for (auto v0 : mesh.vertices(f0))
            for (auto v1 : mesh.vertices(f1))
                if (v0 == v1)
                    return true;
        return false;
    }

    // The result contract: existing, distinct and normalized face indices, no adjacency, no
    // duplicate (a pair may be reported in any order by the underlying collider).
    void check_pairs(const SurfaceMesh &mesh, const Pairs &pairs) {
        std::set<std::pair<int, int> > visited;
        for (const auto &pair : pairs) {
            const int i = pair.first.idx();
            const int j = pair.second.idx();
            test::require(i >= 0 && i < static_cast<int>(mesh.n_faces()), "face index out of range");
            test::require(j >= 0 && j < static_cast<int>(mesh.n_faces()), "face index out of range");
            test::require(i != j, "a face was reported against itself");
            test::require(i < j, "a self-intersecting pair was not ordered by index");
            test::require(!share_a_vertex(mesh, pair.first, pair.second), "adjacent faces were reported");
            test::require(visited.insert(std::make_pair(i, j)).second, "a pair was reported twice");
        }
    }

    // A torus of major radius 1. Once its tube is thicker than the ring (minor radius > 1), the
    // tube passes through the opposite side of the ring and the surface intersects itself.
    void make_torus(SurfaceMesh &mesh, float minor_radius, int nu, int nv) {
        const float two_pi = 6.28318530717958647692f;
        for (int i = 0; i < nu; ++i)
            for (int j = 0; j < nv; ++j) {
                const float u = two_pi * i / nu;
                const float v = two_pi * j / nv;
                const float d = 1 + minor_radius * std::cos(v);
                mesh.add_vertex(vec3(d * std::cos(u), d * std::sin(u), minor_radius * std::sin(v)));
            }
        for (int i = 0; i < nu; ++i)
            for (int j = 0; j < nv; ++j) {
                const int i1 = (i + 1) % nu;
                const int j1 = (j + 1) % nv;
                const auto v00 = SurfaceMesh::Vertex(i * nv + j);
                const auto v10 = SurfaceMesh::Vertex(i1 * nv + j);
                const auto v11 = SurfaceMesh::Vertex(i1 * nv + j1);
                const auto v01 = SurfaceMesh::Vertex(i * nv + j1);
                mesh.add_triangle(v00, v10, v11);
                mesh.add_triangle(v00, v11, v01);
            }
    }

} // namespace


int main() {
    return test::run("collider self-intersection detection", [] {
        // A triangle in the z=0 plane pierced by a vertical triangle sharing no vertex with it.
        {
            SurfaceMesh mesh;
            add_triangle(mesh, vec3(-1, -1, 0), vec3(1, -1, 0), vec3(0, 1, 0));
            add_triangle(mesh, vec3(-.3f, -.5f, -1), vec3(.3f, -.5f, -1), vec3(0, -.2f, 1));
            const auto pairs = Collider::detect_self_intersection(&mesh);
            check_pairs(mesh, pairs);
            test::require(pairs.size() == 1, "the crossing pair was not reported exactly once");
            test::require(pairs[0].first.idx() == 0 && pairs[0].second.idx() == 1,
                          "the crossing pair was not reported with the smaller face first");
        }

        // The same two triangles, moved apart: no contact, and therefore no self-intersection.
        {
            SurfaceMesh mesh;
            add_triangle(mesh, vec3(-1, -1, 0), vec3(1, -1, 0), vec3(0, 1, 0));
            add_triangle(mesh, vec3(-.3f, -.5f, 5), vec3(.3f, -.5f, 5), vec3(0, -.2f, 7));
            test::require(Collider::detect_self_intersection(&mesh).empty(), "separated faces were reported");
        }

        // A flat 2x2 grid: eight triangles, all pairwise adjacent or identical, none intersecting.
        {
            SurfaceMesh mesh;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    mesh.add_vertex(vec3(float(i), float(j), 0));
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j) {
                    const auto v00 = SurfaceMesh::Vertex(i * 3 + j);
                    const auto v10 = SurfaceMesh::Vertex((i + 1) * 3 + j);
                    const auto v11 = SurfaceMesh::Vertex((i + 1) * 3 + j + 1);
                    const auto v01 = SurfaceMesh::Vertex(i * 3 + j + 1);
                    mesh.add_triangle(v00, v10, v11);
                    mesh.add_triangle(v00, v11, v01);
                }
            const auto pairs = Collider::detect_self_intersection(&mesh);
            check_pairs(mesh, pairs);
            test::require(pairs.empty(), "a flat grid reported self-intersections");
        }

        // A torus whose tube is thinner than its ring: a clean genus-one surface.
        {
            SurfaceMesh mesh;
            make_torus(mesh, .6f, 24, 12);
            const auto pairs = Collider::detect_self_intersection(&mesh);
            check_pairs(mesh, pairs);
            test::require(pairs.empty(), "a clean torus reported self-intersections");
        }

        // The same torus with a tube thicker than its ring: the tube passes through itself.
        {
            SurfaceMesh mesh;
            make_torus(mesh, 1.2f, 24, 12);
            const auto pairs = Collider::detect_self_intersection(&mesh);
            check_pairs(mesh, pairs);
            test::require(!pairs.empty(), "a self-intersecting torus was not detected");
        }

        // A non-triangle mesh cannot be processed: no result, and (in particular) no crash when
        // the internally built collider is destroyed with no AABB tree.
        {
            SurfaceMesh mesh;
            const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
            const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
            const auto v2 = mesh.add_vertex(vec3(1, 1, 0));
            const auto v3 = mesh.add_vertex(vec3(0, 1, 0));
            mesh.add_quad(v0, v1, v2, v3);
            test::require(Collider::detect_self_intersection(&mesh).empty(), "a quad mesh reported intersections");
        }

        // A null mesh is rejected without touching it.
        test::require(Collider::detect_self_intersection(nullptr).empty(), "a null mesh was accepted");
    });
}
