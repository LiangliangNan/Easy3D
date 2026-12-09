// SPDX-License-Identifier: GPL-3.0-or-later
// buffer::update writes a drawable's render buffers from a model and the drawable's
// coloring scheme. These tests read each drawable's CPU snapshot, so they need no device.
//
// The scheme fixes the vertex layout. A per-face property gives one vertex per face corner
// and no element buffer; per-vertex properties and a uniform color share the model's
// vertices and use the element buffer. Every prepared set must also be self-consistent:
// each attribute is empty or one per vertex, indices address valid vertices, and the
// attributes the scheme does not fill are cleared (see easy3d/renderer/buffer.h).

#include <easy3d/renderer/buffer.h>
#include <easy3d/renderer/obj_materials.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/core/graph.h>
#include <easy3d/core/point_cloud.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace easy3d;

namespace {

    const Drawable::BufferData &data(const Drawable &drawable) {
        return drawable.buffer_data();
    }

    void require(bool value, const char *message) {
        if (!value)
            throw std::runtime_error(message);
    }

    void require_near(float actual, float expected, float tolerance, const char *message) {
        require(std::fabs(actual - expected) <= tolerance, message);
    }

    void require_same(const vec3 &actual, const vec3 &expected, const char *message) {
        require((actual - expected).length() <= 1e-5f, message);
    }

    // The contract every prepared set must keep, whatever the model and the scheme.
    void require_consistent(const Drawable &drawable) {
        const auto &d = data(drawable);
        require(d.vertices.size() == drawable.num_vertices(), "vertex count differs from the buffer");
        require(d.indices.size() == drawable.num_indices(), "index count differs from the buffer");
        require(d.normals.empty() || d.normals.size() == d.vertices.size(), "normals are not one per vertex");
        require(d.colors.empty() || d.colors.size() == d.vertices.size(), "colors are not one per vertex");
        require(d.texcoords.empty() || d.texcoords.size() == d.vertices.size(),
                "texcoords are not one per vertex");
        for (auto i : d.indices)
            require(std::size_t(i) < d.vertices.size(), "an index addresses a missing vertex");
        if (drawable.type() == Drawable::DT_TRIANGLES)
            require((d.indices.empty() ? d.vertices.size() : d.indices.size()) % 3 == 0,
                    "triangle input is not a whole number of triangles");
        if (drawable.type() == Drawable::DT_LINES)
            require((d.indices.empty() ? d.vertices.size() : d.indices.size()) % 2 == 0,
                    "line input is not a whole number of lines");
    }

    void require_empty(const Drawable &drawable) {
        const auto &d = data(drawable);
        require(d.vertices.empty() && d.normals.empty() && d.colors.empty() && d.texcoords.empty() &&
                        d.indices.empty(),
                "a failed update left buffers behind");
        require(drawable.num_vertices() == 0 && drawable.num_indices() == 0,
                "a failed update left element counts behind");
    }

    // Two triangles in the z = 0 plane: 4 vertices, 5 edges, 2 faces.
    void build_triangles(SurfaceMesh &mesh) {
        const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
        const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
        const auto v2 = mesh.add_vertex(vec3(1, 1, 0));
        const auto v3 = mesh.add_vertex(vec3(0, 1, 0));
        mesh.add_triangle(v0, v1, v2);
        mesh.add_triangle(v0, v2, v3);
    }

    // Two quads side by side: 6 vertices, 7 edges, 2 faces of 4 corners (4 triangles).
    void build_quads(SurfaceMesh &mesh) {
        const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
        const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
        const auto v2 = mesh.add_vertex(vec3(2, 0, 0));
        const auto v3 = mesh.add_vertex(vec3(0, 1, 0));
        const auto v4 = mesh.add_vertex(vec3(1, 1, 0));
        const auto v5 = mesh.add_vertex(vec3(2, 1, 0));
        mesh.add_face({v0, v1, v4, v3});
        mesh.add_face({v1, v2, v5, v4});
    }

    // The model vertex a tessellated vertex came from; the tessellator orders vertices by first use.
    int vertex_at(const SurfaceMesh &mesh, const vec3 &position) {
        for (auto v : mesh.vertices())
            if ((mesh.position(v) - position).length() <= 1e-5f)
                return v.idx();
        return -1;
    }

    void build_cloud(PointCloud &cloud, int count) {
        for (int i = 0; i < count; ++i)
            cloud.add_vertex(vec3(static_cast<float>(i), 0, 0));
    }

    void build_graph(Graph &graph) {
        const auto a = graph.add_vertex(vec3(0, 0, 0));
        const auto b = graph.add_vertex(vec3(1, 0, 0));
        const auto c = graph.add_vertex(vec3(0, 1, 0));
        graph.add_edge(a, b);
        graph.add_edge(b, c);
    }

    // A tetrahedron: all four faces are border faces, so the interior part is empty.
    void build_tetra(PolyMesh &mesh) {
        const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
        const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
        const auto v2 = mesh.add_vertex(vec3(0, 1, 0));
        const auto v3 = mesh.add_vertex(vec3(0, 0, 1));
        mesh.add_tetra(v0, v1, v2, v3);
    }

