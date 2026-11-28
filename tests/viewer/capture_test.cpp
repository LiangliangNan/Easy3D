// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <tutorials/Tutorial_405_VirtualScanner/viewer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/buffer.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/util/setting.h>
#ifndef EASY3D_HAS_VULKAN
#include <easy3d/renderer/opengl.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#endif
#include <algorithm>
#include <cmath>
using namespace easy3d;
using test::require;
namespace {
std::shared_ptr<SurfaceMesh> quad() {
    auto m=std::make_shared<SurfaceMesh>();
    m->add_quad(m->add_vertex(vec3(-1,-1,0)),m->add_vertex(vec3(1,-1,0)),m->add_vertex(vec3(1,1,0)),m->add_vertex(vec3(-1,1,0)));return m;
}
void material(const std::shared_ptr<SurfaceMesh>& m) {
    for(auto d:m->renderer()->lines_drawables())d->set_visible(false);
    for(auto d:m->renderer()->points_drawables())d->set_visible(false);
    auto* d=m->renderer()->get_triangles_drawable("faces");d->set_lighting(false);d->set_uniform_coloring(vec4(1,0,0,1));
}
template<class Host> void camera(Host& v) {v.camera()->set_view_direction(vec3(0,0,-1));v.camera()->set_up_vector(vec3(0,1,0));v.camera()->set_type(Camera::ORTHOGRAPHIC);v.fit_screen();}
struct Scanner:TutorialVirtualScanner {using TutorialVirtualScanner::key_press_event;};
}
int main(int argc,char**) {return test::run("shared capture and tutorial scanner",[&]{
#ifdef EASY3D_HAS_VULKAN
    DeviceOptions options;options.validation=options.sync_validation=argc>1;
#else
    DeviceOptions options;
#endif
    OffScreen host(151,113,options);auto mesh=quad();host.add_model(mesh);material(mesh);camera(host);
    const auto matrix=host.camera()->model_view_projection_matrix();
#ifndef EASY3D_HAS_VULKAN
    // Cold capture must tolerate pixel-transfer buffers, including lazy texture uploads.
    GLuint buffers[2];glGenBuffers(2,buffers);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,buffers[0]);glBufferData(GL_PIXEL_PACK_BUFFER,4096,nullptr,GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,buffers[1]);glBufferData(GL_PIXEL_UNPACK_BUFFER,4096,nullptr,GL_STREAM_DRAW);
    glPixelStorei(GL_PACK_ROW_LENGTH,19);glPixelStorei(GL_UNPACK_ROW_LENGTH,23);glDisable(GL_MULTISAMPLE);
#endif
    const auto one=host.capture(1),four=host.capture(4);
    require(one.width==151 && one.height==113 && one.rgba.size()==151*113*4,"capture dimensions or color storage differ");
    require(one.depth==four.depth,"color MSAA changed scene depth");
    const size_t center=56*151+75;
    require(one.ids[center].object==0 && one.rgba[4*center]>250 && one.rgba[4*center+1]<3,"capture lost model identity/color");
    for(size_t i=0;i<one.ids.size();++i)require(one.ids[i].object==four.ids[i].object,"MSAA changed capture object IDs");
#ifndef EASY3D_HAS_VULKAN
    GLint binding=0;glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&binding);require(GLuint(binding)==buffers[0],"capture lost pack buffer");
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&binding);require(GLuint(binding)==buffers[1],"capture lost unpack buffer");
    glGetIntegerv(GL_PACK_ROW_LENGTH,&binding);require(binding==19,"capture lost pack layout");
    glGetIntegerv(GL_UNPACK_ROW_LENGTH,&binding);require(binding==23,"capture lost unpack layout");
    require(!glIsEnabled(GL_MULTISAMPLE) && glGetError()==GL_NO_ERROR,"capture changed multisampling or generated GL errors");
    require(one.ids[center].primitive==UINT32_MAX,"GL capture invented primitive provenance");
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glDeleteBuffers(2,buffers);
    glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glEnable(GL_MULTISAMPLE);
