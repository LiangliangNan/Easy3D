// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>

#include <easy3d/algo/delaunay_2d.h>
#include <easy3d/algo/polygon_partition.h>
#include <easy3d/algo/point_cloud_simplification.h>
#include <easy3d/algo/surface_mesh_curvature.h>
#include <easy3d/algo/surface_mesh_enumerator.h>
#include <easy3d/algo/surface_mesh_factory.h>
#include <easy3d/algo/surface_mesh_sampler.h>
#include <easy3d/algo/surface_mesh_triangulation.h>
#include <easy3d/algo/tessellator.h>
#include <easy3d/algo/triangle_mesh_kdtree.h>
#include <easy3d/util/line_stream.h>
#include <easy3d/core/box.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/types.h>

#include <cmath>
#include <sstream>

using namespace easy3d;

namespace {

// The generated plane must span the unit square: the x coordinate used to advance by 1/resolution
// cast to an integer, which collapsed every vertex of the grid onto the line x == 0.
void factories() {
    SurfaceMesh plane = SurfaceMeshFactory::plane(4);
    test::require(plane.n_vertices() == 25, "plane(4) must have 25 vertices");
    test::require(plane.n_faces() == 16, "plane(4) must have 16 faces");

    Box3 box;
    for (auto v : plane.vertices())
        box.grow(plane.position(v));
    test::require(box.is_valid(), "the generated plane must have valid bounds");
    test::require(box.max_point().x > 0.99f && box.max_point().y > 0.99f,
                  "the generated plane must span the unit square");
    test::require(box.min_point().x == 0.0f && box.min_point().y == 0.0f,
                  "the generated plane must start at the origin");

    // invalid resolutions used to divide by zero (or wrap around) instead of being rejected
    test::require(SurfaceMeshFactory::plane(0).n_vertices() == 0, "plane(0) must be rejected");
    test::require(SurfaceMeshFactory::uv_sphere(vec3(0), 1.0f, 0, 0).n_vertices() == 0,
                  "uv_sphere with a zero resolution must be rejected");
    test::require(SurfaceMeshFactory::cone(0).n_vertices() == 0, "cone(0) must be rejected");
    test::require(SurfaceMeshFactory::cylinder(0).n_vertices() == 0, "cylinder(0) must be rejected");
    test::require(SurfaceMeshFactory::torus(0, 0).n_vertices() == 0, "torus(0, 0) must be rejected");
}

// The component ids are indexed by vertex handle, so they must cover the deleted slots as well.
void enumerator_on_garbage() {
    SurfaceMesh mesh;
    auto v0 = mesh.add_vertex(vec3(0, 0, 0));
    auto v1 = mesh.add_vertex(vec3(1, 0, 0));
    auto v2 = mesh.add_vertex(vec3(0, 1, 0));
    auto v3 = mesh.add_vertex(vec3(5, 5, 5));
    mesh.add_triangle(v0, v1, v2);
    mesh.delete_vertex(v3);
    test::require(mesh.has_garbage(), "the mesh must have uncollected garbage");

    auto ids = mesh.add_vertex_property<int>("v:test:component");
    const int num = SurfaceMeshEnumerator::enumerate_connected_components(&mesh, ids);
    test::require(num == 1, "the mesh must have a single connected component");
    test::require(ids.vector().size() == mesh.vertices_size(),
                  "the component ids must be stored for every stored vertex");
    for (auto v : mesh.vertices())
        test::require(ids[v] == 0, "every vertex must belong to the component");
}

// Only triangle faces can be represented; a polygon must not be silently truncated to its first
// three vertices, and an empty mesh must yield no nearest neighbor.
void triangle_mesh_kdtree_inputs() {
    SurfaceMesh quad;
    auto q0 = quad.add_vertex(vec3(0, 0, 0));
    auto q1 = quad.add_vertex(vec3(1, 0, 0));
    auto q2 = quad.add_vertex(vec3(1, 1, 0));
    auto q3 = quad.add_vertex(vec3(0, 1, 0));
    test::require(quad.add_quad(q0, q1, q2, q3).is_valid(), "the quad must be accepted");

    TriangleMeshKdTree quad_tree(&quad, 0);
    const TriangleMeshKdTree::NearestNeighbor on_quad = quad_tree.nearest(vec3(0.5f, 0.5f, 1.0f));
    test::require(!on_quad.face.is_valid(), "a mesh without triangles has no nearest triangle");

    SurfaceMesh empty;
    TriangleMeshKdTree empty_tree(&empty, 0);
    const TriangleMeshKdTree::NearestNeighbor on_empty = empty_tree.nearest(vec3(0, 0, 0));
    test::require(!on_empty.face.is_valid(), "an empty mesh has no nearest triangle");
}

// get_neighbors() indexed an empty cache, and the input buffers were allocated with new[] but
// released with free(); re-triangulating also leaked the previous buffers.
void delaunay_inputs() {
    Delaunay2 dt;
    std::vector<vec2> points = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};

