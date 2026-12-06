// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>

#include <easy3d/algo_ext/overlapping_faces.h>
#include <easy3d/algo_ext/surfacer.h>
#include <easy3d/core/plane.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/types.h>

#include <utility>
#include <vector>

using namespace easy3d;

namespace {

// Two triangles at the same location are a duplicate pair; exactly one of them must be removed, no
// matter how many pairs the pair enumeration reports for a duplication set.
void duplicate_faces() {
    SurfaceMesh mesh;
    const auto a0 = mesh.add_vertex(vec3(0, 0, 0));
    const auto a1 = mesh.add_vertex(vec3(1, 0, 0));
    const auto a2 = mesh.add_vertex(vec3(0, 1, 0));
    const auto b0 = mesh.add_vertex(vec3(0, 0, 0));
    const auto b1 = mesh.add_vertex(vec3(1, 0, 0));
    const auto b2 = mesh.add_vertex(vec3(0, 1, 0));
    test::require(mesh.add_triangle(a0, a1, a2).is_valid(), "the first triangle must be accepted");
    test::require(mesh.add_triangle(b0, b1, b2).is_valid(), "the second triangle must be accepted");

    OverlappingFaces overlapping;
    std::vector<std::pair<SurfaceMesh::Face, SurfaceMesh::Face> > duplicates, folding;
    overlapping.detect(&mesh, duplicates, folding, 1e-6);
    test::require(duplicates.size() == 1, "the two coincident triangles must be reported as duplicates");

    const unsigned int removed = overlapping.remove(&mesh, 1e-6);
    test::require(removed == 1, "exactly one of the duplicate faces must be removed");
    test::require(mesh.n_faces() == 1, "one face must remain");
}

// Slicing a non-triangle mesh used to index an empty result vector, and a plane with a zero normal
// used to report success after doing nothing.
void surfacer_inputs() {
    SurfaceMesh quad;
    const auto q0 = quad.add_vertex(vec3(0, 0, 0));
    const auto q1 = quad.add_vertex(vec3(1, 0, 0));
    const auto q2 = quad.add_vertex(vec3(1, 1, 0));
    const auto q3 = quad.add_vertex(vec3(0, 1, 0));
    test::require(quad.add_quad(q0, q1, q2, q3).is_valid(), "the quad must be accepted");

    const std::vector<Surfacer::Polyline> lines = Surfacer::slice(&quad, Plane3(0, 0, 1, 0));
    test::require(lines.empty(), "slicing a non-triangle mesh must return no polylines");

    SurfaceMesh triangle;
    const auto t0 = triangle.add_vertex(vec3(0, 0, 0));
    const auto t1 = triangle.add_vertex(vec3(1, 0, 0));
    const auto t2 = triangle.add_vertex(vec3(0, 1, 0));
    test::require(triangle.add_triangle(t0, t1, t2).is_valid(), "the triangle must be accepted");

    const unsigned int num_faces = triangle.n_faces();
    test::require(!Surfacer::clip(&triangle, Plane3(0, 0, 0, 0)),
                  "a plane with a zero normal must not clip");
    test::require(triangle.n_faces() == num_faces, "the mesh must be left unchanged");
}

// Repairing the polygon soup of a mesh with deleted elements must not lose faces: the soup used to be
// indexed by face handle while its size was the number of live faces.
void repair_with_garbage() {
    SurfaceMesh mesh;
    const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
    const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
    const auto v2 = mesh.add_vertex(vec3(1, 1, 0));
    const auto v3 = mesh.add_vertex(vec3(0, 1, 0));
    const auto unused = mesh.add_vertex(vec3(5, 5, 5));
    test::require(mesh.add_triangle(v0, v1, v2).is_valid(), "the first triangle must be accepted");
    test::require(mesh.add_triangle(v0, v2, v3).is_valid(), "the second triangle must be accepted");
    mesh.delete_vertex(unused);
    test::require(mesh.has_garbage(), "the mesh must have uncollected garbage");

    Surfacer::repair_polygon_soup(&mesh);
    test::require(mesh.n_faces() == 2, "repairing must keep both faces");
    test::require(!mesh.has_garbage(), "the repaired mesh must not have garbage");
}

// Vertices of a polygon soup used to be welded with an epsilon of FLT_MIN, i.e. only bit-identical
// points were merged. The tolerance must be relative to the size of the model instead.
void surfacer_welds_near_duplicates() {
    // two triangles that share an edge, but whose shared corners are 1e-9 apart
    std::vector<vec3> points = {
        vec3(0, 0, 0), vec3(1, 0, 0), vec3(1, 1, 0),
        vec3(1e-9f, 0, 0), vec3(1, 1e-9f, 0), vec3(0, 1, 0)
    };
    std::vector<Surfacer::Polygon> polygons = {Surfacer::Polygon{0, 1, 2}, Surfacer::Polygon{3, 4, 5}};
    test::require(Surfacer::orient_and_stitch_polygon_soup(points, polygons),
                  "two triangles sharing an edge must form a valid polygon mesh");
    test::require(points.size() == 4, "the near-duplicate vertices must be welded (four corners remain)");
    test::require(polygons.size() == 2, "both faces must survive the welding");
    for (const auto &polygon : polygons) {
        for (int index : polygon)
            test::require(index >= 0 && static_cast<std::size_t>(index) < points.size(),
                          "a welded polygon must reference an existing vertex");
    }

    // vertices that are clearly apart (1e-3 in a unit-size model) must not be merged
    std::vector<vec3> apart = {
        vec3(0, 0, 0), vec3(1, 0, 0), vec3(1, 1, 0),
        vec3(1e-3f, 0, 0), vec3(1, 0, 1), vec3(1e-3f, 1e-3f, 1)
    };
    std::vector<Surfacer::Polygon> apart_faces = {Surfacer::Polygon{0, 1, 2}, Surfacer::Polygon{3, 4, 5}};
    test::require(Surfacer::orient_and_stitch_polygon_soup(apart, apart_faces),
                  "two well separated triangles must form a valid polygon mesh");
    test::require(apart.size() == 6, "distinct vertices must not be welded");

    // a polygon referencing a vertex that does not exist must be dropped, not remapped into another one
    std::vector<vec3> broken_points = {vec3(0, 0, 0), vec3(1, 0, 0), vec3(0, 1, 0)};
    std::vector<Surfacer::Polygon> broken = {Surfacer::Polygon{0, 1, 2}, Surfacer::Polygon{0, 1, 99}};
    Surfacer::orient_and_stitch_polygon_soup(broken_points, broken);
    test::require(broken.size() == 1, "a polygon with an invalid vertex index must be dropped");
    for (const auto &polygon : broken) {
        for (int index : polygon)
            test::require(index >= 0 && static_cast<std::size_t>(index) < broken_points.size(),
                          "the remaining polygon must reference existing vertices");
    }
}

} // namespace

int main() {
    return test::run("algo_ext on duplicate, invalid and dirty input", [] {
        duplicate_faces();
        surfacer_inputs();
        repair_with_garbage();
        surfacer_welds_near_duplicates();
    });
}
