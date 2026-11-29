#include "test_window.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/viewer/viewer.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/initializer.h>
#include <easy3d/util/resource.h>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace easy3d;
void require(bool ok,const char* text) { if (!ok) throw std::runtime_error(text); }
struct HintViewer : Viewer {
    using Viewer::Viewer;
    void hide_logo() {show_easy3d_logo_=false;}
    using Viewer::mouse_press_event;
    using Viewer::mouse_drag_event;
    using Viewer::mouse_release_event;
};
void same_picking(const graphics::FrameImage& a,const graphics::FrameImage& b) {
    require(a.width==b.width && a.height==b.height,"hint changed framebuffer extent");
    for (size_t i=0;i<a.ids.size();++i)
        require(a.depth[i]==b.depth[i] && a.ids[i].object==b.ids[i].object &&
                a.ids[i].primitive==b.ids[i].primitive,"hint changed depth or picking IDs");
}
// Mouse hooks and pick() take logical window coordinates. Find the first logical pixel
// that picks the scene and report the framebuffer texel the GPU samples (where the
// viewer draws the pivot cross), so overlay pixel checks stay in framebuffer space.
bool first_pick(const Viewer& v,int fw,int fh,int& px,int& py,size_t& texel) {
    for (int ly=0; ly<v.height(); ++ly)
        for (int lx=0; lx<v.width(); ++lx) {
            if (!v.pick(lx,ly)) continue;
            px=lx;py=ly;
            const int sx=std::min(fw-1,int(std::floor(double(lx)*fw/v.width())));
            const int sy=std::min(fh-1,int(std::floor(double(ly)*fh/v.height())));
            texel=size_t(sy)*fw+sx;
            return true;
        }
    return false;
}
int main(int argc,char**) {
    try {
        initialize(false,false,false);
        ensure_test_glfw();
        WindowOptions options; options.width=233;options.height=197;options.visible=false;
        DeviceOptions device_options; device_options.validation=device_options.sync_validation=argc>1;
        HintViewer v("Interaction overlays", options, device_options);v.hide_logo();v.set_background_color(vec4(1));
        require(v.add_model(resource::directory()+"/data/bunny.ply"),"scene model missing");
        const int w=v.framebuffer_width(),h=v.framebuffer_height();
        std::vector<graphics::Vertex> vertices(3);
        vertices[0].position=vec3(0,0,0);vertices[1].position=vec3(float(w),0,0);vertices[2].position=vec3(0,float(h),0);
        graphics::DrawCommand application;
        application.geometry=std::make_shared<graphics::Geometry>(vertices);
        application.color=vec4(1,0,0,.25f);
        application.model_view_projection=graphics::screen_space_projection(w,h);
        v.set_overlays({application});
        auto focus=glfwSetWindowFocusCallback(easy3d::test_window(v),nullptr);glfwSetWindowFocusCallback(easy3d::test_window(v),focus);
        auto key=glfwSetKeyCallback(easy3d::test_window(v),nullptr);glfwSetKeyCallback(easy3d::test_window(v),key);
        for (unsigned samples:{1u,4u}) {
            if (!(v.device().supported_sample_counts()&samples)) continue;
            v.set_samples(samples);
            const auto baseline=v.capture();
            const auto camera=v.camera()->model_view_projection_matrix();
            // Mouse hooks take logical window coordinates; the viewer renders the region
            // hint in framebuffer space at logical*dpi, i.e. still w/4..3w/4 on screen.
            const int x0=v.width()/4,y0=v.height()/4,x1=3*v.width()/4,y1=3*v.height()/4;
            v.mouse_press_event(x0,y0,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
            v.mouse_drag_event(x1,y1,x1-x0,y1-y0,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
            const auto region=v.capture(); same_picking(baseline,region);
            require(region.rgba!=baseline.rgba,"region overlay missing");
            const size_t inside=4*(size_t(h/2)*w+w/2);
            for (unsigned c=0;c<3;++c) {
                const float expected=.8f*baseline.rgba[inside+c]+(c==2?51:0);
                require(std::abs(region.rgba[inside+c]-expected)<=2,"region fill did not blend blue at alpha 0.2");
            }
            bool solid_boundary = false;
            for (int dx = -1; dx <= 1; ++dx) {
                const int edge_x = w/4 + dx;
                if (edge_x < 0 || edge_x >= w)
                    continue;
                const size_t edge = 4 * (size_t(h / 2) * w + edge_x);
                solid_boundary = solid_boundary ||
                                 (region.rgba[edge] < 5 && region.rgba[edge + 1] < 5 &&
                                  region.rgba[edge + 2] > 250);
            }
            require(solid_boundary, "region boundary is not solid blue within one pixel of its edge");
            const auto after=v.camera()->model_view_projection_matrix();
            for (unsigned i=0;i<16;++i) require(camera[i]==after[i],"region preview moved camera");
            // Application overlay replacement must not erase the host's UI layer.
            v.set_overlays({}); require(v.capture().rgba!=region.rgba,"application overlay did not clear");
            v.set_overlays({application}); require(v.capture().rgba==region.rgba,"application update erased interaction hint");
#ifdef EASY3D_HAS_VULKAN
            require(ImageIO::save("vulkan-interaction-hints.png",region.rgba,w,h,4,false),"hint artifact save failed");
#else
            require(ImageIO::save("opengl-interaction-hints.png",region.rgba,w,h,4,false),"hint artifact save failed");
#endif
#ifdef __APPLE__
            const int control=Viewer::KEY_LEFT_SUPER;
#else
            const int control=Viewer::KEY_LEFT_CONTROL;
#endif
            key(easy3d::test_window(v),control,0,GLFW_RELEASE,0);
            require(v.capture().rgba==baseline.rgba,"modifier release left stale region preview");
            // Losing focus ends the gesture, including a later stale release.
            focus(easy3d::test_window(v),GLFW_FALSE);
            v.mouse_release_event(x1,y1,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
            require(v.capture().rgba==baseline.rgba,"stale release zoomed after focus cancellation");
            int px=0,py=0;size_t hit=0;
            require(first_pick(v,w,h,px,py,hit),"scene has no pivot hit");
            const auto picked=v.pick(px,py);
            v.mouse_press_event(px,py,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
            v.mouse_release_event(px,py,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
            const auto pivot=v.capture();same_picking(baseline,pivot);
            require(pivot.rgba!=baseline.rgba,"pivot cross missing");
            require(pivot.rgba[4*hit]<5 && pivot.rgba[4*hit+1]<5 && pivot.rgba[4*hit+2]<5,
                    "pivot cross did not match the original black marker");
            const auto hint_pick=v.pick(px,py);
            require(hint_pick.drawable==picked.drawable && hint_pick.position==picked.position,"cross obscured pivot picking");
            v.mouse_press_event(px,py,Viewer::BUTTON_RIGHT,Viewer::MODIF_SHIFT);
            v.mouse_release_event(px,py,Viewer::BUTTON_RIGHT,Viewer::MODIF_SHIFT);
            require(v.capture().rgba==baseline.rgba,"pivot reset left stale cross or erased application overlay");
            // Frame presentation and explicit capture must share the same layers.
            v.mouse_press_event(x0,y0,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
            v.mouse_drag_event(x1,y1,x1-x0,y1-y0,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
            Viewer::poll_events();require(v.draw_frame(),"hint presentation failed");
            same_picking(region,v.capture());
            focus(easy3d::test_window(v),GLFW_FALSE);
        }
        // Expiration also applies to explicit captures when no frames were drawn.
        const auto baseline=v.capture();
        int px=0,py=0;size_t hit=0;
        require(first_pick(v,w,h,px,py,hit),"scene has no pivot hit for expiry");
        v.mouse_press_event(px,py,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
        v.mouse_release_event(px,py,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
        require(v.capture().rgba!=baseline.rgba,"expiry test cross missing");
        std::this_thread::sleep_for(std::chrono::milliseconds(10020));
        require(v.capture().rgba==baseline.rgba,"pivot cross did not expire without frame callbacks");
        v.mouse_press_event(v.width()/4,v.height()/4,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
        v.mouse_drag_event(v.width()/2,v.height()/2,v.width()/4,v.height()/4,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
        v.resize(257,211);Viewer::poll_events();v.draw_frame();
        const auto resized=v.capture(); focus(easy3d::test_window(v),GLFW_FALSE);
        require(v.capture().rgba==resized.rgba,"resize did not cancel stale pixel-coordinate hint");
        v.clear_scene();
        const auto empty=v.capture();
        for (auto id:empty.ids) require(id.object==UINT32_MAX,"clear retained scene pick IDs");
        key(easy3d::test_window(v),Viewer::KEY_A,0,GLFW_PRESS,0); // persistent corner axes survive scene clearing
        const auto no_axes=v.capture();same_picking(empty,no_axes);
        for (auto c:no_axes.rgba) require(c==255,"clear retained interaction or application overlays");
        require(v.device().validation_errors()==0,"interaction overlay validation errors");
        std::cout << "PASS: pivot/region hints, alpha, MSAA, depth/IDs, layer isolation, expiry, resize and focus\n";
    } catch (const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