    dt.set_vertices(points);
    test::require(dt.nb_cells() >= 2, "four points must produce at least two triangles");

    std::vector<unsigned int> neighbors;
    dt.get_neighbors(0, neighbors);
    test::require(!neighbors.empty(), "a vertex of the triangulation must have neighbors");

    dt.set_vertices(points); // re-triangulation
    test::require(dt.nb_cells() >= 2, "re-triangulating the same points must produce triangles");

    dt.set_vertices(std::vector<vec2>());
    test::require(dt.nb_cells() == 0, "triangulating no points must produce no triangles");
}

// The result list must be replaced (not appended to) and invalid indices must be rejected instead
// of being used to index the point list.
void polygon_partition_inputs() {
    const std::vector<vec2> square = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<PolygonPartition::Polygon> parts;
    test::require(PolygonPartition::apply_HM(square, parts), "a convex square must be partitioned");
    const std::size_t first_size = parts.size();
    test::require(first_size > 0, "the partition must produce at least one part");

    test::require(PolygonPartition::apply_HM(square, parts), "the second partition must succeed");
    test::require(parts.size() == first_size, "the result list must be replaced, not appended to");

    std::vector<PolygonPartition::Polygon> polys = {{0, 1, 2, 9}};
    std::vector<PolygonPartition::Polygon> holes;
    std::vector<PolygonPartition::Polygon> out;
    const std::vector<vec2> triangle = {{0, 0}, {1, 0}, {1, 1}};
    test::require(!PolygonPartition::apply(triangle, polys, holes, out),
                  "an out-of-range vertex index must be rejected");
}

// A zero-area surface cannot be sampled; the density used to be a division by zero.
void sampler_on_degenerate_mesh() {
    SurfaceMesh flat;
    auto a = flat.add_vertex(vec3(0, 0, 0));
    auto b = flat.add_vertex(vec3(1, 0, 0));
    auto c = flat.add_vertex(vec3(2, 0, 0));
    auto d = flat.add_vertex(vec3(3, 0, 0));
    test::require(flat.add_triangle(a, b, c).is_valid(), "the degenerate triangle must be accepted");
    test::require(flat.add_triangle(b, d, c).is_valid(), "the degenerate triangle must be accepted");

    auto cloud = SurfaceMeshSampler::apply(&flat, 100);
    test::require(cloud == nullptr, "sampling a mesh with zero surface area must fail");
}

// Border vertices take the (weighted) average of their interior neighbors; the loop variable used
// to be overwritten, so border vertices kept 0 and the last neighbor lost its value.
void curvature_of_border_vertices() {
    SurfaceMesh surface = SurfaceMeshFactory::plane(6);
    for (auto v : surface.vertices()) {
        const vec3 p = surface.position(v);
        surface.position(v) = vec3(p.x - 0.5f, p.y - 0.5f, 0.25f * (p.x * p.x + p.y * p.y));
    }

    SurfaceMeshCurvature curvature(&surface);
    curvature.analyze();

    int border_with_curvature = 0, border = 0;
    for (auto v : surface.vertices()) {
        const float kmin = curvature.min_curvature(v);
        const float kmax = curvature.max_curvature(v);
        test::require(std::isfinite(kmin) && std::isfinite(kmax), "the curvature must be finite");
        if (surface.is_border(v)) {
            ++border;
            if (std::abs(kmin) + std::abs(kmax) > 1e-6f)
                ++border_with_curvature;
        }
    }
    test::require(border > 0, "the patch must have a boundary");
    test::require(border_with_curvature > 0,
                  "the curvature of border vertices must be interpolated from their neighbors");
}