#endif
    const auto hit=host.pick(75,56);require(hit.model==mesh && std::abs(hit.depth-one.depth[center])<1e-6f,"capture and picking disagree");
    auto overlay=graphics::shape::draw_quad_filled(Rect(0,151,0,113),vec4(0,1,0,.5f),151,113);host.set_overlays({overlay});
    const auto annotated=host.capture(4);require(annotated.depth==one.depth && annotated.ids[center].object==0,"annotation contaminated scene metadata");
    require(std::abs(int(annotated.rgba[4*center])-127)<=2 && std::abs(int(annotated.rgba[4*center+1])-128)<=2,"capture overlay compositing differs");
    const auto color_only=host.capture(4,graphics::FrameReadback::color);
    require(color_only.rgba==annotated.rgba && color_only.depth.empty() && color_only.ids.empty(),
            "color-only capture diverged from the full presented frame");
    host.set_overlays({graphics::shape::draw_depth_texture(Rect(0,151,0,113),151,113)});
    for (unsigned samples : {1u, 4u}) {
        const auto preview=host.capture(samples);
        const auto *rgba=&preview.rgba[4*center];
        require(std::abs(int(rgba[0])-int(one.depth[center]*255))<=2 && rgba[0]==rgba[1] && rgba[1]==rgba[2],
                "capture depth preview lost presented scene depth");
        require(preview.depth==one.depth && preview.ids[center].object==0,"depth preview contaminated scene metadata");
    }
    for(unsigned i=0;i<16;++i)require(host.camera()->model_view_projection_matrix()[i]==matrix[i],"capture mutated the camera");
    auto* nearer=mesh->renderer()->add_points_drawable("nearer query drawable");
    nearer->update_vertex_buffer({vec3(0,0,.3f)});nearer->set_point_size(31);
    nearer->set_impostor_type(PointsDrawable::PLAIN);nearer->set_lighting(false);
    nearer->set_uniform_coloring(vec4(0,1,0,1));
    const auto overlap_hit=host.pick(75,56);
    require(overlap_hit.model==mesh && overlap_hit.drawable.get()==nearer,
            "model-level query ID selected the wrong overlapping drawable");
    nearer->set_visible(false);
    auto point=std::make_shared<PointsDrawable>("capture sphere");host.add_drawable(point);
    point->update_vertex_buffer({vec3(0,0,.3f)});point->set_point_size(31);point->set_impostor_type(PointsDrawable::SPHERE);
    point->set_lighting(false);point->set_uniform_coloring(vec4(0,0,1,1));host.set_overlays({});
    const auto sphere=host.capture(4);const auto sphere_hit=host.pick(75,56);
    require(sphere.ids[center].object==1 && sphere_hit.drawable==point && sphere.depth[center]<one.depth[center] && std::abs(sphere.depth[center]-sphere_hit.depth)<1e-6f,"capture sphere depth or standalone ID differs from picking");
    host.clear_scene();const auto empty=host.capture(1);
    require(std::all_of(empty.ids.begin(),empty.ids.end(),[](const graphics::FrameImage::Id& p){return p.object==UINT32_MAX;}),"clear_scene retained captured objects");
    // A boolean property tints the marked primitives over the drawable's own color;
    // emptying the property clears the overlay and restores the capture exactly.
    setting::highlight_color=vec4(1,0,0,1);
    auto pair=std::make_shared<SurfaceMesh>();
    auto a=pair->add_vertex(vec3(-1,-.5f,0));auto b=pair->add_vertex(vec3(-.2f,-.5f,0));auto c=pair->add_vertex(vec3(-.6f,.5f,0));
    pair->add_triangle(a,b,c);
    auto d=pair->add_vertex(vec3(.2f,-.5f,0));auto e=pair->add_vertex(vec3(1,-.5f,0));auto f=pair->add_vertex(vec3(.6f,.5f,0));
    pair->add_triangle(d,e,f);
    host.add_model(pair);
    auto* faces=pair->renderer()->get_triangles_drawable("faces");
    faces->set_lighting(false);faces->set_uniform_coloring(vec4(0,0,1,1));camera(host);
    auto select=pair->face_property<bool>("f:select",false);
    const auto plain=host.capture(1);
    const auto left_uv=host.camera()->projected_coordinates_of(vec3(-.6f,-.1667f,0));
    const auto right_uv=host.camera()->projected_coordinates_of(vec3(.6f,-.1667f,0));
    const size_t left=size_t(left_uv.y)*plain.width+size_t(left_uv.x);
    const size_t right=size_t(right_uv.y)*plain.width+size_t(right_uv.x);
    select[SurfaceMesh::Face(1)]=true;
    faces->set_highlight_property(State::FACE,"f:select");
    buffer::update_highlight_mask(pair.get(),faces);
    const auto masked=host.capture(1);
    require(masked.rgba[4*left]==plain.rgba[4*left] && masked.rgba[4*left+1]==plain.rgba[4*left+1] &&
            masked.rgba[4*left+2]==plain.rgba[4*left+2],"highlight mask tinted an unmarked face");
    require(std::abs(int(masked.rgba[4*right])-204)<=2 && masked.rgba[4*right+1]<=2 &&
            std::abs(int(masked.rgba[4*right+2])-51)<=2,"highlight mask did not mix the color at strength 0.8");
    for(size_t i=0;i<plain.ids.size();++i)require(plain.ids[i].object==masked.ids[i].object,"highlight mask changed capture IDs");
    faces->set_selected(true);
    const auto composed=host.capture(1);
    require(std::abs(int(composed.rgba[4*right])-235)<=2 && std::abs(int(composed.rgba[4*right+2])-20)<=2,
            "highlight mask did not compose with the drawable selection");
    faces->set_selected(false);
    bool rejected=false;
    try { faces->update_highlight_mask({0.5f}); } catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"highlight mask accepted one strength for two primitives");
    rejected=false;
    try { faces->update_highlight_mask({0.5f,2.0f}); } catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"highlight mask accepted a strength outside [0, 1]");
    faces->set_highlight_property(State::FACE,"");
    buffer::update_highlight_mask(pair.get(),faces);
    require(host.capture(1).rgba==plain.rgba,"clearing the highlight property did not restore the appearance");
    select[SurfaceMesh::Face(1)]=true;
    auto ranges=pair->face_property<std::pair<int,int>>("f:triangle_range");
    ranges[SurfaceMesh::Face(1)]={999,1000};
    faces->set_highlight_property(State::FACE,"f:select");
    buffer::update_highlight_mask(pair.get(),faces);
    require(host.capture(1).rgba==plain.rgba,"out-of-range highlight mask tinted a primitive");
    // The same overlay applies to points through a vertex property.
    auto dots=std::make_shared<PointCloud>();
    dots->add_vertex(vec3(-.5f,0,.3f));dots->add_vertex(vec3(.5f,0,.3f));
    host.add_model(dots);
    auto* points=dots->renderer()->get_points_drawable("vertices");
    points->set_point_size(15);points->set_lighting(false);points->set_uniform_coloring(vec4(0,0,1,1));
    auto marked=dots->vertex_property<bool>("v:select",false);marked[PointCloud::Vertex(1)]=true;
    points->set_highlight_property(State::VERTEX,"v:select");
    buffer::update(dots.get(),points);
    const auto point_capture=host.capture(1);
    const auto point_uv=host.camera()->projected_coordinates_of(vec3(.5f,0,.3f));
    const size_t point_pixel=size_t(point_uv.y)*point_capture.width+size_t(point_uv.x);
    require(point_capture.rgba[4*point_pixel]>200 && point_capture.rgba[4*point_pixel+2]<100,
            "highlight mask did not tint a marked point");
    Scanner scanner;scanner.resize(101,79);scanner.set_usage("");scanner.key_press_event(Scanner::KEY_SPACE,0);require(scanner.models().empty(),"empty tutorial scan added points");
    auto source=quad();scanner.add_model(source);material(source);camera(scanner);scanner.camera()->set_pivot_point(vec3(.1f,.2f,.3f));
    const auto expected=scanner.capture(1);const auto acquisition=scanner.camera()->model_view_projection_matrix();const auto pivot=scanner.camera()->pivot_point();
    scanner.key_press_event(Scanner::KEY_SPACE,0);
    auto cloud=std::dynamic_pointer_cast<PointCloud>(scanner.models().back());
    size_t count=0;for(unsigned y=0;y<expected.height;++y)for(unsigned x=0;x<expected.width;++x) {
        const auto p=size_t(y)*expected.width+x;if(expected.ids[p].object==UINT32_MAX)continue;
        require(cloud && count<cloud->points().size() && distance(cloud->points()[count++],scanner.pixel_to_world(x,y,expected.depth[p]))<1e-4f,"tutorial scan lost framebuffer pixel centers");
    }
    require(count>100 && cloud->n_vertices()==count,"tutorial scan omitted/added scene samples");
    require(scanner.camera()->pivot_point()==pivot,"tutorial scan changed pivot");
    for(unsigned i=0;i<16;++i)require(scanner.camera()->model_view_projection_matrix()[i]==acquisition[i],"tutorial scan changed acquisition camera");
#ifdef EASY3D_HAS_VULKAN
    require(host.device().validation_errors()==0 && scanner.device().validation_errors()==0,"capture validation errors");
#endif
});}