    // ---------------------------------------------------------------------------------------------
    // Surface mesh, triangle drawable: the two layouts, per face and per vertex.

    void test_triangle_uniform() {
        SurfaceMesh mesh;
        build_triangles(mesh);

        TrianglesDrawable drawable("faces");
        drawable.set_uniform_coloring(vec4(0.7f, 0.7f, 0.7f, 1.0f));
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 4 && d.indices.size() == 6,
                "uniform color does not share the mesh vertices through the element buffer");
        require(d.normals.size() == 4, "uniform color does not upload one normal per vertex");
        require(d.colors.empty() && d.texcoords.empty(), "uniform color left a per-vertex attribute behind");
        require_same(d.vertices[2], mesh.position(SurfaceMesh::Vertex(2)),
                     "uniform color does not keep the mesh vertex order");
        require(d.indices == std::vector<unsigned int>({0, 1, 2, 0, 2, 3}),
                "uniform color does not number the faces' triangles");

        // One triangle per face, so a face's range is its own index.
        auto ranges = mesh.get_face_property<std::pair<int, int> >("f:triangle_range");
        require(ranges, "no triangle range was written");
        int expected = 0;
        for (auto f : mesh.faces()) {
            require(ranges[f] == std::make_pair(expected, expected), "a triangle face has a wrong range");
            ++expected;
        }

