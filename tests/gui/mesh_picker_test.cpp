// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/gui/picker_surface_mesh.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/manipulated_frame.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/viewer/viewer.h>
#include <cmath>
#include <limits>
#include <type_traits>
#include <tests/viewer/test_window.h>   // ensure_test_glfw()
#ifndef EASY3D_HAS_VULKAN
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#endif
using namespace easy3d;
using test::require;
SurfaceMesh::Face face(SurfaceMesh& mesh,const std::vector<vec3>& points) {
    std::vector<SurfaceMesh::Vertex> vertices;for(const auto& p:points)vertices.push_back(mesh.add_vertex(p));
    auto result=mesh.add_face(vertices);require(result.is_valid(),"cannot create mesh fixture");return result;
}
void math_tests() {
    Camera camera;camera.set_screen_width_and_height(400,300);camera.set_view_direction(vec3(0,0,-1));camera.set_up_vector(vec3(0,1,0));
    camera.set_type(Camera::ORTHOGRAPHIC);camera.set_scene_bounding_box(vec3(-2),vec3(2));camera.show_entire_scene();
    static_assert(!std::is_copy_constructible<Picker>::value,"pickers own resources and must not be copied");
    SurfaceMeshPicker picker(&camera);
    bool invalid=false;try{Picker bad(nullptr);}catch(const std::invalid_argument&){invalid=true;}require(invalid,"null camera was accepted");

    SurfaceMesh mesh;
    const auto removed=face(mesh,{vec3(-1,-1,0),vec3(1,-1,0),vec3(0,1,0)});
    const auto rear=face(mesh,{vec3(-1,-1,-.5f),vec3(1,-1,-.5f),vec3(0,1,-.5f)});
    const auto front=face(mesh,{vec3(-1,-1,0),vec3(1,-1,0),vec3(0,1,0)});
    mesh.delete_face(removed);
    const auto center=picker.camera()->projected_coordinates_of(vec3(0));const int x=int(center.x),y=int(center.y);
    // Face picking needs a rendered face drawable; a detached mesh cannot be picked.
    require(!picker.pick_face(&mesh,x,y).is_valid() && !picker.picked_face().is_valid(),
            "mesh without a drawable was picked");
    require(picker.picked_point(&mesh,front,x,y)==vec3(0),"invalid pick exposed a surface point");
    require(!picker.pick_face(&mesh,-1,y).is_valid(),"outside query retained a stale face");
    require(!picker.pick_face(nullptr,x,y).is_valid(),"null mesh retained a stale face");

    // pick_faces_CPU stays geometric and needs no render context.
    Polygon2 region;region.push_back(vec2(0,0));region.push_back(vec2(399,0));region.push_back(vec2(399,299));region.push_back(vec2(0,299));
    const auto all=picker.pick_faces_CPU(&mesh,region);require(all==std::vector<SurfaceMesh::Face>({rear,front}),"through-region selection lost deleted source slots");
    require(picker.pick_faces_CPU(&mesh,Rect(399,0,299,0))==all,"rectangle and polygon region semantics differ");
    SurfaceMesh other;
    face(other,{vec3(8,8,0),vec3(9,8,0),vec3(8,9,0)});face(other,{vec3(-8,-8,0),vec3(-9,-8,0),vec3(-8,-9,0)});
    const auto other_face=face(other,{vec3(-1,-1,0),vec3(1,-1,0),vec3(0,1,0)});
    Polygon2 boundary;for(auto vertex:other.vertices(other_face)) boundary.push_back(vec2(picker.camera()->projected_coordinates_of(other.position(vertex))));
    require(picker.pick_faces_CPU(&other,boundary)==std::vector<SurfaceMesh::Face>({other_face}),"polygon boundary vertices were excluded");
    require(picker.pick_faces_CPU(&mesh,Polygon2()).empty(),"empty polygon selected faces");
    Polygon2 degenerate;degenerate.push_back(vec2(0));degenerate.push_back(vec2(1));degenerate.push_back(vec2(2));
    require(picker.pick_faces_CPU(&mesh,degenerate).empty(),"degenerate region selected faces");
    region[0].x=std::numeric_limits<float>::quiet_NaN();require(picker.pick_faces_CPU(&mesh,region).empty(),"nonfinite region selected faces");
    // Completely beyond the camera's far plane must not be selected in projection.
    SurfaceMesh far_plane;face(far_plane,{vec3(-1,-1,-10000),vec3(1,-1,-10000),vec3(0,1,-10000)});
    require(picker.pick_faces_CPU(&far_plane,Rect(0,399,0,299)).empty(),"region selection ignored the camera frustum");
    // Region selection honors clipping and the model transform.
    auto* clipping=ClippingPlane::instance();clipping->fit_scene(vec3(0,0,-.1f),1);clipping->set_enabled(true);clipping->set_cross_section(false);
    require(picker.pick_faces_CPU(&mesh,Rect(0,399,0,299))==std::vector<SurfaceMesh::Face>({rear}),"region selection ignored clipping");
    clipping->set_cross_section(true);clipping->set_cross_section_width(.01f);
    require(picker.pick_faces_CPU(&mesh,Rect(0,399,0,299)).empty(),"region selection ignored cross-section thickness");
    clipping->set_enabled(false);clipping->set_cross_section(false);
    mesh.set_manipulator(std::make_shared<Manipulator>(&mesh));mesh.manipulator()->frame()->translate(vec3(100,0,0));
    require(picker.pick_faces_CPU(&mesh,Rect(0,399,0,299)).empty(),"region selection ignored the model transform");
}
void rendered_tests() {
    Viewer viewer("Mesh picker",window_options(161,121,1,false,false));
    viewer.set_usage("");
    auto mesh=std::make_shared<SurfaceMesh>();
    const auto dead=face(*mesh,{vec3(-1,-1,.5f),vec3(1,-1,.5f),vec3(0,1,.5f)});
    const auto front=face(*mesh,{vec3(-1,-1,0),vec3(1,-1,0),vec3(0,1,0)});
    const auto rear=face(*mesh,{vec3(-1,-1,-.5f),vec3(1,-1,-.5f),vec3(0,1,-.5f)});
    mesh->delete_face(dead);
    auto warped=std::make_shared<SurfaceMesh>();
    const auto warped_face=face(*warped,{vec3(-1,-1,0),vec3(1,-1,0),vec3(1,1,.8f),vec3(-1,1,0)});
    auto concave=std::make_shared<SurfaceMesh>();
    const auto polygon=face(*concave,{vec3(-1,-1,0),vec3(1,-1,0),vec3(1,1,0),vec3(.2f,1,0),
                                       vec3(.2f,0,0),vec3(-.2f,0,0),vec3(-.2f,1,0),vec3(-1,1,0)});
    viewer.add_model(mesh);viewer.add_model(warped);viewer.add_model(concave);
    auto* camera=viewer.camera();
    camera->set_view_direction(vec3(0,0,-1));camera->set_up_vector(vec3(0,1,0));
    camera->set_type(Camera::PERSPECTIVE);viewer.fit_screen();camera->set_type(Camera::ORTHOGRAPHIC);
    require(viewer.run_frames(2)==0,"mesh picker viewer frame failed");

    SurfaceMeshPicker picker(camera);
    const auto pixel=picker.camera()->projected_coordinates_of(vec3(0));
    const int x=int(pixel.x),y=int(pixel.y);
    // The deleted front-most face keeps its source slot but must never be picked.
    require(picker.pick_face(mesh.get(),x,y)==front,"rasterized pick lost the nearest live face");
    require(picker.picked_face()==front,"picked face query lost its result");
    require(distance(picker.picked_point(mesh.get(),front,x,y),vec3(0))<.03f,
            "rasterized pick point differs from the visible surface");
    require(picker.picked_point(mesh.get(),rear,x,y)==vec3(0),"picked point ignored the picked face");
    require(picker.picked_point(mesh.get(),front,x+3,y)==vec3(0),"picked point ignored the picked pixel");

    // Visibility of the model and of its face drawable gates picking.
    mesh->renderer()->set_visible(false);
    require(!picker.pick_face(mesh.get(),x,y).is_valid(),"hidden model was picked");
    mesh->renderer()->set_visible(true);
    auto* drawable=mesh->renderer()->get_triangles_drawable("faces");
    require(drawable!=nullptr,"surface mesh lost its faces drawable");
    drawable->set_visible(false);
    require(!picker.pick_face(mesh.get(),x,y).is_valid(),"hidden face drawable was picked");
    drawable->set_visible(true);

    // Rasterized picking follows the drawn drawable.
    auto moved=mesh->points();
    for(auto vertex:mesh->vertices(front)) moved[vertex.idx()].z=5;
    drawable->update_vertex_buffer(moved);
    require(picker.pick_face(mesh.get(),x,y)==rear,"rasterized pick ignored the drawn drawable");
    require(picker.picked_point(mesh.get(),rear,x,y).z<-.4f,"rasterized pick point is not on the drawn face");
    drawable->update_vertex_buffer(mesh->points());
    require(picker.pick_face(mesh.get(),x,y)==front,"restored drawable was not pickable");

    // Visible-only regions keep what is on screen: the rear copy is occluded.
    const Rect screen(0,camera->screen_width()-1,0,camera->screen_height()-1);
    require(picker.pick_faces(mesh.get(),screen)==std::vector<SurfaceMesh::Face>({front}),
            "visible region kept occluded or deleted faces");
    // A region crossing the face boundary is selected even though no vertex is inside,
    // while the geometric through-selection needs every vertex.
    Polygon2 small;
    small.push_back(vec2(pixel.x-2,pixel.y-2));small.push_back(vec2(pixel.x+2,pixel.y-2));
    small.push_back(vec2(pixel.x+2,pixel.y+2));small.push_back(vec2(pixel.x-2,pixel.y+2));
    require(picker.pick_faces(mesh.get(),small)==std::vector<SurfaceMesh::Face>({front}),
            "visible region missed a face crossing the region boundary");
    require(picker.pick_faces_CPU(mesh.get(),small).empty(),
            "through-region selection accepted a region without face vertices");
    drawable->set_visible(false);
    require(picker.pick_faces(mesh.get(),small).empty(),"hidden face drawable was region-picked");
    drawable->set_visible(true);

    // Vertex/edge snapping remains geometric on the picked face.
    const auto first=*mesh->vertices(front).begin();
    const auto vertex_pixel=picker.camera()->projected_coordinates_of(mesh->position(first));
    require(picker.pick_vertex(mesh.get(),front,int(vertex_pixel.x)+1,int(vertex_pixel.y)-1)==first,
            "vertex snapping differs");
    auto halfedge=mesh->halfedge(front);
    const auto midpoint=(mesh->position(mesh->source(halfedge))+mesh->position(mesh->target(halfedge)))*.5f;
    const auto edge_pixel=picker.camera()->projected_coordinates_of(midpoint);
    require(picker.pick_edge(mesh.get(),front,int(edge_pixel.x),int(edge_pixel.y)).is_valid(),
            "edge sensitivity failed");

    // The transform of the picked model is applied by the raster pass.
    mesh->set_manipulator(std::make_shared<Manipulator>(mesh.get()));
    mesh->manipulator()->frame()->translate(vec3(.4f,.25f,.3f));
    const auto translated=picker.camera()->projected_coordinates_of(vec3(.4f,.25f,.3f));
    const int tx=int(translated.x),ty=int(translated.y);
    require(picker.pick_face(mesh.get(),tx,ty)==front,"model transform was ignored");
    require(std::abs(picker.picked_point(mesh.get(),front,tx,ty).z-.3f)<1e-4f,
            "picked point is not world space after manipulation");

    // Clipping removes the front surface; a cross-section removes the remainder.
    auto* clipping=ClippingPlane::instance();
    clipping->fit_scene(vec3(.4f,.25f,.2f),1);clipping->set_enabled(true);clipping->set_cross_section(false);
    require(picker.pick_face(mesh.get(),tx,ty)==rear,"clipping was ignored by rasterized picking");
    require(picker.pick_faces(mesh.get(),screen)==std::vector<SurfaceMesh::Face>({rear}),
            "visible region ignored clipping");
    clipping->set_cross_section(true);clipping->set_cross_section_width(.01f);
    require(!picker.pick_face(mesh.get(),tx,ty).is_valid(),"cross-section thickness was ignored");
    require(picker.pick_faces(mesh.get(),screen).empty(),"visible region ignored cross-section thickness");
    clipping->set_enabled(false);clipping->set_cross_section(false);

    // Perspective projection and rotation keep the raster path aligned with the camera.
    mesh->manipulator()->frame()->rotate(quat(vec3(0,1,0),.6f));
    camera->set_type(Camera::PERSPECTIVE);camera->show_entire_scene();
    const mat4 transform=mesh->manipulator()->matrix();
    const auto rotated=picker.camera()->projected_coordinates_of(transform*vec3(0));
    require(picker.pick_face(mesh.get(),int(rotated.x),int(rotated.y))==front,
            "perspective/rotated mesh was missed");
    const auto rotated_vertex=picker.camera()->projected_coordinates_of(transform*mesh->position(first));
    require(picker.pick_vertex(mesh.get(),front,int(rotated_vertex.x),int(rotated_vertex.y))==first,
            "vertex hit did not follow model rotation");
    mesh->manipulator()->frame()->set_orientation(quat());mesh->manipulator()->frame()->set_position(vec3(0));
    camera->set_type(Camera::ORTHOGRAPHIC);viewer.fit_screen();

    // Nonplanar and concave polygons use the same tessellation as rendering.
    const auto corner=picker.camera()->projected_coordinates_of(vec3(.9f,-.9f,0));
    require(picker.pick_face(warped.get(),int(corner.x),int(corner.y))==warped_face,
            "nonplanar polygon was missed");
    require(picker.picked_point(warped.get(),warped_face,int(corner.x),int(corner.y)).z<.12f,
            "picked point used a fitted plane instead of the tessellated surface");
    const auto inside=picker.camera()->projected_coordinates_of(vec3(.7f,.5f,0)),notch=picker.camera()->projected_coordinates_of(vec3(0,.5f,0));
    require(picker.pick_face(concave.get(),int(inside.x),int(inside.y))==polygon,
            "concave face interior was missed");
    require(!picker.pick_face(concave.get(),int(notch.x),int(notch.y)).is_valid(),
            "concave notch was incorrectly filled");
    require(!picker.picked_face().is_valid(),"failed pick retained a stale face");

    SurfaceMesh detached;
    const auto detached_face=face(detached,{vec3(-1,-1,0),vec3(1,-1,0),vec3(0,1,0)});
    require(!picker.pick_face(&detached,x,y).is_valid(),"detached mesh was picked");
    Polygon2 detached_polygon;
    for(auto vertex:detached.vertices(detached_face)) detached_polygon.push_back(vec2(picker.camera()->projected_coordinates_of(detached.position(vertex))));
    require(picker.pick_faces_CPU(&detached,detached_polygon)==std::vector<SurfaceMesh::Face>({detached_face}),
            "detached region selection failed");
    require(picker.pick_faces(&detached,detached_polygon).empty(),
            "detached mesh visible region selected faces");

    // A mesh may draw its faces with several triangles drawables (one per OBJ material part),
    // each numbering its own triangles from zero. A pick must resolve the primitive through
    // the drawable that produced the pixel, not through the first face drawable.
    viewer.clear_scene();
    auto parts=std::make_shared<SurfaceMesh>();
    const auto left=face(*parts,{vec3(-3,-1,0),vec3(-1,-1,0),vec3(-2,1,0)});
    const auto right=face(*parts,{vec3(1,-1,0),vec3(3,-1,0),vec3(2,1,0)});
    viewer.add_model(parts,false);
    auto* part_left=parts->renderer()->add_triangles_drawable("part_left");
    auto* part_right=parts->renderer()->add_triangles_drawable("part_right");
    // Provenance belongs to the drawable, so each triangle is one primitive of its own part.
    auto upload=[](TrianglesDrawable* drawable,const std::vector<vec3>& points,SurfaceMesh::Face source) {
        drawable->update_vertex_buffer(points);
        drawable->update_normal_buffer(std::vector<vec3>(points.size(),vec3(0,0,1)));
        drawable->update_element_buffer(std::vector<unsigned int>({0,1,2}));
        drawable->set_source_faces({source.idx()});
    };
    require(part_left && part_right,"cannot create a second face drawable");
    upload(part_left,{vec3(-3,-1,0),vec3(-1,-1,0),vec3(-2,1,0)},left);
    upload(part_right,{vec3(1,-1,0),vec3(3,-1,0),vec3(2,1,0)},right);
    viewer.fit_screen();
    require(viewer.run_frames(1)==0,"multi-drawable picker frame failed");
    const auto left_pixel=camera->projected_coordinates_of(vec3(-2,0,0));
    const auto right_pixel=camera->projected_coordinates_of(vec3(2,0,0));
    require(picker.pick_face(parts.get(),int(left_pixel.x),int(left_pixel.y))==left,
            "a click did not resolve the face through the drawable that drew it");
    require(picker.pick_face(parts.get(),int(right_pixel.x),int(right_pixel.y))==right,
            "a click on the second face drawable used the first drawable's provenance");
    const Rect both(0,camera->screen_width()-1,0,camera->screen_height()-1);
    require(picker.pick_faces(parts.get(),both)==std::vector<SurfaceMesh::Face>({left,right}),
            "visible region selection missed a face of the second face drawable");
    part_right->set_visible(false);
    require(!picker.pick_face(parts.get(),int(right_pixel.x),int(right_pixel.y)).is_valid(),
            "a hidden face drawable still won a click");
    require(picker.pick_faces(parts.get(),both)==std::vector<SurfaceMesh::Face>({left}),
            "visible region kept a face of a hidden drawable");
}
int main(int argc,char**) {return test::run("GUI mesh picking and geometric regions",[&]{
    if(argc>1){rendered_tests();return;}
    math_tests();
});}
