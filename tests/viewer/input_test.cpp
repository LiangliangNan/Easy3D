#include "test_window.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/fileio/surface_mesh_io.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/util/initializer.h>
#include <easy3d/util/resource.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using namespace easy3d;
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
bool same_orientation(const quat& a,const quat& b) {
    float error=0;
    for (unsigned i=0;i<4;++i) error+=std::abs(a[i]-b[i]);
    return error<1e-6f;
}
struct InputViewer : Viewer {
    using Viewer::Viewer;
    using Viewer::mouse_press_event;
    using Viewer::mouse_drag_event;
    using Viewer::mouse_release_event;
    unsigned opened=0;
    mutable unsigned saved=0, snapshots=0;
    bool open() override { ++opened; return true; }
    bool save() const override { ++saved; return true; }
    bool snapshot() const override { ++snapshots; return true; }
};
struct ClipboardRestore {
    GLFWwindow* window;
    std::string value;
    explicit ClipboardRestore(GLFWwindow* w) : window(w) {
        const char* text=glfwGetClipboardString(w); if (text) value=text;
    }
    ~ClipboardRestore() { glfwSetClipboardString(window,value.c_str()); }
};
// Copying and pasting the camera go through glfwSetClipboardString/glfwGetClipboardString, so that
// roundtrip also depends on an OS service: a macOS runner whose GUI session cannot reach the
// pasteboard refuses the read with GLFW_FORMAT_UNAVAILABLE (65545, "Cocoa: Failed to retrieve
// string from pasteboard", CI run 13 on macos-15). Only that refusal, and a pasteboard that does
// not answer a sentinel at all, excuse a skip, because neither leaves a roundtrip to assert. Any
// other GLFW error, and a readable pasteboard whose text the app does not act on, are defects and
// fail the test instead. An error callback is a C function pointer, so the reason goes through
// these file-scope helpers.
static int g_clipboard_error_code = GLFW_NO_ERROR;
static std::string g_clipboard_error_text;
static void capture_clipboard_error(int code, const char* description) {
    g_clipboard_error_code = code;
    g_clipboard_error_text = description ? description : "?";
}
// Installs that capture for one clipboard interaction. The code is kept, not just its description,
// because the code is what decides whether the failure may be skipped.
struct ClipboardErrors {
    GLFWerrorfun previous;
    ClipboardErrors() : previous(glfwSetErrorCallback(capture_clipboard_error)) {
        g_clipboard_error_code = GLFW_NO_ERROR;
        g_clipboard_error_text.clear();
    }
    ~ClipboardErrors() { glfwSetErrorCallback(previous); }
    bool refused() const { return g_clipboard_error_code == GLFW_FORMAT_UNAVAILABLE; }
    std::string reason() const {
        if (g_clipboard_error_code == GLFW_NO_ERROR) return "no GLFW error";
        std::ostringstream out;
        out << "GLFW error " << g_clipboard_error_code << ": " << g_clipboard_error_text;
        return out.str();
    }
};
// A write is only trusted once the pasteboard reads the text back. A hosted macOS runner has
// answered a write with the text that was there before it, which left the sentinel below in place
// for the paste that came next, so a test whose pasteboard looked usable a moment earlier read
// valid text the app had never written and moved nothing (CI on macos-15). Retried once, because
// the same runner has served a second read. A refusal leaves the skip to the caller; any other
// GLFW error is a defect.
static bool write_pasteboard(GLFWwindow* window,const std::string& text) {
    for (int attempt=0;attempt<2;++attempt) {
        if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        glfwSetClipboardString(window,text.c_str());
        const ClipboardErrors errors;
        const char* read=glfwGetClipboardString(window);
        const bool read_back=read && text==read;
        if (!errors.refused() && g_clipboard_error_code != GLFW_NO_ERROR)
            throw std::runtime_error("the platform clipboard failed with " + errors.reason());
        if (read_back) return true;
    }
    return false;
}
// Echoing a sentinel first lets a runner without any clipboard skip up front, naming the platform
// rather than the camera. The echo only says the clipboard answers at all, so the caller still
// measures the library's own read leg below.
static bool clipboard_usable(GLFWwindow* window) {
    if (write_pasteboard(window,"__easy3d_clipboard_probe__")) return true;
    std::cout << "note: platform clipboard unavailable (the pasteboard did not echo the written"
                 " string), skipping the camera copy/paste roundtrip\n";
    return false;
}
// Viewer::copy_view() serializes the camera as three position and four orientation components, and
// paste_view() refuses anything else; a probe has to speak that exact format to be a test of the
// clipboard rather than of the parser.
static std::string camera_text(const vec3& position,const quat& orientation) {
    std::ostringstream out;
    out << std::setprecision(9) << position.x << ' ' << position.y << ' ' << position.z;
    for (unsigned i=0;i<4;++i) out << ' ' << orientation[i];
    return out.str();
}
// The pasteboard buffer belongs to GLFW and is replaced by the next get or set call, so a caller
// that presses a key before using the text must keep its own copy.
static std::string clipboard_text(GLFWwindow* window) {
    const char* text=glfwGetClipboardString(window);
    return text?std::string(text):std::string();
}
// Parses the position prefix of the format copy_view() writes, so the write leg can tell whether
// the app's copy replaced the pasteboard instead of treating any readable text as its own.
static bool clipboard_position(const std::string& text,vec3& position) {
    std::istringstream in(text);
    for (unsigned i=0;i<3;++i)
        if (!(in >> position[i]) || !std::isfinite(position[i])) return false;
    return true;
}
// paste_view() animates over 0.5 s, so arrival is driven until it happens rather than assumed to
// have happened by the time the shortcut returns.
static bool paste_arrives(Viewer& viewer,const vec3& target) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while ((viewer.camera()->position()-target).norm()>=1e-5f && std::chrono::steady_clock::now()<deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        viewer.draw_frame();
    }
    return (viewer.camera()->position()-target).norm()<1e-5f;
}
// Presses Ctrl+V and waits for the camera to arrive. A pasteboard read the platform refuses leaves
// no roundtrip to assert and is skipped; a readable pasteboard the app does not act on, or any other
// GLFW error raised meanwhile, fails the test and reports the text the pasteboard held. A hosted
// macOS runner has failed the roundtrip once with the pasteboard still holding the written text and
// no GLFW error visible here (CI on macos-15), so a paste that does not arrive is retried while the
// pasteboard still holds the text: a transient platform refusal is retried away, while a shortcut
// the app never acts on fails every attempt. The text is checked again, because a view the
// pasteboard has since dropped says the app had nothing of ours to paste.
template <typename Press>
static bool paste_from_pasteboard(GLFWwindow* window,Press press,Viewer& viewer,const vec3& target,const std::string& held) {
    std::string reason="no GLFW error";
    for (int attempt=0;attempt<3;++attempt) {
        if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const ClipboardErrors errors;
        press();
        if (paste_arrives(viewer,target)) return true;
        reason=errors.reason();
        if (errors.refused()) {
            std::cout << "note: the platform refused the pasteboard read (" << reason
                      << "), skipping the camera copy/paste roundtrip\n";
            return false;
        }
        if (g_clipboard_error_code != GLFW_NO_ERROR)
            throw std::runtime_error("the platform clipboard failed with " + reason);
        const ClipboardErrors reread;
        const char* now=glfwGetClipboardString(window);
        const std::string current=now?std::string(now):std::string();
        if (!reread.refused() && g_clipboard_error_code != GLFW_NO_ERROR)
            throw std::runtime_error("the platform clipboard failed with " + reread.reason());
        if (current!=held) {
            std::cout << "note: the pasteboard did not hold the view that was written to it any more ("
                      << (current.empty()?std::string("it could not be re-read"):"it reads \"" + current + "\"")
                      << "), skipping the camera copy/paste roundtrip\n";
            return false;
        }
    }
    std::ostringstream out;
    out << "Ctrl+V did not move the camera to the view the pasteboard held (\"" << held
        << "\", " << reason << ")";
    throw std::runtime_error(out.str());
}
int main(int argc,char**) {
    try {
        initialize(false,false,false);
#ifdef EASY3D_HAS_VULKAN
        TestWindow options; options.visible=false; options.width=241; options.height=181;
        options.device.validation=options.device.sync_validation=argc>1;
        InputViewer v("Input parity", options.window(), options.device);
#else
        (void)argc;
        InputViewer v("Input parity", window_options(241, 181, 1));
        v.hide();
#endif
        ensure_test_glfw();
        auto key=glfwSetKeyCallback(easy3d::test_window(v),nullptr); glfwSetKeyCallback(easy3d::test_window(v),key);
        auto press=[&](int k,int mods=0){key(easy3d::test_window(v),k,0,GLFW_PRESS,mods);};
        auto release=[&](int k){key(easy3d::test_window(v),k,0,GLFW_RELEASE,0);};
        // Two distinct in-memory meshes: the file overload deduplicates by name on OpenGL,
        // while add_model(shared_ptr) deduplicates by pointer identity on both backends.
        const std::string bunny=resource::directory()+"/data/bunny.ply";
        auto mesh_a=SurfaceMeshIO::load(bunny);
        auto mesh_b=SurfaceMeshIO::load(bunny);
        auto* first=v.add_model(mesh_a);
        auto* second=v.add_model(mesh_b);
        require(first && second && first!=second && v.current_model()==second,"model setup failed");
        press(InputViewer::KEY_COMMA); require(v.current_model()==first,"previous-model shortcut failed");
        press(InputViewer::KEY_PERIOD); require(v.current_model()==second,"next-model shortcut failed");
        press(InputViewer::KEY_PERIOD); require(v.current_model()==first,"model cycling did not wrap");
        v.fit_screen();
        v.set_usage("", "");
        const auto without_hint=v.capture();
        v.set_usage("", "HUD text rendering check");
        require(v.capture().rgba!=without_hint.rgba,"Viewer hint text was not rendered");
        v.set_usage("", "");
        const auto image=v.capture();
        press(InputViewer::KEY_A);
        require(v.capture().rgba!=image.rgba,"A did not hide the corner axes");
        press(InputViewer::KEY_A);
        require(v.capture().rgba==image.rgba,"A did not restore the corner axes");
        // Choose a covered pixel nearest the image center: an interior surface point survives
        // the logical->framebuffer quantization that legacy hooks apply on HiDPI displays.
        size_t hit=0; double best=-1;
        const double cx=image.width*0.5, cy=image.height*0.5;
        for (size_t i=0;i<image.ids.size();++i) {
            if (image.ids[i].object==UINT32_MAX) continue;
            const double dx=double(i%image.width)-cx, dy=double(i/image.width)-cy, d=dx*dx+dy*dy;
            if (best<0 || d<best) { best=d; hit=i; }
        }
        require(best>=0,"pivot test scene is empty");
        const int px=int(hit%image.width),py=int(hit/image.width);
        // pick() and the legacy mouse hooks both use logical window coordinates on
        // both backends. Map the framebuffer hit pixel to its logical cursor once.
        const int mx=int(double(px)*v.width()/v.framebuffer_width());
        const int my=int(double(py)*v.height()/v.framebuffer_height());
        const auto surface=v.pick(mx,my); const bool found=bool(surface); const auto picked=surface.position;
        require(found,"pivot depth pick failed");
        const vec3 hook_target=picked;
        v.mouse_press_event(mx,my,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
        require((v.camera()->pivot_point()-hook_target).norm()<1e-6f,"Shift-click selected wrong surface pivot");
        v.mouse_release_event(mx,my,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
        const auto before_focus=v.camera()->position(); press(InputViewer::KEY_Z);
        v.mouse_press_event(mx,my,Viewer::BUTTON_LEFT,0);
        const auto expected_focus=0.1f*before_focus+0.9f*hook_target;
        const auto animation_deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        bool approached=false;
        while ((v.camera()->position()-expected_focus).norm()>=1e-5f &&
               std::chrono::steady_clock::now()<animation_deadline) {
            approached=approached ||
                       (v.camera()->position()-hook_target).norm()<(before_focus-hook_target).norm();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            v.draw_frame();
        }
        require(approached,"Z-click did not approach picked surface");
        require((v.camera()->position()-expected_focus).norm()<1e-5f,"Z-click camera animation did not reach its target");
        v.mouse_release_event(mx,my,Viewer::BUTTON_LEFT,0); release(InputViewer::KEY_Z); v.fit_screen();
        auto* renderer=first->renderer();
        auto* faces=renderer->get_triangles_drawable("faces");
        auto* vertices=renderer->get_points_drawable("vertices");
        auto* edges=renderer->get_lines_drawable("edges");
        const bool smooth=faces->smooth_shading(); press(InputViewer::KEY_M); require(faces->smooth_shading()!=smooth,"shading toggle failed");
        press(InputViewer::KEY_M,Viewer::MODIF_SHIFT); require(faces->smooth_shading()!=smooth,"modified M triggered plain shortcut");
        bool visible=vertices->is_visible(); press(InputViewer::KEY_V); require(vertices->is_visible()!=visible,"vertex visibility failed");
        visible=edges->is_visible(); press(InputViewer::KEY_E); require(edges->is_visible()!=visible,"edge visibility failed");
        const float size=vertices->point_size(),width=edges->line_width();
        press(InputViewer::KEY_EQUAL); press(InputViewer::KEY_RIGHT_BRACKET);
        require(vertices->point_size()==size+1 && edges->line_width()==width+1,"size shortcuts failed");
        for (unsigned i=0;i<10;++i) {press(InputViewer::KEY_MINUS);press(InputViewer::KEY_LEFT_BRACKET);}
        require(vertices->point_size()==1 && edges->line_width()==1,"size shortcuts went below one");
        const auto type=v.camera()->type(); press(InputViewer::KEY_P,Viewer::MODIF_SHIFT);
        require(v.camera()->type()==type,"modified P changed projection");
        press(InputViewer::KEY_P); require(v.camera()->type()!=type,"projection shortcut failed"); press(InputViewer::KEY_P);
        const auto orientation=v.camera()->orientation(); press(InputViewer::KEY_LEFT);
        require(!same_orientation(v.camera()->orientation(),orientation),"arrow turn failed");
        auto pos=v.camera()->position(); press(InputViewer::KEY_UP);
        require(v.camera()->position()!=pos,"arrow movement failed");
        pos=v.camera()->position(); press(InputViewer::KEY_RIGHT,Viewer::MODIF_CTRL);
        require(v.camera()->position()!=pos,"modified arrow movement failed");
        v.fit_screen(); pos=v.camera()->position();
        v.mouse_press_event(20,20,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
        v.mouse_drag_event(120,100,100,80,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
        require(v.camera()->position()==pos,"region drag moved the camera before release");
        v.mouse_release_event(120,100,Viewer::BUTTON_LEFT,Viewer::MODIF_CTRL);
        require(v.camera()->position()!=pos,"region zoom did not fit selected region");
        v.fit_screen();
        v.mouse_press_event(20,20,Viewer::BUTTON_RIGHT,0); press(InputViewer::KEY_X);
        pos=v.camera()->position(); v.mouse_drag_event(20,50,0,30,Viewer::BUTTON_RIGHT,0);
        require(v.camera()->position()==pos,"horizontal constraint allowed vertical pan");
        release(InputViewer::KEY_X); v.mouse_drag_event(20,80,0,30,Viewer::BUTTON_RIGHT,0);
        require(v.camera()->position()!=pos,"key release left the axis constraint active");
        press(InputViewer::KEY_Y); pos=v.camera()->position();
        v.mouse_drag_event(50,80,30,0,Viewer::BUTTON_RIGHT,0);
        require(v.camera()->position()==pos,"vertical constraint allowed horizontal pan");
        release(InputViewer::KEY_Y); v.mouse_release_event(50,80,Viewer::BUTTON_RIGHT,0);
        v.mouse_press_event(20,20,Viewer::BUTTON_MIDDLE,0);
        pos=v.camera()->position(); auto ori=v.camera()->orientation();
        v.mouse_drag_event(20,50,0,30,Viewer::BUTTON_MIDDLE,0);
        require(v.camera()->position()!=pos && same_orientation(v.camera()->orientation(),ori),"middle drag did not zoom");
        v.mouse_release_event(20,50,Viewer::BUTTON_MIDDLE,0);
        v.camera()->set_pivot_point(vec3(1,2,3));
        v.mouse_press_event(20,20,Viewer::BUTTON_RIGHT,Viewer::MODIF_SHIFT);
        require(v.camera()->pivot_point()==v.camera()->scene_center(),"Shift-right pivot reset failed");
        v.mouse_release_event(20,20,Viewer::BUTTON_RIGHT,Viewer::MODIF_SHIFT);
        v.camera()->set_pivot_point(vec3(1,2,3));
        v.mouse_press_event(-10,-10,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
        require(v.camera()->pivot_point()==v.camera()->scene_center(),"empty Shift-click did not reset pivot");
        v.mouse_release_event(-10,-10,Viewer::BUTTON_LEFT,Viewer::MODIF_SHIFT);
        auto focus=glfwSetWindowFocusCallback(easy3d::test_window(v),nullptr);glfwSetWindowFocusCallback(easy3d::test_window(v),focus);
        press(InputViewer::KEY_X); focus(easy3d::test_window(v),GLFW_FALSE); pos=v.camera()->position();
        v.mouse_press_event(20,20,Viewer::BUTTON_RIGHT,0);
        v.mouse_drag_event(20,50,0,30,Viewer::BUTTON_RIGHT,0);
        require(v.camera()->position()!=pos,"focus loss left a held constraint active");
        v.mouse_release_event(20,50,Viewer::BUTTON_RIGHT,0);
        {
            // Capture the clipboard before the probe writes its sentinel, so the RAII helper
            // puts back what was there rather than leaving the sentinel behind.
            ClipboardRestore clipboard(easy3d::test_window(v));
            if (clipboard_usable(easy3d::test_window(v))) {
                // Paste a view the pasteboard already holds and see whether the app acts on it.
                // That is the read leg Viewer::paste_view() needs, measured through the library
                // rather than through this executable's own GLFW image.
                const auto home=v.camera()->position();
                const vec3 probe(home.x+2,home.y-1,home.z+3);
                const std::string held=camera_text(probe,v.camera()->orientation());
                auto paste=[&]{press(InputViewer::KEY_V,Viewer::MODIF_CTRL);};
                if (!write_pasteboard(easy3d::test_window(v),held))
                    std::cout << "note: the pasteboard did not keep the view that was written to it,"
                                 " skipping the camera copy/paste roundtrip\n";
                else if (paste_from_pasteboard(easy3d::test_window(v),paste,v,probe,held)) {
                    v.camera()->set_position(home);
                    const auto copied=v.camera()->position(); press(InputViewer::KEY_C,Viewer::MODIF_CTRL);
                    // And the write leg, measured the same way: what the app copied has to be
                    // readable and describe the camera it copied, or there is no roundtrip left to
                    // assert about the camera. Keep a copy because the paste below replaces the
                    // buffer this text came from.
                    const std::string written=clipboard_text(easy3d::test_window(v));
                    vec3 written_position(0);
                    const bool copied_current=clipboard_position(written,written_position) &&
                                              (written_position-copied).norm()<1e-4f;
                    if (!copied_current)
                        std::cout << "note: the app's copy left the pasteboard at \""
                                  << (written.empty()?"unreadable":written)
                                  << "\" instead of the current view, so the write leg cannot be"
                                     " measured here; skipping the camera copy/paste roundtrip\n";
                    else {
                        v.camera()->set_position(copied+vec3(1));
                        if (paste_from_pasteboard(easy3d::test_window(v),paste,v,copied,written)) {
                            if (write_pasteboard(easy3d::test_window(v),"bad camera")) {
                                press(InputViewer::KEY_V,Viewer::MODIF_CTRL);
                                require((v.camera()->position()-copied).norm()<1e-5f,"invalid clipboard changed camera");
                            } else
                                std::cout << "note: the pasteboard did not keep the invalid text,"
                                             " skipping the invalid-clipboard check\n";
                        }
                    }
                }
            }
        }
        press(InputViewer::KEY_O,Viewer::MODIF_CTRL); press(InputViewer::KEY_S,Viewer::MODIF_CTRL); press(InputViewer::KEY_S);
        require(v.opened==1 && v.saved==1 && v.snapshots==1,"file shortcuts did not dispatch virtual hooks");
        bool bound=false, action=false;
        v.bind_shortcut([&](Viewer* viewer,Model* model){bound=viewer==&v && model==first;return true;},
               first,Viewer::KEY_P,Viewer::MODIF_SHIFT);
        press(InputViewer::KEY_P,Viewer::MODIF_SHIFT); require(bound,"custom modifier binding not dispatched");
        release(InputViewer::KEY_P);
        bound=false;
        v.unbind_shortcut(Viewer::KEY_P,Viewer::MODIF_SHIFT);
        press(InputViewer::KEY_P,Viewer::MODIF_SHIFT); require(!bound,"unbind(key, modifier) left a binding active");
        release(InputViewer::KEY_P);
        // unbind(model) removes only the bindings that carry that model.
        v.bind_shortcut([&](Viewer* viewer){action=viewer==&v;return true;},Viewer::KEY_J,Viewer::MODIF_ALT);
        v.bind_shortcut([&](Viewer*,Model*){bound=true;return true;},second,Viewer::KEY_K,Viewer::MODIF_ALT);
        v.unbind_shortcut(second);
        press(InputViewer::KEY_K,Viewer::MODIF_ALT); require(!bound,"unbind(model) left a model binding active");
        press(InputViewer::KEY_J,Viewer::MODIF_ALT); require(action,"unbind(model) removed a model-free action");
        release(InputViewer::KEY_K); release(InputViewer::KEY_J);
        // A bound function may remove its own binding; the callable stays alive for the call.
        unsigned once=0;
        v.bind_shortcut([&](Viewer* self){++once;self->unbind_shortcut(Viewer::KEY_I,Viewer::MODIF_ALT);return true;},
               Viewer::KEY_I,Viewer::MODIF_ALT);
        press(InputViewer::KEY_I,Viewer::MODIF_ALT); press(InputViewer::KEY_I,Viewer::MODIF_ALT);
        release(InputViewer::KEY_I);
        require(once==1,"self-unbinding shortcut was not removed or crashed");
        // Deleting a model automatically removes the shortcuts that target it.
        bound=false;
        v.bind_shortcut([&](Viewer*,Model*){bound=true;return true;},first,Viewer::KEY_U,Viewer::MODIF_ALT);
        press(InputViewer::KEY_DELETE); require(v.models().size()==1 && v.current_model()==second,"delete-current-model failed");
        press(InputViewer::KEY_U,Viewer::MODIF_ALT); require(!bound,"delete_model kept a binding to the deleted model");
        release(InputViewer::KEY_U);
        // clear_scene() drops model-bound shortcuts but keeps model-free actions alive.
        v.bind_shortcut([&](Viewer*,Model*){bound=true;return true;},second,Viewer::KEY_L,Viewer::MODIF_ALT);
        v.clear_scene(); require(v.current_model()==nullptr,"clearing scene left dangling current model");
        press(InputViewer::KEY_L,Viewer::MODIF_ALT); require(!bound,"clear_scene kept a binding to a deleted model");
        action=false; press(InputViewer::KEY_J,Viewer::MODIF_ALT); require(action,"clear_scene removed a model-free action");
        release(InputViewer::KEY_L); release(InputViewer::KEY_J);
        require(v.validation_errors()==0,"input validation errors");
        // Alt-F4 asks first: the question comes on the next frame, never in this key callback.
        // The close_confirmation test covers the question and the yes answer.
        press(InputViewer::KEY_F4,Viewer::MODIF_ALT); require(!v.should_close(),"Alt-F4 closed the viewer inside the key callback");
        std::cout << "PASS: camera/model shortcuts, modifiers, axes, region/middle zoom, focus, bindings and dialogs\n";
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
