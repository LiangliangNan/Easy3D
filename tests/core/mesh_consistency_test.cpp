// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/core/surface_mesh.h>
#include <algorithm>
#include <cstdio>

using namespace easy3d;

int main() { return test::run("mesh copy, property clearing, degenerate faces and garbage-safe writing",[] {
    // --- PolyMesh assignment must copy the edge and halfface bookkeeping too
    PolyMesh mesh;
    auto a = mesh.add_vertex(vec3(0,0,0)), b = mesh.add_vertex(vec3(1,0,0));
    auto c = mesh.add_vertex(vec3(0,1,0)), d = mesh.add_vertex(vec3(0,0,1));
    mesh.add_tetra(a,b,c,d);
    PolyMesh copy;
    copy = mesh;
    test::require(copy.n_vertices()==mesh.n_vertices() && copy.n_edges()==mesh.n_edges() &&
                  copy.n_faces()==mesh.n_faces() && copy.n_cells()==mesh.n_cells(),
                  "the copied mesh has different element counts");
    test::require(copy.n_halffaces()==mesh.n_halffaces(),"the copied mesh lost its halffaces");
    for (auto e : copy.edges()) {
        test::require(copy.vertex(e,0).is_valid() && copy.vertex(e,1).is_valid(),"a copied edge has no vertices");
        test::require(copy.vertex(e,0)!=copy.vertex(e,1),"a copied edge is degenerate");
    }

    // --- clear() keeps the standard properties only
    mesh.add_cell_property<int>("c:label", 7);
    mesh.clear();
    auto cell_props = mesh.cell_properties();
    test::require(std::find(cell_props.begin(), cell_props.end(), "c:label")==cell_props.end(),
                  "clear() kept a user-defined cell property");
    test::require(std::find(cell_props.begin(), cell_props.end(), "c:connectivity")!=cell_props.end(),
                  "clear() removed the standard cell property");

    // --- add_face() rejects faces that would break the connectivity and the geometry code
    PolyMesh faces;
    auto p0 = faces.add_vertex(vec3(0,0,0)), p1 = faces.add_vertex(vec3(1,0,0)), p2 = faces.add_vertex(vec3(0,1,0));
    test::require(!faces.add_face({}).is_valid(),"an empty face must be rejected");
    test::require(!faces.add_face({p0,p1}).is_valid(),"a two-vertex face must be rejected");
    test::require(!faces.add_face({p0,p1,p1}).is_valid(),"a face with duplicate vertices must be rejected");
    test::require(!faces.add_face({p0,p1,PolyMesh::Vertex()}).is_valid(),"a face with an invalid vertex must be rejected");
    test::require(faces.n_faces()==0 && faces.n_edges()==0,"a rejected face must not change the mesh");
    test::require(faces.add_face({p0,p1,p2}).is_valid(),"a valid triangle must be accepted");

    // --- collinear vertices are degenerate, a regular triangle is not
    PolyMesh collinear;
    auto q0 = collinear.add_vertex(vec3(0,0,0)), q1 = collinear.add_vertex(vec3(1,0,0)), q2 = collinear.add_vertex(vec3(2,0,0));
    test::require(collinear.add_face({q0,q1,q2}).is_valid(),"a collinear triangle must still be a valid face");
    test::require(collinear.is_degenerate(*collinear.faces().begin()),"collinear vertices must be a degenerate face");
    PolyMesh regular;
    auto r0 = regular.add_vertex(vec3(0,0,0)), r1 = regular.add_vertex(vec3(1,0,0)), r2 = regular.add_vertex(vec3(0,1,0));
    test::require(regular.add_triangle(r0,r1,r2).is_valid(),"a regular triangle must be accepted");
    test::require(!regular.is_degenerate(*regular.faces().begin()),"a regular triangle must not be degenerate");

    // the same criterion applies to surface meshes
    SurfaceMesh surface_collinear;
    auto u0 = surface_collinear.add_vertex(vec3(0,0,0)), u1 = surface_collinear.add_vertex(vec3(1,0,0)),
         u2 = surface_collinear.add_vertex(vec3(2,0,0));
    test::require(surface_collinear.add_triangle(u0,u1,u2).is_valid(),"a collinear surface triangle must be accepted");
    test::require(surface_collinear.is_degenerate(*surface_collinear.faces().begin()),
                  "collinear surface vertices must be a degenerate face");
    SurfaceMesh surface_regular;
    auto w0 = surface_regular.add_vertex(vec3(0,0,0)), w1 = surface_regular.add_vertex(vec3(1,0,0)),
         w2 = surface_regular.add_vertex(vec3(0,1,0));
    test::require(surface_regular.add_triangle(w0,w1,w2).is_valid(),"a regular surface triangle must be accepted");
    test::require(!surface_regular.is_degenerate(*surface_regular.faces().begin()),
                  "a regular surface triangle must not be degenerate");

    // --- a surface mesh with uncollected garbage cannot be written
    SurfaceMesh surface;
    auto s0 = surface.add_vertex(vec3(0,0,0)), s1 = surface.add_vertex(vec3(1,0,0));
    auto s2 = surface.add_vertex(vec3(0,1,0)), s3 = surface.add_vertex(vec3(1,1,0));
    surface.add_triangle(s0,s1,s2);
    auto second = surface.add_triangle(s1,s3,s2);
    surface.delete_face(second);
    test::require(surface.has_garbage(),"deleting a face must leave garbage");
    test::require(!surface.write("core_mesh_garbage.sm"),"writing a mesh with uncollected garbage must fail");
    surface.collect_garbage();
    test::require(surface.write("core_mesh_garbage.sm"),"writing after garbage collection must succeed");
    std::remove("core_mesh_garbage.sm");
}); }
