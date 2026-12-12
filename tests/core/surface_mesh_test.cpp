// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/surface_mesh_builder.h>
#include <easy3d/fileio/surface_mesh_io.h>
#include <memory>
using namespace easy3d;
int main() { return test::run("surface mesh builder, topology, properties and I/O",[] {
    SurfaceMesh mesh;SurfaceMeshBuilder builder(&mesh);builder.begin_surface();
    auto a=builder.add_vertex(vec3(0)),b=builder.add_vertex(vec3(1,0,0)),c=builder.add_vertex(vec3(0,1,0)),d=builder.add_vertex(vec3(0,0,1));
    builder.add_triangle(a,b,d);builder.add_triangle(b,c,d);builder.add_triangle(c,a,d);builder.add_triangle(a,c,b);builder.end_surface();
    test::require(mesh.n_vertices()==4 && mesh.n_edges()==6 && mesh.n_faces()==4,"tetrahedron topology differs");
    mesh.update_face_normals();auto normals=mesh.get_face_property<vec3>("f:normal");
    for(auto f:mesh.faces()) {size_t n=0;for(auto v:mesh.vertices(f)) {test::require(!mesh.is_border(v),"closed tetrahedron has a border");++n;}test::require(n==3 && normals[f].length()>.99f,"invalid face/normal");}
    test::require(SurfaceMeshIO::save("mesh.off",&mesh),"surface mesh save failed");
    auto loaded=SurfaceMeshIO::load("mesh.off");
    test::require(loaded && loaded->n_faces()==4 && loaded->n_edges()==6,"mesh round trip failed");
    std::weak_ptr<SurfaceMesh> loaded_lifetime=loaded;
    auto retained=loaded;
    loaded.reset();
    test::require(!loaded_lifetime.expired() && retained->n_faces()==4,"load did not return shared ownership");
    retained.reset();
    test::require(loaded_lifetime.expired(),"loaded mesh ownership leaked");
    test::require(!SurfaceMeshIO::load("__easy3d_missing__/mesh.off"),"failed mesh load did not return null");
    // A face split by insert_edge keeps its face properties: the new face is part of the old one. A mesh
    // stores the material part of an OBJ face in a face property, so a lost property hides new triangles.
    {
        SurfaceMesh split;SurfaceMeshBuilder sb(&split);sb.begin_surface();
        const auto s0=sb.add_vertex(vec3(0,0,0)),s1=sb.add_vertex(vec3(2,0,0)),s2=sb.add_vertex(vec3(2,2,0)),s3=sb.add_vertex(vec3(0,2,0));
        const auto quad=sb.add_face({s0,s1,s2,s3});sb.end_surface(false);
        test::require(quad.is_valid(),"the test quad was rejected");
        auto part=split.add_face_property<int>("f:part",-1);part[quad]=7;
        split.insert_edge(split.halfedge(quad),split.next(split.next(split.halfedge(quad))));
        test::require(split.n_faces()==2,"insert_edge did not split the face");
        for(auto f:split.faces()) test::require(part[f]==7,"insert_edge lost a face property");
    }
    // Same for the triangles that SurfaceMesh::triangulate(Face) cuts a polygon into.
    {
        SurfaceMesh tri;SurfaceMeshBuilder tb(&tri);tb.begin_surface();
        const auto t0=tb.add_vertex(vec3(0,0,0)),t1=tb.add_vertex(vec3(2,0,0)),t2=tb.add_vertex(vec3(2,1,0)),t3=tb.add_vertex(vec3(1,1,0)),t4=tb.add_vertex(vec3(0,2,0));
        const auto concave=tb.add_face({t0,t1,t2,t3,t4});tb.end_surface(false);
        test::require(concave.is_valid(),"the test polygon was rejected");
        auto part=tri.add_face_property<int>("f:part",-1);part[concave]=7;
        tri.triangulate(concave);
        test::require(tri.n_faces()==3 && tri.is_triangle_mesh(),"triangulate did not split the face into triangles");
        for(auto f:tri.faces()) test::require(part[f]==7,"triangulate lost a face property");
    }
    mesh.delete_face(SurfaceMesh::Face(0));mesh.collect_garbage();test::require(mesh.n_faces()==3,"face deletion failed");
    // A handle outside the allocated storage must be ignored: indexing the deleted-flags
    // properties with it corrupts the mesh (or loops) instead of failing.
    const auto faces=mesh.n_faces(),vertices=mesh.n_vertices();
    mesh.delete_face(SurfaceMesh::Face(int(mesh.faces_size())));
    mesh.delete_vertex(SurfaceMesh::Vertex(int(mesh.vertices_size())));
    mesh.delete_edge(SurfaceMesh::Edge(int(mesh.edges_size())));
    test::require(mesh.n_faces()==faces && mesh.n_vertices()==vertices,"an invalid handle changed the mesh");
}); }