// Degenerate faces must not produce NaN curvatures (they used to divide by a zero Voronoi area).
void curvature_of_degenerate_mesh() {
    SurfaceMesh mesh;
    auto a = mesh.add_vertex(vec3(0, 0, 0));
    auto b = mesh.add_vertex(vec3(1, 0, 0));
    auto c = mesh.add_vertex(vec3(2, 0, 0));
    auto d = mesh.add_vertex(vec3(0, 1, 0));
    test::require(mesh.add_triangle(a, b, c).is_valid(), "the degenerate triangle must be accepted");
    test::require(mesh.add_triangle(b, d, c).is_valid(), "the regular triangle must be accepted");

    SurfaceMeshCurvature curvature(&mesh);
    curvature.analyze();
    for (auto v : mesh.vertices()) {
        test::require(std::isfinite(curvature.min_curvature(v)) && std::isfinite(curvature.max_curvature(v)),
                      "the curvature of degenerate faces must be finite");
    }
}

// The keep flags were sized by the number of live vertices but indexed by the stored points, so a
// deleted vertex made the algorithm write past the end of the flags.
void simplification_of_garbage_cloud() {
    PointCloud cloud;
    cloud.add_vertex(vec3(0, 0, 0));
    cloud.add_vertex(vec3(0.1f, 0, 0));
    cloud.add_vertex(vec3(0, 0.1f, 0));
    auto dead = cloud.add_vertex(vec3(0.05f, 0.05f, 0));
    cloud.delete_vertex(dead);
    test::require(cloud.has_garbage(), "the cloud must have uncollected garbage");

    const std::vector<PointCloud::Vertex> removed = PointCloudSimplification::uniform_simplification(&cloud, 10.0f);
    test::require(!removed.empty(), "points within the threshold must be removed");
}

// Triangulating a quad must split it into two triangles.
void triangulation_of_quad() {
    SurfaceMesh quad;
    auto q0 = quad.add_vertex(vec3(0, 0, 0));
    auto q1 = quad.add_vertex(vec3(1, 0, 0));
    auto q2 = quad.add_vertex(vec3(1, 1, 0));
    auto q3 = quad.add_vertex(vec3(0, 1, 0));
    test::require(quad.add_quad(q0, q1, q2, q3).is_valid(), "the quad must be accepted");

    SurfaceMeshTriangulation triangulation(&quad);
    triangulation.triangulate();
    test::require(quad.n_faces() == 2, "a quad must be split into two triangles");
    test::require(quad.is_triangle_mesh(), "the result must be a triangle mesh");
}

// csg::intersection_of() must not depend on the winding of its inputs: WINDING_ABS_GEQ_TWO counts the
// contours covering a point, so a clockwise contour cancels the counter-clockwise one.
void intersection_of_opposite_orientation() {
    auto square = [](float x, float y, float s) {
        Polygon2 poly;
        poly.emplace_back(vec2(x, y));
        poly.emplace_back(vec2(x + s, y));
        poly.emplace_back(vec2(x + s, y + s));
        poly.emplace_back(vec2(x, y + s));
        return poly;
    };
    auto area = [](const std::vector<Polygon2> &polygons) {
        double sum = 0.0;
        for (const auto &poly : polygons) {
            for (std::size_t i = 0; i < poly.size(); ++i) {
                const vec2 &a = poly[i];
                const vec2 &b = poly[(i + 1) % poly.size()];
                sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
            }
        }
        return std::abs(sum) * 0.5;
    };

    const Polygon2 a = square(0.0f, 0.0f, 1.0f);
    Polygon2 b = square(0.5f, 0.5f, 1.0f);
    Polygon2 b_reversed = b;
    if (!b_reversed.is_clockwise())
        b_reversed.reverse_orientation();

    std::vector<Polygon2> result;
    csg::intersection_of(a, b, result);
    test::require(!result.empty(), "the intersection of two overlapping squares must not be empty");
    test::require(std::abs(area(result) - 0.25) < 1e-5, "the intersection must be the overlapping area");

    std::vector<Polygon2> reversed;
    csg::intersection_of(a, b_reversed, reversed);
    test::require(!reversed.empty(), "the intersection must not depend on the winding of an input");
    test::require(std::abs(area(reversed) - 0.25) < 1e-5,
                  "reversing an input must give the same intersection");
}

