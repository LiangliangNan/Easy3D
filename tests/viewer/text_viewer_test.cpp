#include "test_window.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include <tutorials/Tutorial_309_TextRendering/viewer.h>
#include <easy3d/util/resource.h>
#include <easy3d/util/initializer.h>
#include <easy3d/fileio/image_io.h>
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include <iostream>

#include "easy3d/core/model.h"
#include "easy3d/renderer/drawable_triangles.h"
#include "easy3d/renderer/renderer.h"

using namespace easy3d;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void frame(TutorialTextRendering& viewer) {
    for (unsigned i=0;i<300;++i) {
        Viewer::poll_events();
        if (viewer.draw_frame()) return;
        glfwWaitEventsTimeout(0.01);
    }
    throw std::runtime_error("text viewer did not present");
}
void same_picking(const graphics::FrameImage& a,const graphics::FrameImage& b) {
    require(a.depth==b.depth && a.ids.size()==b.ids.size(),"text controls changed depth");
    for (std::size_t i=0;i<a.ids.size();++i)
        require(a.ids[i].object==b.ids[i].object && a.ids[i].primitive==b.ids[i].primitive,"text controls changed picking IDs");
}
int main(int argc,char**) {
    try {
        initialize(false,false,false);
        ensure_test_glfw();
        TestWindow options; options.width=800; options.height=600;
        options.device.validation=options.device.sync_validation=argc>1;
        TutorialTextRendering viewer("Native text viewer test"); set_size(viewer, options);
        block_navigation_input(viewer);
        auto model = viewer.add_model(resource::directory()+"/data/sphere.obj");
        require(model!=nullptr,"could not load tutorial sphere");
        model->renderer()->get_triangles_drawable("faces")->set_coloring_method(State::UNIFORM_COLOR);
        viewer.fit_screen();
        if (viewer.device().supported_sample_counts()&4) viewer.set_samples(4);
        // Drain initial show/HiDPI callbacks before taking a pixel-exact baseline.
        frame(viewer); frame(viewer);
        const auto baseline=viewer.capture();
        const auto camera_matrix=viewer.camera()->model_view_projection_matrix();
        // Drive the saved callback directly; unrelated desktop keys must not close or resize the fixture.
        auto key=glfwSetKeyCallback(easy3d::test_window(viewer),nullptr);
        auto press=[&](int code) { key(easy3d::test_window(viewer),code,0,GLFW_PRESS,0); frame(viewer); };
        for (const auto pair: {std::pair<int,int>{TutorialTextRendering::KEY_EQUAL,TutorialTextRendering::KEY_MINUS},
                              {TutorialTextRendering::KEY_PERIOD,TutorialTextRendering::KEY_COMMA},{TutorialTextRendering::KEY_UP,TutorialTextRendering::KEY_DOWN},
                              {TutorialTextRendering::KEY_L,TutorialTextRendering::KEY_C},{TutorialTextRendering::KEY_R,TutorialTextRendering::KEY_C},
                              {TutorialTextRendering::KEY_O,TutorialTextRendering::KEY_O},{TutorialTextRendering::KEY_SPACE,TutorialTextRendering::KEY_SPACE}}) {
            std::cout << "checking shortcut " << pair.first << " / " << pair.second << std::endl;
            press(pair.first);
            const auto edited=viewer.capture();
            require(edited.rgba!=baseline.rgba,"text shortcut did not affect rendered text");
            same_picking(baseline,edited);
            press(pair.second);
            const auto restored=viewer.capture();
            const auto current_matrix=viewer.camera()->model_view_projection_matrix();
            for (unsigned i=0;i<16;++i)
                require(std::abs(camera_matrix[i]-current_matrix[i])<1e-6f,"text shortcuts changed the camera");
            require(restored.width==baseline.width && restored.height==baseline.height,
                    "window resized during text shortcut comparison");
            unsigned differences=0,maximum=0;
            for (std::size_t i=0;i<baseline.rgba.size();++i) {
                unsigned d=unsigned(std::abs(int(restored.rgba[i])-int(baseline.rgba[i])));
                differences+=d>0; maximum=std::max(maximum,d);
            }
            if (differences) {
                std::cout << "restored differences " << differences << " max " << maximum << std::endl;
                ImageIO::save("vulkan-text-expected.png",baseline.rgba,baseline.width,baseline.height,4,false);
                ImageIO::save("vulkan-text-actual.png",restored.rgba,restored.width,restored.height,4,false);
            }
            require(restored.rgba==baseline.rgba,"text shortcut did not restore original text");
        }
        viewer.resize(760,550); frame(viewer);
        const auto resized=viewer.capture();
        require(resized.width!=baseline.width && resized.height!=baseline.height,"text viewer did not resize");
        require(viewer.snapshot("vulkan-text.png"),"could not save text tutorial snapshot");
        viewer.set_samples(1); frame(viewer);
        const auto single=viewer.capture(); same_picking(resized,single);
        bool found=false; viewer.point_under_pixel(viewer.width()/2,viewer.height()/2,found);
        require(found,"text overlays blocked sphere world-point picking");
        require(viewer.device().validation_errors()==0,"text viewer validation errors");
        std::cout << "PASS: native text controls, resize/HiDPI, MSAA, sphere world-point picking, snapshot\n";
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