        // The whole-mesh update records the face of every rendered triangle.
        require(d.source_faces == std::vector<int>({0, 1}), "the triangles lost their source faces");
    }

    void test_triangle_face_scalar() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        auto scalar = mesh.face_property<float>("f:test_face");
        float value = 0.0f;
        for (auto f : mesh.faces()) {
            scalar[f] = value;
            value += 10.0f;
        }

        TrianglesDrawable drawable("faces");
        drawable.set_scalar_coloring(State::FACE, "f:test_face", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 6 && d.indices.empty(),
                "a per-face property does not give one vertex per corner without the element buffer");
        require(d.normals.size() == 6 && d.colors.empty(), "a per-face scalar field uploaded the wrong attributes");

        // The field spans [0, 10]: the first face sits at the start of the range, the second at the end.
        require(d.texcoords.size() == 6, "a per-face scalar field needs one texcoord per corner");
        for (int i = 0; i < 3; ++i) {
            require_near(d.texcoords[std::size_t(i)].x, 0.0f, 1e-5f, "the first face is not at the range start");
            require_near(d.texcoords[std::size_t(i + 3)].x, 1.0f, 1e-5f, "the second face is not at the range end");
            require_near(d.texcoords[std::size_t(i)].y, 0.5f, 1e-5f, "a scalar texcoord left its row");
        }

        // The corners follow the faces' halfedge order.
        int corner = 0;
        for (auto f : mesh.faces())
            for (auto v : mesh.vertices(f))
                require_same(d.vertices[std::size_t(corner++)], mesh.position(v),
                             "a per-face corner is not the face vertex");
    }

    void test_triangle_vertex_scalar() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        auto scalar = mesh.vertex_property<float>("v:test_vertex");
        for (auto v : mesh.vertices())
            scalar[v] = static_cast<float>(v.idx());

        TrianglesDrawable drawable("faces");
        drawable.set_scalar_coloring(State::VERTEX, "v:test_vertex", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 4 && d.indices.size() == 6,
                "a per-vertex property does not share the mesh vertices through the element buffer");
        require(d.texcoords.size() == 4, "a per-vertex scalar field needs one texcoord per vertex");
        for (int i = 0; i < 4; ++i)
            require_near(d.texcoords[std::size_t(i)].x, static_cast<float>(i) / 3.0f, 1e-5f,
                         "a vertex value was not mapped over the field's range");
    }

    // The two layouts describe the same triangles: the per-face corners are the per-vertex
    // corners of each face, in the same order.
    void test_face_and_vertex_layouts_agree() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        auto face = mesh.face_property<float>("f:test_layout");
        for (auto f : mesh.faces())
            face[f] = static_cast<float>(f.idx());
        auto vertex = mesh.vertex_property<float>("v:test_layout");
        for (auto v : mesh.vertices())
            vertex[v] = static_cast<float>(v.idx());

        TrianglesDrawable per_face("per_face");
        per_face.set_scalar_coloring(State::FACE, "f:test_layout", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &per_face);

        TrianglesDrawable per_vertex("per_vertex");
        per_vertex.set_scalar_coloring(State::VERTEX, "v:test_layout", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &per_vertex);

        const auto &f = data(per_face);
        const auto &v = data(per_vertex);
        require(f.vertices.size() == v.indices.size(), "the two layouts render different corner counts");
        for (std::size_t i = 0; i < f.vertices.size(); ++i)
            require_same(f.vertices[i], v.vertices[v.indices[i]], "the layouts draw different corners");
    }

    // ---------------------------------------------------------------------------------------------
    // Surface mesh, polygonal faces: the tessellated layout.

    void test_quad_uniform() {
        SurfaceMesh mesh;
        build_quads(mesh);
        require(!mesh.is_triangle_mesh(), "the fixture is not a polygonal mesh");

        TrianglesDrawable drawable("faces");
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 6 && d.indices.size() == 12,
                "a tessellated uniform mesh does not share its vertices through the element buffer");
        require(d.colors.empty() && d.texcoords.empty(), "a tessellated uniform mesh kept an attribute");
        require(d.source_faces.size() == 4, "a tessellated mesh lost its source faces");
        require(d.source_faces[0] == 0 && d.source_faces[1] == 0 && d.source_faces[2] == 1 &&
                        d.source_faces[3] == 1,
                "the two triangles of a quad did not keep their face");

        auto ranges = mesh.get_face_property<std::pair<int, int> >("f:triangle_range");
        require(ranges, "a tessellated mesh has no triangle range");
        int first = 0;
        for (auto f : mesh.faces()) {
            require(ranges[f] == std::make_pair(first, first + 1), "a quad does not own two triangles");
            first += 2;
        }
    }

    void test_quad_face_scalar() {
        SurfaceMesh mesh;
        build_quads(mesh);
        auto scalar = mesh.face_property<float>("f:test_quad");
        scalar[SurfaceMesh::Face(0)] = 0.0f;
        scalar[SurfaceMesh::Face(1)] = 1.0f;

        TrianglesDrawable drawable("faces");
        drawable.set_scalar_coloring(State::FACE, "f:test_quad", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 12 && d.indices.empty(),
                "a per-face scalar field on a polygonal mesh must draw one corner per triangle corner");
        require(d.texcoords.size() == 12, "a per-face scalar field needs one texcoord per corner");
        for (int triangle = 0; triangle < 4; ++triangle) {
            const float expected = triangle < 2 ? 0.0f : 1.0f;
            for (int corner = 0; corner < 3; ++corner)
                require_near(d.texcoords[std::size_t(triangle * 3 + corner)].x, expected, 1e-5f,
                             "a triangle of a quad does not carry its face's value");
        }
    }

    void test_quad_vertex_scalar() {
        SurfaceMesh mesh;
        build_quads(mesh);
        auto scalar = mesh.vertex_property<float>("v:test_quad");
        for (auto v : mesh.vertices())
            scalar[v] = static_cast<float>(v.idx());

        TrianglesDrawable drawable("faces");
        drawable.set_scalar_coloring(State::VERTEX, "v:test_quad", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 6 && d.indices.size() == 12,
                "a per-vertex property on a polygonal mesh does not share the tessellated vertices");
        require(d.texcoords.size() == 6, "a per-vertex scalar field needs one texcoord per model vertex");
        for (std::size_t i = 0; i < d.vertices.size(); ++i) {
            const int vertex = vertex_at(mesh, d.vertices[i]);
            require(vertex >= 0, "a tessellated vertex has no model vertex");
            require_near(d.texcoords[i].x, static_cast<float>(vertex) / 5.0f, 1e-5f,
                         "a vertex value was not mapped over the field's range");
        }
        // Interpolated across each triangle, so the corners of one triangle differ.
        require_near(d.texcoords[d.indices[0]].x, 0.0f, 1e-5f, "the first corner has a wrong value");
        require(d.texcoords[d.indices[1]].x != d.texcoords[d.indices[2]].x,
                "a per-vertex field is not interpolated over the triangle");
    }

    void test_quad_color_properties() {
        SurfaceMesh mesh;
        build_quads(mesh);
        auto face_colors = mesh.face_property<vec3>("f:test_quad_color");
        for (auto f : mesh.faces())
            face_colors[f] = f.idx() == 0 ? vec3(1, 0, 0) : vec3(0, 0, 1);
        auto vertex_colors = mesh.vertex_property<vec3>("v:test_quad_color");
        for (auto v : mesh.vertices())
            vertex_colors[v] = vec3(static_cast<float>(v.idx()) / 5.0f, 0, 0);

        TrianglesDrawable per_face("per_face");
        per_face.set_property_coloring(State::FACE, "f:test_quad_color");
        buffer::update(&mesh, &per_face);
        require_consistent(per_face);
        {
            const auto &d = data(per_face);
            require(d.vertices.size() == 8 && d.indices.size() == 12,
                    "a per-face color does not share the tessellated vertices");
            require(d.colors.size() == 8 && d.texcoords.empty(), "a per-face color uploaded the wrong attributes");
            for (std::size_t i = 0; i < d.indices.size(); ++i)
                require_same(d.colors[d.indices[i]], i < 6 ? vec3(1, 0, 0) : vec3(0, 0, 1),
                             "a triangle of a quad does not carry its face's color");
        }

        TrianglesDrawable per_vertex("per_vertex");
        per_vertex.set_property_coloring(State::VERTEX, "v:test_quad_color");
        buffer::update(&mesh, &per_vertex);
        require_consistent(per_vertex);
        {
            const auto &d = data(per_vertex);
            require(d.vertices.size() == 6 && d.indices.size() == 12,
                    "a per-vertex color does not share the tessellated vertices");
            require(d.colors.size() == 6 && d.texcoords.empty(), "a per-vertex color uploaded the wrong attributes");
            require_same(d.colors[5], vec3(1, 0, 0), "a vertex color was not copied");
        }
    }

    void test_textured_vertices() {
        SurfaceMesh mesh;
        build_quads(mesh);
        auto texcoord = mesh.vertex_property<vec2>("v:test_uv");
        for (auto v : mesh.vertices())
            texcoord[v] = vec2(static_cast<float>(v.idx()) / 5.0f, 0.25f);

        TrianglesDrawable drawable("faces");
        drawable.set_coloring(State::TEXTURED, State::VERTEX, "v:test_uv");
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 6 && d.indices.size() == 12, "a mesh texture does not share the vertices");
        require(d.texcoords.size() == 6, "a mesh texture needs one texcoord per vertex");
        for (std::size_t i = 0; i < d.vertices.size(); ++i) {
            const int vertex = vertex_at(mesh, d.vertices[i]);
            require(vertex >= 0, "a tessellated vertex has no model vertex");
            require_near(d.texcoords[i].x, static_cast<float>(vertex) / 5.0f, 1e-5f,
                         "a mesh texcoord was not copied");
            require_near(d.texcoords[i].y, 0.25f, 1e-5f, "a mesh texcoord left its row");
        }
        require(d.colors.empty(), "a mesh texture uploaded colors");
    }

    void test_halfedge_texture() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        auto texcoord = mesh.halfedge_property<vec2>("h:test_uv");
        for (auto h : mesh.halfedges())
            texcoord[h] = vec2(static_cast<float>(h.idx()) / 10.0f, 0.25f);

        TrianglesDrawable drawable("faces");
        drawable.set_coloring(State::TEXTURED, State::HALFEDGE, "h:test_uv");
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);

        const auto &d = data(drawable);
        require(d.vertices.size() == 6 && d.indices.empty() && d.texcoords.size() == 6,
                "a per-halfedge texture does not give one vertex per corner");
        int corner = 0;
        for (auto f : mesh.faces())
            for (auto h : mesh.halfedges(f))
                require_near(d.texcoords[std::size_t(corner++)].x,
                             static_cast<float>(h.idx()) / 10.0f, 1e-5f,
                             "a per-halfedge texcoord was not copied");
    }

    // ---------------------------------------------------------------------------------------------
    // Scheme switching and clamping.

    void test_scheme_switch_clears_attributes() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        auto vertex = mesh.vertex_property<float>("v:test_switch");
        for (auto v : mesh.vertices())
            vertex[v] = static_cast<float>(v.idx());
        auto face = mesh.face_property<vec3>("f:test_switch");
        for (auto f : mesh.faces())
            face[f] = vec3(1, 0, 0);
        auto colors = mesh.vertex_property<vec3>("v:test_switch_color");
        for (auto v : mesh.vertices())
            colors[v] = vec3(0, 1, 0);

        TrianglesDrawable drawable("faces");

        drawable.set_property_coloring(State::FACE, "f:test_switch");
        buffer::update(&mesh, &drawable);
        require(data(drawable).colors.size() == 6 && data(drawable).vertices.size() == 6,
                "the per-face color layout is wrong");

        drawable.set_scalar_coloring(State::VERTEX, "v:test_switch", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);
        {
            const auto &d = data(drawable);
            require(d.colors.empty(), "the colors of the previous scheme survived");
            require(d.vertices.size() == 4 && d.indices.size() == 6 && d.texcoords.size() == 4,
                    "switching to a per-vertex field did not rebuild the layout");
        }

        drawable.set_property_coloring(State::VERTEX, "v:test_switch_color");
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);
        require(data(drawable).texcoords.empty(), "the texcoords of the previous scheme survived");
        require(data(drawable).colors.size() == 4, "the per-vertex colors were not uploaded");

        drawable.set_uniform_coloring(vec4(0.5f, 0.5f, 0.5f, 1.0f));
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);
        require(data(drawable).colors.empty() && data(drawable).texcoords.empty(),
                "a uniform color kept the attributes of the previous scheme");
        require(data(drawable).vertices.size() == 4 && data(drawable).indices.size() == 6,
                "a uniform color does not restore the shared layout");
    }

    void test_missing_property_falls_back_to_uniform() {
        SurfaceMesh mesh;
        build_triangles(mesh);

        TrianglesDrawable drawable("faces");
        drawable.set_scalar_coloring(State::FACE, "f:test_absent", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &drawable);
        require_consistent(drawable);
        require(drawable.coloring_method() == State::UNIFORM_COLOR,
                "a missing scalar field did not fall back to uniform coloring");
        require(data(drawable).vertices.size() == 4 && data(drawable).indices.size() == 6,
                "the fallback did not build the uniform layout");
        require(data(drawable).texcoords.empty(), "the fallback kept a texcoord buffer");
    }

    void test_scalar_clamping() {
        PointCloud cloud;
        build_cloud(cloud, 10);
        auto scalar = cloud.vertex_property<float>("v:test_clamp");
        for (auto v : cloud.vertices())
            scalar[v] = static_cast<float>(v.idx());

        // 20% clamped on each side of 10 values [0, 9] leaves the range [1, 8].
        PointsDrawable drawable("vertices");
        drawable.set_scalar_coloring(State::VERTEX, "v:test_clamp", nullptr, 0.2f, 0.2f);
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        {
            const auto &d = data(drawable);
            require(d.vertices.size() == 10 && d.texcoords.size() == 10, "the point cloud layout is wrong");
            require_near(d.texcoords[1].x, 0.0f, 1e-5f, "the clamped lower value is not the range start");
            require_near(d.texcoords[0].x, (0.0f - 1.0f) / 7.0f, 1e-5f,
                         "a value below the clamped range does not map outside [0, 1]");
            require_near(d.texcoords[8].x, 1.0f, 1e-5f, "the clamped upper value is not the range end");
            require_near(d.texcoords[9].x, (9.0f - 1.0f) / 7.0f, 1e-5f,
                         "a value above the clamped range does not map outside [0, 1]");
            require_near(d.texcoords[5].x, (5.0f - 1.0f) / 7.0f, 1e-5f, "a middle value has a wrong coordinate");
        }

        // A field with one value has no range to map, so everything sits in the middle.
        auto constant = cloud.vertex_property<float>("v:test_constant");
        for (auto v : cloud.vertices())
            constant[v] = 3.0f;
        drawable.set_scalar_coloring(State::VERTEX, "v:test_constant", nullptr, 0.0f, 0.0f);
        buffer::update(&cloud, &drawable);
        for (const auto &texcoord : data(drawable).texcoords)
            require_near(texcoord.x, 0.5f, 1e-5f, "a constant field does not map to the middle");
    }

    // ---------------------------------------------------------------------------------------------
    // Points and edges.

    void test_surface_points_and_edges() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        auto vertex = mesh.vertex_property<float>("v:test_parts");
        for (auto v : mesh.vertices())
            vertex[v] = static_cast<float>(v.idx());

        PointsDrawable points("vertices");
        buffer::update(&mesh, &points);
        require_consistent(points);
        require(data(points).vertices.size() == 4 && data(points).indices.empty(),
                "the mesh points do not upload one vertex per model vertex");

        points.set_scalar_coloring(State::VERTEX, "v:test_parts", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &points);
        require_consistent(points);
        require(data(points).texcoords.size() == 4, "the mesh points lost their scalar coordinates");

        points.set_uniform_coloring(vec4(1.0f, 1.0f, 1.0f, 1.0f));
        buffer::update(&mesh, &points);
        require_consistent(points);
        require(data(points).texcoords.empty(), "uniform points kept the texcoords of the previous scheme");

        LinesDrawable edges("edges");
        buffer::update(&mesh, &edges);
        require_consistent(edges);
        require(data(edges).vertices.size() == 4 && data(edges).indices.size() == 10,
                "uniform edges do not share the mesh vertices");

        edges.set_scalar_coloring(State::VERTEX, "v:test_parts", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &edges);
        require_consistent(edges);
        require(data(edges).texcoords.size() == 4, "a per-vertex field on edges needs one texcoord per vertex");

        auto edge_scalar = mesh.edge_property<float>("e:test_parts");
        for (auto e : mesh.edges())
            edge_scalar[e] = static_cast<float>(e.idx());
        edges.set_scalar_coloring(State::EDGE, "e:test_parts", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &edges);
        require_consistent(edges);
        {
            const auto &d = data(edges);
            require(d.vertices.size() == 10 && d.indices.empty() && d.texcoords.size() == 10,
                    "a per-edge property does not give two vertices per edge without the element buffer");
            for (std::size_t e = 0; e < 5; ++e)
                require_near(d.texcoords[2 * e].x, d.texcoords[2 * e + 1].x, 1e-5f,
                             "an edge's two ends carry different values");
            require_near(d.texcoords[0].x, 0.0f, 1e-5f, "the first edge is not at the range start");
            require_near(d.texcoords[8].x, 1.0f, 1e-5f, "the last edge is not at the range end");
        }

        // A per-edge color must drop the texcoords the previous scalar scheme wrote.
        auto edge_colors = mesh.edge_property<vec3>("e:test_parts_color");
        for (auto e : mesh.edges())
            edge_colors[e] = vec3(0, 0, 1);
        edges.set_property_coloring(State::EDGE, "e:test_parts_color");
        buffer::update(&mesh, &edges);
        require_consistent(edges);
        require(data(edges).texcoords.empty(), "the edges kept the texcoords of the previous scalar scheme");
        require(data(edges).colors.size() == 10, "a per-edge color needs one color per edge end");

        edges.set_uniform_coloring(vec4(1.0f, 1.0f, 1.0f, 1.0f));
        buffer::update(&mesh, &edges);
        require_consistent(edges);
        require(data(edges).colors.empty() && data(edges).texcoords.empty(),
                "uniform edges kept the attributes of the previous scheme");
    }

    void test_point_cloud() {
        PointCloud cloud;
        build_cloud(cloud, 4);
        auto scalar = cloud.vertex_property<float>("v:test_cloud");
        for (auto v : cloud.vertices())
            scalar[v] = static_cast<float>(v.idx());

        PointsDrawable drawable("vertices");
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        require(data(drawable).vertices.size() == 4 && data(drawable).indices.empty(),
                "a whole cloud does not draw its own vertex slots");

        drawable.set_scalar_coloring(State::VERTEX, "v:test_cloud", nullptr, 0.0f, 0.0f);
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        require(data(drawable).texcoords.size() == 4, "the cloud lost its scalar coordinates");

        // Deleted slots are skipped with an index buffer until the cloud is compacted.
        cloud.delete_vertex(PointCloud::Vertex(1));
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        require(data(drawable).indices == std::vector<unsigned int>({0, 2, 3}),
                "a cloud with deleted slots does not index its live slots");
        require(data(drawable).texcoords.size() == 4, "the deleted slot changed the attribute layout");

        cloud.collect_garbage();
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        require(data(drawable).vertices.size() == 3 && data(drawable).indices.empty(),
                "a compacted cloud does not draw its own vertex slots");

        auto colors = cloud.vertex_property<vec3>("v:test_cloud_color");
        for (auto v : cloud.vertices())
            colors[v] = vec3(1, 0, 0);
        // A per-vertex color must drop the texcoords the previous scalar field wrote.
        drawable.set_property_coloring(State::VERTEX, "v:test_cloud_color");
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        require(data(drawable).colors.size() == 3, "the cloud did not upload its per-vertex colors");
        require(data(drawable).texcoords.empty(), "the cloud kept the texcoords of the previous scalar field");

        // So must a uniform color.
        drawable.set_uniform_coloring(vec4(1.0f, 1.0f, 1.0f, 1.0f));
        buffer::update(&cloud, &drawable);
        require_consistent(drawable);
        require(data(drawable).colors.empty() && data(drawable).texcoords.empty(),
                "uniform points kept the attributes of the previous scheme");
    }

    void test_point_cloud_vector_field() {
        PointCloud cloud;
        build_cloud(cloud, 4);
        auto field = cloud.vertex_property<vec3>("v:test_field");
        for (auto v : cloud.vertices())
            field[v] = vec3(0, 1, 0);

        LinesDrawable drawable("vector field");
        buffer::update(&cloud, &drawable, "v:test_field", 2.0f);
        require_consistent(drawable);
        {
            const auto &d = data(drawable);
            require(d.vertices.size() == 8, "a point vector field needs two vertices per point");
            const float length = cloud.bounding_box().radius() * 0.01f * 2.0f;
            for (int i = 0; i < 4; ++i) {
                require_same(d.vertices[std::size_t(2 * i)], cloud.position(PointCloud::Vertex(i)),
                             "a vector does not start at its point");
                require_near((d.vertices[std::size_t(2 * i + 1)] - d.vertices[std::size_t(2 * i)]).length(),
                             length, 1e-5f, "a vector does not have the requested length");
            }
        }

        LinesDrawable missing("vector field");
        buffer::update(&cloud, &missing, "v:test_absent", 2.0f);
        require_empty(missing);
    }

    void test_graph() {
        Graph graph;
        build_graph(graph);
        auto scalar = graph.vertex_property<float>("v:test_graph");
        for (auto v : graph.vertices())
            scalar[v] = static_cast<float>(v.idx());
        auto edge_scalar = graph.edge_property<float>("e:test_graph");
        for (auto e : graph.edges())
            edge_scalar[e] = static_cast<float>(e.idx());

        PointsDrawable points("vertices");
        points.set_scalar_coloring(State::VERTEX, "v:test_graph", nullptr, 0.0f, 0.0f);
        buffer::update(&graph, &points);
        require_consistent(points);
        require(data(points).vertices.size() == 3 && data(points).texcoords.size() == 3,
                "the graph points do not carry their scalar values");

        LinesDrawable edges("edges");
        buffer::update(&graph, &edges);
        require_consistent(edges);
        require(data(edges).vertices.size() == 3 && data(edges).indices.size() == 4,
                "uniform graph edges do not share the graph vertices");

        edges.set_scalar_coloring(State::VERTEX, "v:test_graph", nullptr, 0.0f, 0.0f);
        buffer::update(&graph, &edges);
        require_consistent(edges);
        require(data(edges).vertices.size() == 3 && data(edges).indices.size() == 4 &&
                        data(edges).texcoords.size() == 3,
                "per-vertex graph edges do not share the graph vertices");

        edges.set_scalar_coloring(State::EDGE, "e:test_graph", nullptr, 0.0f, 0.0f);
        buffer::update(&graph, &edges);
        require_consistent(edges);
        require(data(edges).vertices.size() == 4 && data(edges).indices.empty(),
                "a per-edge property does not give two vertices per graph edge");
    }

    // ---------------------------------------------------------------------------------------------
    // Polyhedral mesh: the border part and the interior part are separate drawables.

    void test_poly_mesh_triangles() {
        PolyMesh mesh;
        build_tetra(mesh);
        auto vertex = mesh.vertex_property<float>("v:test_poly");
        for (auto v : mesh.vertices())
            vertex[v] = static_cast<float>(v.idx());
        auto face = mesh.face_property<float>("f:test_poly");
        for (auto f : mesh.faces())
            face[f] = static_cast<float>(f.idx());

        TrianglesDrawable interior("faces:interior");
        buffer::update(&mesh, &interior, false);
        require_empty(interior);
        require(interior.num_vertices() == 0, "an empty part still reports vertices");

        // Uniform border part: the tessellator shares the four tetrahedron vertices.
        TrianglesDrawable uniform("faces:border");
        buffer::update(&mesh, &uniform, true);
        require_consistent(uniform);
        require(data(uniform).vertices.size() == 4 && data(uniform).indices.size() == 12,
                "a uniform border part does not share the tessellated vertices");

        // Per-vertex part: still four vertices, now with one scalar coordinate each.
        TrianglesDrawable per_vertex("faces:border");
        per_vertex.set_scalar_coloring(State::VERTEX, "v:test_poly", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &per_vertex, true);
        require_consistent(per_vertex);
        require(data(per_vertex).vertices.size() == 4 && data(per_vertex).indices.size() == 12 &&
                        data(per_vertex).texcoords.size() == 4,
                "a per-vertex scalar field on a border part has a wrong layout");

        // Per-face part: a corner cannot be shared, so every corner becomes its own vertex.
        TrianglesDrawable per_face("faces:border");
        per_face.set_scalar_coloring(State::FACE, "f:test_poly", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &per_face, true);
        require_consistent(per_face);
        {
            const auto &d = data(per_face);
            require(d.indices.size() == 12, "a per-face scalar field draws the wrong triangle count");
            require(d.vertices.size() == 12 && d.texcoords.size() == 12,
                    "a per-face scalar field on a polyhedral mesh must not share corners");
            for (std::size_t triangle = 0; triangle < 4; ++triangle) {
                const float u = d.texcoords[triangle * 3].x;
                for (std::size_t corner = 1; corner < 3; ++corner)
                    require_near(d.texcoords[triangle * 3 + corner].x, u, 1e-5f,
                                 "a triangle of a polyhedral face does not carry its face's value");
            }
        }

        PointsDrawable points("vertices");
        points.set_scalar_coloring(State::VERTEX, "v:test_poly", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &points);
        require_consistent(points);
        require(data(points).vertices.size() == 4 && data(points).texcoords.size() == 4,
                "the polyhedral mesh points do not carry their scalar values");
    }

    void test_poly_mesh_colors() {
        PolyMesh mesh;
        build_tetra(mesh);
        auto face_colors = mesh.face_property<vec3>("f:test_poly_color");
        for (auto f : mesh.faces())
            face_colors[f] = vec3(static_cast<float>(f.idx()) / 3.0f, 0, 0);
        auto vertex_colors = mesh.vertex_property<vec3>("v:test_poly_color");
        for (auto v : mesh.vertices())
            vertex_colors[v] = vec3(0, 0, 1);

        TrianglesDrawable per_face("faces:border");
        per_face.set_property_coloring(State::FACE, "f:test_poly_color");
        buffer::update(&mesh, &per_face, true);
        require_consistent(per_face);
        {
            const auto &d = data(per_face);
            require(d.vertices.size() == 12 && d.indices.size() == 12,
                    "a per-face color on a polyhedral mesh must not share corners");
            require(d.colors.size() == 12 && d.texcoords.empty(), "a per-face color uploaded the wrong attributes");
            for (std::size_t i = 0; i < 4; ++i)
                for (std::size_t corner = 0; corner < 3; ++corner)
                    require_same(d.colors[d.indices[i * 3 + corner]], vec3(static_cast<float>(i) / 3.0f, 0, 0),
                                 "a triangle of a polyhedral face does not carry its face's color");
        }

        TrianglesDrawable per_vertex("faces:border");
        per_vertex.set_property_coloring(State::VERTEX, "v:test_poly_color");
        buffer::update(&mesh, &per_vertex, true);
        require_consistent(per_vertex);
        {
            const auto &d = data(per_vertex);
            require(d.vertices.size() == 4 && d.indices.size() == 12 && d.colors.size() == 4,
                    "a per-vertex color on a polyhedral mesh does not share the vertices");
        }
    }

    // ---------------------------------------------------------------------------------------------
    // The highlight mask across a rebuild.

    void test_highlight_survives_a_scheme_switch() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        TrianglesDrawable drawable("faces", &mesh);

        auto color = mesh.vertex_property<vec3>("v:test_tint");
        for (auto v : mesh.vertices())
            color[v] = vec3(1, 0, 0);

        drawable.set_property_coloring(State::VERTEX, "v:test_tint");
        require_consistent(drawable);  // 4 vertices and 6 indices: 2 triangles
        drawable.update_highlight_mask(std::vector<float>(2, 0.8f));

        // Another scheme on the same triangles: the tint still numbers the same primitives.
        auto scalar = mesh.face_property<float>("f:test_tint");
        float value = 0.0f;
        for (auto f : mesh.faces())
            scalar[f] = value++;
        drawable.set_scalar_coloring(State::FACE, "f:test_tint", nullptr, 0.0f, 0.0f);
        drawable.update();
        require_consistent(drawable);
        require(drawable.highlight_mask().size() == 2,
                "a scheme switch that keeps the primitive count dropped the highlight");
        for (float strength : drawable.highlight_mask())
            require_near(strength, 0.8f, 0.0f, "the kept highlight lost its strength");
    }

    // An OBJ drawn with material parts: the drawable's update function rebuilds the part from
    // the whole-mesh layout of buffer::update() and keeps only its own triangles, so a part's
    // vertex and primitive counts come from that narrowing, not from the scheme alone.
    void test_highlight_survives_a_scheme_switch_on_a_part() {
        auto mesh = std::make_shared<SurfaceMesh>();
        build_triangles(*mesh);
        // One material part per triangle.
        auto material = mesh->add_face_property<int>(material_part_property(), 0);
        int index = 0;
        for (auto f : mesh->faces())
            material[f] = index++;
        mesh->set_renderer(std::make_shared<Renderer>(mesh.get(), false));

        ObjMaterialMesh asset;
        asset.mesh = mesh;
        asset.parts.resize(2);
        asset.parts[0].name = "faces_0";
        asset.parts[1].name = "faces_1";
        asset.create_drawables();

        TrianglesDrawable *part = nullptr;
        for (const auto &drawable : mesh->renderer()->triangles_drawables())
            if (drawable->name() == "faces_0")
                part = drawable.get();
        require(part != nullptr, "the OBJ material part drawable was not created");

        // A uniform part draws its one triangle from shared vertices and an element buffer.
        part->set_uniform_coloring(vec4(1, 1, 1, 1));
        part->update();
        part->cpu_buffers();
        require(part->num_indices() == 3 && part->num_vertices() == 3,
                "a uniform material part does not draw one indexed triangle");
        part->update_highlight_mask(std::vector<float>(1, 0.8f));

        // Another scheme on the same triangle. The whole mesh now has one vertex per face corner
        // (6 for its 2 faces) and no element buffer, and the part keeps 3 of those corners with
        // an element buffer of its own: one triangle again, so the mask still fits.
        auto scalar = mesh->face_property<float>("f:test_part");
        float value = 0.0f;
        for (auto f : mesh->faces())
            scalar[f] = value++;
        part->set_scalar_coloring(State::FACE, "f:test_part", nullptr, 0.0f, 0.0f);
        part->update();
        part->cpu_buffers();
        require(part->num_indices() == 3 && part->num_vertices() == 3,
                "a per-face material part does not draw its one narrowed triangle");
        require(part->highlight_mask().size() == 1,
                "a scheme switch on a material part dropped its highlight");
        require_near(part->highlight_mask()[0], 0.8f, 0.0f,
                     "the material part kept the wrong highlight strength");
    }

    void test_highlight_cleared_when_geometry_changes() {
        SurfaceMesh mesh;
        build_triangles(mesh);
        TrianglesDrawable drawable("faces", &mesh);
        drawable.set_uniform_coloring(vec4(1, 1, 1, 1));
        require_consistent(drawable);
        drawable.update_highlight_mask(std::vector<float>(2, 0.8f));

        // A third triangle: the drawable now draws three, so the old mask no longer fits.
        const auto v4 = mesh.add_vertex(vec3(2, 0, 0));
        const auto v5 = mesh.add_vertex(vec3(3, 0, 0));
        const auto v6 = mesh.add_vertex(vec3(2, 1, 0));
        mesh.add_triangle(v4, v5, v6);
        drawable.update();
        require_consistent(drawable);
        require(drawable.highlight_mask().empty(),
                "a changed primitive count kept the mask of the old geometry");
    }

    // ---------------------------------------------------------------------------------------------
    // Failure paths.

    void test_empty_models() {
        SurfaceMesh mesh;
        TrianglesDrawable triangles("faces");
        triangles.set_scalar_coloring(State::FACE, "f:test_empty", nullptr, 0.0f, 0.0f);
        buffer::update(&mesh, &triangles);
        require_empty(triangles);

        PolyMesh poly;
        TrianglesDrawable poly_triangles("faces:border");
        buffer::update(&poly, &poly_triangles, true);
        require_empty(poly_triangles);
    }

} // namespace

int main() {
    try {
        test_triangle_uniform();
        test_triangle_face_scalar();
        test_triangle_vertex_scalar();
        test_face_and_vertex_layouts_agree();
        test_quad_uniform();
        test_quad_face_scalar();
        test_quad_vertex_scalar();
        test_quad_color_properties();
        test_textured_vertices();
        test_halfedge_texture();
        test_scheme_switch_clears_attributes();
        test_highlight_survives_a_scheme_switch();
        test_highlight_survives_a_scheme_switch_on_a_part();
        test_highlight_cleared_when_geometry_changes();
        test_missing_property_falls_back_to_uniform();
        test_scalar_clamping();
        test_surface_points_and_edges();
        test_point_cloud();
        test_point_cloud_vector_field();
        test_graph();
        test_poly_mesh_triangles();
        test_poly_mesh_colors();
        test_empty_models();
    } catch (const std::exception &e) {
        std::cerr << "FAIL: buffer update: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "PASS: buffer update\n";
    return EXIT_SUCCESS;
}
