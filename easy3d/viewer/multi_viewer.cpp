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

#include <easy3d/viewer/multi_viewer.h>
#include <easy3d/core/model.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_lines_2D.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/drawable_renderer.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/dialog.h>
#include <easy3d/util/logging.h>
#include <easy3d/fileio/image_io.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#ifdef EASY3D_HAS_VULKAN
#else
#include <easy3d/renderer/opengl.h>
#include <easy3d/renderer/framebuffer_object.h>
#include <easy3d/renderer/backends/opengl/query_state.h>
#include <easy3d/viewer/backends/glfw_runtime.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
#endif

namespace easy3d {
namespace {
#ifndef EASY3D_HAS_VULKAN
struct CellScissor {
    GLboolean enabled;GLint box[4];
    CellScissor() : enabled(glIsEnabled(GL_SCISSOR_TEST)) {glGetIntegerv(GL_SCISSOR_BOX,box);glEnable(GL_SCISSOR_TEST);}
    ~CellScissor() {glScissor(box[0],box[1],box[2],box[3]);if(!enabled) glDisable(GL_SCISSOR_TEST);}
};
#endif
// Top-left pixel bounds. Integer boundaries cover odd/HiDPI extents without gaps.
ivec4 cell_bounds(int row,int col,int rows,int cols,int width,int height) {
    const int x=col*width/cols, y=row*height/rows;
    return ivec4(x,y,(col+1)*width/cols-x,(row+1)*height/rows-y);
}
// Endpoints of the internal grid boundaries of a width x height target, one pair
// per boundary, in the target's own pixels. A cell boundary is an integer pixel
// edge; the one-pixel divider must be centered on the first pixel of the next
// cell (edge + 0.5), not on the edge itself. Centering on the edge makes the
// ribbon span two half-covered pixels and its coverage depends on the backend's
// rasterization rule, which showed up as missing dividers on hosted runners.
std::vector<vec2> division_lines(int rows,int cols,int width,int height) {
    std::vector<vec2> points;
    for(int r=1;r<rows;++r) {const float y=static_cast<float>(r*height/rows)+0.5f;points.push_back(vec2(0,y));points.push_back(vec2(static_cast<float>(width),y));}
    for(int c=1;c<cols;++c) {const float x=static_cast<float>(c*width/cols)+0.5f;points.push_back(vec2(x,0));points.push_back(vec2(x,static_cast<float>(height)));}
    return points;
}
// Grid lines are one logical pixel wide. Both a LinesDrawable2D width and a
// screen-space draw command width are target pixels, so convert through the
// logical window width: this is the DPI scale for a window-sized target and
// output/logical for a higher-resolution snapshot or capture.
float division_line_width(int target_width,int logical_width) {
    return logical_width>0 ? static_cast<float>(target_width)/static_cast<float>(logical_width) : 1.0f;
}
void configure_cell(Camera& cell,const Camera& source,int width,int height) {
    cell.set_screen_width_and_height(width,height);
    cell.set_projection_matrix(source.projection_matrix());
    cell.set_model_view_matrix(source.model_view_matrix());
}

}
MultiViewer::MultiViewer(int rows,int cols,const std::string& title,
                         const WindowOptions& window,
                         const DeviceOptions& options)
    : Viewer(title,window,options) {
    snapshot_hud_=false;
    set_layout(rows,cols);
}
MultiViewer::~MultiViewer() = default;
void MultiViewer::set_layout(int rows,int cols) {
    if (rows<=0 || cols<=0)
        throw std::invalid_argument("multi-view layout must contain a positive, representable number of cells");
    num_rows_=rows;num_cols_=cols;active_row_=std::min(active_row_,rows-1);active_col_=std::min(active_col_,cols-1);views_.resize(rows);
    for(auto& row:views_) row.resize(cols);
#ifdef EASY3D_HAS_VULKAN
    division_commands_.clear();
#endif
    cancel_interaction();
    update_division();
}
void MultiViewer::assign(int row,int col,const Model* model) {
    if(row<0 || row>=num_rows_ || col<0 || col>=num_cols_ || !model) {
        LOG(ERROR)<<"invalid multi-view model assignment";return;
    }
    views_[row][col].models.push_back(model);
}
void MultiViewer::assign(int row,int col,const Drawable* drawable) {
    if(row<0 || row>=num_rows_ || col<0 || col>=num_cols_ || !drawable) {
        LOG(ERROR)<<"invalid multi-view drawable assignment";return;
    }
    const_cast<Drawable*>(drawable)->set_visible(true);
    views_[row][col].drawables.push_back(drawable);
}
void MultiViewer::set_division_visible(bool visible) { if(drawable_division_) drawable_division_->set_visible(visible); }
bool MultiViewer::division_visible() const { return drawable_division_ && drawable_division_->is_visible(); }
void MultiViewer::init() { Viewer::init(); update_division(); }
void MultiViewer::post_resize(int,int) { update_division(); }
void MultiViewer::update_division() {
    if(views_.empty()) return;
    if(!drawable_division_) {
        drawable_division_.reset(new LinesDrawable2D("division"));
    }
    const auto active=cell_bounds(active_row_,active_col_,num_rows_,num_cols_,width(),height());
    camera()->set_screen_width_and_height(active.z,active.w);
    const int fw=framebuffer_width(),fh=framebuffer_height();
#ifdef EASY3D_HAS_VULKAN
    division_commands_.clear();
#endif
    for(int r=0;r<num_rows_;++r) for(int c=0;c<num_cols_;++c) {
        auto bounds=cell_bounds(r,c,num_rows_,num_cols_,fw,fh);
#ifndef EASY3D_HAS_VULKAN
        bounds.y=fh-bounds.y-bounds.w;
#endif
        views_[r][c].viewport=bounds;
    }
    const auto points=division_lines(num_rows_,num_cols_,fw,fh);
    drawable_division_->update_vertex_buffer(points,fw,fh,true);
}
bool MultiViewer::delete_model(Model* model) {
    auto owned=std::find_if(models_.begin(),models_.end(),[&](const std::shared_ptr<Model>& m) {return m.get()==model;});
    if(owned==models_.end()) return false;
    std::vector<const Drawable*> removed;
    if(model->renderer()) {
        for(const auto& d:model->renderer()->points_drawables()) removed.push_back(d.get());
        for(const auto& d:model->renderer()->lines_drawables()) removed.push_back(d.get());
        for(const auto& d:model->renderer()->triangles_drawables()) removed.push_back(d.get());
    }
    if(!Viewer::delete_model(model)) return false;
    for(auto& row:views_) for(auto& view:row) {
        view.models.erase(std::remove(view.models.begin(),view.models.end(),model),view.models.end());
        view.drawables.erase(std::remove_if(view.drawables.begin(),view.drawables.end(),[&](const Drawable* d) {
            return std::find(removed.begin(),removed.end(),d)!=removed.end();
        }),view.drawables.end());
    }
    return true;
}
bool MultiViewer::delete_drawable(Drawable* drawable) {
    if(!Viewer::delete_drawable(drawable)) return false;
    for(auto& row:views_) for(auto& view:row)
        view.drawables.erase(std::remove(view.drawables.begin(),view.drawables.end(),drawable),view.drawables.end());
    return true;
}
void MultiViewer::clear_scene() {
    for(auto& row:views_) for(auto& view:row) {view.models.clear();view.drawables.clear();}
    Viewer::clear_scene();
}
vec3 MultiViewer::world_to_window(const vec3& world) const {
    const auto vp=cell_bounds(active_row_,active_col_,num_rows_,num_cols_,width(),height());
    Camera cell(*camera());cell.frame()->set_pivot_point(camera()->pivot_point());
    configure_cell(cell,*camera(),vp.z,vp.w);
    const int viewport[] = {vp.x,vp.y,vp.z,vp.w};
    return transform::project(world,cell.model_view_projection_matrix(),viewport,false);
}
vec3 MultiViewer::window_to_world(const vec3& window) const {
    if(!std::isfinite(window.x) || !std::isfinite(window.y) || !std::isfinite(window.z) || width()<=0 || height()<=0)
        throw std::invalid_argument("invalid multi-view unprojection");
    int row=num_rows_-1,col=num_cols_-1;
    for(int r=0;r<num_rows_;++r) if(window.y < static_cast<float>((r+1)*height()/num_rows_)) {row=r;break;}
    for(int c=0;c<num_cols_;++c) if(window.x < static_cast<float>((c+1)*width()/num_cols_)) {col=c;break;}
    const auto vp=cell_bounds(row,col,num_rows_,num_cols_,width(),height());
    Camera cell(*camera());cell.frame()->set_pivot_point(camera()->pivot_point());
    configure_cell(cell,*camera(),vp.z,vp.w);
    const int viewport[] = {vp.x,vp.y,vp.z,vp.w};
    return transform::unproject(window,cell.model_view_projection_matrix(),viewport,false);
}
bool MultiViewer::read_scene_depth(int x, int y, const Camera& snapshot, float& depth) const {
    const int width = framebuffer_width(), height = framebuffer_height();
    if (x < 0 || y < 0 || x >= width || y >= height)
        return false;
#ifndef EASY3D_HAS_VULKAN
    if (supports_device_query(snapshot, width, height, false)) {
        auto commands = draw_commands(snapshot, width, height, nullptr);
        commands.erase(std::remove_if(commands.begin(), commands.end(), [](const graphics::DrawCommand& command) {
            return command.overlay;
        }), commands.end());
        auto &query = query_device();
#else
    auto commands = draw_commands(snapshot, width, height, nullptr);
    commands.erase(std::remove_if(commands.begin(), commands.end(), [](const graphics::DrawCommand& command) {
        return command.overlay;
    }), commands.end());
    auto &query = const_cast<graphics::RenderDevice&>(device());
#endif
        const auto pixel = query.sample_pixel(
                uint32_t(width), uint32_t(height), commands, uint32_t(x), uint32_t(y));
        depth = pixel.depth;
        return pixel.id.object != UINT32_MAX;
#ifndef EASY3D_HAS_VULKAN
    }
    detail::OpenGLContextScope context_guard(window_);
    opengl::QueryState state;
    state.prepare(width, height);
    FramebufferObject target(width, height, 0);
    if (!target.add_color_buffer() || !target.add_depth_buffer(GL_DEPTH_COMPONENT32F) || !target.is_valid())
        throw std::runtime_error("cannot create multi-view scene depth framebuffer");
    if (!target.bind())
        throw std::runtime_error("cannot bind multi-view scene depth framebuffer");
    glClear(GL_DEPTH_BUFFER_BIT);
    draw_scene(snapshot);
    glReadPixels(x, height - 1 - y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    return depth < 1.0f;
#endif
}
vec3 MultiViewer::point_under_pixel(int x, int y, bool& found) const {
    found = false;
    int px = 0, py = 0;
    if (!window_pixel(x, y, px, py))
        return vec3(0);
    float depth = 1;
    if (!read_scene_depth(px, py, *camera(), depth) || !std::isfinite(depth) || depth < 0 || depth >= 1)
        return vec3(0);
    const int fw = framebuffer_width(), fh = framebuffer_height();
    const vec3 window(float(transform::scale_coordinate(px + .5f, fw, width())),
                      float(transform::scale_coordinate(py + .5f, fh, height())), depth);
    found = true;
    return window_to_world(window);
}
bool MultiViewer::snapshot() const {
    std::string name=current_model()?file_system::replace_extension(current_model()->name(),"png"):"untitled.png";
    const auto file=dialog::save("Please choose a file name",name,{"Image Files (*.png *.jpg *.bmp *.tga)","*.png *.jpg *.bmp *.tga","All Files (*.*)","*"},true);
    return !file.empty() && snapshot(file,1,samples(),0);
}
std::vector<graphics::DrawCommand> MultiViewer::draw_commands(const Camera& cam,int width,int height,
                                                            std::vector<DrawSource>* sources, bool) const {
    std::vector<graphics::DrawCommand> result;std::vector<DrawSource> ignored;
    auto& mapped=sources?*sources:ignored;
    for(int r=0;r<num_rows_;++r) for(int c=0;c<num_cols_;++c) {
        const ivec4 vp=cell_bounds(r,c,num_rows_,num_cols_,width,height);
        if(vp.z<=0 || vp.w<=0) continue;
        // Logical cell bounds drive the cell camera (DPI-independent impostor sizing);
        // the framebuffer cell width drives plain point/line scaling in draw_commands.
        const auto lv=cell_bounds(r,c,num_rows_,num_cols_,Viewer::width(),Viewer::height());
        Camera cell(cam);cell.frame()->set_pivot_point(cam.pivot_point());
        configure_cell(cell,snapshot_active_?*camera():cam,lv.z,lv.w);
        std::vector<DrawSource> local;
        const auto commands=Viewer::draw_commands(cell,vp.z,vp.w,&local,true);
        const auto& view=views_[r][c];
        for(auto command:commands) {
            if(command.object_id!=UINT32_MAX) {
                const auto& source=local.at(command.object_id);
                const bool assigned_model=source.model && source.model->renderer()->is_visible() &&
                    std::find(view.models.begin(),view.models.end(),source.model.get())!=view.models.end();
                if(!assigned_model && std::find(view.drawables.begin(),view.drawables.end(),source.drawable.get())==view.drawables.end()) continue;
                if(mapped.size()>=UINT32_MAX) throw std::length_error("too many multi-view picking sources");
                if(sources) {command.object_id=static_cast<uint32_t>(mapped.size());mapped.push_back(source);}
                else if(source.model) command.object_id=static_cast<uint32_t>(std::find(models_.begin(),models_.end(),source.model)-models_.begin());
                else command.object_id=static_cast<uint32_t>(models_.size()+static_cast<std::size_t>(std::find(drawables_.begin(),drawables_.end(),source.drawable)-drawables_.begin()));
            }
            command.viewport=vp;result.push_back(std::move(command));
        }
    }
    if(division_visible()) {
        // The ribbon is one logical pixel wide, so its target-pixel width follows
        // the target (DPI for a window, output/logical for a snapshot).
#ifdef EASY3D_HAS_VULKAN
        if(division_commands_.empty() || division_width_!=width || division_height_!=height) {
            const auto points=division_lines(num_rows_,num_cols_,width,height);
            division_commands_.clear();
            if(!points.empty()) division_commands_.push_back(graphics::shape::draw_lines_2d(points,vec4(0,0,0,1),width,height,division_line_width(width,Viewer::width())));
            division_width_=width;division_height_=height;
        }
        result.insert(result.end(),division_commands_.begin(),division_commands_.end());
#else
        const auto points=division_lines(num_rows_,num_cols_,width,height);
        if(!points.empty())
            result.push_back(graphics::shape::draw_lines_2d(points,vec4(0,0,0,1),width,height,division_line_width(width,Viewer::width())));
#endif
    }
    return result;
}
#ifndef EASY3D_HAS_VULKAN
bool MultiViewer::supports_portable_rendering() const {
    // Match actual cell drawing: invisible or unassigned content cannot affect the frame.
    const auto supported = [](const Drawable *d) {
        if (!d || !d->is_visible())
            return true;
        if (d->is_ao_enabled() && d->has_ao_texture())
            return false;
        const Drawable &drawable = *d;
        return typeid(drawable) == typeid(TrianglesDrawable) || typeid(drawable) == typeid(LinesDrawable) ||
               typeid(drawable) == typeid(PointsDrawable) || typeid(drawable) == typeid(LinesDrawable2D);
    };
    const auto supported_model = [&](const Model *model) {
        if (!model->renderer() || !model->renderer()->is_visible())
            return true;
        for (const auto &d : model->renderer()->triangles_drawables())
            if (!supported(d.get())) return false;
        for (const auto &d : model->renderer()->lines_drawables())
            if (!supported(d.get())) return false;
        for (const auto &d : model->renderer()->points_drawables())
            if (!supported(d.get())) return false;
        return true;
    };
    for (const auto &row : views_) {
        for (const auto &view : row) {
            if (view.viewport.z <= 0 || view.viewport.w <= 0)
                continue;
            for (const auto *model : view.models)
                if (!supported_model(model)) return false;
            for (const auto *drawable : view.drawables)
                if (!supported(drawable)) return false;
        }
    }
    return true;
}

void MultiViewer::draw() const {
    CellScissor clip;
    ivec4 viewport;
    glGetIntegerv(GL_VIEWPORT, viewport);
    set_overlays_presented(false);

    const auto draw_native = [&]() {
        for (const auto& row : views_) {
            for (const auto& view : row) {
                const auto &vp = view.viewport;
                if(vp[2]<=0 || vp[3]<=0) continue;
                glViewport(vp[0], vp[1], vp[2], vp[3]);
                glScissor(vp[0],vp[1],vp[2],vp[3]);
                for (const auto& owned: models_) {
                    const auto* m=owned.get();
                    if (std::find(view.models.begin(),view.models.end(),m)==view.models.end() || !m->renderer() || !m->renderer()->is_visible())
                        continue;
                    std::size_t count = 0;
                    for (auto d: m->renderer()->lines_drawables()) {
                        if (d->is_visible()) {
                            d->draw(camera());
                            ++count;
                        }
                    }
                    for (auto d: m->renderer()->points_drawables()) {
                        if (d->is_visible())
                            d->draw(camera());
                    }
                    if (count > 0) {
                        glEnable(GL_POLYGON_OFFSET_FILL);
                        glPolygonOffset(0.5f, -0.0001f);
                    }
                    for (auto d: m->renderer()->triangles_drawables()) {
                        if (d->is_visible())
                            d->draw(camera());
                    }
                    if (count > 0)
                        glDisable(GL_POLYGON_OFFSET_FILL);
                }
                for (const auto d: view.drawables) {
                    if (d->is_visible())
                        d->draw(camera());
                }
                ClippingPlane::instance()->draw(camera());
            }
        }
    };

    // Settings validation belongs before the fallback choice. RenderDevice owns
    // backend support and fallback policy. Setters already validate, but this
    // keeps direct state edits and MultiViewer's native path consistent with
    // Viewer::draw().
    try {
        validate_render_settings_for_presentation();
    } catch (const std::exception &e) {
        LOG_N_TIMES(1, WARNING) << "invalid render settings: " << e.what();
        throw;
    }

    bool portable = supports_portable_rendering();
    if (portable) {
        std::vector<graphics::DrawCommand> commands;
        try {
            const int fw = viewport[2], fh = viewport[3];
            const auto &settings = render_settings();
            commands = draw_commands(*camera(), fw, fh, nullptr, false);
            // configure_cell() gives every cell the parent projection/model-view. One
            // full-frame effect composition is therefore valid for all cells and keeps
            // the single shadow map, AO image and effect UVs consistent on both
            // backends (per-cell effect quads sample the wrong Vulkan UV region).
            Viewer::append_settings_effects(commands, *camera(), fw, fh);
            const auto overlays = overlay_commands(!snapshot_active_, true);
            commands.insert(commands.end(), overlays.begin(), overlays.end());
        } catch (const std::exception &e) {
            LOG_N_TIMES(1, WARNING) << "portable MultiViewer command preparation failed; using native fallback: " << e.what();
            portable = false;
        }
        // A presentation failure can leave partial output, so it must not trigger a native redraw.
        if (portable) {
            const auto &settings = render_settings();
            const auto method = settings.transparency.enabled ? settings.transparency.method
                                                              : graphics::TransparencyMethod::sorted;
            const unsigned layers = settings.transparency.enabled ? settings.transparency.layers : 4u;
            query_device().present(uint32_t(viewport[2]), uint32_t(viewport[3]), commands, background_color(), samples(),
                                   method, layers);
            set_overlays_presented(true);
            prune_drawable_cache();
            for (int r = 0; r < num_rows_; ++r) {
                for (int c = 0; c < num_cols_; ++c) {
                    const auto physical = cell_bounds(r, c, num_rows_, num_cols_, viewport[2], viewport[3]);
                    if (physical.z <= 0 || physical.w <= 0)
                        continue;
                    const auto logical = cell_bounds(r, c, num_rows_, num_cols_, width(), height());
                    Camera cell(*camera());
                    cell.frame()->set_pivot_point(camera()->pivot_point());
                    configure_cell(cell, *camera(), logical.z, logical.w);
                    glViewport(physical.x, viewport[3] - physical.y - physical.w, physical.z, physical.w);
                    glScissor(physical.x, viewport[3] - physical.y - physical.w, physical.z, physical.w);
                    ClippingPlane::instance()->draw(&cell);
                }
            }
        }
    }
    if (!portable) {
        const auto &settings = render_settings();
        if (settings.shadow.enabled || settings.ambient_occlusion.enabled || settings.eye_dome_lighting ||
            settings.transparency.enabled)
            LOG_N_TIMES(1, WARNING) << "native MultiViewer fallback ignores RenderSettings effects and transparency";
        if (!settings.clipping_planes.empty() && !ClippingPlane::instance()->is_enabled())
            LOG_N_TIMES(1, WARNING) << "native MultiViewer fallback ignores RenderSettings clipping planes";
        draw_native();
    }

    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glScissor(viewport[0],viewport[1],viewport[2],viewport[3]);
    if (!portable && division_visible()) {
        drawable_division_->set_line_width(division_line_width(viewport[2], width()));
        drawable_division_->draw(camera());
    }
    draw_overlays(false);
}
#endif

#ifndef EASY3D_HAS_VULKAN
void MultiViewer::prepare_pick_view(int x,int y,int width,int height) const {
    // x/y and width/height are framebuffer pixels (the primitive-ID pass target).
    if(x<0 || y<0 || x>=width || y>=height) {glDisable(GL_SCISSOR_TEST);glViewport(0,0,width,height);return;}
    int row=num_rows_-1,col=num_cols_-1;
    for(int r=0;r<num_rows_;++r) if(y < (r+1)*height/num_rows_) {row=r;break;}
    for(int c=0;c<num_cols_;++c) if(x < (c+1)*width/num_cols_) {col=c;break;}
    const auto& vp=views_[row][col].viewport;
    if(vp.z<=0 || vp.w<=0) {glDisable(GL_SCISSOR_TEST);glViewport(0,0,width,height);return;}
    glEnable(GL_SCISSOR_TEST);
    glScissor(vp.x,vp.y,vp.z,vp.w);
    glViewport(vp.x,vp.y,vp.z,vp.w);
}
void MultiViewer::draw_scene(const Camera& snapshot,const DrawSource* source,bool guides) const {
    CellScissor clip;
    // Partition the caller's render target (the current GL viewport) into physical cell
    // viewports. Offscreen queries render into a framebuffer-sized target, while the
    // overlay-depth callback renders into a snapshot-output-sized target; querying the
    // viewport keeps cells aligned with either. The cell camera stays logical (camera()
    // dims) so world-space impostor radii carry DPI-independent sizing.
    GLint target[4];glGetIntegerv(GL_VIEWPORT,target);
    const int fw=target[2],fh=target[3];
    Camera cell(snapshot);cell.frame()->set_pivot_point(snapshot.pivot_point());
    auto draw=[&](const Drawable* d) {
        if(!d || (source && source->drawable.get()!=d) || !d->is_visible() || dynamic_cast<const LinesDrawable2D*>(d)) return;
        d->draw(&cell);
    };
    for(int r=0;r<num_rows_;++r) for(int c=0;c<num_cols_;++c) {
        const auto& view=views_[r][c];
        auto vp=cell_bounds(r,c,num_rows_,num_cols_,fw,fh);
        if(vp.z<=0 || vp.w<=0) continue;
        const auto logical=cell_bounds(r,c,num_rows_,num_cols_,width(),height());
        configure_cell(cell,snapshot,logical.z,logical.w);
        vp.y=fh-vp.y-vp.w;
        glViewport(vp.x,vp.y,vp.z,vp.w);glScissor(vp.x,vp.y,vp.z,vp.w);
        for(const auto& model:models_) if(model->renderer() && (!source || source->model==model)) {
            const bool assigned=model->renderer()->is_visible() && std::find(view.models.begin(),view.models.end(),model.get())!=view.models.end();
            auto append=[&](const Drawable* d) {if(assigned || std::find(view.drawables.begin(),view.drawables.end(),d)!=view.drawables.end()) draw(d);};
            for(const auto& d:model->renderer()->triangles_drawables()) append(d.get());
            for(const auto& d:model->renderer()->lines_drawables()) append(d.get());
            for(const auto& d:model->renderer()->points_drawables()) append(d.get());
        }
        for(const auto& d:drawables_) if((!source || !source->model) && std::find(view.drawables.begin(),view.drawables.end(),d.get())!=view.drawables.end()) draw(d.get());
        if(guides) {
            ClippingPlane::instance()->draw(&cell);
            glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
            const auto flat=[&](const Drawable* d) {if(d && d->is_visible()) if(auto p=dynamic_cast<const LinesDrawable2D*>(d)) p->draw(&cell);};
            for(const auto& model:models_) if(model->renderer()) {
                const bool assigned=model->renderer()->is_visible() && std::find(view.models.begin(),view.models.end(),model.get())!=view.models.end();
                for(const auto& d:model->renderer()->lines_drawables())
                    if(assigned || std::find(view.drawables.begin(),view.drawables.end(),d.get())!=view.drawables.end()) flat(d.get());
            }
            for(const auto& d:drawables_) if(std::find(view.drawables.begin(),view.drawables.end(),d.get())!=view.drawables.end()) flat(d.get());
            glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
        }
    }
    if(guides && division_visible()) {
        glViewport(0,0,fw,fh);glScissor(0,0,fw,fh);
        glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
        // Same target-pixel width rule; fw is the current render target, not
        // necessarily the window framebuffer (captures may be larger).
        drawable_division_->set_line_width(division_line_width(fw,width()));
        drawable_division_->draw(&snapshot);
        glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
    }
}
#endif
bool MultiViewer::mouse_press_event(int x,int y,int button,int modifiers) {
    for(int r=0;r<num_rows_;++r) for(int c=0;c<num_cols_;++c) {
        const auto vp=cell_bounds(r,c,num_rows_,num_cols_,width(),height());
        if(x>=vp.x && y>=vp.y && x<vp.x+vp.z && y<vp.y+vp.w) {
            active_row_=r;active_col_=c;interaction_origin_=ivec2(vp.x,vp.y);
            camera()->set_screen_width_and_height(vp.z,vp.w);
            return Viewer::mouse_press_event(x,y,button,modifiers);
        }
    }
    return false;
}
bool MultiViewer::snapshot(const std::string& file,float scale,int count,int bg,bool expand) const {
    // Cell partitioning multiplies a target dimension by a row/column index, so the
    // target must stay inside int with the layout factor included: checking only that
    // the target itself fits would still allow (cols-1)*width to overflow.
    const int max_target_width=std::numeric_limits<int>::max()/num_cols_,max_target_height=std::numeric_limits<int>::max()/num_rows_;
    if(!std::isfinite(scale) || scale<=0 || count<=0 || count>64 || (count&(count-1)) || bg<0 || bg>2 ||
       framebuffer_width()*static_cast<double>(scale)>max_target_width || framebuffer_height()*static_cast<double>(scale)>max_target_height) return false;
    auto* self=const_cast<MultiViewer*>(this);
    const int original_samples=self->samples_;
    const vec4 original_background=self->background_color_;
    if(!initialized_) { self->init(); self->initialized_=true; }
    const int w=static_cast<int>(std::ceil(framebuffer_width()*static_cast<double>(scale))),h=static_cast<int>(std::ceil(framebuffer_height()*static_cast<double>(scale)));
    const mat4 original=camera()->projection_matrix();const bool active=snapshot_active_;
    const double z_near=camera()->z_near(), z_far=camera()->z_far();float x,y;
    if(camera()->type()==Camera::PERSPECTIVE) {y=static_cast<float>(z_near*std::tan(camera()->field_of_view()*.5));x=static_cast<float>(y*camera()->aspect_ratio());}
    else camera()->get_ortho_width_height(x,y);
    const double output_aspect=(static_cast<double>(w)/num_cols_)/(static_cast<double>(h)/num_rows_);
    if((expand && output_aspect>static_cast<double>(x)/y) || (!expand && output_aspect<static_cast<double>(x)/y)) x=static_cast<float>(output_aspect*y);
    else y=static_cast<float>(x/output_aspect);
    self->camera()->set_projection_matrix(camera()->type()==Camera::PERSPECTIVE
        ? transform::frustum(-x,x,-y,y,static_cast<float>(z_near),static_cast<float>(z_far)) : transform::ortho(-x,x,-y,y,static_cast<float>(z_near),static_cast<float>(z_far)));
    snapshot_active_=true;bool result=false;
#ifdef EASY3D_HAS_VULKAN
    try {result=Viewer::snapshot(file,scale,count,bg,expand);}
    catch(...) {self->camera()->set_projection_matrix(original);snapshot_active_=active;throw;}
#else
    detail::OpenGLContextScope context_guard(window_);
    GLint viewport[4],draw_fbo,read_fbo,scissor[4];GLfloat clear[4];glGetIntegerv(GL_VIEWPORT,viewport);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw_fbo);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read_fbo);
    glGetIntegerv(GL_SCISSOR_BOX,scissor);const GLboolean scissor_enabled=glIsEnabled(GL_SCISSOR_TEST);
    const auto saved=views_;
    try {
        count = Viewer::supported_sample_count(count);
        const vec4 color = bg == 0 ? original_background : bg == 1 ? vec4(1) : vec4(0);
        self->samples_ = count;
        self->background_color_ = color;
        FramebufferObject target(w, h, count);
        if (!target.add_color_buffer() || !target.add_depth_buffer(GL_DEPTH_COMPONENT32F) || !target.is_valid() || !target.bind())
            throw std::runtime_error("cannot create multi-view snapshot target");
        for (int r = 0; r < num_rows_; ++r) for (int c = 0; c < num_cols_; ++c) {
            auto vp = cell_bounds(r, c, num_rows_, num_cols_, w, h);
            vp.y = h - vp.y - vp.w;
            self->views_[r][c].viewport = vp;
        }
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(color.x, color.y, color.z, color.w);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        self->draw();
        self->draw_overlays(true);
        std::vector<unsigned char> rgba;
        if (!target.read_color(0, rgba, GL_RGBA, true))
            throw std::runtime_error("cannot read multi-view snapshot color");
        target.release();
        if (bg == 2) {
            for (size_t i = 0; i < rgba.size(); i += 4) {
                const unsigned alpha = rgba[i + 3];
                if (alpha && alpha < 255)
                    for (unsigned c = 0; c < 3; ++c)
                        rgba[i + c] = static_cast<unsigned char>(std::min(255u,
                            (unsigned(rgba[i + c]) * 255 + alpha / 2) / alpha));
            }
        }
        result = ImageIO::save(file, rgba, w, h, 4);
    } catch (const std::exception &e) {
        LOG(ERROR) << "Multi-view snapshot failed: " << e.what();
    }
    self->views_=saved;self->samples_=original_samples;self->background_color_=original_background;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,draw_fbo);glBindFramebuffer(GL_READ_FRAMEBUFFER,read_fbo);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glClearColor(clear[0],clear[1],clear[2],clear[3]);
    glScissor(scissor[0],scissor[1],scissor[2],scissor[3]);if(scissor_enabled) glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
#endif
    self->camera()->set_projection_matrix(original);snapshot_active_=active;return result;
}

}
