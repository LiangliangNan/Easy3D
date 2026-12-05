// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/fileio/poly_mesh_io.h>
#include <memory>
using namespace easy3d;
int main() { return test::run("polyhedral mesh cells, incidence and I/O",[] {
    PolyMesh mesh;auto a=mesh.add_vertex(vec3(0)),b=mesh.add_vertex(vec3(1,0,0)),c=mesh.add_vertex(vec3(0,1,0)),d=mesh.add_vertex(vec3(0,0,1));
    mesh.add_tetra(a,b,c,d);
    test::require(mesh.n_vertices()==4 && mesh.n_edges()==6 && mesh.n_faces()==4 && mesh.n_cells()==1,"tetrahedron counts differ");
    for(auto cell:mesh.cells()) {size_t n=0;for(auto v:mesh.vertices(cell)) {test::require(mesh.is_valid(v),"invalid incident vertex");++n;}test::require(n==4,"cell incidence differs");}
    auto labels=mesh.add_cell_property<int>("c:label",7);for(auto cell:mesh.cells()) test::require(labels[cell]==7,"cell property default differs");
    // extract_boundary(): each boundary face once, oriented outward
    std::vector<std::vector<PolyMesh::Vertex>> bnd;
    mesh.extract_boundary(bnd);
    test::require(bnd.size()==4,"boundary face count differs");
    const vec3 tet_center=(mesh.position(a)+mesh.position(b)+mesh.position(c)+mesh.position(d))*0.25f;
    for(const auto& f:bnd) {
        test::require(f.size()==3,"boundary face is not a triangle");
        vec3 fc(0,0,0);for(auto v:f) fc+=mesh.position(v);fc/=3.0f;
        vec3 n=cross(mesh.position(f[1])-mesh.position(f[0]),mesh.position(f[2])-mesh.position(f[0]));
        test::require(dot(n,fc-tet_center)>0,"boundary face normal points into the tetrahedron");
    }
    // a mesh without cells is a surface mesh: every face once, in its own order
    PolyMesh surface;
    auto p=surface.add_vertex(vec3(0)),q=surface.add_vertex(vec3(1,0,0)),r=surface.add_vertex(vec3(0,1,0));
    surface.add_triangle(p,q,r);
    std::vector<std::vector<PolyMesh::Vertex>> sfaces;
    surface.extract_boundary(sfaces);
    test::require(sfaces.size()==1,"a mesh without cells must not duplicate its faces");
    test::require(sfaces[0].size()==3 && sfaces[0][0]==p && sfaces[0][1]==q && sfaces[0][2]==r,"a mesh without cells must keep its face order");
    test::require(PolyMeshIO::save("tetra.plm",&mesh),"polyhedral mesh save failed");
    auto loaded=PolyMeshIO::load("tetra.plm");
    test::require(loaded && loaded->n_cells()==1 && loaded->n_faces()==4,"polyhedral mesh round trip failed");
    test::require(!PolyMeshIO::load("__easy3d_missing__/tetra.plm"),"failed polyhedral mesh load did not return null");
}); }
