// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>

#include <easy3d/core/point_cloud.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/fileio/ply_reader_writer.h>
#include <easy3d/fileio/point_cloud_io.h>
#include <easy3d/fileio/surface_mesh_io.h>
#include <easy3d/util/file_system.h>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace easy3d;

namespace {

const std::string root = "file_io_test_tmp";

void write_text(const std::string &name, const std::string &content) {
    std::ofstream out((root + "/" + name).c_str());
    out << content;
}

// a closed tetrahedron: 4 vertices, 4 triangles (also valid for the STL writer)
SurfaceMesh tetrahedron() {
    SurfaceMesh mesh;
    const auto v0 = mesh.add_vertex(vec3(0, 0, 0));
    const auto v1 = mesh.add_vertex(vec3(1, 0, 0));
    const auto v2 = mesh.add_vertex(vec3(0, 1, 0));
    const auto v3 = mesh.add_vertex(vec3(0, 0, 1));
    mesh.add_triangle(v0, v2, v1);
    mesh.add_triangle(v0, v1, v3);
    mesh.add_triangle(v1, v2, v3);
    mesh.add_triangle(v2, v0, v3);
    return mesh;
}

std::string path(const std::string &name) { return root + "/" + name; }

// Every format with a writer must survive a save/load round trip with the same element counts.
void round_trips() {
    const SurfaceMesh mesh = tetrahedron();

    for (const std::string &ext : {"ply", "off", "stl", "sm", "obj"}) {
        const std::string file = path(std::string("roundtrip.") + ext);
        const std::string msg_save = "saving " + ext + " failed";
        test::require(SurfaceMeshIO::save(file, &mesh), msg_save.c_str());

        const auto loaded = SurfaceMeshIO::load(file);
        const std::string msg_load = "loading " + ext + " failed";
        test::require(loaded != nullptr, msg_load.c_str());

        const std::string msg_vertices = "vertex count of " + ext + " changed";
        test::require(loaded->n_vertices() == mesh.n_vertices(), msg_vertices.c_str());
        const std::string msg_faces = "face count of " + ext + " changed";
        test::require(loaded->n_faces() == mesh.n_faces(), msg_faces.c_str());
    }
}

// A file that ends before the declared data must be rejected instead of allocating/resizing the
// mesh from uninitialized counts.
void truncated_sm() {
    write_text("truncated.sm", "abc");
    test::require(SurfaceMeshIO::load(path("truncated.sm")) == nullptr,
                  "a truncated .sm file must be rejected");

    // a header that is cut inside the element counts
    std::ofstream out(path("short_header.sm").c_str(), std::ios::binary);
    const std::uint32_t nv = 10;
    out.write(reinterpret_cast<const char *>(&nv), sizeof(nv));
    out.close();
    test::require(SurfaceMeshIO::load(path("short_header.sm")) == nullptr,
                  "a .sm file with a short header must be rejected");
}

// Malformed headers and out-of-range face indices must not produce a mesh (and must not crash).
void malformed_off() {
    write_text("bad_keyword.off", "PLY\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n");
    test::require(SurfaceMeshIO::load(path("bad_keyword.off")) == nullptr,
                  "a file that is not OFF must be rejected");

    write_text("negative_count.off", "OFF\n-1 2 0\n");
    test::require(SurfaceMeshIO::load(path("negative_count.off")) == nullptr,
                  "an OFF file with negative counts must be rejected");

    write_text("bad_indices.off", "OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 99\n");
    test::require(SurfaceMeshIO::load(path("bad_indices.off")) == nullptr,
                  "an OFF face with out-of-range indices must not form a mesh");

    // and a well-formed one still loads
    write_text("triangle.off", "OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n");
    const auto loaded = SurfaceMeshIO::load(path("triangle.off"));
    test::require(loaded != nullptr && loaded->n_vertices() == 3 && loaded->n_faces() == 1,
                  "a valid OFF triangle must load");
}

// A polygon with no (or a single) position used to underflow "size() - 2" and read far out of bounds.
void geojson_rings() {
    write_text("empty_ring.geojson",
               "{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":"
               "{\"type\":\"Polygon\",\"coordinates\":[]}}]}");
    test::require(SurfaceMeshIO::load(path("empty_ring.geojson")) == nullptr,
                  "a GeoJSON polygon without positions must not produce a mesh");

    write_text("square.geojson",
               "{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":"
               "{\"type\":\"Polygon\",\"coordinates\":[[[0,0],[1,0],[1,1],[0,1],[0,0]]]}}]}");
    const auto loaded = SurfaceMeshIO::load(path("square.geojson"));
    test::require(loaded != nullptr, "a GeoJSON square must load");
    test::require(loaded->n_vertices() == 4 && loaded->n_faces() == 1,
                  "the closing position of a GeoJSON ring must not become an extra vertex");
}

// A facet that ends early must be dropped instead of being built from stale coordinates.
void truncated_stl() {
    write_text("truncated.stl",
               "solid s\n"
               "  facet normal 0 0 1\n"
               "    outer loop\n"
               "      vertex 0 0 0\n"
               "      vertex 1 0 0\n");
    test::require(SurfaceMeshIO::load(path("truncated.stl")) == nullptr,
                  "a truncated ASCII STL must not produce a mesh");

    // an 84-byte file whose triangle count is bogus must be treated as ASCII, not as a binary STL
    // with four billion triangles
    std::ofstream out(path("corrupt_count.stl").c_str(), std::ios::binary);
    const std::string header(80, ' ');
    out.write(header.data(), header.size());
    const std::uint32_t count = 0xFFFFFFFFu;
    out.write(reinterpret_cast<const char *>(&count), sizeof(count));
    out.close();
    test::require(SurfaceMeshIO::load(path("corrupt_count.stl")) == nullptr,
                  "a binary STL with a corrupt triangle count must not be loaded");
}

// Writing a mesh with uncollected garbage would mix live counts with stale handles/positions.
void saves_reject_garbage() {
    SurfaceMesh mesh = tetrahedron();
    mesh.delete_face(*mesh.faces().begin());
    test::require(mesh.has_garbage(), "the mesh must have uncollected garbage");

    for (const std::string &ext : {"ply", "off", "sm"}) {
        const std::string msg = "saving " + ext + " a mesh with garbage must fail";
        test::require(!SurfaceMeshIO::save(path(std::string("garbage.") + ext), &mesh), msg.c_str());
    }

    // the STL writer stores no indices, so it is not affected
    test::require(SurfaceMeshIO::save(path("garbage.stl"), &mesh),
                  "saving a mesh with garbage as STL must still work");
}

// The OBJ writer stores an optional property only when its values are usable: all-zero normals and
// all-(0,0) texture coordinates were never set, and a face must then carry no index for them.
void obj_skips_unusable_properties() {
    { // zero normals and zero texture coordinates must not appear in the file
        SurfaceMesh mesh = tetrahedron();
        mesh.add_halfedge_property<vec2>("h:texcoord", vec2(0, 0));
        mesh.add_vertex_property<vec3>("v:normal", vec3(0, 0, 0));
        const std::string file = path("zero_properties.obj");
        test::require(SurfaceMeshIO::save(file, &mesh), "saving a mesh with zero properties failed");

        std::size_t vt = 0, vn = 0, faces = 0;
        bool index_in_face = false;
        std::ifstream in(file.c_str());
        std::string line;
        while (std::getline(in, line)) {
            if (line.compare(0, 3, "vt ") == 0)
                ++vt;
            else if (line.compare(0, 3, "vn ") == 0)
                ++vn;
            else if (line.compare(0, 2, "f ") == 0) {
                ++faces;
                if (line.find('/') != std::string::npos)
                    index_in_face = true;
            }
        }
        test::require(vt == 0, "all-zero texture coordinates must not be written to an obj");
        test::require(vn == 0, "all-zero normals must not be written to an obj");
        test::require(faces == mesh.n_faces(), "the number of faces of the obj changed");
        test::require(!index_in_face, "an obj face must have no index for data that was not written");
    }

    { // usable data is still written, together with its indices
        SurfaceMesh mesh = tetrahedron();
        mesh.update_vertex_normals();
        auto texcoord = mesh.add_halfedge_property<vec2>("h:texcoord");
        unsigned int i = 0;
        for (auto h : mesh.halfedges())
            texcoord[h] = vec2(0.25f * static_cast<float>(i++), 0.5f);
        const std::string file = path("valid_properties.obj");
        test::require(SurfaceMeshIO::save(file, &mesh), "saving a mesh with valid properties failed");

        std::size_t vt = 0, vn = 0;
        bool index_in_face = false;
        std::ifstream in(file.c_str());
        std::string line;
        while (std::getline(in, line)) {
            if (line.compare(0, 3, "vt ") == 0)
                ++vt;
            else if (line.compare(0, 3, "vn ") == 0)
                ++vn;
            else if (line.compare(0, 2, "f ") == 0 && line.find('/') != std::string::npos)
                index_in_face = true;
        }
        test::require(vt == mesh.n_halfedges(), "the texture coordinates must be written");
        test::require(vn == mesh.n_vertices(), "the normals must be written");
        test::require(index_in_face, "an obj face must carry the indices of the data written");
    }

    { // a non-finite position makes the file unreadable, so the save must fail
        SurfaceMesh mesh = tetrahedron();
        auto points = mesh.get_vertex_property<vec3>("v:point");
        points[*mesh.vertices().begin()].y = std::numeric_limits<float>::quiet_NaN();
        test::require(!SurfaceMeshIO::save(path("nan_position.obj"), &mesh),
                      "saving a mesh with a non-finite vertex position must fail");
    }
}

// A point cloud without segmentation information must still save (the group collector used to read
// two vertex properties that do not exist).
void point_cloud_round_trips() {
    PointCloud cloud;
    cloud.add_vertex(vec3(0, 0, 0));
    cloud.add_vertex(vec3(1, 0, 0));
    cloud.add_vertex(vec3(1, 1, 0));
    auto colors = cloud.add_vertex_property<vec3>("v:color");
    for (auto v : cloud.vertices())
        colors[v] = vec3(0.5f, 0.25f, 0.75f);

    for (const std::string &ext : {"ply", "bin", "xyz", "bxyz", "vg", "bvg"}) {
        const std::string file = path(std::string("cloud.") + ext);
        const std::string msg_save = "saving a point cloud as " + ext + " failed";
        test::require(PointCloudIO::save(file, &cloud), msg_save.c_str());

        const auto loaded = PointCloudIO::load(file);
        const std::string msg_load = "loading a point cloud from " + ext + " failed";
        test::require(loaded != nullptr, msg_load.c_str());
        const std::string msg_count = "the number of points of " + ext + " changed";
        test::require(loaded->n_vertices() == cloud.n_vertices(), msg_count.c_str());
    }
}

// Counts read from a point cloud file must be validated before they size an array or a mesh.
void malformed_point_cloud_blocks() {
    { // one point, but the colour block declares two colours
        std::ofstream out(path("bad.bin").c_str(), std::ios::binary);
        const std::int32_t num = 1;
        out.write(reinterpret_cast<const char *>(&num), sizeof(num));
        const float point[3] = {0.0f, 0.0f, 0.0f};
        out.write(reinterpret_cast<const char *>(point), sizeof(point));
        const std::int32_t num_colors = 2;
        out.write(reinterpret_cast<const char *>(&num_colors), sizeof(num_colors));
        const float colors[6] = {1, 0, 0, 0, 1, 0};
        out.write(reinterpret_cast<const char *>(colors), sizeof(colors));
    }
    test::require(PointCloudIO::load(path("bad.bin")) == nullptr,
                  "a .bin whose colour count does not match its point count must be rejected");

    { // shorter than its header
        std::ofstream out(path("short.bin").c_str(), std::ios::binary);
        const char two_bytes[2] = {0, 0};
        out.write(two_bytes, sizeof(two_bytes));
    }
    test::require(PointCloudIO::load(path("short.bin")) == nullptr,
                  "a .bin shorter than its header must be rejected");

    { // an empty binary vertex-group file
        std::ofstream out(path("short.bvg").c_str(), std::ios::binary);
        const std::int32_t num = 0;
        out.write(reinterpret_cast<const char *>(&num), sizeof(num));
    }
    test::require(PointCloudIO::load(path("short.bvg")) == nullptr,
                  "a .bvg without points must be rejected");

    { // a point count for which the file is far too short
        std::ofstream out(path("truncated.bvg").c_str(), std::ios::binary);
        const std::int32_t num = 1000;
        out.write(reinterpret_cast<const char *>(&num), sizeof(num));
    }
    test::require(PointCloudIO::load(path("truncated.bvg")) == nullptr,
                  "a .bvg whose point block is truncated must be rejected");
}

// A group index read from the file is used as a vertex handle: an invalid one must be ignored
// instead of writing outside the vertex properties.
void invalid_vertex_group_index() {
    write_text("bad_index.vg",
               "num_points: 2\n"
               "0 0 0\n"
               "1 0 0\n"
               "num_colors: 0\n"
               "num_normals: 0\n"
               "num_groups: 1\n"
               "group_type: 0\n"
               "num_group_parameters: 4\n"
               "group_parameters: 0 0 1 0\n"
               "group_label: g\n"
               "group_color: 1 0 0\n"
               "group_num_points: 2\n"
               "0 -1\n"
               "num_children: 0\n");

    const auto loaded = PointCloudIO::load(path("bad_index.vg"));
    test::require(loaded != nullptr && loaded->n_vertices() == 2,
                  "a .vg with a valid header must load even if a group index is invalid");
    auto index_prop = loaded->get_vertex_property<int>("v:primitive_index");
    test::require(index_prop && index_prop[PointCloud::Vertex(1)] == -1,
                  "an invalid point index in a vertex group must be ignored");
}

// ImageIO::save() documents that it rejects unsupported dimensions/channel counts and short data.
void image_size_validation() {
    const std::vector<unsigned char> data(12, 255); // four RGB pixels
    test::require(!ImageIO::save(path("short.png"), data, 4, 4, 3),
                  "saving an image whose data is shorter than its dimensions must fail");
    test::require(!ImageIO::save(path("channels.png"), data, 1, 1, 5),
                  "saving an image with 5 channels must fail");
    test::require(!ImageIO::save(path("zero.png"), data, 0, 1, 3),
                  "saving an image with zero width must fail");
}

// A MultiPolygon is a list of polygons: every one of them is a separate face (flattening the rings
// would concatenate them into a single polygon).
void geojson_multipolygon() {
    write_text("multi.geojson",
               "{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":"
               "{\"type\":\"MultiPolygon\",\"coordinates\":["
               "[[[0,0],[1,0],[1,1],[0,1],[0,0]]],"
               "[[[2,0],[3,0],[3,1],[2,1],[2,0]]]"
               "]}}]}");
    const auto loaded = SurfaceMeshIO::load(path("multi.geojson"));
    test::require(loaded != nullptr, "a GeoJSON MultiPolygon must load");
    test::require(loaded->n_faces() == 2, "every polygon of a MultiPolygon must be a separate face");
    test::require(loaded->n_vertices() == 8, "the polygons of a MultiPolygon must not be concatenated");
}

// PlyReader must report the elements in the order of the file header.
void ply_element_order() {
    const SurfaceMesh mesh = tetrahedron();
    test::require(SurfaceMeshIO::save(path("order.ply"), &mesh), "saving a ply failed");

    std::vector<io::Element> elements;
    io::PlyReader reader;
    test::require(reader.read(path("order.ply"), elements), "reading the ply header failed");
    test::require(!elements.empty() && elements[0].name == "vertex",
                  "the elements must be reported in header order (vertex first)");
}

} // namespace

int main() {
    return test::run("surface mesh file i/o round trips and malformed files", [] {
        file_system::delete_directory(root);
        test::require(file_system::create_directory(root), "creating the test directory failed");

        round_trips();
        truncated_sm();
        malformed_off();
        geojson_rings();
        truncated_stl();
        saves_reject_garbage();
        obj_skips_unusable_properties();
        point_cloud_round_trips();
        malformed_point_cloud_blocks();
        invalid_vertex_group_index();
        image_size_validation();
        geojson_multipolygon();
        ply_element_order();

        test::require(file_system::delete_directory(root), "removing the test directory failed");
    });
}
