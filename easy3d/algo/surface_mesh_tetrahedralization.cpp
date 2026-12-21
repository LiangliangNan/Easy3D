/** \cond LICENSE
 * Copyright (C) 2015-present by Liangliang Nan <liangliang.nan@gmail.com>
 * Copyright (C) 2000-2005 INRIA - Project ALICE
 *
 * The code in this file is partly from OGF/Graphite (2.0 alpha-4) with
 * modifications and enhancement:
 *      https://gforge.inria.fr/forum/forum.php?forum_id=11459
 * The original code was distributed under the GNU GPL license.
 \endcond */

#include <easy3d/algo/surface_mesh_tetrahedralization.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/stop_watch.h>

#include <3rd_party/tetgen/tetgen.h>


namespace easy3d {


    SurfaceMeshTetrahedralization::SurfaceMeshTetrahedralization()
            : allow_steiner_points_on_boundary_(true), tag_regions_(false), max_tet_shape_(2.0),
              min_dihedral_angle_(0.0), max_tet_volume_(-1.0), command_line_("") {
    }


    std::shared_ptr<PolyMesh> SurfaceMeshTetrahedralization::apply(SurfaceMesh *mesh) {
        if (!mesh) {
            LOG(WARNING) << "input mesh is nullptr";
            return nullptr;
        }

        for (auto e : mesh->edges()) {
            if (mesh->is_border(e)) {
                LOG(WARNING) << "input mesh is not closed, cannot perform tetrahedralization";
                return nullptr;
            }
        }

        StopWatch w;
        LOG(INFO) << "tetrahedralizing...";

        std::unique_ptr<tetgenbehavior> tetgen_args(new tetgenbehavior);
        // Create tetgen argument string from options.
        std::string arg_str;
        if (command_line_.empty()) {
            std::ostringstream s;
            // Q: quiet
            // p: input data is surface
            // n: output tet neighbors
            // q: desired quality
            // V: verbose
            s << "Qpnq" << max_tet_shape_;
            LOG(INFO) << "maximum allowed radius-edge ratio: " << max_tet_shape_;

            if (min_dihedral_angle_ > 0) {
                s << "/" << min_dihedral_angle_;
                LOG(INFO) << "minimum allowed dihedral angle: " << min_dihedral_angle_;
            }

            if (max_tet_volume_ > 0.0) {
                s << "a" << max_tet_volume_;
                LOG(INFO) << "max allowed tetrahedron volume: " << max_tet_volume_;
            }

            // A: generate region tags for each shell.
            if (tag_regions_) {
                s << "A";
                LOG(INFO) << "adding a cell property \"c:region\" to indicate different bounded regions";
            }

            // Y: prohibit steiner points on boundaries
            if (allow_steiner_points_on_boundary_)
                LOG(INFO) << "allowing Steiner points on the boundary edges and faces";
            else {
                s << "Y";
                LOG(INFO) << "preserving boundary edges and faces";
            }

            arg_str = s.str();
            LOG(INFO) << "using command line: " << arg_str;
            tetgen_args->parse_commandline(const_cast<char *>(arg_str.c_str()));
        } else {
            arg_str = command_line_;
            LOG(INFO) << "using user-specified command line: " << arg_str;
            tetgen_args->parse_commandline(const_cast<char *>(arg_str.c_str()));
        }

        std::unique_ptr<tetgenio> tetgen_surface = to_tetgen_surface(mesh);
        std::unique_ptr<tetgenio> tetgen_volume(new tetgenio);

        try {
            ::tetrahedralize(tetgen_args.get(), tetgen_surface.get(), tetgen_volume.get());
        } catch (const std::exception &e) {
            LOG(WARNING) << "tetgen failed: " << e.what();
            if (command_line_.empty() && allow_steiner_points_on_boundary_) {
                // Adding Steiner points on the boundary can fail on dense real-world surfaces
                // (e.g. Poisson reconstructions). Retry while preserving the boundary.
                const std::string retry_cmd = arg_str + "Y";
                LOG(WARNING) << "retrying with boundary edges and faces preserved: " << retry_cmd;
                tetgen_args.reset(new tetgenbehavior);
                tetgen_args->parse_commandline(const_cast<char *>(retry_cmd.c_str()));
                tetgen_surface = to_tetgen_surface(mesh);
                tetgen_volume.reset(new tetgenio);
                try {
                    ::tetrahedralize(tetgen_args.get(), tetgen_surface.get(), tetgen_volume.get());
                } catch (const std::exception &e2) {
                    LOG(ERROR) << e2.what() << " Result may not be valid.";
                }
            } else {
                LOG(ERROR) << "relaunching in diagnose mode";
                tetgen_args.reset(new tetgenbehavior);
                tetgen_args->parse_commandline(const_cast<char *>("pd"));
                tetgen_surface = to_tetgen_surface(mesh);
                tetgen_volume.reset(new tetgenio);
                try {
                    ::tetrahedralize(tetgen_args.get(), tetgen_surface.get(), tetgen_volume.get());
                } catch (const std::exception &e2) {
                    LOG(ERROR) << e2.what() << " Result may not be valid.";
                }
            }
        }

        auto result = to_easy3d_poly_mesh(tetgen_volume.get());

        if (result) {
            LOG(INFO) << "done. "
                      << "#vertex: " << result->n_vertices() << ", "
                      << "#edge: " << result->n_edges() << ", "
                      << "#face: " << result->n_faces() << ", "
                      << "#cell: " << result->n_cells() << "). "
                      << w.time_string();
        } else
            LOG(WARNING) << "tetrahedralization failed. " << w.time_string();

        return result;
    }


