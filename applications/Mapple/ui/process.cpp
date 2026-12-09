/** \cond LICENSE
 * Copyright (C) 2015 Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

#include "../mapple_viewer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>
#include <sstream>
#include <unordered_map>

#include <easy3d/algo/delaunay_2d.h>
#include <easy3d/algo/delaunay_3d.h>
#include <easy3d/algo/gaussian_noise.h>
#include <easy3d/algo/point_cloud_normals.h>
#include <easy3d/algo/point_cloud_poisson_reconstruction.h>
#include <easy3d/algo/point_cloud_ransac.h>
#include <easy3d/algo/point_cloud_simplification.h>
#include <easy3d/algo/surface_mesh_ambient_occlusion.h>
#include <easy3d/algo/surface_mesh_components.h>
#include <easy3d/algo/surface_mesh_curvature.h>
#include <easy3d/algo/surface_mesh_enumerator.h>
#include <easy3d/algo/surface_mesh_fairing.h>
#include <easy3d/algo/surface_mesh_features.h>
#include <easy3d/algo/surface_mesh_geodesic.h>
#include <easy3d/algo/surface_mesh_geometry.h>
#include <easy3d/algo/surface_mesh_hole_filling.h>
#include <easy3d/algo/surface_mesh_parameterization.h>
#include <easy3d/algo/surface_mesh_polygonization.h>
#include <easy3d/algo/surface_mesh_remeshing.h>
#include <easy3d/algo/surface_mesh_sampler.h>
#include <easy3d/algo/surface_mesh_simplification.h>
#include <easy3d/algo/surface_mesh_smoothing.h>
#include <easy3d/algo/surface_mesh_stitching.h>
#include <easy3d/algo/surface_mesh_subdivision.h>
#include <easy3d/algo/surface_mesh_tetrahedralization.h>
#include <easy3d/algo/surface_mesh_triangulation.h>
#include <easy3d/algo/surface_mesh_topology.h>
#include <easy3d/algo/text_mesher.h>
#ifdef HAS_CGAL
#include <easy3d/algo_ext/surfacer.h>
#endif
#include <easy3d/core/graph.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/poly_mesh.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/surface_mesh_builder.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/texture.h>
#include <easy3d/util/dialogs.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/resource.h>

#include <3rd_party/imgui/imgui.h>

using namespace easy3d;


namespace {

// Height fields: the coordinates at vertices, edge midpoints and face centroids.
template <class Mesh>
void add_vertex_height_field(Mesh *mesh) {
    auto x = mesh->template vertex_property<float>("v:height_x");
    auto y = mesh->template vertex_property<float>("v:height_y");
    auto z = mesh->template vertex_property<float>("v:height_z");
    for (auto v : mesh->vertices()) {
        const vec3 &p = mesh->position(v);
        x[v] = p.x;
        y[v] = p.y;
        z[v] = p.z;
    }
}

template <class Mesh>
void add_edge_height_field(Mesh *mesh) {
    auto x = mesh->template edge_property<float>("e:height_x");
    auto y = mesh->template edge_property<float>("e:height_y");
    auto z = mesh->template edge_property<float>("e:height_z");
    for (auto e : mesh->edges()) {
        const vec3 &c = 0.5f * (mesh->position(mesh->vertex(e, 0)) + mesh->position(mesh->vertex(e, 1)));
        x[e] = c.x;
        y[e] = c.y;
        z[e] = c.z;
    }
}

template <class Mesh>
void add_face_height_field(Mesh *mesh) {
    auto x = mesh->template face_property<float>("f:height_x");
    auto y = mesh->template face_property<float>("f:height_y");
    auto z = mesh->template face_property<float>("f:height_z");
    for (auto f : mesh->faces()) {
        vec3 c(0.0f);
        float count = 0.0f;
        for (auto v : mesh->vertices(f)) {
            c += mesh->position(v);
            ++count;
        }
        c /= count;
        x[f] = c.x;
        y[f] = c.y;
        z[f] = c.z;
    }
}

// Averages the face normals onto the edges (the height-field command's companion
// vector field, matching the Qt app).
void add_edge_normals(SurfaceMesh *mesh) {
    mesh->update_face_normals();
    auto face_normals = mesh->get_face_property<vec3>("f:normal");
    auto edge_normals = mesh->edge_property<vec3>("e:normal");
    for (auto e : mesh->edges()) {
        vec3 n(0.0f);
        for (int i = 0; i < 2; ++i) {
            auto f = mesh->face(e, i);
            if (f.is_valid())
                n += face_normals[f];
        }
        edge_normals[e] = n.normalize();
    }
}

} // namespace


const char *MappleViewer::process_title(ProcessOp op) {
    switch (op) {
        case ProcessOp::PC_ESTIMATE_NORMALS:
            return "Estimate Normals";
        case ProcessOp::PC_REORIENT_NORMALS:
            return "Re-orient Normals";
        case ProcessOp::PC_NORMALIZE_NORMALS:
            return "Normalize Normals";
        case ProcessOp::PC_SIMPLIFY:
            return "Simplify Point Cloud";
        case ProcessOp::PC_POISSON:
            return "Poisson Reconstruction";
        case ProcessOp::PC_RANSAC:
            return "Extract Primitives";
        case ProcessOp::PC_DELAUNAY_2D:
            return "Delaunay 2D (XY)";
        case ProcessOp::PC_DELAUNAY_3D:
            return "Delaunay 3D";
        case ProcessOp::MESH_SMOOTH:
            return "Smooth Surface Mesh";
        case ProcessOp::MESH_SIMPLIFY:
            return "Simplify Surface Mesh";
        case ProcessOp::MESH_REMESH:
            return "Remesh Surface Mesh";
        case ProcessOp::MESH_FILL_HOLES:
            return "Fill Holes";
        case ProcessOp::MESH_POLYGONIZE:
            return "Polygonize";
        case ProcessOp::MESH_FAIRING:
            return "Fair Surface Mesh";
        case ProcessOp::MESH_SAMPLE:
            return "Sample Surface";
        case ProcessOp::MESH_COMPONENTS:
            return "Connected Components";
        case ProcessOp::MESH_PLANAR_PARTITION:
            return "Planar Partition";
        case ProcessOp::MESH_TRIANGULATE:
            return "Triangulate";
        case ProcessOp::MESH_DUAL:
            return "Dual Mesh";
        case ProcessOp::MESH_SUBDIVIDE_CC:
            return "Subdivide (Catmull-Clark)";
        case ProcessOp::MESH_SUBDIVIDE_LOOP:
            return "Subdivide (Loop)";
        case ProcessOp::MESH_SUBDIVIDE_SQRT3:
            return "Subdivide (Sqrt3)";
        case ProcessOp::MESH_PARAMETERIZE:
            return "Parameterize Surface Mesh";
        case ProcessOp::MESH_GEODESIC:
            return "Geodesic Distance";
        case ProcessOp::MESH_REPAIR_SOUP:
            return "Repair Polygon Soup";
        case ProcessOp::MESH_ORIENT_STITCH_SOUP:
            return "Orient and Stitch Polygon Soup";
        case ProcessOp::MESH_STITCH_REORIENT:
            return "Stitch with Reorientation";
        case ProcessOp::MESH_STITCH:
            return "Stitch without Reorientation";
        case ProcessOp::MESH_ORIENT_OUTWARD:
            return "Orient Outward";
        case ProcessOp::MESH_REVERSE_ORIENTATION:
            return "Reverse Orientation";
        case ProcessOp::MESH_REMOVE_ISOLATED:
            return "Remove Isolated Vertices";
        case ProcessOp::MESH_REMOVE_DUPLICATE_FACES:
            return "Remove Duplicate and Folding Faces";
        case ProcessOp::MESH_DETECT_SELF_INTERSECTIONS:
            return "Detect Self-Intersections";
        case ProcessOp::MESH_REMESH_SELF_INTERSECTIONS:
            return "Remesh Self-Intersections";
        case ProcessOp::MESH_CLIP:
            return "Clip by Clipping Plane";
        case ProcessOp::MESH_SPLIT:
            return "Split by Clipping Plane";
        case ProcessOp::MESH_SLICE:
            return "Slice by Clipping Plane";
        case ProcessOp::MESH_TETRAHEDRALIZE:
            return "Tetrahedralization";
        case ProcessOp::MESH_CREATE_FROM_TEXT:
            return "Create Mesh from Text";
        case ProcessOp::POLY_EXTRACT_BOUNDARY:
            return "Extract Boundary";
        case ProcessOp::EDIT_GAUSSIAN_NOISE:
            return "Add Gaussian Noise";
        case ProcessOp::PROP_HEIGHT_FIELD:
            return "Compute Height Field";
        case ProcessOp::PROP_CURVATURES:
            return "Compute Surface Mesh Curvatures";
        case ProcessOp::PROP_AMBIENT_OCCLUSION:
            return "Compute Ambient Occlusion";
        case ProcessOp::PROP_TOPOLOGY:
            return "Topology Statistics";
        default:
            return "";
    }
}

void MappleViewer::open_process(ProcessOp op) {
    if (process_job_ || show_snapshot_dialog_)
        return;
    Model *model = current_model();
    // Creating a mesh from text is the one command that needs no current model.
    if (!model && op != ProcessOp::MESH_CREATE_FROM_TEXT)
        return;

    auto *cloud = dynamic_cast<PointCloud *>(model);
    auto *mesh = dynamic_cast<SurfaceMesh *>(model);

    const bool point_cloud_op = op == ProcessOp::PC_ESTIMATE_NORMALS ||
                                op == ProcessOp::PC_REORIENT_NORMALS ||
                                op == ProcessOp::PC_NORMALIZE_NORMALS || op == ProcessOp::PC_SIMPLIFY ||
                                op == ProcessOp::PC_POISSON || op == ProcessOp::PC_RANSAC ||
                                op == ProcessOp::PC_DELAUNAY_2D || op == ProcessOp::PC_DELAUNAY_3D;
    if (point_cloud_op) {
        if (!cloud)
            return;
    } else if (op == ProcessOp::PROP_HEIGHT_FIELD) {
        // Any model type; run_process_algorithm reports unsupported ones.
    } else if (op == ProcessOp::PROP_CURVATURES || op == ProcessOp::PROP_AMBIENT_OCCLUSION) {
        if (!mesh)
            return;
    } else if (op == ProcessOp::PROP_TOPOLOGY) {
        if (!mesh && !dynamic_cast<Graph *>(model))
            return;
    } else if (op == ProcessOp::POLY_EXTRACT_BOUNDARY) {
        if (!dynamic_cast<PolyMesh *>(model))
            return;
    } else if (op == ProcessOp::EDIT_GAUSSIAN_NOISE) {
        if (!cloud && !mesh)
            return;
    } else if (op != ProcessOp::MESH_CREATE_FROM_TEXT && !mesh) {
        return;
    }

    // Targets depend on the current model; refresh them so reopening a window always
    // starts from a sensible value.
    if (op == ProcessOp::PC_SIMPLIFY && cloud) {
        process_params_.point_target = static_cast<int>(std::max(1u, cloud->n_vertices() / 2));
        process_params_.point_average_spacing = -1.0f;
    }
    if (op == ProcessOp::MESH_SIMPLIFY && mesh)
        process_params_.simplify_target = static_cast<int>(std::max(4u, mesh->n_vertices() / 2));
    if (op == ProcessOp::MESH_SAMPLE && mesh)
        process_params_.sample_points = static_cast<int>(std::max<std::size_t>(1000000, mesh->n_vertices() + 1));
    if (op == ProcessOp::MESH_CREATE_FROM_TEXT && process_params_.font_file.empty())
        process_params_.font_file =
                file_system::append_path(resource::directory(), "fonts/en_Earth-Normal.ttf");

    process_op_ = op;
}

void MappleViewer::run_process(ProcessOp op) {
    // A parameter window owns the command slot while it is open.
    if (process_op_ != ProcessOp::NONE)
        return;
    open_process(op);
    if (process_op_ == op)
        apply_process();
}

void MappleViewer::draw_process_dialog() {
    if (process_op_ == ProcessOp::NONE)
        return;
    // Creating a mesh from text works without a current model.
    Model *model = current_model();
    if (!model && process_op_ != ProcessOp::MESH_CREATE_FROM_TEXT) {
        process_op_ = ProcessOp::NONE;
        return;
    }

    // Dim the scene and panels; the window itself stays fully lit.
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::GetBackgroundDrawList()->AddRectFilled(
            viewport->Pos, ImVec2(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y),
            IM_COL32(0, 0, 0, 96));

    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_Appearing);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_AlwaysAutoResize;
    const bool visible = ImGui::Begin(process_title(process_op_), nullptr, flags);

    if (visible) {
        if (model) {
            ImGui::TextDisabled("%s", model->name().c_str());
            ImGui::Separator();
            if (auto *mesh = dynamic_cast<SurfaceMesh *>(model))
                ImGui::Text("%u vertices, %u faces", mesh->n_vertices(), mesh->n_faces());
            else if (auto *cloud = dynamic_cast<PointCloud *>(model))
                ImGui::Text("%u points", cloud->n_vertices());
            ImGui::Spacing();
        }

        ProcessParams &p = process_params_;
        switch (process_op_) {
            case ProcessOp::PC_ESTIMATE_NORMALS:
                ImGui::InputInt("Neighbors", &p.normals_k);
                p.normals_k = std::min(1000, std::max(6, p.normals_k));
                ImGui::Checkbox("Compute curvature", &p.compute_curvature);
                break;

            case ProcessOp::PC_REORIENT_NORMALS:
                ImGui::InputInt("Neighbors", &p.normals_k);
                p.normals_k = std::min(1000, std::max(6, p.normals_k));
                ImGui::TextDisabled("Orients the existing normals consistently; requires normals.");
                break;

            case ProcessOp::PC_SIMPLIFY:
                if (ImGui::RadioButton("Expected count", !p.point_simplify_by_distance))
                    p.point_simplify_by_distance = false;
                ImGui::SameLine();
                if (ImGui::RadioButton("Distance threshold", p.point_simplify_by_distance))
                    p.point_simplify_by_distance = true;
                if (!p.point_simplify_by_distance) {
                    ImGui::InputInt("Remaining points", &p.point_target);
                    ImGui::TextDisabled("Keeps a uniform subset of the current points.");
                } else {
                    ImGui::InputFloat("Threshold", &p.point_simplify_distance, 0.001f, 0.01f, "%.4f");
                    ImGui::Checkbox("Uniform (minimum spacing)", &p.point_simplify_uniform);
                    ImGui::TextDisabled(p.point_simplify_uniform ?
                                        "Keeps one point per neighborhood of the given radius." :
                                        "Keeps one representative per grid cell of the given size.");
                    if (p.point_average_spacing > 0.0f)
                        ImGui::InputFloat("Average spacing", &p.point_average_spacing, 0.0f, 0.0f, "%.4f",
                                          ImGuiInputTextFlags_ReadOnly);
                    else
                        ImGui::TextDisabled("Average spacing: unknown");
                    ImGui::SameLine();
                    if (ImGui::Button("Compute")) {
                        auto *cloud = dynamic_cast<PointCloud *>(model);
                        if (cloud && cloud->n_vertices() > 0) {
                            p.point_average_spacing = PointCloudSimplification::average_space(
                                    cloud, nullptr, 6, false, 10000);
                            LOG(INFO) << "average point spacing: " << p.point_average_spacing;
                        }
                    }
                    ImGui::TextDisabled("A threshold near the average spacing removes roughly half the points.");
                }
                break;

            case ProcessOp::PC_POISSON:
                ImGui::InputInt("Octree depth", &p.poisson_depth);
                p.poisson_depth = std::min(15, std::max(1, p.poisson_depth));
                ImGui::InputFloat("Samples per node", &p.poisson_samples, 1.0f, 5.0f, "%.1f");
                p.poisson_samples = clamp(p.poisson_samples, 1.0f, 20.0f);
                ImGui::Checkbox("Trim result", &p.poisson_trim);
                ImGui::BeginDisabled(!p.poisson_trim);
                ImGui::InputFloat("Trim density", &p.poisson_trim_value, 1.0f, 5.0f, "%.1f");
                ImGui::InputFloat("Island ratio", &p.poisson_island_ratio, 0.001f, 0.01f, "%.4f");
                ImGui::EndDisabled();
                ImGui::TextDisabled("Adds a new mesh; requires normals.");
                ImGui::TextDisabled("Runs in the background and can take a while.");
                break;

            case ProcessOp::PC_RANSAC: {
                ImGui::TextDisabled("Primitive types");
                ImGui::Checkbox("Plane", &p.ransac_plane);
                ImGui::SameLine();
                ImGui::Checkbox("Sphere", &p.ransac_sphere);
                ImGui::SameLine();
                ImGui::Checkbox("Cylinder", &p.ransac_cylinder);
                ImGui::Checkbox("Cone", &p.ransac_cone);
                ImGui::SameLine();
                ImGui::Checkbox("Torus", &p.ransac_torus);
                ImGui::InputInt("Min support", &p.ransac_min_support);
                ImGui::InputFloat("Distance threshold", &p.ransac_distance, 0.001f, 0.01f, "%.4f");
                ImGui::InputFloat("Bitmap resolution", &p.ransac_bitmap, 0.005f, 0.01f, "%.3f");
                ImGui::SliderFloat("Normal threshold", &p.ransac_normal, 0.0f, 1.0f, "%.2f");
                ImGui::InputFloat("Overlook probability", &p.ransac_overlook, 0.0005f, 0.001f, "%.4f");
                ImGui::Checkbox("Selected points only", &p.ransac_selected_only);
                ImGui::TextDisabled("Requires normals; colors points by primitive.");
                break;
            }

            case ProcessOp::EDIT_GAUSSIAN_NOISE: {
                ImGui::InputFloat("Sigma", &p.noise_sigma, 0.0001f, 0.001f, "%.5f");
                const float suggested = model->bounding_box().radius() * 0.01f;
                ImGui::TextDisabled("Suggested: %.5f (1%% of the bounding-sphere radius)", suggested);
                if (ImGui::Button("Use suggested sigma"))
                    p.noise_sigma = suggested;
                ImGui::TextDisabled("Adds Gaussian noise in x, y and z to the current model.");
                break;
            }

            case ProcessOp::MESH_CREATE_FROM_TEXT:
                ImGui::InputText("Text", p.text_buffer, sizeof(p.text_buffer));
                ImGui::InputInt("Font size", &p.text_font_size);
                ImGui::InputInt("Extrusion", &p.text_extrusion);
                ImGui::InputInt("Bezier steps", &p.text_bezier_steps);
                ImGui::Checkbox("Collision free", &p.text_collision_free);
                ImGui::TextDisabled("%s", file_system::simple_name(p.font_file).c_str());
                ImGui::SameLine();
                if (ImGui::Button("Font...")) {
                    const std::string file = dialog::open(
                            "Choose a font file", file_system::parent_directory(p.font_file),
                            {"True Type Font (*.ttf)", "All Files (*.*)"});
                    if (!file.empty())
                        p.font_file = file;
                }
                ImGui::TextDisabled("Adds a new mesh; a surface mesh named like the text is rebuilt.");
                break;

            case ProcessOp::MESH_SMOOTH:
                if (ImGui::RadioButton("Explicit", !p.smooth_implicit))
                    p.smooth_implicit = false;
                ImGui::SameLine();
                if (ImGui::RadioButton("Implicit", p.smooth_implicit))
                    p.smooth_implicit = true;
                if (!p.smooth_implicit)
                    ImGui::InputInt("Iterations", &p.smooth_iterations);
                ImGui::Checkbox("Uniform Laplacian", &p.smooth_uniform);
                break;

            case ProcessOp::MESH_SIMPLIFY:
                ImGui::InputInt("Remaining vertices", &p.simplify_target);
                ImGui::TextDisabled("Requires a triangle mesh.");
                break;

            case ProcessOp::MESH_REMESH:
                if (ImGui::RadioButton("Uniform", p.remesh_scheme == 0))
                    p.remesh_scheme = 0;
                ImGui::SameLine();
                if (ImGui::RadioButton("Adaptive", p.remesh_scheme == 1))
                    p.remesh_scheme = 1;
                if (p.remesh_scheme == 0)
                    ImGui::SliderFloat("Edge length x", &p.remesh_edge_factor, 0.1f, 5.0f, "%.2f",
                                       ImGuiSliderFlags_Logarithmic);
                ImGui::Checkbox("Preserve features", &p.remesh_use_features);
                ImGui::BeginDisabled(!p.remesh_use_features);
                ImGui::SliderInt("Feature angle", &p.remesh_dihedral, 1, 180, "%d deg");
                ImGui::EndDisabled();
                ImGui::TextDisabled(p.remesh_scheme == 0 ?
                                    "Uniform: edge length is the factor times the current mean edge length." :
                                    "Adaptive: edge lengths scale with the feature density.");
                break;

            case ProcessOp::MESH_FILL_HOLES:
                ImGui::InputInt("Max hole size", &p.hole_max_size);
                ImGui::TextDisabled("Boundary edges; larger holes are left open.");
                ImGui::TextDisabled("Holes around non-manifold vertices are skipped.");
                break;

            case ProcessOp::MESH_POLYGONIZE:
                ImGui::SliderFloat("Angle threshold", &p.polygonize_angle, 0.1f, 45.0f, "%.2f deg");
                ImGui::TextDisabled("Coplanar neighboring faces are merged into convex polygons.");
                ImGui::TextDisabled("The mesh is rebuilt; its properties are discarded.");
                break;

            case ProcessOp::MESH_FAIRING:
                ImGui::TextDisabled("Criterion");
                if (ImGui::RadioButton("Minimize area", p.fairing_criterion == 0))
                    p.fairing_criterion = 0;
                if (ImGui::RadioButton("Minimize curvature", p.fairing_criterion == 1))
                    p.fairing_criterion = 1;
                if (ImGui::RadioButton("Minimize curvature variation", p.fairing_criterion == 2))
                    p.fairing_criterion = 2;
                ImGui::TextDisabled("Fixes the boundary and smooths the interior.");
                break;

            case ProcessOp::MESH_SAMPLE:
                ImGui::InputInt("Points", &p.sample_points);
                ImGui::TextDisabled("Adds a new point cloud sampled over the surface.");
                ImGui::TextDisabled("Must exceed the current vertex count.");
                break;

            case ProcessOp::MESH_PARAMETERIZE:
                ImGui::TextDisabled("Method");
                if (ImGui::RadioButton("LSCM", p.param_method == 0))
                    p.param_method = 0;
                if (ImGui::RadioButton("Discrete harmonic", p.param_method == 1))
                    p.param_method = 1;
                ImGui::BeginDisabled(p.param_method != 1);
                ImGui::Checkbox("Uniform weights", &p.param_uniform_weights);
                ImGui::EndDisabled();
                ImGui::Checkbox("Preview with checkerboard", &p.param_preview);
                ImGui::TextDisabled("Requires a triangle mesh with a boundary.");
                ImGui::TextDisabled("Stores texture coordinates in v:texcoord.");
                break;

            case ProcessOp::PROP_CURVATURES:
                ImGui::InputInt("Post-smoothing iterations", &p.curvature_smoothing);
                p.curvature_smoothing = std::max(0, std::min(p.curvature_smoothing, 100));
                ImGui::Checkbox("Two-ring neighborhood", &p.curvature_two_ring);
                ImGui::TextDisabled("Adds v:curv-min, v:curv-max, v:curv-mean, v:curv-gauss");
                ImGui::TextDisabled("and v:curv-max_abs on the vertices.");
                ImGui::TextDisabled("Runs in the background.");
                break;

            case ProcessOp::PROP_AMBIENT_OCCLUSION:
                ImGui::SliderFloat("Radius ratio", &p.ao_radius_ratio, 0.01f, 1.0f, "%.3f",
                                   ImGuiSliderFlags_Logarithmic);
                ImGui::InputInt("Rays per vertex", &p.ao_samples);
                ImGui::InputFloat("Bias ratio", &p.ao_bias_ratio, 0.0005f, 0.001f, "%.4f");
                ImGui::TextDisabled("Bakes v:ao and writes the occlusion into the vertex colors v:ao_color.");
                ImGui::TextDisabled("Runs in the background on triangle meshes.");
                break;

            default:
                break;
        }

        ImGui::Spacing();
        ImGui::Separator();
        if (ImGui::Button("Apply", ImVec2(100, 0))) {
            apply_process();
            ImGui::End();
            return;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            process_op_ = ProcessOp::NONE;
    }

    ImGui::End();
}

bool MappleViewer::is_long_running(ProcessOp op) {
    switch (op) {
        case ProcessOp::PC_ESTIMATE_NORMALS:
        case ProcessOp::PC_REORIENT_NORMALS:
        case ProcessOp::PC_SIMPLIFY:
        case ProcessOp::PC_POISSON:
        case ProcessOp::MESH_SIMPLIFY:
        case ProcessOp::MESH_REMESH:
        case ProcessOp::MESH_SAMPLE:
        case ProcessOp::MESH_REPAIR_SOUP:
        case ProcessOp::MESH_ORIENT_STITCH_SOUP:
        case ProcessOp::MESH_STITCH_REORIENT:
        case ProcessOp::MESH_STITCH:
        case ProcessOp::MESH_REMOVE_DUPLICATE_FACES:
        case ProcessOp::MESH_DETECT_SELF_INTERSECTIONS:
        case ProcessOp::MESH_REMESH_SELF_INTERSECTIONS:
        case ProcessOp::MESH_TETRAHEDRALIZE:
            return true;
        case ProcessOp::PROP_CURVATURES:
        case ProcessOp::PROP_AMBIENT_OCCLUSION:
            return true;
        default:
            return false;
    }
}

void MappleViewer::apply_process() {
    Model *model = current_model();
    if (!model || process_op_ == ProcessOp::NONE || process_job_)
        return;

    if (is_long_running(process_op_)) {
        start_process_job();
        return;
    }

    const auto start = std::chrono::steady_clock::now();
    run_process_algorithm(model);
    if (process_op_ == ProcessOp::NONE) // unknown command; nothing to finalize
        return;
    finalize_process(model, start);
}

void MappleViewer::start_process_job() {
    process_job_.reset(new ProcessJob);
    process_job_->start = std::chrono::steady_clock::now();
    process_job_->target = current_model();
    process_job_->cancelable = process_op_ == ProcessOp::MESH_REMESH ||
                               process_op_ == ProcessOp::MESH_SAMPLE;
    process_job_->thread = std::thread([this] {
        // CGAL preconditions throw; letting that escape the thread would terminate the
        // process. Report it in the log and still let the main thread finalize.
        try {
            run_process_algorithm(process_job_->target);
        } catch (const std::exception &e) {
            LOG(ERROR) << process_title(process_op_) << " failed: " << e.what();
            process_job_->failed = true;
        } catch (...) {
            LOG(ERROR) << process_title(process_op_) << " failed";
            process_job_->failed = true;
        }
        process_job_->done.store(true, std::memory_order_release);
    });
    LOG(INFO) << process_title(process_op_) << " started in the background";
    update();
}

void MappleViewer::poll_process_job() {
    if (!process_job_ || !process_job_->done.load(std::memory_order_acquire))
        return;

    process_job_->thread.join();
    Model *target = process_job_->target;
    std::shared_ptr<Model> result = process_job_->result;
    const auto start = process_job_->start;
    const bool failed = process_job_->failed;
    process_job_.reset();

    if (result)
        add_model(result);
    if (failed)
        LOG(WARNING) << process_title(process_op_) << " stopped early; the model may be partially modified";
    finalize_process(target, start);
}

void MappleViewer::request_process_cancel() {
    if (!process_job_ || !process_job_->cancelable || process_job_->cancel_requested)
        return;
    process_job_->cancel_requested = true;
    cancel();
    LOG(INFO) << "cancellation requested";
}

void MappleViewer::draw_process_progress() {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::GetBackgroundDrawList()->AddRectFilled(
            viewport->Pos, ImVec2(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y),
            IM_COL32(0, 0, 0, 96));

    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_Appearing);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_AlwaysAutoResize;
    if (!ImGui::Begin(process_title(process_op_), nullptr, flags)) {
        ImGui::End();
        return;
    }

    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - process_job_->start;
    ImGui::Text("Running for %.1f s", elapsed.count());

    const int percent = process_job_->percent.load();
    if (percent >= 0) {
        ImGui::ProgressBar(static_cast<float>(percent) / 100.0f);
        ImGui::TextDisabled("%d%%", percent);
    } else {
        // No progress callback in this algorithm: show a sweeping bar instead of a
        // frozen, meaningless percentage.
        const float sweep = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.35f, 1.0f);
        ImGui::ProgressBar(sweep, ImVec2(-1, 0), "Working...");
    }

    ImGui::Spacing();
    if (process_job_->cancelable) {
        if (process_job_->cancel_requested)
            ImGui::TextDisabled("Cancellation requested...");
        else if (ImGui::Button("Cancel", ImVec2(100, 0)))
            request_process_cancel();
        if (!process_job_->cancel_requested) {
            ImGui::SameLine();
            ImGui::TextDisabled("Esc also cancels.");
        }
    } else
        ImGui::TextDisabled("This command cannot be interrupted.");
    ImGui::End();
}

void MappleViewer::run_process_algorithm(Model *model) {
    auto *cloud = dynamic_cast<PointCloud *>(model);
    auto *mesh = dynamic_cast<SurfaceMesh *>(model);
    ProcessParams &p = process_params_;

    switch (process_op_) {
        case ProcessOp::EDIT_GAUSSIAN_NOISE: {
            const float sigma = std::max(0.00001f, std::min(1.0f, p.noise_sigma));
            if (mesh) {
                GaussianNoise::apply(mesh, sigma);
                LOG(INFO) << "gaussian noise (sigma " << sigma << ") added to " << mesh->n_vertices()
                          << " mesh vertices";
            } else if (cloud) {
                GaussianNoise::apply(cloud, sigma);
                LOG(INFO) << "gaussian noise (sigma " << sigma << ") added to " << cloud->n_vertices()
                          << " points";
            }
            break;
        }

        case ProcessOp::PC_ESTIMATE_NORMALS:
            if (cloud) {
                const int k = std::min(1000, std::max(6, p.normals_k));
                if (PointCloudNormals::estimate(cloud, static_cast<unsigned int>(k), p.compute_curvature))
                    LOG(INFO) << "estimated normals for " << cloud->n_vertices() << " points (k = " << k << ")";
                else
                    LOG(WARNING) << "normal estimation failed";
            }
            break;

        case ProcessOp::PC_REORIENT_NORMALS:
            if (cloud) {
                if (!cloud->get_vertex_property<vec3>("v:normal")) {
                    LOG(WARNING) << "re-orienting normals requires normals "
                                    "(Process > Point Cloud > Estimate Normals)";
                    break;
                }
                const int k = std::min(1000, std::max(6, p.normals_k));
                if (PointCloudNormals::reorient(cloud, static_cast<unsigned int>(k)))
                    LOG(INFO) << "re-oriented normals of " << cloud->n_vertices() << " points (k = " << k << ")";
                else
                    LOG(WARNING) << "normal reorientation failed";
            }
            break;

        case ProcessOp::PC_NORMALIZE_NORMALS:
            if (cloud) {
                auto normals = cloud->get_vertex_property<vec3>("v:normal");
                if (!normals) {
                    LOG(WARNING) << "normalizing normals requires normals "
                                    "(Process > Point Cloud > Estimate Normals)";
                    break;
                }
                for (auto v : cloud->vertices())
                    normals[v].normalize();
                LOG(INFO) << "normals normalized for " << cloud->n_vertices() << " points";
            }
            break;

        case ProcessOp::PC_SIMPLIFY:
            if (cloud) {
                const auto before = cloud->n_vertices();
                std::vector<PointCloud::Vertex> removed;
                if (!p.point_simplify_by_distance) {
                    const int target = std::max(1, p.point_target);
                    removed = PointCloudSimplification::uniform_simplification(
                            cloud, static_cast<unsigned int>(target));
                } else {
                    const float threshold = std::max(0.0f, p.point_simplify_distance);
                    if (threshold <= 0.0f) {
                        LOG(WARNING) << "distance threshold must be positive";
                        break;
                    }
                    if (p.point_simplify_uniform)
                        removed = PointCloudSimplification::uniform_simplification(cloud, threshold);
                    else
                        removed = PointCloudSimplification::grid_simplification(cloud, threshold);
                }
                for (auto v : removed)
                    cloud->delete_vertex(v);
                cloud->collect_garbage();
                LOG(INFO) << "point cloud simplified: " << (before - cloud->n_vertices())
                          << " points removed, " << cloud->n_vertices() << " remain";
            }
            break;

        case ProcessOp::PC_POISSON:
            if (cloud) {
                if (!cloud->get_vertex_property<vec3>("v:normal")) {
                    LOG(WARNING) << "poisson reconstruction requires normals (Process > Point Cloud > Estimate Normals)";
                    break;
                }
                PoissonReconstruction recon;
                recon.set_depth(std::min(15, std::max(1, p.poisson_depth)));
                recon.set_samples_per_node(clamp(p.poisson_samples, 1.0f, 20.0f));
                std::shared_ptr<SurfaceMesh> result(recon.apply(cloud));
                if (!result) {
                    LOG(WARNING) << "poisson reconstruction failed";
                    break;
                }
                if (p.poisson_trim) {
                    auto density = result->get_vertex_property<float>("v:density");
                    float min_density = std::numeric_limits<float>::max();
                    float max_density = -std::numeric_limits<float>::max();
                    if (density) {
                        for (auto v : result->vertices()) {
                            min_density = std::min(min_density, density[v]);
                            max_density = std::max(max_density, density[v]);
                        }
                    }
                    if (!density)
                        LOG(WARNING) << "no density property on the reconstruction; trim skipped";
                    else if (p.poisson_trim_value <= min_density || p.poisson_trim_value >= max_density)
                        LOG(WARNING) << "trim value (" << p.poisson_trim_value
                                     << ") out of density range [" << min_density << ", " << max_density
                                     << "]; trim skipped";
                    else {
                        auto trimmed = PoissonReconstruction::trim(
                                result.get(), p.poisson_trim_value, p.poisson_island_ratio, false);
                        if (trimmed)
                            result = std::move(trimmed);
                    }
                }
                result->set_name(file_system::name_less_extension(cloud->name()) + "_poisson.ply");
                LOG(INFO) << "poisson reconstruction: " << result->n_vertices() << " vertices, "
                          << result->n_faces() << " faces";
                if (process_job_)
                    process_job_->result = result;
                else
                    add_model(result);
            }
            break;

        case ProcessOp::PC_RANSAC:
            if (cloud) {
                if (!cloud->get_vertex_property<vec3>("v:normal")) {
                    LOG(WARNING) << "primitive extraction requires normals (Process > Point Cloud > Estimate Normals)";
                    break;
                }
                PrimitivesRansac ransac;
                if (p.ransac_plane)
                    ransac.add_primitive_type(PrimitivesRansac::PLANE);
                if (p.ransac_sphere)
                    ransac.add_primitive_type(PrimitivesRansac::SPHERE);
                if (p.ransac_cylinder)
                    ransac.add_primitive_type(PrimitivesRansac::CYLINDER);
                if (p.ransac_cone)
                    ransac.add_primitive_type(PrimitivesRansac::CONE);
                if (p.ransac_torus)
                    ransac.add_primitive_type(PrimitivesRansac::TORUS);
                if (!p.ransac_plane && !p.ransac_sphere && !p.ransac_cylinder && !p.ransac_cone && !p.ransac_torus) {
                    LOG(WARNING) << "no primitive type selected";
                    break;
                }

                const unsigned int min_support = static_cast<unsigned int>(std::max(3, p.ransac_min_support));
                int num = 0;
                if (p.ransac_selected_only) {
                    auto selected = cloud->get_vertex_property<bool>("v:select");
                    std::vector<int> indices;
                    if (selected) {
                        for (auto v : cloud->vertices())
                            if (selected[v])
                                indices.push_back(v.idx());
                    }
                    if (indices.size() < 3) {
                        LOG(WARNING) << "select at least three points before extracting from them";
                        break;
                    }
                    num = ransac.detect(cloud, indices, min_support, p.ransac_distance,
                                        p.ransac_bitmap, p.ransac_normal, p.ransac_overlook);
                } else
                    num = ransac.detect(cloud, min_support, p.ransac_distance,
                                        p.ransac_bitmap, p.ransac_normal, p.ransac_overlook);
                LOG(INFO) << num << " primitive(s) extracted";

                if (num > 0) {
                    auto segments = cloud->vertex_property<int>("v:primitive_index");
                    auto coloring = cloud->vertex_property<vec3>("v:color-segments", vec3(0.0f));
                    Renderer::color_from_segmentation(cloud, segments, coloring);
                    if (auto *drawable = cloud->renderer() ?
                                         cloud->renderer()->get_points_drawable("vertices", false) : nullptr)
                        drawable->set_property_coloring(State::VERTEX, "v:color-segments");                }
            }
            break;

        case ProcessOp::PC_DELAUNAY_2D:
            if (cloud) {
                if (cloud->n_vertices() < 3) {
                    LOG(WARNING) << "delaunay 2D needs at least three points";
                    break;
                }
                const std::vector<vec3> &pts = cloud->points();
                std::vector<vec2> projected;
                projected.reserve(pts.size());
                for (const auto &p : pts)
                    projected.emplace_back(p.x, p.y);

                Delaunay2 delaunay;
                delaunay.set_vertices(projected);
                if (delaunay.nb_triangles() == 0) {
                    LOG(WARNING) << "delaunay 2D produced no triangles (degenerate XY projection)";
                    break;
                }

                auto result = std::make_shared<SurfaceMesh>();
                result->set_name(file_system::name_less_extension(cloud->name()) + "_delaunay_XY.ply");
                for (const auto &p : pts)
                    result->add_vertex(p);
                const int num_points = static_cast<int>(pts.size());
                std::size_t added = 0;
                for (unsigned int t = 0; t < delaunay.nb_triangles(); ++t) {
                    SurfaceMesh::Vertex tri[3];
                    bool valid = true;
                    for (int j = 0; j < 3; ++j) {
                        const int v = delaunay.tri_vertex(t, j);
                        if (v < 0 || v >= num_points) {
                            valid = false;
                            break;
                        }
                        tri[j] = SurfaceMesh::Vertex(v);
                    }
                    if (valid && result->add_triangle(tri[0], tri[1], tri[2]).is_valid())
                        ++added;
                }
                result->update_face_normals();
                result->update_vertex_normals();
                LOG(INFO) << "delaunay 2D (XY): " << added << " triangles from " << pts.size() << " points";
                add_model(result);
            }
            break;

        case ProcessOp::PC_DELAUNAY_3D:
            if (cloud) {
                if (cloud->n_vertices() < 4) {
                    LOG(WARNING) << "delaunay 3D needs at least four points";
                    break;
                }
                const std::vector<vec3> &pts = cloud->points();
                Delaunay3 delaunay;
                delaunay.set_vertices(pts);
                if (delaunay.nb_tets() == 0) {
                    LOG(WARNING) << "delaunay 3D produced no tetrahedra";
                    break;
                }

                auto result = std::make_shared<PolyMesh>();
                result->set_name(file_system::name_less_extension(cloud->name()) + "_delaunay.ply");
                for (const auto &p : pts)
                    result->add_vertex(p);
                const int num_points = static_cast<int>(pts.size());
                for (unsigned int t = 0; t < delaunay.nb_tets(); ++t) {
                    PolyMesh::Vertex tet[4];
                    bool valid = true;
                    for (int j = 0; j < 4; ++j) {
                        const int v = delaunay.tet_vertex(t, j);
                        if (v < 0 || v >= num_points) {
                            valid = false;
                            break;
                        }
                        tet[j] = PolyMesh::Vertex(v);
                    }
                    if (valid)
                        result->add_tetra(tet[0], tet[1], tet[2], tet[3]);
                }
                result->update_face_normals();
                result->update_vertex_normals();
                LOG(INFO) << "delaunay 3D: " << delaunay.nb_tets() << " tetrahedra from " << pts.size() << " points";
                add_model(result);
            }
            break;

        case ProcessOp::MESH_SMOOTH:
            if (mesh) {
                SurfaceMeshSmoothing smoother(mesh);
                if (p.smooth_implicit) {
                    // Cotan weights scale with the scene; only re-center and rescale
                    // when no boundary fixes the geometry (matching the Qt dialog).
                    const float radius = camera()->scene_radius();
                    const float dt = p.smooth_uniform ? 0.001f : 0.001f * radius * radius;
                    bool has_boundary = false;
                    for (auto v : mesh->vertices()) {
                        if (mesh->is_border(v)) {
                            has_boundary = true;
                            break;
                        }
                    }
                    smoother.implicit_smoothing(dt, p.smooth_uniform, !has_boundary);
                    LOG(INFO) << "implicit smoothing (timestep " << dt << ")";
                } else {
                    const int iterations = std::max(1, p.smooth_iterations);
                    smoother.explicit_smoothing(static_cast<unsigned int>(iterations), p.smooth_uniform);
                    LOG(INFO) << "explicit smoothing: " << iterations << " iterations";
                }
            }
            break;

        case ProcessOp::MESH_SIMPLIFY:
            if (mesh) {
                const auto before = mesh->n_vertices();
                const int target = std::max(4, p.simplify_target);
                SurfaceMeshSimplification ss(mesh);
                ss.initialize(10.0f, 0.0f, 0u, 180.0f, 0.0f);
                ss.simplify(static_cast<unsigned int>(target));
                LOG(INFO) << "mesh simplified: " << before << " -> " << mesh->n_vertices()
                          << " vertices, " << mesh->n_faces() << " faces";
            }
            break;

        case ProcessOp::MESH_REMESH:
            if (mesh) {
                if (p.remesh_use_features) {
                    SurfaceMeshFeatures features(mesh);
                    features.clear();
                    features.detect_angle(static_cast<float>(p.remesh_dihedral));
                    features.detect_boundary();
                }
                if (p.remesh_scheme == 1) {
                    const float diag = mesh->bounding_box().diagonal_length();
                    SurfaceMeshRemeshing(mesh).adaptive_remeshing(
                            0.001f * diag, 0.100f * diag, 0.001f * diag);
                    LOG(INFO) << "adaptively remeshed (" << mesh->n_vertices() << " vertices, "
                              << mesh->n_faces() << " faces)";
                } else {
                    float mean_edge = 0.0f;
                    for (auto e : mesh->edges())
                        mean_edge += distance(mesh->position(mesh->vertex(e, 0)), mesh->position(mesh->vertex(e, 1)));
                    if (mesh->n_edges())
                        mean_edge /= static_cast<float>(mesh->n_edges());
                    if (mean_edge <= 0.0f) {
                        LOG(WARNING) << "cannot remesh a mesh without edges";
                        break;
                    }
                    SurfaceMeshRemeshing(mesh).uniform_remeshing(mean_edge * p.remesh_edge_factor);
                    LOG(INFO) << "remeshed to edge length " << (mean_edge * p.remesh_edge_factor)
                              << " (" << mesh->n_vertices() << " vertices, " << mesh->n_faces() << " faces)";
                }
            }
            break;

        case ProcessOp::MESH_FILL_HOLES:
            if (mesh) {
                // Collect the boundary loops, skipping holes around non-manifold
                // vertices: closing those would create invalid connectivity.
                const int allowed = std::max(3, p.hole_max_size);
                int smallest = std::numeric_limits<int>::max();
                int largest = std::numeric_limits<int>::min();
                std::vector<std::pair<SurfaceMesh::Halfedge, int>> holes;
                auto visited = mesh->add_halfedge_property<bool>("Mapple::hole::visited", false);
                for (auto h : mesh->halfedges()) {
                    if (visited[h] || !mesh->is_border(h))
                        continue;
                    int size = 0;
                    SurfaceMesh::Halfedge hh = h;
                    do {
                        visited[hh] = true;
                        ++size;
                        if (!mesh->is_manifold(mesh->target(hh))) {
                            size += 123456;
                            break;
                        }
                        hh = mesh->next(hh);
                    } while (hh != h);
                    smallest = std::min(smallest, size);
                    largest = std::max(largest, size);
                    if (size <= allowed)
                        holes.emplace_back(h, size);
                }
                mesh->remove_halfedge_property(visited);

                int filled = 0;
                for (const auto &hole : holes) {
                    if (SurfaceMeshHoleFilling(mesh).fill_hole(hole.first))
                        ++filled;
                }
                if (holes.empty()) {
                    if (smallest == std::numeric_limits<int>::max())
                        LOG(WARNING) << "model is closed and has no holes to fill";
                    else
                        LOG(WARNING) << "no holes meet the requirement (smallest: " << smallest
                                     << ", largest: " << largest << ")";
                } else
                    LOG(INFO) << filled << " (out of " << holes.size() << ") hole(s) filled, "
                              << mesh->n_faces() << " faces";
            }
            break;

        case ProcessOp::MESH_POLYGONIZE:
            if (mesh) {
                const auto before = mesh->n_faces();
                SurfaceMeshPolygonization polygonizer;
                polygonizer.apply(mesh, p.polygonize_angle);
                LOG(INFO) << "polygonized " << before << " faces into " << mesh->n_faces()
                          << " faces (mesh properties were discarded)";
            }
            break;

        case ProcessOp::MESH_FAIRING:
            if (mesh) {
                SurfaceMeshFairing fair(mesh);
                if (p.fairing_criterion == 0) {
                    fair.minimize_area();
                    LOG(INFO) << "faired by minimizing surface area";
                } else if (p.fairing_criterion == 1) {
                    fair.minimize_curvature();
                    LOG(INFO) << "faired by minimizing surface curvature";
                } else {
                    fair.fair(3);
                    LOG(INFO) << "faired by minimizing curvature variation";
                }
            }
            break;

        case ProcessOp::MESH_SAMPLE:
            if (mesh) {
                const int target = std::max(static_cast<int>(mesh->n_vertices()) + 1, p.sample_points);
                std::shared_ptr<PointCloud> cloud(SurfaceMeshSampler::apply(mesh, target));
                if (!cloud) {
                    LOG(WARNING) << "surface sampling failed";
                    break;
                }
                cloud->set_name(file_system::name_less_extension(mesh->name()) + "_sampled.ply");
                LOG(INFO) << "sampled " << cloud->n_vertices() << " points from " << mesh->n_faces() << " faces";
                if (process_job_)
                    process_job_->result = cloud;
                else
                    add_model(cloud);
            }
            break;

        case ProcessOp::MESH_PARAMETERIZE:
            if (mesh) {
                if (!mesh->is_triangle_mesh()) {
                    LOG(WARNING) << "parameterization requires a triangle mesh (Process > Surface Mesh > Triangulate)";
                    break;
                }
                bool has_boundary = false;
                for (auto v : mesh->vertices()) {
                    if (mesh->is_border(v)) {
                        has_boundary = true;
                        break;
                    }
                }
                if (!has_boundary) {
                    LOG(WARNING) << "parameterization requires a boundary (a closed surface has none)";
                    break;
                }

                SurfaceMeshParameterization para(mesh);
                if (p.param_method == 0) {
                    LOG(INFO) << "parameterization (least squares conformal map)...";
                    para.lscm();
                } else {
                    LOG(INFO) << "parameterization (discrete harmonic, "
                              << (p.param_uniform_weights ? "uniform" : "cotan") << " weights)...";
                    para.harmonic(p.param_uniform_weights);
                }

                if (p.param_preview) {
                    for (auto *drawable : face_drawables(mesh))
                        drawable->set_texture_coloring(State::VERTEX, "v:texcoord");
                }
                LOG(INFO) << "texture coordinates stored in v:texcoord";
            }
            break;

        case ProcessOp::MESH_GEODESIC:
            if (mesh) {
                // Faces are the selection unit of a mesh, so their vertices seed the
                // distance field; this reuses the existing selection tools.
                auto selected = mesh->get_face_property<bool>("f:select");
                std::vector<SurfaceMesh::Vertex> seeds;
                std::set<SurfaceMesh::Vertex> unique;
                std::size_t selected_faces = 0;
                if (selected) {
                    for (auto f : mesh->faces()) {
                        if (!selected[f])
                            continue;
                        ++selected_faces;
                        for (auto v : mesh->vertices(f)) {
                            if (unique.insert(v).second)
                                seeds.push_back(v);
                        }
                    }
                }
                if (seeds.empty()) {
                    LOG(WARNING) << "select one or more faces to seed the geodesic distance";
                    break;
                }

                const auto components = SurfaceMeshComponent::extract(mesh);
                if (components.size() > 1)
                    LOG(WARNING) << "mesh has " << components.size()
                                 << " connected components; distances stop at component boundaries";

                SurfaceMeshGeodesic geodesic(mesh);
                geodesic.compute(seeds);
                // The selection view would hide the distance coloring, and the seeds
                // have served their purpose.
                clear_selection();
                for (auto *drawable : face_drawables(mesh))
                    drawable->set_coloring(State::SCALAR_FIELD, State::VERTEX, "v:geodesic:distance");
                LOG(INFO) << "geodesic distance from " << seeds.size() << " seed vertices ("
                          << selected_faces << " selected faces)";
            }
            break;

        case ProcessOp::MESH_REPAIR_SOUP:
#ifdef HAS_CGAL
            if (mesh) {
                const auto before_vertices = mesh->n_vertices();
                const auto before_faces = mesh->n_faces();
                Surfacer::repair_polygon_soup(mesh);
                LOG(INFO) << "polygon soup repaired: " << before_vertices << " -> " << mesh->n_vertices()
                          << " vertices, " << before_faces << " -> " << mesh->n_faces() << " faces";            }
#else
            LOG(WARNING) << process_title(process_op_) << " requires CGAL support "
                         << "(build Easy3D with -DEasy3D_ENABLE_CGAL=ON)";
#endif
            break;

        case ProcessOp::MESH_ORIENT_STITCH_SOUP:
#ifdef HAS_CGAL
            if (mesh) {
                const auto before_vertices = mesh->n_vertices();
                const auto before_faces = mesh->n_faces();
                if (Surfacer::orient_and_stitch_polygon_soup(mesh))
                    LOG(INFO) << "polygon soup oriented and stitched: " << before_vertices << " -> "
                              << mesh->n_vertices() << " vertices, " << before_faces << " -> "
                              << mesh->n_faces() << " faces";
                else
                    LOG(WARNING) << "orientation and stitching failed: the polygons do not form a "
                                    "valid polygon mesh";            }
#else
            if (mesh) {
                SurfaceMeshStitching(mesh).apply();
                LOG(WARNING) << "install CGAL to allow stitching connected components with "
                                "incompatible boundaries";
            }
#endif
            break;

        case ProcessOp::MESH_STITCH_REORIENT:
#ifdef HAS_CGAL
            if (mesh) {
                const int stitched = Surfacer::stitch_borders(mesh);
                Surfacer::merge_reversible_connected_components(mesh);
                LOG(INFO) << "borders stitched (" << stitched << " pairs) and reversible components merged";            }
#else
            if (mesh) {
                SurfaceMeshStitching(mesh).apply();
                LOG(WARNING) << "install CGAL to allow stitching connected components with "
                                "incompatible boundaries";
            }
#endif
            break;

        case ProcessOp::MESH_STITCH:
#ifdef HAS_CGAL
            if (mesh) {
                const int stitched = Surfacer::stitch_borders(mesh);
                LOG(INFO) << "borders stitched (" << stitched << " pairs)";            }
#else
            if (mesh) {
                SurfaceMeshStitching(mesh).apply();
                LOG(WARNING) << "install CGAL to allow stitching connected components with "
                                "incompatible boundaries";
            }
#endif
            break;

        case ProcessOp::MESH_ORIENT_OUTWARD:
#ifdef HAS_CGAL
            if (mesh) {
                if (!mesh->is_triangle_mesh() || !mesh->is_closed()) {
                    LOG(WARNING) << "orienting outward requires a closed triangle mesh";
                    break;
                }
                Surfacer::orient_closed_triangle_mesh(mesh);
                LOG(INFO) << "face orientations corrected to point outward";            }
#else
            LOG(WARNING) << process_title(process_op_) << " requires CGAL support "
                         << "(build Easy3D with -DEasy3D_ENABLE_CGAL=ON)";
#endif
            break;

        case ProcessOp::MESH_REVERSE_ORIENTATION:
            if (mesh) {
                mesh->reverse_orientation();
                LOG(INFO) << "face orientations reversed";
            }
            break;

        case ProcessOp::MESH_REMOVE_ISOLATED:
            if (mesh) {
                const auto before = mesh->n_vertices();
                for (auto v : mesh->vertices())
                    if (mesh->is_isolated(v))
                        mesh->delete_vertex(v);
                mesh->collect_garbage();
                LOG(INFO) << (before - mesh->n_vertices()) << " isolated vertices deleted, "
                          << mesh->n_vertices() << " remain";
            }
            break;

        case ProcessOp::MESH_REMOVE_DUPLICATE_FACES:
#ifdef HAS_CGAL
            if (mesh) {
                const auto before = mesh->n_faces();
                const unsigned int num_degenerate = Surfacer::remove_degenerate_faces(mesh, 1e-5f);
                const unsigned int num_overlapping = Surfacer::remove_overlapping_faces(mesh);
                LOG(INFO) << (num_degenerate + num_overlapping) << " faces removed (" << num_degenerate
                          << " degenerate, " << num_overlapping << " overlapping): " << before << " -> "
                          << mesh->n_faces() << " faces";
            }
#else
            LOG(WARNING) << process_title(process_op_) << " requires CGAL support "
                         << "(build Easy3D with -DEasy3D_ENABLE_CGAL=ON)";
#endif
            break;

        case ProcessOp::MESH_DETECT_SELF_INTERSECTIONS:
#ifdef HAS_CGAL
            if (mesh) {
                const auto pairs = Surfacer::detect_self_intersections(mesh);
                if (pairs.empty()) {
                    LOG(INFO) << "no intersecting faces detected";
                    break;
                }
                auto select = mesh->get_face_property<bool>("f:select");
                if (select)
                    select.vector().resize(mesh->n_faces(), false);
                else
                    select = mesh->face_property<bool>("f:select", false);
                for (const auto &pair : pairs) {
                    select[pair.first] = true;
                    select[pair.second] = true;
                }
                LOG(INFO) << pairs.size() << " pairs of faces intersect (marked in face property 'f:select')";
            }
#else
            LOG(WARNING) << process_title(process_op_) << " requires CGAL support "
                         << "(build Easy3D with -DEasy3D_ENABLE_CGAL=ON)";
#endif
            break;

        case ProcessOp::MESH_REMESH_SELF_INTERSECTIONS:
#ifdef HAS_CGAL
            if (mesh) {
                const auto before = mesh->n_faces();
                if (Surfacer::remesh_self_intersections(mesh, true))
                    LOG(INFO) << "self-intersections remeshed: " << before << " -> "
                              << mesh->n_faces() << " faces";
                else
                    LOG(INFO) << "no intersecting faces detected";
            }
#else
            LOG(WARNING) << process_title(process_op_) << " requires CGAL support "
                         << "(build Easy3D with -DEasy3D_ENABLE_CGAL=ON)";
#endif
            break;

        case ProcessOp::MESH_CLIP:
        case ProcessOp::MESH_SPLIT:
        case ProcessOp::MESH_SLICE:
#ifdef HAS_CGAL
            if (mesh) {
                if (!mesh->is_triangle_mesh()) {
                    LOG(WARNING) << process_title(process_op_) << " requires a triangle mesh "
                                 << "(Process > Surface Mesh > Triangulate)";
                    break;
                }
                auto *plane = ClippingPlane::instance();
                if (!plane->is_enabled()) {
                    LOG(WARNING) << "the clipping plane is not enabled "
                                 << "(Rendering panel > Clipping Plane)";
                    break;
                }
                const Plane3 cut = plane->plane0();

                if (process_op_ == ProcessOp::MESH_CLIP) {
                    const auto before = mesh->n_faces();
                    if (Surfacer::clip(mesh, cut, false))
                        LOG(INFO) << "clipped with the clipping plane: " << before << " -> "
                                  << mesh->n_faces() << " faces";
                    else
                        LOG(WARNING) << "nothing to clip: the plane does not cut the mesh";
                } else if (process_op_ == ProcessOp::MESH_SPLIT) {
                    const auto before = mesh->n_faces();
                    Surfacer::split(mesh, cut);
                    LOG(INFO) << "split with the clipping plane: " << before << " -> "
                              << mesh->n_faces() << " faces";
                } else {
                    const auto polylines = Surfacer::slice(mesh, cut);
                    if (polylines.empty()) {
                        LOG(WARNING) << "nothing to slice: the plane does not cut the mesh";
                        break;
                    }
                    auto graph = std::make_shared<Graph>();
                    graph->set_name(file_system::name_less_extension(mesh->name()) + "_slice");
                    std::size_t num_edges = 0;
                    for (const auto &polyline : polylines) {
                        if (polyline.size() < 2)
                            continue;
                        // Closed polylines repeat their first point at the end.
                        const bool closed = (polyline.front() - polyline.back()).length() < 1e-6f;
                        const std::size_t n = closed ? polyline.size() - 1 : polyline.size();
                        std::vector<Graph::Vertex> vertices;
                        vertices.reserve(n);
                        for (std::size_t i = 0; i < n; ++i)
                            vertices.push_back(graph->add_vertex(polyline[i]));
                        for (std::size_t i = 1; i < vertices.size(); ++i) {
                            graph->add_edge(vertices[i - 1], vertices[i]);
                            ++num_edges;
                        }
                        if (closed && vertices.size() > 2) {
                            graph->add_edge(vertices.back(), vertices.front());
                            ++num_edges;
                        }
                    }
                    add_model(graph);
                    graph->renderer()->get_points_drawable("vertices")->set_visible(false);
                    LOG(INFO) << "sliced with the clipping plane: " << polylines.size()
                              << " polylines, " << num_edges << " edges";
                }
            }
#else
            LOG(WARNING) << process_title(process_op_) << " requires CGAL support "
                         << "(build Easy3D with -DEasy3D_ENABLE_CGAL=ON)";
#endif
            break;

        case ProcessOp::MESH_COMPONENTS:
            if (mesh) {
                const auto components = SurfaceMeshComponent::extract(mesh);
                auto ids = mesh->face_property<int>("f:components", -1);
                int id = 0;
                for (const auto &comp : components) {
                    for (auto f : comp.faces())
                        ids[f] = id;
                    ++id;
                }
                auto coloring = mesh->face_property<vec3>("f:color_components", vec3(0.5f));
                Renderer::color_from_segmentation(mesh, ids, coloring);
                for (auto *drawable : face_drawables(mesh))
                    drawable->set_property_coloring(State::FACE, "f:color_components");
                LOG(INFO) << components.size() << " connected component(s)";
                if (!components.empty())
                    LOG(INFO) << "largest component has " << components.front().n_faces() << " faces";
            }
            break;

        case ProcessOp::MESH_PLANAR_PARTITION:
            if (mesh) {
                mesh->update_face_normals();
                auto ids = mesh->face_property<int>("f:planar_partition", -1);
                const int num = SurfaceMeshEnumerator::enumerate_planar_components(mesh, ids, 1.0f);
                auto coloring = mesh->face_property<vec3>("f:color_planar_partition", vec3(0.0f));
                Renderer::color_from_segmentation(mesh, ids, coloring);
                for (auto *drawable : face_drawables(mesh))
                    drawable->set_property_coloring(State::FACE, "f:color_planar_partition");
                LOG(INFO) << num << " planar patch(es) at a 1 degree normal threshold";
            }
            break;

        case ProcessOp::MESH_TRIANGULATE:
            if (mesh) {
                const auto before = mesh->n_faces();
                SurfaceMeshTriangulation triangulator(mesh);
                triangulator.triangulate(SurfaceMeshTriangulation::MIN_AREA);
                LOG(INFO) << "triangulated " << before << " faces into " << mesh->n_faces() << " triangles";
            }
            break;

        case ProcessOp::MESH_DUAL:
            if (mesh) {
                const auto before = mesh->n_faces();
                geom::dual(mesh);
                LOG(INFO) << "dual mesh: " << before << " -> " << mesh->n_faces()
                          << " faces (mesh properties were discarded)";
            }
            break;

        case ProcessOp::MESH_SUBDIVIDE_CC:
        case ProcessOp::MESH_SUBDIVIDE_LOOP:
        case ProcessOp::MESH_SUBDIVIDE_SQRT3:
            if (mesh) {
                const auto before = mesh->n_vertices();
                bool ok = false;
                if (process_op_ == ProcessOp::MESH_SUBDIVIDE_CC)
                    ok = SurfaceMeshSubdivision::catmull_clark(mesh);
                else if (process_op_ == ProcessOp::MESH_SUBDIVIDE_LOOP)
                    ok = SurfaceMeshSubdivision::loop(mesh);
                else
                    ok = SurfaceMeshSubdivision::sqrt3(mesh);
                if (ok)
                    LOG(INFO) << "subdivided: " << before << " -> " << mesh->n_vertices()
                              << " vertices, " << mesh->n_faces() << " faces";
                else
                    LOG(WARNING) << "subdivision failed";
            }
            break;

        case ProcessOp::MESH_TETRAHEDRALIZE:
            if (mesh) {
                SurfaceMeshTetrahedralization tetra;
                std::shared_ptr<PolyMesh> result(tetra.apply(mesh));
                if (!result || result->empty()) {
                    LOG(WARNING) << "tetrahedralization failed (it needs a closed triangle mesh)";
                    break;
                }
                result->set_name(file_system::name_less_extension(mesh->name()) +
                                 "_tetrahedralization.plm");
                LOG(INFO) << "tetrahedralization: " << result->n_vertices() << " vertices, "
                          << result->n_faces() << " faces";
                if (process_job_)
                    process_job_->result = result;
                else
                    add_model(result);
            }
            break;

        case ProcessOp::MESH_CREATE_FROM_TEXT: {
            const std::string text(p.text_buffer);
            if (text.empty()) {
                LOG(WARNING) << "the text is empty";
                break;
            }
            if (!file_system::is_file(p.font_file)) {
                LOG(WARNING) << "font file does not exist: " << p.font_file;
                break;
            }

            const int font_size = std::max(5, p.text_font_size);
            const int extrusion = std::max(1, p.text_extrusion);
            const int steps = std::max(1, std::min(10, p.text_bezier_steps));
            TextMesher mesher(p.font_file, static_cast<unsigned short>(steps));

            SurfaceMesh *target = dynamic_cast<SurfaceMesh *>(model);
            if (target && target->name() == text) {
                // Like the Qt command: rebuild a mesh that carries the same text.
                target->clear();
                if (!mesher.generate(target, text, 0, 0, font_size, extrusion, p.text_collision_free)) {
                    LOG(WARNING) << "failed to rebuild the text mesh";
                    break;
                }
                target->update_face_normals();
                target->update_vertex_normals();
                if (target->manipulator())
                    target->manipulator()->reset();                LOG(INFO) << "text mesh rebuilt: '" << text << "' (" << target->n_faces() << " faces)";
            } else {
                auto created = mesher.generate(text, 0, 0, font_size, extrusion, p.text_collision_free);
                if (!created) {
                    LOG(WARNING) << "failed to generate a mesh from the text";
                    break;
                }
                created->set_name(text);
                LOG(INFO) << "mesh created from text '" << text << "': " << created->n_vertices()
                          << " vertices, " << created->n_faces() << " faces";
                add_model(created);
            }
            break;
        }

        case ProcessOp::POLY_EXTRACT_BOUNDARY: {
            auto *poly = dynamic_cast<PolyMesh *>(model);
            if (poly) {
                std::vector<std::vector<PolyMesh::Vertex>> faces;
                poly->extract_boundary(faces);
                if (faces.empty()) {
                    LOG(ERROR) << "extract boundary failed: the polyhedral mesh has no boundary face";
                    break;
                }

                auto boundary = std::make_shared<SurfaceMesh>();
                boundary->set_name(file_system::name_less_extension(poly->name()) + "_boundary.ply");
                std::unordered_map<PolyMesh::Vertex, SurfaceMesh::Vertex, PolyMesh::Vertex::Hash> unique;
                SurfaceMeshBuilder builder(boundary.get());
                builder.begin_surface();
                for (const auto &face : faces) {
                    std::vector<SurfaceMesh::Vertex> vertices;
                    vertices.reserve(face.size());
                    for (auto pv : face) {
                        auto it = unique.find(pv);
                        if (it == unique.end()) {
                            auto sv = builder.add_vertex(poly->position(pv));
                            it = unique.insert(std::make_pair(pv, sv)).first;
                        }
                        vertices.push_back(it->second);
                    }
                    builder.add_face(vertices);
                }
                builder.end_surface();
                boundary->update_face_normals();
                boundary->update_vertex_normals();
                LOG(INFO) << "boundary extracted: " << faces.size() << " faces, "
                          << boundary->n_vertices() << " vertices";
                add_model(boundary);
            }
            break;
        }

        case ProcessOp::PROP_HEIGHT_FIELD: {
            // Graph derives from PointCloud, so it must be tested first.
            auto *graph = dynamic_cast<Graph *>(model);
            auto *poly = dynamic_cast<PolyMesh *>(model);
            if (mesh) {
                add_vertex_height_field(mesh);
                add_edge_height_field(mesh);
                add_face_height_field(mesh);
                add_edge_normals(mesh);
                LOG(INFO) << "height field added: v:/e:/f:height_x/y/z, plus f:normal and e:normal";
            } else if (graph) {
                add_vertex_height_field(graph);
                add_edge_height_field(graph);
                LOG(INFO) << "height field added: v:/e:height_x/y/z";
            } else if (cloud) {
                add_vertex_height_field(cloud);
                LOG(INFO) << "height field added: v:height_x/y/z";
            } else if (poly) {
                add_vertex_height_field(poly);
                add_edge_height_field(poly);
                add_face_height_field(poly);
                poly->update_face_normals();
                LOG(INFO) << "height field added: v:/e:/f:height_x/y/z, plus f:normal";
            } else
                LOG(WARNING) << "the height field requires a point cloud, surface mesh, polyhedral mesh or graph";
            break;
        }

        case ProcessOp::PROP_CURVATURES:
            if (mesh) {
                SurfaceMeshCurvature analyzer(mesh);
                analyzer.analyze_tensor(static_cast<unsigned int>(p.curvature_smoothing), p.curvature_two_ring);
                analyzer.compute_mean_curvature();
                analyzer.compute_gauss_curvature();
                analyzer.compute_max_abs_curvature();
                LOG(INFO) << "curvatures computed for " << mesh->n_vertices() << " vertices (post-smoothing "
                          << p.curvature_smoothing << " iterations, "
                          << (p.curvature_two_ring ? "two-ring" : "one-ring") << " neighborhood): v:curv-min, "
                          << "v:curv-max, v:curv-mean, v:curv-gauss, v:curv-max_abs";
            }
            break;

        case ProcessOp::PROP_AMBIENT_OCCLUSION:
            if (mesh) {
                if (!mesh->is_triangle_mesh()) {
                    LOG(WARNING) << process_title(process_op_) << " requires a triangle mesh "
                                    "(Process > Surface Mesh > Triangulate)";
                    break;
                }
                SurfaceMeshAmbientOcclusion::Parameters parameters;
                parameters.radius_ratio = std::max(0.001f, std::min(1.0f, p.ao_radius_ratio));
                parameters.sample_count = std::max(4, p.ao_samples);
                parameters.bias_ratio = std::max(0.0f, p.ao_bias_ratio);
                auto ao = SurfaceMeshAmbientOcclusion::bake(mesh, parameters);
                SurfaceMeshAmbientOcclusion::colorize(mesh, ao);
                LOG(INFO) << "ambient occlusion baked: v:ao and v:ao_color (radius " << parameters.radius_ratio
                          << " x bounding-sphere radius, " << parameters.sample_count << " rays/vertex)";
                // The AO bake writes its colors into v:ao_color; show them instead of leaving the
                // user to find the property in the Rendering panel.
                if (mesh->get_vertex_property<vec3>("v:ao_color")) // just in case SurfaceMeshAmbientOcclusion::colorize failed
                    apply_color_property(model, State::VERTEX, "v:ao_color");
            }
            break;

        case ProcessOp::PROP_TOPOLOGY: {
            auto *graph = dynamic_cast<Graph *>(model);
            if (mesh) {
                const auto &components = SurfaceMeshComponent::extract(mesh);
                std::size_t isolated = 0;
                for (auto v : mesh->vertices()) {
                    if (mesh->is_isolated(v))
                        ++isolated;
                }

                std::ostringstream stream;
                stream << "model has " << components.size() << " connected component(s)";
                if (isolated > 0)
                    stream << " and " << isolated << " isolated vertex/vertices";
                stream << '\n';

                constexpr std::size_t max_reported = 10;
                if (components.size() > max_reported)
                    stream << "    topology of the first " << max_reported << " components:\n";
                for (std::size_t i = 0; i < std::min(components.size(), max_reported); ++i) {
                    const SurfaceMeshComponent &comp = components[i];
                    SurfaceMeshTopology topo(&comp);
                    std::string type = "unknown";
                    if (topo.is_sphere())
                        type = "sphere";
                    else if (topo.is_disc())
                        type = "disc";
                    else if (topo.is_cylinder())
                        type = "cylinder";
                    else if (topo.is_torus())
                        type = "torus";
                    else if (topo.is_closed())
                        type = "unknown closed";

                    stream << "        " << i << ": " << type << ", F = " << comp.n_faces()
                           << ", V = " << comp.n_vertices() << ", E = " << comp.n_edges()
                           << ", B = " << topo.number_of_borders();
                    if (topo.number_of_borders() == 1)
                        stream << ", border size = " << topo.largest_border_size();
                    else if (topo.number_of_borders() > 1)
                        stream << ", largest border size = " << topo.largest_border_size();
                    stream << '\n';
                }
                LOG(INFO) << stream.str();
            } else if (graph) {
                std::map<unsigned int, int> degree_count;
                for (auto v : graph->vertices())
                    ++degree_count[graph->valence(v)];

                std::ostringstream stream;
                stream << "graph has " << graph->n_vertices() << " vertices and " << graph->n_edges() << " edges\n";
                for (const auto &entry : degree_count)
                    stream << "    number of degree " << entry.first << " vertices: " << entry.second << '\n';
                LOG(INFO) << stream.str();
            }
            break;
        }

        default:
            process_op_ = ProcessOp::NONE;
            return;
    }
}

void MappleViewer::finalize_process(Model *model, std::chrono::steady_clock::time_point start) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
    LOG(INFO) << process_title(process_op_) << " finished in " << elapsed.count() << " ms";

    // The geometry changed; keep the shading normals in sync before the buffers rebuild.
    if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        mesh->update_face_normals();
        mesh->update_vertex_normals();
    }
    if (model && model->renderer()) {
        // A command that rebuilds the mesh (e.g. polygonization) discards its model properties, and with them
        // the face property that records the OBJ material part of each face. Part 0 then draws the whole
        // mesh and the other part drawables draw nothing, so drop those empty drawables.
        const int removed = model->renderer()->remove_empty_triangles_drawables();
        if (removed > 0)
            LOG(INFO) << removed << " empty drawable(s) removed after the edit";
        model->renderer()->update();
    }
    invalidate_selection_count();
    clear_hover();
    refresh_selection_after_model_change(model);
    finish_selection_change(model);

    process_op_ = ProcessOp::NONE;
    update();
}
