#include "test_window.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "obj_fixture.h"
#include <tutorials/Tutorial_308_TexturedMesh/viewer.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/texture.h>
#include <easy3d/util/initializer.h>
#include <cmath>
#include <iostream>
#ifdef EASY3D_HAS_VULKAN
#else
#include <easy3d/renderer/backends/opengl/opengl.h>
#endif
using namespace easy3d;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
#ifdef EASY3D_HAS_VULKAN
void frame(TexturedViewer& viewer) {
    for (unsigned i=0;i<100;++i) {
        Viewer::poll_events(); if (viewer.draw_frame()) return;
        glfwWaitEventsTimeout(0.01);
    }
    throw std::runtime_error("textured viewer did not present");
}
#endif
int main(int argc,char**) {
    try {
        initialize(false,false,false);
#ifdef EASY3D_HAS_VULKAN // the only GLFW calls below are in this backend's blocks
        ensure_test_glfw();
#endif
#ifdef EASY3D_HAS_VULKAN
        const std::string dir="vulkan-obj-viewer-fixture";
#else
        const std::string dir="opengl-obj-viewer-fixture";
#endif
        const auto file=obj_fixture::create(dir);
#ifdef EASY3D_HAS_VULKAN
        TestWindow options; options.width=480; options.height=360;
        options.device.validation=options.device.sync_validation=argc>1;
        TexturedViewer viewer("Native material viewer test"); set_size(viewer, options);
        if (viewer.device().supported_sample_counts()&4) viewer.set_samples(4);
        const std::string output="vulkan-materials.png";
#else
        TexturedViewer viewer("OpenGL material viewer test");
        while (glGetError()!=GL_NO_ERROR) {}
        const std::string output="opengl-materials.png";
#endif
        viewer.camera()->set_type(Camera::ORTHOGRAPHIC);
        viewer.camera()->set_view_direction(vec3(0,0,-1)); viewer.camera()->set_up_vector(vec3(0,1,0));
        auto* model=viewer.add_model(file);
        require(model && viewer.models().size()==1,"textured viewer failed to load material mesh");
        for (const auto& d:model->renderer()->triangles_drawables()) {
            d->set_lighting(false);
            if (!d->texture()) continue;
            require(!static_cast<const Drawable &>(*d).buffer_data().vertices.empty(),
                    "material drawable did not expose portable CPU geometry");
            require(d->texture()->pixels() != nullptr,"material texture missing CPU pixels");
        }
#ifdef EASY3D_HAS_VULKAN
        frame(viewer);
#endif
        require(viewer.snapshot(output),"material viewer snapshot failed");
        std::vector<unsigned char> rgba; int w=0,h=0,channels=0;
        require(ImageIO::load(output,rgba,w,h,channels,4,false),"could not read material snapshot");
        auto probe=[&](const vec3& world,int r,int g,int b) {
            const auto p=viewer.camera()->projected_coordinates_of(world);
            const int x=int(p.x*w/viewer.camera()->screen_width()),y=int(p.y*h/viewer.camera()->screen_height());
            require(x>=0 && y>=0 && x<w && y<h,"material viewer probe outside snapshot");
            const auto i=(std::size_t(y)*w+x)*4;
            require(std::abs(int(rgba[i])-r)<3 && std::abs(int(rgba[i+1])-g)<3 && std::abs(int(rgba[i+2])-b)<3,
                    "material viewer snapshot has incorrect colors/UVs");
        };
        probe(vec3(-1.5f,.5f,0),0,0,255); probe(vec3(-2.5f,1.5f,0),255,0,0);
        probe(vec3(2,1,0),0,255,0); probe(vec3(-2,-2,0),255,255,0); probe(vec3(2,-2,0),255,0,255);
        model->renderer()->update();
#ifdef EASY3D_HAS_VULKAN
        frame(viewer);
#endif
        require(viewer.snapshot(output),"material refresh snapshot failed");
        std::vector<unsigned char> refreshed;
        require(ImageIO::load(output,refreshed,w,h,channels,4,false) && refreshed==rgba,"material refresh changed rendered groups");
#ifdef EASY3D_HAS_VULKAN
        auto drop=glfwSetDropCallback(easy3d::test_window(viewer),nullptr); glfwSetDropCallback(easy3d::test_window(viewer),drop);
        const auto replacement_file=dir+"/plain.obj";
        const char* replacement=replacement_file.c_str();
        drop(easy3d::test_window(viewer),1,&replacement); frame(viewer);
        const auto* reloaded=dynamic_cast<SurfaceMesh*>(viewer.current_model());
        require(viewer.models().size()==1 && reloaded && reloaded->n_faces()==1,"OBJ drop did not replace material scene");
        viewer.resize(360,280); frame(viewer);
        const auto p=viewer.camera()->projected_coordinates_of(vec3(.2f,.2f,0));
        bool found=false; viewer.point_under_pixel(int(double(p.x)*viewer.width()/viewer.camera()->screen_width()),int(double(p.y)*viewer.height()/viewer.camera()->screen_height()),found);
        require(found,"material reload lost world-point picking");
        require(viewer.device().validation_errors()==0,"native material viewer validation errors");
#else
        require(viewer.add_model(dir+"/plain.obj") && viewer.models().size()==1,"legacy OBJ reload failed");
#endif
        std::cout << "PASS: shared material viewer, backend resources, snapshot UV/colors, refresh and reload\n";
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