    std::unique_ptr<tetgenio> SurfaceMeshTetrahedralization::to_tetgen_surface(SurfaceMesh *mesh) const {
        std::unique_ptr<tetgenio> tetgen_surface(new tetgenio);
        tetgen_surface->initialize();

        tetgen_surface->firstnumber = 0;

        // tetgen needs compact indices, while the handles of a mesh with uncollected garbage are not
        // equal to the positions in the point/facet arrays, so build a vertex index map
        std::vector<int> vertex_index(mesh->vertices_size(), -1);
        int num_vertices = 0;
        for (auto v : mesh->vertices())
            vertex_index[v.idx()] = num_vertices++;

        tetgen_surface->numberofpoints = num_vertices;

        // Liangliang: tetgen uses double by default.
        tetgen_surface->pointlist = new double[tetgen_surface->numberofpoints * 3];
        int idx = 0;
        for (auto v : mesh->vertices()) {
            const vec3 &p = mesh->position(v);
            tetgen_surface->pointlist[idx++] = p.x;
            tetgen_surface->pointlist[idx++] = p.y;
            tetgen_surface->pointlist[idx++] = p.z;
        }

        tetgen_surface->numberoffacets = static_cast<int>(mesh->n_faces());
        tetgen_surface->facetlist = new tetgenio::facet[tetgen_surface->numberoffacets];
        int facet_index = 0;
        for (auto face : mesh->faces()) {
            tetgenio::facet &f = tetgen_surface->facetlist[facet_index++];
            f.numberofpolygons = 1;
            f.polygonlist = new tetgenio::polygon[f.numberofpolygons];
            f.numberofholes = 0;
            f.holelist = nullptr;
            tetgenio::polygon &p = f.polygonlist[0];
            p.numberofvertices = static_cast<int>(mesh->valence(face));
            p.vertexlist = new int[p.numberofvertices];
            int vid = 0;
            for (auto vertex : mesh->vertices(face)) {
                p.vertexlist[vid++] = vertex_index[vertex.idx()];
            }
        }

        return tetgen_surface;
    }


    std::shared_ptr<PolyMesh> SurfaceMeshTetrahedralization::to_easy3d_poly_mesh(tetgenio *volume) const {
        if (volume->numberofpoints <= 0 || volume->numberoftetrahedra <= 0)
            return nullptr;

        auto mesh = std::make_shared<PolyMesh>();

        PolyMesh::CellProperty<double> region;
        if (tag_regions_)
            region = mesh->add_cell_property<double>("c:region");

        double *p = volume->pointlist;
        for (int i = 0; i < volume->numberofpoints; i++) {
            mesh->add_vertex(vec3(static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])));
            p += 3;
        }

        int *t = volume->tetrahedronlist;
        for (int i = 0; i < volume->numberoftetrahedra; i++) {
            PolyMesh::Cell c = mesh->add_tetra(
                    PolyMesh::Vertex(t[0] - volume->firstnumber),
                    PolyMesh::Vertex(t[1] - volume->firstnumber),
                    PolyMesh::Vertex(t[2] - volume->firstnumber),
                    PolyMesh::Vertex(t[3] - volume->firstnumber)
                    );

            // the attribute list only exists when tetgen was asked to output region attributes
            if (tag_regions_ && c.is_valid() && volume->tetrahedronattributelist)
                region[c] = volume->tetrahedronattributelist[i];

            t += 4;
        }

        return mesh;
    }

}