// SurfaceMeshCurvature creates 'curv:cotan' as a temporary: a property of that name owned by the
// caller must survive the analysis.
void curvature_keeps_caller_property() {
    SurfaceMesh mesh;
    const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
    const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
    const auto v2 = mesh.add_vertex(vec3(0, 1, 0));
    const auto v3 = mesh.add_vertex(vec3(0, 0, 1));
    mesh.add_triangle(v0, v2, v1);
    mesh.add_triangle(v0, v1, v3);
    mesh.add_triangle(v1, v2, v3);
    mesh.add_triangle(v2, v0, v3);

    auto cotan = mesh.add_edge_property<double>("curv:cotan", 0.0);
    test::require(static_cast<bool>(cotan), "creating the edge property failed");

    SurfaceMeshCurvature curvature(&mesh);
    curvature.analyze(0);
    test::require(static_cast<bool>(mesh.get_edge_property<double>("curv:cotan")),
                  "curvature analysis must not remove a 'curv:cotan' property it did not create");
}

void line_stream_before_first_line() {
    std::istringstream input("1 2 3\n");
    io::LineInputStream in(input);
    test::require(!in.fail(), "fail() must not dereference the line stream before the first line");
    in.get_line();
    test::require(!in.fail(), "reading a valid line must not fail");
}

// A self-intersecting quad makes GLU create an intersection vertex through the combine
// callback. The callback used to read GLU's double weights as float, so the new vertex blended
// its normal with garbage weights and could get a non-finite normal. Every generated vertex
// attribute must be finite, and a blended normal of unit normals must not exceed unit length.
void tessellator_combine_attributes() {
    const std::vector<vec3> positions = {
        vec3(0, 0, 0), vec3(1, 1, 0), vec3(1, 0, 0), vec3(0, 1, 0)}; // bowtie: edges 0-1 and 2-3 cross
    const std::vector<vec3> normals = {
        vec3(0, 0, 1), normalize(vec3(1, 0, 2)), vec3(0, 0, 1), normalize(vec3(0, 1, 2))};

    Tessellator tessellator;
    tessellator.begin_polygon(vec3(0, 0, 1));
    tessellator.set_winding_rule(Tessellator::WINDING_NONZERO);
    tessellator.begin_contour();
    for (std::size_t i = 0; i < positions.size(); ++i) {
        Tessellator::Vertex vertex(positions[i], int(i));
        vertex.append(normals[i]);
        vertex.append(vec2(0.25f * float(i), 0.5f));
        tessellator.add_vertex(vertex);
    }
    tessellator.end_contour();
    tessellator.end_polygon();

    test::require(!tessellator.elements().empty(), "the bowtie must tessellate into triangles");
    bool generated = false;
    for (const auto *vertex : tessellator.vertices()) {
        test::require(vertex->size() == 8, "a vertex must hold position, normal and texture coordinate");
        for (double value : *vertex)
            test::require(std::isfinite(value), "every generated vertex attribute must be finite");
        const vec3 normal{static_cast<float>((*vertex)[3]), static_cast<float>((*vertex)[4]),
                          static_cast<float>((*vertex)[5])};
        test::require(length(normal) <= 1.0f + 1e-4f,
                      "a blended normal of unit normals must not exceed unit length");
        if (vertex->index < 0) {
            generated = true;
            test::require(std::abs(float((*vertex)[0]) - 0.5f) < 1e-5f &&
                          std::abs(float((*vertex)[1]) - 0.5f) < 1e-5f,
                          "the intersection vertex must lie where the two edges cross");
        }
    }
    test::require(generated, "the bowtie must create an intersection vertex through the combine callback");
}

} // namespace

int main() {
    return test::run("algorithms on invalid and degenerate input", [] {
        factories();
        enumerator_on_garbage();
        triangle_mesh_kdtree_inputs();
        delaunay_inputs();
        polygon_partition_inputs();
        sampler_on_degenerate_mesh();
        curvature_of_border_vertices();
        curvature_of_degenerate_mesh();
        simplification_of_garbage_cloud();
        triangulation_of_quad();
        intersection_of_opposite_orientation();
        curvature_keeps_caller_property();
        line_stream_before_first_line();
        tessellator_combine_attributes();
    });
}
