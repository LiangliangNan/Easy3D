/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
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

#include "mapple_viewer.h"
#include "camera_path/keyframe_timeline.h"
#include "imgui_layer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <easy3d/algo/tessellator.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/fileio/translator.h>
#include <easy3d/gui/picker.h>
#include <easy3d/gui/picker_point_cloud.h>
#include <easy3d/gui/picker_surface_mesh.h>
#include <easy3d/renderer/buffer.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/drawable.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/keyframe_interpolator.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/manipulated_frame.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/obj_materials.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/render_device.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/text_layout.h>
#include <easy3d/util/dialogs.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/resource.h>
#include <easy3d/util/setting.h>

#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>

#include <3rd_party/imgui/imgui.h>

using namespace easy3d;

namespace {

    // The drawables that show a model's selection, and the property holding it.
    struct SelectionTarget {
        std::vector<Drawable *> drawables;
        State::Location location;
        const char *property;
    };

    bool selection_target(Model *model, SelectionTarget &target) {
        if (!model || !model->renderer())
            return false;
        Renderer *renderer = model->renderer();
        if (dynamic_cast<PointCloud *>(model)) {
            PointsDrawable *drawable = renderer->get_points_drawable("vertices", false);
            if (!drawable && !renderer->points_drawables().empty())
                drawable = renderer->points_drawables().front().get();
            if (!drawable)
                return false;
            target.drawables.push_back(drawable);
            target.location = State::VERTEX;
            target.property = "v:select";
            return true;
        }
        if (dynamic_cast<SurfaceMesh *>(model)) {
            // Every face drawable tints its own faces, so a mesh drawn with material parts
            // shows the selection on all of them, and a plain mesh on its "faces" drawable.
            for (auto *drawable : MappleViewer::face_drawables(model))
                target.drawables.push_back(drawable);
            if (target.drawables.empty())
                return false;
            target.location = State::FACE;
            target.property = "f:select";
            return true;
        }
        return false;
    }

    // A drag may leave the scene over a panel; keep the region inside the scene rect.
    float clamp_scene_coord(int value, int origin, int extent) {
        const int last = origin + std::max(0, extent - 1);
        return static_cast<float>(std::min(std::max(value, origin), last));
    }

    bool has_any_selection(Model *model) {        if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
            auto select = cloud->get_vertex_property<bool>("v:select");
            if (!select)
                return false;
            for (auto v : cloud->vertices())
                if (select[v])
                    return true;
        } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
            auto select = mesh->get_face_property<bool>("f:select");
            if (!select)
                return false;
            for (auto f : mesh->faces())
                if (select[f])
                    return true;
        }
        return false;
    }

    // The face whose triangulated range contains a rendered triangle. pick() normally
    // resolves this through the drawable's source faces; this fallback covers drawables
    // whose triangle-to-face mapping is available only as f:triangle_range.
    SurfaceMesh::Face face_from_primitive(SurfaceMesh *mesh, std::uint32_t primitive) {
        const auto ranges = mesh->get_face_property<std::pair<int, int>>("f:triangle_range");
        if (ranges)
            for (auto f : mesh->faces()) {
                const auto range = ranges[f];
                if (range.first >= 0 && range.second >= range.first &&
                    primitive >= std::uint32_t(range.first) && primitive <= std::uint32_t(range.second))
                    return f;
            }
        return SurfaceMesh::Face();
    }

    const char *transparency_method_name(int method) {
        switch (method) {
            case 0: return "average color blending";
            case 2: return "per-pixel linked lists";
            default: return "depth peeling";
        }
    }

    graphics::TransparencyMethod transparency_method_from_index(int method) {
        switch (method) {
            case 0: return graphics::TransparencyMethod::average;
            case 2: return graphics::TransparencyMethod::linked_lists;
            default: return graphics::TransparencyMethod::peeling;
        }
    }

    // Projects a world point to logical window coordinates (top-left origin). False
    // when it is behind the eye or outside the depth range. A perspective projection
    // divides by the view depth, which is zero exactly at the eye (e.g. the camera
    // sitting on a selected keyframe station), so that depth is rejected before the
    // division; nothing nearer than the near plane is visible anyway.
    bool project_to_screen(const Camera *camera, const vec3 &point, vec2 &screen) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
            return false;
        if (camera->type() == Camera::PERSPECTIVE) {
            const float depth = dot(point - camera->position(), camera->view_direction());
            if (!(depth > 0.5f * camera->z_near()))
                return false;
        }
        const vec3 p = camera->projected_coordinates_of(point);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z < 0.0f || p.z > 1.0f)
            return false;
        screen = vec2(p.x, p.y);
        return true;
    }

} // namespace


MappleViewer::MappleViewer(const std::string &title,
                           const WindowOptions &window,
                           const DeviceOptions &options
        ) : Viewer(title, window, options) {
    // The vendored GLFW is a private dependency of easy3d_viewer, so an app that also calls
    // GLFW (here through the ImGui backend) links its own static copy. On Windows that copy
    // must be initialized before it can operate on the viewer's window. See issue #178.
#if defined(_WIN32) && defined(_MSC_VER)
    if (!glfwInit())
        throw std::runtime_error("glfwInit failed for Mapple's GLFW copy");
#endif

    // Restore the layout, view toggles and file history of the previous run.
    settings_.load();
    show_rendering_panel_ = settings_.show_rendering_panel;
    show_models_panel_ = settings_.show_models_panel;
    show_log_panel_ = settings_.show_log_panel;
    left_width_ = settings_.left_width;
    right_width_ = settings_.right_width;
    log_height_ = settings_.log_height;
    show_pick_readout_ = settings_.pick_readout;
    log_auto_scroll_ = settings_.log_auto_scroll;
    models_auto_focus_ = settings_.models_auto_focus;
    // Applied by the first panel frame, after the scene is there; the flag alone
    // hides nothing yet.
    models_selected_only_ = settings_.models_selected_only;
#ifdef HAS_FFMPEG
    video_bitrate_mbps_ = settings_.video_bitrate_mbps;
    video_samples_ = settings_.video_samples;
#endif

    // The camera path belongs to the app: the base Viewer does not own an interpolator.
    kfi_.reset(new KeyframeInterpolator(camera()->frame()));

    // Initialize the camera-path playback clock to "now" so the first advance step
    // lands on the current frame rather than consuming the whole path.
    next_camera_path_frame_ = std::chrono::steady_clock::now();

    // File > Loading option is session-only; every launch starts with no translation.
    Translator::instance()->set_status(Translator::DISABLED);

    // The window is still hidden: give it the saved size and place now, so it never appears at
    // another size or place. The viewer shows it with the first complete frame, panels included.
    // Showing it here would put an empty window on screen while that frame is prepared, which is
    // noticeable on Vulkan because its first frame takes longer. The place is applied only where a
    // monitor is connected, because the saved one may be on a screen that is gone.
    Viewer::resize(settings_.viewer_width, settings_.viewer_height);
    if (on_a_monitor(settings_.viewer_pos_x, settings_.viewer_pos_y))
        Viewer::set_position(settings_.viewer_pos_x, settings_.viewer_pos_y);
}

MappleViewer::~MappleViewer() {
    // Stop the path playback while the camera frame it drives is still alive.
    if (kfi_)
        kfi_->stop_interpolation();
    if (process_job_) {
        // Cancellation is cooperative; commands without progress checks finish first.
        cancel();
        if (process_job_->thread.joinable())
            process_job_->thread.join();
        process_job_->result.reset();
        process_job_.reset();
    }
    // The guide drawables would otherwise outlive the scene cleanup (this class holds
    // them too) and free their buffers after the window and device are gone.
    release_camera_path_guides();
    // Destroy the ImGui context and its font texture while the viewer (and its graphics
    // device) is still alive.
    imgui_.reset();

    // Persist the layout, view toggles and file history for the next run.
    Viewer::viewer_size(settings_.viewer_width, settings_.viewer_height);
    Viewer::position(settings_.viewer_pos_x, settings_.viewer_pos_y);
    settings_.show_rendering_panel = show_rendering_panel_;
    settings_.show_models_panel = show_models_panel_;
    settings_.show_log_panel = show_log_panel_;
    settings_.left_width = left_width_;
    settings_.right_width = right_width_;
    settings_.log_height = log_height_;
    settings_.pick_readout = show_pick_readout_;
    settings_.log_auto_scroll = log_auto_scroll_;
    settings_.models_auto_focus = models_auto_focus_;
    settings_.models_selected_only = models_selected_only_;
    if (camera_path_) {
        settings_.ground_up_axis = static_cast<int>(camera_path_->ground_up_axis());
        settings_.follow_ground_slopes = camera_path_->follow_ground_slopes();
    }
#ifdef HAS_FFMPEG
    settings_.video_bitrate_mbps = video_bitrate_mbps_;
    settings_.video_samples = video_samples_;
#endif
    settings_.save();
}

void MappleViewer::notify(std::size_t percent, bool update_viewer) {
    // Worker thread: publish the value; the status bar reads it per frame. Storing it is
    // not enough to repaint: the loop waits for events between frames and would show the
    // new number only at its next idle tick. update() posts an empty event (one of the
    // few GLFW calls a thread other than the main one may make), as PolyFit's
    // progress_changed() pumps a frame, so the bar moves when the percentage changes.
    if (!process_job_)
        return;
    const int value = static_cast<int>(percent);
    if (process_job_->percent.exchange(value) == value)
        return;
    if (update_viewer)
        update();
}

Model *MappleViewer::add_model(std::shared_ptr<Model> model, bool create_drawables, bool fit_scene) {
    Model *added = Viewer::add_model(std::move(model), create_drawables, fit_scene);
    if (!added)
        return nullptr;

    // The drawables pick up a model's manipulator transform at draw time; attaching it
    // after the renderer was built is safe. Its frame reports moves so the scene redraws.
    if (!added->manipulator()) {
        auto manipulator = std::make_shared<Manipulator>(added);
        manipulator->frame()->modified.connect([this] { update(); });
        added->set_manipulator(manipulator);
    }
    return added;
}

std::vector<TrianglesDrawable *> MappleViewer::face_drawables(Model *model) {
    std::vector<TrianglesDrawable *> drawables;
    if (!model || !model->renderer())
        return drawables;
    // Every triangles drawable shows faces: the standard "faces" one, or one per OBJ
    // material, which is the same thing spread over several drawables.
    for (const auto &drawable : model->renderer()->triangles_drawables())
        drawables.push_back(drawable.get());
    return drawables;
}

namespace {

    // The selection mask of a model drawn with material parts. Each part numbers only its own
    // triangles, so the mesh-wide triangle ranges buffer::update_highlight_mask() follows do not
    // address them; the drawable's own face provenance does. A drawable without usable
    // provenance keeps the generic behaviour.
    void update_part_highlight_mask(SurfaceMesh *mesh, TrianglesDrawable *drawable) {
        const auto select = mesh->get_face_property<bool>(drawable->highlight_property());
        // Realizing first does a pending rebuild of the part, so the mask is sized for the
        // geometry that will be drawn and not for the one it replaces.
        const auto &buffers = drawable->cpu_buffers();
        const std::size_t count = buffers.indices.size() / 3;
        if (!select || buffers.source_faces.size() != count) {
            buffer::update_highlight_mask(mesh, drawable);
            return;
        }
        std::vector<float> mask(count, 0.0f);
        for (std::size_t i = 0; i < count; ++i) {
            const int f = buffers.source_faces[i];
            if (f >= 0 && std::size_t(f) < mesh->n_faces() &&
                !mesh->is_deleted(SurfaceMesh::Face(f)) && select[SurfaceMesh::Face(f)])
                mask[i] = 0.8f;
        }
        drawable->update_highlight_mask(mask);
    }

} // namespace

Model *MappleViewer::add_model(const std::string &file_name, bool create_drawables, bool fit_scene) {
    const std::string name = file_system::convert_to_native_style(file_name);
    // Only an OBJ has MTL materials to honour, and a caller that creates its own drawables
    // must not find parts already there: both keep the default loading path.
    if (!create_drawables || file_system::extension(name, true) != "obj")
        return Viewer::add_model(file_name, create_drawables, fit_scene);
    // Same rule as Viewer::add_model(file): a file already in the scene is not loaded twice.
    for (const auto &model : models())
        if (model->name() == name) {
            LOG(WARNING) << "model has already been added to the viewer: " << name;
            return model.get();
        }

    try {
        // Parse before touching the scene, so a bad file leaves the current models alone.
        ObjMaterialMesh asset = load_obj_materials(name);
        // Attach the mesh without the standard drawables, which the material parts replace
        // with one textured drawable each. This is the virtual form: it also attaches the
        // manipulator the Edit commands need.
        Model *model = add_model(asset.mesh, false, false);
        if (!model)
            return nullptr;
        model->set_name(name);
        try {
            // The parts replace only the face drawable: keep the standard vertex and edge
            // drawables, so a textured OBJ renders and edits like every other mesh.
            model->renderer()->create_default_drawables(false);
            asset.create_drawables();
        } catch (...) {
            // Half-set-up model: drop it rather than leave an empty entry in the scene.
            delete_model(model);
            throw;
        }
        if (fit_scene)
            fit_screen();
        return model;
    } catch (const std::exception &e) {
        LOG(ERROR) << e.what();
        return nullptr;
    }
}

void MappleViewer::send(easy3d::logging::Level level, const std::string &msg) {
    std::lock_guard<std::mutex> lock(log_mutex_);
    log_.push_back({level, msg});
    while (log_.size() > max_log_lines_)
        log_.pop_front();
    ++log_generation_;
}

float MappleViewer::pixel_ratio() const {
    const int w = width();
    return w > 0 ? static_cast<float>(framebuffer_width()) / static_cast<float>(w) : 1.0f;
}

void MappleViewer::init() {
    Viewer::init();

    // The UI replaces the viewer's screen-space HUD: the information is shown in the panels
    // and the status bar. The Easy3D logo and the corner axes stay on, in the upper- and
    // lower-left corners of the area those leave free, which draw_panels() tracks.
    show_frame_rate_ = false;

    imgui_.reset(new ImGuiLayer);
    if (!imgui_->init(window(), dpi_scaling(), pixel_ratio()))
        throw std::runtime_error("failed to initialize Dear ImGui");
    int w = 0, h = 0;
    viewer_size(w, h);
    imgui_->set_display_size(w, h);

    // The walking and orbit tools create keyframes on the app-owned camera path.
    camera_path_.reset(new mapple::CameraPath(camera(), kfi_.get()));
    // The up rule of the ground modes survives a restart: a scene that needed +Y (or the
    // view's up) must not silently stand on Auto next time. An unknown stored value keeps
    // the default.
    if (settings_.ground_up_axis >= static_cast<int>(mapple::CameraPath::GroundUpAxis::Auto) &&
        settings_.ground_up_axis <= static_cast<int>(mapple::CameraPath::GroundUpAxis::View))
        camera_path_->set_ground_up_axis(
                static_cast<mapple::CameraPath::GroundUpAxis>(settings_.ground_up_axis));
    // The follow-slopes switch is stored beside it, so a track that should fly level stays
    // level next session.
    camera_path_->set_follow_ground_slopes(settings_.follow_ground_slopes);
    // Editing the poses (handles, aiming, insert/delete) is the app's keyframe
    // editor; its undo point is the same one-level path snapshot as the path tools'.
    keyframe_editor_.reset(new mapple::KeyframeEditor(camera(), kfi_.get()));
    keyframe_editor_->begin_edit = [this]() { snapshot_camera_path(); };
    // The Camera Path window's timeline strip (drawn by ui/animation.cpp); it keeps its
    // cached segment layout across frames and is invalidated by edit_camera_path_timing().
    keyframe_timeline_.reset(new KeyframeTimeline(kfi_.get()));

    // Restore the effect enabled in the previous session as declarative RenderSettings.
    // The viewer installs them on both live frames and file snapshots.
    if (setting::effect_transparency_method < 0 || setting::effect_transparency_method > 2 ||
        !transparency_method_supported(setting::effect_transparency_method)) {
        if (setting::effect_transparency_method != 1)
            LOG(WARNING) << "transparency method " << setting::effect_transparency_method
                         << " is not available; using depth peeling";
        setting::effect_transparency_method = 1;
    }
    apply_effect_parameters();

    LOG(INFO) << "Mapple UI ready (backend: " << (device().backend() == graphics::Backend::vulkan ? "Vulkan" : "OpenGL") << ")";
}

void MappleViewer::pre_draw() {
    imgui_->new_frame(dpi_scaling(), pixel_ratio());
    Viewer::pre_draw();
    advance_camera_path();
    update_camera_path_guides();
    draw_gui();

    // A video frame renders the scene on its own inside capture(), so it runs
    // between the UI build and the overlay submission: the freshly built UI
    // commands are installed afterwards and stay out of the captured frame.
    // The guides are scene drawables, so they are hidden above while a video records
    // and the capture shows the scene alone.
    if (recording_video())
        advance_video_recording();

    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    std::vector<graphics::DrawCommand> commands = imgui_->render(fw, fh);
    // The rubber band belongs to the scene layer: insert it before the UI geometry
    // so panels and menus always cover it.
    std::vector<graphics::DrawCommand> hints;
    append_selection_overlay(hints);
    append_hover_overlay(hints);
    append_measure_overlay(hints);
    append_scene_axes_overlay(hints);
    append_path_stroke_overlay(hints);
    if (keyframe_editor_)
        keyframe_editor_->append_overlay(hints, static_cast<unsigned>(fw), static_cast<unsigned>(fh),
                                         dpi_scaling());
    append_manipulator_frame(hints);
    if (!hints.empty())
        commands.insert(commands.begin(), hints.begin(), hints.end());
    set_overlays(std::move(commands), true);
}

void MappleViewer::post_resize(int w, int h) {
    Viewer::post_resize(w, h);
    if (imgui_)
        imgui_->set_display_size(w, h);
}

void MappleViewer::update_camera_path_guides() {
    // The glyphs and the path are ordinary scene drawables, so they occlude behind the
    // surfaces and the pivot gesture resolves the glyphs like any other visible geometry.
    const float width = camera_marker_width();
    if (keyframe_editor_)
        keyframe_editor_->set_glyph_width(width);
    // Replaying and recording show the scene alone: the glyphs, the polyline and the aim
    // segments are editing guides, so they are hidden while the path plays or a video records.
    const bool show = show_camera_path_ && kfi_ && !kfi_->is_interpolation_started() &&
                      !recording_video() && width > 0 && kfi_->number_of_keyframes() > 0;
    if (!show) {
        if (camera_markers_)
            camera_markers_->set_visible(false);
        if (camera_path_line_)
            camera_path_line_->set_visible(false);
        if (camera_aim_lines_)
            camera_aim_lines_->set_visible(false);
        return;
    }

    const std::size_t count = kfi_->number_of_keyframes();
    bool same = camera_markers_ && camera_markers_width_ == width &&
                camera_markers_frames_.size() == count && camera_markers_aims_.size() == count;
    for (std::size_t i = 0; same && i < count; ++i) {
        const Frame frame = kfi_->keyframe(i);
        same = camera_markers_frames_[i].position() == frame.position();
        for (unsigned j = 0; same && j < 4; ++j)
            same = camera_markers_frames_[i].orientation()[j] == frame.orientation()[j];
        // An aim line hangs off the glyph, so a recorded, moved or dropped target must
        // redraw the guides even when every pose stayed where it was.
        const mapple::KeyframeAim &cached = camera_markers_aims_[i];
        const bool aimed = kfi_->keyframe_has_target(i);
        same = same && cached.set == aimed &&
               (!aimed || cached.point == kfi_->keyframe_target(i));
    }
    if (same) {
        camera_markers_->set_visible(true);
        if (camera_path_line_)
            camera_path_line_->set_visible(true);
        if (camera_aim_lines_)
            camera_aim_lines_->set_visible(true);
        return;
    }

    if (!camera_markers_) {
        camera_markers_ = std::make_shared<TrianglesDrawable>("camera path markers");
        camera_markers_->set_opacity(1.0f); // camera markers are never transparent
        add_drawable(camera_markers_);
    }
    if (!camera_path_line_) {
        camera_path_line_ = std::make_shared<LinesDrawable>("camera path line");
        add_drawable(camera_path_line_);
    }
    camera_markers_faces_per_glyph_ = KeyframeInterpolator::camera_glyph_triangles();
    kfi_->update_cameras_drawable(*camera_markers_, camera(), width);
    // The curve follows the same poses, so it is rebuilt in this pass as well; with a
    // single keyframe there is no curve to show.
    camera_path_line_->set_visible(kfi_->update_path_drawable(*camera_path_line_));
    camera_markers_frames_.clear();
    for (std::size_t i = 0; i < count; ++i)
        camera_markers_frames_.push_back(kfi_->keyframe(i));
    camera_markers_->set_visible(true);
    camera_markers_width_ = width;

    // The aims the path records: a purple segment from an aimed camera to the point it must
    // keep looking at. It is ordinary scene geometry, so the depth test hides the part of it
    // behind the scene, and it appears and disappears with the glyphs.
    std::vector<vec3> aim_segments;
    camera_markers_aims_.assign(count, mapple::KeyframeAim());
    for (std::size_t i = 0; i < count; ++i) {
        if (!kfi_->keyframe_has_target(i))
            continue;
        camera_markers_aims_[i] = mapple::KeyframeAim(kfi_->keyframe_target(i), true);
        aim_segments.push_back(kfi_->keyframe_position(i));
        aim_segments.push_back(camera_markers_aims_[i].point);
    }
    if (aim_segments.empty()) {
        if (camera_aim_lines_)
            camera_aim_lines_->set_visible(false);
    } else {
        if (!camera_aim_lines_) {
            camera_aim_lines_ = std::make_shared<LinesDrawable>("keyframe aims");
            add_drawable(camera_aim_lines_);
        }
        camera_aim_lines_->update_vertex_buffer(aim_segments);
        camera_aim_lines_->set_uniform_coloring(vec4(0.6f, 0.2f, 1.0f, 1.0f));
        camera_aim_lines_->set_line_width(2.0f);
        camera_aim_lines_->set_visible(true);
    }
}

void MappleViewer::release_camera_path_guides() {
    if (camera_path_line_) {
        delete_drawable(camera_path_line_.get());
        camera_path_line_.reset();
    }
    if (camera_aim_lines_) {
        delete_drawable(camera_aim_lines_.get());
        camera_aim_lines_.reset();
    }
    if (camera_markers_) {
        delete_drawable(camera_markers_.get());
        camera_markers_.reset();
    }
    camera_markers_frames_.clear();
    camera_markers_aims_.clear();
    camera_markers_width_ = 0;
    camera_markers_faces_per_glyph_ = 0;
}

int MappleViewer::keyframe_at(int x, int y) const {
    if (!camera_markers_ || camera_markers_faces_per_glyph_ == 0 || !kfi_)
        return -1;
    const PickResult hit = pick(x, y);
    if (!hit || hit.drawable != camera_markers_ || hit.primitive == UINT32_MAX)
        return -1;
    const int index = static_cast<int>(hit.primitive / camera_markers_faces_per_glyph_);
    if (index < 0 || index >= static_cast<int>(kfi_->number_of_keyframes()))
        return -1;
    return index;
}

void MappleViewer::sync_keyframe_editing() {
    if (!keyframe_editor_)
        return;
    // In Camera Path editing mode (the Camera Path window is open) Alt is what turns the
    // keyframe handles on: held, the handles are there to drag, released, they are gone
    // again. Editing the path does not require drawing it, so hiding the path while the
    // window stays open keeps the handles.
    const bool editing = camera_path_editing_mode() && alt_held_;
    if (editing && keyframe_editor_->selected() < 0 && kfi_ && kfi_->number_of_keyframes() > 0)
        keyframe_editor_->set_selected(static_cast<int>(kfi_->number_of_keyframes()) - 1);
    keyframe_editor_->set_editing(editing);
}

void MappleViewer::set_alt_held(bool held) {
    if (alt_held_ == held)
        return;
    alt_held_ = held;
    sync_keyframe_editing();
    update();
}

void MappleViewer::advance_camera_path() {
    if (!kfi_ || !kfi_->is_interpolation_started())
        return;
    const auto now = std::chrono::steady_clock::now();
    const auto period = std::chrono::milliseconds(kfi_->interpolation_period());
    while (now >= next_camera_path_frame_) {
        kfi_->advance_interpolation();
        next_camera_path_frame_ += period;
        if (!kfi_->is_interpolation_started()) // playback reached its end: the next Play starts a new session
            break;
    }
}

void MappleViewer::set_ao_enabled(bool enabled) {
    const bool was = setting::effect_ao_enabled;
    if (enabled) {
        setting::effect_edl_enabled = false;
        setting::effect_shadow_enabled = false;
        setting::effect_transparency_enabled = false;
    }
    setting::effect_ao_enabled = enabled;
    if (was != enabled)
        LOG(INFO) << "ambient occlusion " << (enabled ? "enabled" : "disabled");
    apply_effect_parameters();
}

void MappleViewer::set_edl_enabled(bool enabled) {
    const bool was = setting::effect_edl_enabled;
    if (enabled) {
        setting::effect_ao_enabled = false;
        setting::effect_shadow_enabled = false;
        setting::effect_transparency_enabled = false;
    }
    setting::effect_edl_enabled = enabled;
    if (was != enabled)
        LOG(INFO) << "eye dome lighting " << (enabled ? "enabled" : "disabled");
    apply_effect_parameters();
}

void MappleViewer::set_shadow_enabled(bool enabled) {
    const bool was = setting::effect_shadow_enabled;
    if (enabled) {
        setting::effect_ao_enabled = false;
        setting::effect_edl_enabled = false;
        setting::effect_transparency_enabled = false;
    }
    setting::effect_shadow_enabled = enabled;
    if (was != enabled)
        LOG(INFO) << "soft shadow " << (enabled ? "enabled" : "disabled");
    apply_effect_parameters();
}

void MappleViewer::set_transparency_enabled(bool enabled) {
    const bool was = setting::effect_transparency_enabled;
    if (enabled) {
        setting::effect_ao_enabled = false;
        setting::effect_edl_enabled = false;
        setting::effect_shadow_enabled = false;
    }
    setting::effect_transparency_enabled = enabled;
    if (was != enabled)
        LOG(INFO) << "transparency " << (enabled ? "enabled" : "disabled");
    apply_effect_parameters();
}

int MappleViewer::transparency_method() const {
    return setting::effect_transparency_method;
}

bool MappleViewer::transparency_method_supported(int method) const {
    if (method < 0 || method > 2)
        return false;
    const auto wanted = transparency_method_from_index(method);
    const auto &supported = device().capabilities().transparency_methods;
    return std::find(supported.begin(), supported.end(), wanted) != supported.end();
}

void MappleViewer::set_transparency_method(int method) {
    if (method < 0 || method > 2)
        return;
    if (!transparency_method_supported(method)) {
        LOG(WARNING) << "transparency method \"" << transparency_method_name(method)
                     << "\" is not available on this backend";
        return;
    }
    const bool changed = method != setting::effect_transparency_method;
    setting::effect_transparency_method = method;
    if (changed)
        LOG(INFO) << "transparency method: " << transparency_method_name(method);
    apply_effect_parameters();
}

bool MappleViewer::ao_enabled() const {
    return render_settings().ambient_occlusion.enabled;
}

bool MappleViewer::edl_enabled() const {
    return render_settings().eye_dome_lighting.enabled;
}

bool MappleViewer::shadow_enabled() const {
    return render_settings().shadow.enabled;
}

bool MappleViewer::transparency_enabled() const {
    return render_settings().transparency.enabled;
}

void MappleViewer::apply_effect_parameters() {
    // Effects are mutually exclusive in Mapple. Persisted settings from an older session
    // can still hold several flags, so resolve them here with the same priority the old
    // init() used: AO, EDL, shadow, then transparency.
    if (setting::effect_ao_enabled) {
        setting::effect_edl_enabled = false;
        setting::effect_shadow_enabled = false;
        setting::effect_transparency_enabled = false;
    } else if (setting::effect_edl_enabled) {
        setting::effect_shadow_enabled = false;
        setting::effect_transparency_enabled = false;
    } else if (setting::effect_shadow_enabled) {
        setting::effect_transparency_enabled = false;
    }

    // Start from the viewer's settings so the clipping planes configured elsewhere
    // are preserved. All effect values come from the persisted rendering settings.
    RenderSettings settings = render_settings();
    settings.shadow.enabled = setting::effect_shadow_enabled;
    settings.shadow.light_distance = std::max(1.1f, setting::effect_shadow_light_distance);
    settings.shadow.softness = std::min(1.0f, std::max(0.0f, setting::effect_shadow_softness));
    settings.shadow.darkness = std::min(1.0f, std::max(0.0f, setting::effect_shadow_darkness));
    // Mapple has always shown a virtual ground plane colored like the background.
    settings.shadow.virtual_background = true;
    settings.shadow.virtual_background_color = background_color();

    settings.ambient_occlusion.enabled = setting::effect_ao_enabled;
    settings.ambient_occlusion.radius_ratio = std::max(0.001f, setting::effect_ao_radius_ratio);
    settings.ambient_occlusion.intensity = std::min(1.0f, std::max(0.0f, setting::effect_ao_intensity));
    settings.ambient_occlusion.bias = std::max(0.0f, setting::effect_ao_bias);
    settings.eye_dome_lighting.enabled = setting::effect_edl_enabled;
    settings.eye_dome_lighting.strength = std::max(0.0f, setting::effect_edl_strength);
    settings.eye_dome_lighting.radius = std::max(0.5f, setting::effect_edl_radius);

    settings.transparency.enabled = setting::effect_transparency_enabled;
    settings.transparency.method = transparency_method_from_index(setting::effect_transparency_method);
    // Zero used to mean "unbounded" for peeling; RenderSettings requires a count.
    const int layers = setting::effect_transparency_method == 2
                       ? setting::effect_transparency_fragments
                       : setting::effect_transparency_peels;
    settings.transparency.layers = static_cast<unsigned>(std::max(1, layers));

    set_render_settings(settings);
    update();
}

bool MappleViewer::mouse_press_event(int x, int y, int button, int modifiers) {
    mouse_captured_ = imgui_ && imgui_->wants_mouse();
    // The press carries the live modifier state; it is the most reliable way to learn
    // that Alt is down (see key_press_event()).
    set_alt_held((modifiers & MODIF_ALT) != 0);
    aim_click_pending_ = false;
    if (mouse_captured_)
        return true;
    // The processing, snapshot and recording windows are modal: clicks outside
    // them must not reach the scene.
    if (process_op_ != ProcessOp::NONE || show_snapshot_dialog_ || recording_video())
        return true;

    // The armed distance tool owns the next two plain left presses in the scene. An Alt
    // press keeps its own meaning (below). The pick and the guide buffers wait for
    // draw_gui(), where the graphics context is current.
    if (measure_armed_ && button == BUTTON_LEFT && !(modifiers & MODIF_ALT) && point_in_scene(x, y)) {
        pending_measure_pick_ = true;
        measure_pick_x_ = x;
        measure_pick_y_ = y;
        clear_hover();
        return true;
    }

    // The armed one-shot path tool owns the next plain left press in the scene: a
    // walk, flight or aim stroke starts there (an aim stroke replaces the path's
    // aims), and an orbit click stands its axis on the surface. An Alt press keeps its
    // own meaning (below).
    const PathTool tool = path_tool_;
    if (tool != PathTool::Off && button == BUTTON_LEFT &&
        !(modifiers & MODIF_ALT) && point_in_scene(x, y)) {
        if (tool == PathTool::Orbit) {
            // One click is the whole gesture: the axis direction comes from the path's up
            // rule, so the press only has to say where the axis stands. Dragging on is the
            // camera looking for a better angle, not part of the orbit.
            apply_orbit_gesture(vec2(static_cast<float>(x), static_cast<float>(y)));
        } else if (tool != PathTool::Aim && !camera_path_->scene_box().is_valid())
            LOG(WARNING) << "the path tools need a visible model";
        else {
            // Every stroke follows the visible surface under the cursor, so the
            // terrain supplies each sample's contact point; no ground plane is assumed.
            // The camera's up is one direction for the whole path, so a sample needs
            // nothing else. The aim stroke is the same kind of stroke: its points
            // become the aim targets.
            vec3 point;
            if (route_point_at(x, y, point)) {
                tracing_route_ = true;
                route_stroke_screen_.assign(1, vec2(static_cast<float>(x), static_cast<float>(y)));
                route_segment_.assign(1, point);
                clear_hover();
                update();
            } else
                LOG(WARNING) << (tool == PathTool::Aim
                                 ? "the aim has to start on a visible model surface"
                                 : "the stroke has to start on a visible model surface");
        }
        return true;
    }

    // In Camera Path editing mode Alt is the keyframes' modifier and never the model's
    // (see sync_keyframe_editing()): the press either grabs the selected pose's glyph or a
    // gizmo handle - Shift drags in the pose's own plane instead of the screen plane - or it
    // starts the click that aims the selected pose at the surface under the cursor (see
    // mouse_release_event). A press that grabs nothing falls through, so the clipping plane
    // keeps its Alt gesture and Shift its pivot one.
    if (camera_path_editing_mode() && (modifiers & MODIF_ALT) && button == BUTTON_LEFT &&
        point_in_scene(x, y) && keyframe_editor_) {
        if (keyframe_editor_->press(x, y, (modifiers & MODIF_SHIFT) != 0,
                                    [this](int px, int py) { return keyframe_at(px, py); }))
            return true;
        if (!(modifiers & MODIF_SHIFT) && !ClippingPlane::instance()->is_enabled() &&
            keyframe_editor_->editable_keyframe() >= 0) {
            aim_click_pending_ = true;
            aim_click_x_ = x;
            aim_click_y_ = y;
        }
    }

    // Alt is the clipping-plane drag modifier; it takes precedence over a selection
    // gesture so the plane stays movable while a selection tool is active.
    if (select_mode_ != SelectMode::OFF && button == BUTTON_LEFT && !(modifiers & MODIF_ALT) &&
        point_in_scene(x, y) && current_model()) {
        selecting_ = true;
        select_start_ = select_end_ = vec2(static_cast<float>(x), static_cast<float>(y));
        lasso_.clear();
        lasso_.push_back(select_start_);
        select_action_ = (modifiers & MODIF_CTRL) ? SelectAction::REMOVE
                       : (modifiers & MODIF_SHIFT) ? SelectAction::ADD
                                                   : SelectAction::REPLACE;
        clear_hover();
        update();
        return true;
    }

    // Alt + left-drag rotates the current model, Alt + right-drag moves it. Model
    // manipulation is disabled while the clipping plane is enabled and in Camera Path
    // editing mode (the Camera Path window is open): there Alt belongs to the plane (the
    // Viewer handles it) or to the keyframe handles, whether or not the path is drawn.
    if ((modifiers & MODIF_ALT) && !ClippingPlane::instance()->is_enabled() &&
        !camera_path_editing_mode() &&
        (button == BUTTON_LEFT || button == BUTTON_RIGHT) && point_in_scene(x, y)) {
        Model *model = current_model();
        if (model && model->manipulator()) {
            manipulating_model_ = true;
            model->manipulator()->frame()->action_start();
            clear_hover();
            update();
        }
    }

    return Viewer::mouse_press_event(x, y, button, modifiers);
}

bool MappleViewer::mouse_release_event(int x, int y, int button, int modifiers) {
    // The release belongs to whichever side received the press, even if the pointer
    // has moved over a panel since; otherwise the scene would miss its release.
    const bool captured = mouse_captured_;
    mouse_captured_ = false;
    if (captured)
        return true;
    if (process_op_ != ProcessOp::NONE || show_snapshot_dialog_ || recording_video())
        return true;

    if (tracing_route_ && button == BUTTON_LEFT) {
        tracing_route_ = false;
        if (path_tool_ == PathTool::Aim)
            commit_aim_stroke();
        else if (path_tool_ == PathTool::Flight)
            commit_flight_track();
        else
            commit_ground_route();
        route_stroke_screen_.clear();
        update();
        return true;
    }

    if (button == BUTTON_LEFT && keyframe_editor_ && keyframe_editor_->dragging()) {
        const mapple::KeyframeEditor::DragResult result = keyframe_editor_->release();
        if (result.moved) {
            // Nothing is recorded for the pose: it stays where the user put it, it takes part in a
            // spacing change like every other keyframe between the path's two ends, and a rebuild
            // of the block's settings replaces it like any other pose in its range.
            LOG(INFO) << "keyframe " << result.keyframe + 1
                      << (result.turned ? " turned" : " moved") << " (Ctrl+Z restores it)";
        }
        return true;
    }

    if (manipulating_model_) {
        manipulating_model_ = false;
        Model *model = current_model();
        if (model && model->manipulator())
            model->manipulator()->frame()->action_end();
        update();
    }

    if (selecting_ && button == BUTTON_LEFT) {
        const float dx = static_cast<float>(x) - select_start_.x;
        const float dy = static_cast<float>(y) - select_start_.y;
        const bool moved = std::fabs(dx) > 2.0f || std::fabs(dy) > 2.0f;
        const bool region = select_mode_ == SelectMode::RECT ? moved
                          : select_mode_ == SelectMode::LASSO ? moved && lasso_.size() > 2
                                                              : false;
        if (region) {
            select_end_ = vec2(clamp_scene_coord(x, scene_x_, scene_w_),
                               clamp_scene_coord(y, scene_y_, scene_h_));
            if (select_mode_ == SelectMode::LASSO)
                lasso_.push_back(select_end_);
            pending_region_ = true;
        } else {
            pending_pick_ = true;
            pending_x_ = x;
            pending_y_ = y;
        }
        pending_action_ = select_action_;
        selecting_ = false;
        update();
        return true;
    }

    // An Alt+click that did not become a drag aims the selected keyframe at the surface
    // point under the cursor. The pick itself waits for draw_gui(), like the other
    // deferred picks; a missed click simply does nothing.
    if (aim_click_pending_) {
        aim_click_pending_ = false;
        if (button == BUTTON_LEFT && std::abs(x - aim_click_x_) <= 2 && std::abs(y - aim_click_y_) <= 2 &&
            keyframe_editor_ && keyframe_editor_->editable_keyframe() >= 0 && point_in_scene(x, y)) {
            pending_aim_pick_ = true;
            aim_pick_x_ = x;
            aim_pick_y_ = y;
        }
    }

    return Viewer::mouse_release_event(x, y, button, modifiers);
}

bool MappleViewer::mouse_drag_event(int x, int y, int dx, int dy, int button, int modifiers) {
    set_alt_held((modifiers & MODIF_ALT) != 0);
    if (mouse_captured_ || process_op_ != ProcessOp::NONE || show_snapshot_dialog_ || recording_video())
        return true;

    // Moving turns the press into a gesture (camera orbit here): it is no longer the
    // click that aims the selected keyframe.
    if (aim_click_pending_ &&
        (std::abs(x - aim_click_x_) > 2 || std::abs(y - aim_click_y_) > 2))
        aim_click_pending_ = false;

    if (tracing_route_) {
        const vec2 sample(static_cast<float>(x), static_cast<float>(y));
        const vec2 delta = sample - route_stroke_screen_.back();
        // One GPU pick per ~4 logical pixels keeps the surface sampling smooth
        // without re-rendering the scene for every drag event.
        if (delta.length2() >= 16.0f) {
            route_stroke_screen_.push_back(sample);
            vec3 point;
            if (route_point_at(x, y, point)) {
                route_segment_.push_back(point);
            } else {
                // Leaving the visible surface ends the current segment; the stroke
                // continues as a new route when the drag comes back on it, instead
                // of cutting straight through the gap.
                if (route_segment_.size() >= 2)
                    route_segments_.push_back(route_segment_);
                route_segment_.clear();
            }
        }
        update();
        return true;
    }

    if (keyframe_editor_ && keyframe_editor_->dragging()) {
        keyframe_editor_->drag(x, y);
        update();
        return true;
    }

    if (manipulating_model_) {
        Model *model = current_model();
        if (ClippingPlane::instance()->is_enabled() || camera_path_editing_mode()) {
            // The clipping plane or Camera Path editing took Alt over during this gesture
            // (e.g. Alt+C while the button is held): end the model gesture and let it have
            // the rest of the drag.
            manipulating_model_ = false;
            if (model && model->manipulator())
                model->manipulator()->frame()->action_end();
            update();
        } else {
            if (model && model->manipulator()) {
                auto *frame = model->manipulator()->frame();
                const ivec2 origin = interaction_origin();
                const int cx = x - origin.x, cy = y - origin.y;
                if (button == BUTTON_LEFT)
                    frame->action_rotate(cx, cy, dx, dy, camera(), ManipulatedFrame::NONE);
                else if (button == BUTTON_RIGHT)
                    frame->action_translate(cx, cy, dx, dy, camera(), ManipulatedFrame::NONE);
            }
            update();
            return true;
        }
    }

    if (selecting_) {
        select_end_ = vec2(clamp_scene_coord(x, scene_x_, scene_w_),
                           clamp_scene_coord(y, scene_y_, scene_h_));
        if (select_mode_ == SelectMode::LASSO) {
            const float lx = select_end_.x - lasso_.back().x;
            const float ly = select_end_.y - lasso_.back().y;
            if (lx * lx + ly * ly >= 4.0f) // sample at least ~2 pixels apart
                lasso_.push_back(select_end_);
        }
        update();
        return true;
    }

    return Viewer::mouse_drag_event(x, y, dx, dy, button, modifiers);
}

bool MappleViewer::mouse_free_move_event(int x, int y, int dx, int dy, int modifiers) {
    set_alt_held((modifiers & MODIF_ALT) != 0);
    if (imgui_ && imgui_->wants_mouse()) {
        clear_hover();
        if (keyframe_editor_ && keyframe_editor_->update_hover(-1, -1))
            update();
        return true;
    }
    if (process_op_ != ProcessOp::NONE || show_snapshot_dialog_ || recording_video()) {
        clear_hover();
        if (keyframe_editor_ && keyframe_editor_->update_hover(-1, -1))
            update();
        return true;
    }

    if (show_pick_readout_ && point_in_scene(x, y)) {
        const auto now = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - hover_stamp_);
        if (elapsed.count() >= 50) {
            pending_hover_ = true;
            hover_x_ = x;
            hover_y_ = y;
        }
    } else
        clear_hover();

    // The gizmo's handles highlight under the cursor, independent of the pick
    // readout, so the element a press would grab is visible before the press.
    if (keyframe_editor_) {
        const bool in_scene = point_in_scene(x, y);
        if (keyframe_editor_->update_hover(in_scene ? x : -1, in_scene ? y : -1))
            update();
    }

    return Viewer::mouse_free_move_event(x, y, dx, dy, modifiers);
}

bool MappleViewer::mouse_scroll_event(int x, int y, int dx, int dy) {
    return (imgui_ && imgui_->wants_mouse()) || process_op_ != ProcessOp::NONE ||
           show_snapshot_dialog_ || recording_video() || Viewer::mouse_scroll_event(x, y, dx, dy);
}

bool MappleViewer::key_press_event(int key, int modifiers) {
    // In Camera Path editing mode Alt is the keyframe handles' modifier. It is read from
    // the modifier state of every event rather than from the key's own press/release
    // events: those reach us only while the scene window has the keyboard focus (the
    // menus, and widgets that take the keyboard, consume them), while the modifiers ride
    // along on the mouse events the scene does receive.
    set_alt_held((modifiers & MODIF_ALT) != 0);
    if (imgui_ && imgui_->wants_keyboard())
        return true;

    if (recording_video()) {
        // The progress window owns the keyboard; Esc asks the recording to stop.
        if (key == KEY_ESCAPE && modifiers == 0)
            cancel_video_recording();
        return true;
    }
    if (show_snapshot_dialog_) {
        if (key == KEY_ESCAPE && modifiers == 0)
            show_snapshot_dialog_ = false;
        return true;
    }
    if (process_op_ != ProcessOp::NONE) {
        // A background command owns the slot until it finishes; Esc only asks a
        // cancelable command to stop. Otherwise Esc dismisses the parameter window.
        if (key == KEY_ESCAPE && modifiers == 0) {
            if (process_job_)
                request_process_cancel();
            else
                process_op_ = ProcessOp::NONE;
        }
        return true;
    }
    // The menu advertises 'S' for Snapshot..., so route it to the dialog instead of
    // letting Viewer take its own one-shot snapshot.
    if (key == KEY_S && modifiers == 0) {
        open_snapshot_dialog();
        return true;
    }
    // An armed path tool takes the first Esc; selection mode keeps its own.
    if (key == KEY_ESCAPE && modifiers == 0 && path_tool_ != PathTool::Off) {
        cancel_camera_path_tool();
        return true;
    }
    // A keyframe drag owns Esc while it runs: restore the pose instead of closing.
    if (key == KEY_ESCAPE && modifiers == 0 && keyframe_editor_ && keyframe_editor_->dragging()) {
        keyframe_editor_->cancel();
        update();
        return true;
    }
    // Escape leaves selection mode, then clears the measurement. With neither active
    // it would close the window, so ask first: the meanings are easy to confuse.
    if (key == KEY_ESCAPE && modifiers == 0) {
        if (select_mode_ != SelectMode::OFF) {
            cancel_selection_gesture();
            pending_mode_ = true;
            pending_select_mode_ = SelectMode::OFF;
        } else if (measure_armed_ || measure_point_count_ > 0) {
            clear_measurement();
        } else {
            // The question is asked on the next frame, not inside this key callback.
            request_close_confirmation();
        }
        return true;
    }
    if (key == KEY_DELETE && modifiers == 0) {
        if (selection_count() > 0)
            confirm_delete_selected();
        return true;
    }
    if (key == KEY_A && modifiers == MODIF_CTRL) {
        pending_command_ = SelectCommand::SELECT_ALL;
        return true;
    }
    if (key == KEY_I && modifiers == MODIF_CTRL) {
        pending_command_ = SelectCommand::INVERT_SELECTION;
        return true;
    }
    // Camera-path shortcuts; the base Viewer no longer owns an interpolator or these keys.
    if (modifiers == MODIF_ALT && key == KEY_K) {
        add_camera_keyframe();
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_Z) {
        undo_camera_path();
        return true;
    }
    if (modifiers == MODIF_ALT && key == KEY_D) {
        clear_camera_path();
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_K) {
        toggle_camera_path_playback();
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_T) {
        set_camera_path_visible(!show_camera_path_);
        return true;
    }

    return Viewer::key_press_event(key, modifiers);
}

bool MappleViewer::key_release_event(int key, int modifiers) {
    // See key_press_event(): the Alt state comes from the event's modifiers.
    set_alt_held((modifiers & MODIF_ALT) != 0);
    return (imgui_ && imgui_->wants_keyboard()) || Viewer::key_release_event(key, modifiers);
}

bool MappleViewer::char_input_event(unsigned int codepoint) {
    return (imgui_ && imgui_->wants_keyboard()) || Viewer::char_input_event(codepoint);
}

bool MappleViewer::focus_event(bool focused) {
    if (!focused) {
        set_alt_held(false);   // no key releases reach us once the focus is gone
        cancel_path_gesture();
        if (manipulating_model_) {
            manipulating_model_ = false;
            Model *model = current_model();
            if (model && model->manipulator())
                model->manipulator()->frame()->action_end();
        }
        cancel_selection_gesture();
        pending_pick_ = pending_region_ = pending_hover_ = false;
        clear_hover();
    }
    return Viewer::focus_event(focused);
}

void MappleViewer::draw_gui() {
    if (process_job_)
        poll_process_job();

    // A recording owns the scene for the same reason a background job does: nothing
    // may change the model, the appearance or the camera while frames are written.
    const bool recording = recording_video();
    if (!recording)
        process_pending_work();
    // A background job owns the model; its finalize step updates the UI after it ends.
    if (!recording && !process_job_)
        update_ui();

    // The UI stays laid out in both cases but inert. Snapshot and video capture drop
    // the UI overlays before rendering their frame, so none of it reaches the output.
    const bool busy = recording || process_job_ != nullptr;
    if (busy)
        ImGui::BeginDisabled();
    draw_menu_bar();
    if (busy)
        ImGui::EndDisabled();

    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const float x = viewport->Pos.x;
    const float y = viewport->Pos.y + menu_height_;
    const float w = viewport->Size.x;
    const float h = std::max(0.0f, viewport->Size.y - menu_height_);

    const float toolbar_height = ImGui::GetFrameHeight() + 8.0f;
    const float status_height = ImGui::GetTextLineHeight() + 8.0f;

    if (busy)
        ImGui::BeginDisabled();
    draw_toolbar(x, y, w, toolbar_height);
    if (busy)
        ImGui::EndDisabled();

    if (recording) {
        draw_status_bar(x, y + h - status_height, w, status_height);
        draw_panels(x, y + toolbar_height, w, std::max(0.0f, h - toolbar_height - status_height));
        draw_record_progress();
        return;
    }

    if (process_job_) {
        // The panels keep their place so the UI does not jump; the model ones are
        // drawn disabled by draw_panels() because the worker owns the model. The
        // status bar shows the command's progress instead of the counts.
        draw_status_bar(x, y + h - status_height, w, status_height);
        draw_panels(x, y + toolbar_height, w, std::max(0.0f, h - toolbar_height - status_height));
        return;
    }

    draw_status_bar(x, y + h - status_height, w, status_height);
    draw_panels(x, y + toolbar_height, w, std::max(0.0f, h - toolbar_height - status_height));

    draw_about_window();
    draw_process_dialog();
    draw_snapshot_dialog();
    // The camera-path and property windows are non-modal, so they stay out while a
    // modal dialog owns the screen; their state is untouched.
    if (process_op_ == ProcessOp::NONE && !show_snapshot_dialog_) {
        draw_properties_window();
        draw_animation_window();
    }
}

//------------------------------------------------------------------------
// Selection
//------------------------------------------------------------------------

bool MappleViewer::point_in_scene(int x, int y) const {
    return scene_w_ > 0 && scene_h_ > 0 &&
           x >= scene_x_ && x < scene_x_ + scene_w_ &&
           y >= scene_y_ && y < scene_y_ + scene_h_;
}

void MappleViewer::set_select_mode(SelectMode mode) {
    if (mode == select_mode_)
        return;
    if (mode != SelectMode::OFF && measure_armed_)
        clear_measurement(); // an unfinished measurement would keep eating the clicks
    cancel_selection_gesture();
    // The selection display outlives the tool: switching modes (including Off) only
    // changes how the pointer interacts with the scene. Only an empty selection or
    // Clear Selection restores the drawable's own appearance.
    clear_hover();
    if (mode != SelectMode::OFF) {
        Model *model = current_model();
        if (model && has_any_selection(model))
            refresh_selection_display(model);
    }
    select_mode_ = mode;
    update();
}

void MappleViewer::process_pending_work() {
    if (pending_mode_) {
        pending_mode_ = false;
        set_select_mode(pending_select_mode_);
    }

    if (pending_command_ != SelectCommand::NONE) {
        const SelectCommand command = pending_command_;
        pending_command_ = SelectCommand::NONE;
        switch (command) {
            case SelectCommand::SELECT_ALL:
                select_all_primitives();
                break;
            case SelectCommand::CLEAR_SELECTION:
                clear_selection();
                break;
            case SelectCommand::INVERT_SELECTION:
                invert_selection();
                break;
            case SelectCommand::DELETE_SELECTION:
                delete_selected_primitives();
                break;
            case SelectCommand::NONE:
                break;
        }
    }

    if (pending_pick_) {
        pending_pick_ = false;
        const int x = pending_x_, y = pending_y_;
        perform_selection(x, y, pending_action_);
    } else if (pending_region_) {
        pending_region_ = false;
        select_region(pending_action_);
        lasso_.clear();
    }

    if (pending_measure_pick_) {
        pending_measure_pick_ = false;
        measure_click(measure_pick_x_, measure_pick_y_);
    }

    if (pending_aim_pick_) {
        pending_aim_pick_ = false;
        aim_selected_keyframe_at(aim_pick_x_, aim_pick_y_);
    }

    if (pending_hover_) {
        pending_hover_ = false;
        update_hover(hover_x_, hover_y_);
    }
}

void MappleViewer::cancel_selection_gesture() {
    selecting_ = false;
    select_start_ = select_end_ = vec2(0);
    lasso_.clear();
}

void MappleViewer::perform_selection(int x, int y, SelectAction action) {
    Model *model = current_model();
    if (!model || !point_in_scene(x, y))
        return;

    if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (!select)
            select = cloud->add_vertex_property<bool>("v:select", false);
        if (!point_picker_)
            point_picker_.reset(new PointCloudPicker(camera()));
        const PointCloud::Vertex vertex = point_picker_->pick_vertex(cloud, x, y);
        if (action == SelectAction::REPLACE)
            for (auto v : cloud->vertices())
                select[v] = false;
        if (vertex.is_valid() && !cloud->is_deleted(vertex))
            select[vertex] = action != SelectAction::REMOVE;
        finish_selection_change(model);
        update();
    } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (!select)
            select = mesh->add_face_property<bool>("f:select", false);
        if (!mesh_picker_)
            mesh_picker_.reset(new SurfaceMeshPicker(camera()));
        const SurfaceMesh::Face face = mesh_picker_->pick_face(mesh, x, y);
        if (action == SelectAction::REPLACE)
            for (auto f : mesh->faces())
                select[f] = false;
        if (face.is_valid() && !mesh->is_deleted(face))
            select[face] = action != SelectAction::REMOVE;
        finish_selection_change(model);
        update();
    }
}

void MappleViewer::select_region(SelectAction action) {
    Model *model = current_model();
    if (!model)
        return;

    const bool deselect = action == SelectAction::REMOVE;
    if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (!select)
            select = cloud->add_vertex_property<bool>("v:select", false);
        if (!point_picker_)
            point_picker_.reset(new PointCloudPicker(camera()));
        if (action == SelectAction::REPLACE)
            for (auto v : cloud->vertices())
                select[v] = false;
        if (select_mode_ == SelectMode::LASSO && lasso_.size() >= 3)
            point_picker_->pick_vertices(cloud, Polygon2(lasso_.begin(), lasso_.end()), deselect);
        else {
            const Rect rect(select_start_.x, select_end_.x, select_start_.y, select_end_.y);
            point_picker_->pick_vertices(cloud, rect, deselect);
        }
        finish_selection_change(model);
        update();
        LOG(INFO) << selection_count() << " of " << cloud->n_vertices() << " points selected";
    } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (!select)
            select = mesh->add_face_property<bool>("f:select", false);
        if (!mesh_picker_)
            mesh_picker_.reset(new SurfaceMeshPicker(camera()));
        std::vector<SurfaceMesh::Face> faces;
        // Mesh regions select what is on screen: the picker rasterizes the face drawable
        // and keeps faces that own a pixel inside the region, so hidden faces stay out and
        // faces crossing the region boundary are still selected.
        if (select_mode_ == SelectMode::LASSO && lasso_.size() >= 3)
            faces = mesh_picker_->pick_faces(mesh, Polygon2(lasso_.begin(), lasso_.end()));
        else {
            const Rect rect(select_start_.x, select_end_.x, select_start_.y, select_end_.y);
            faces = mesh_picker_->pick_faces(mesh, rect);
        }
        if (action == SelectAction::REPLACE)
            for (auto f : mesh->faces())
                select[f] = false;
        for (auto f : faces)
            select[f] = !deselect;
        finish_selection_change(model);
        update();
        LOG(INFO) << selection_count() << " of " << mesh->n_faces() << " faces selected";
    }
}

void MappleViewer::select_all_primitives() {
    Model *model = current_model();
    if (!model)
        return;
    if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (!select)
            select = cloud->add_vertex_property<bool>("v:select", false);
        for (auto v : cloud->vertices())
            select[v] = true;
    } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (!select)
            select = mesh->add_face_property<bool>("f:select", false);
        for (auto f : mesh->faces())
            select[f] = true;
    } else
        return;
    if (select_mode_ == SelectMode::OFF)
        set_select_mode(SelectMode::CLICK);
    finish_selection_change(model);
    update();
}

void MappleViewer::clear_selection() {
    Model *model = current_model();
    if (!model)
        return;
    if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (select)
            for (auto v : cloud->vertices())
                select[v] = false;
    } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (select)
            for (auto f : mesh->faces())
                select[f] = false;
    }
    finish_selection_change(model);
    update();
}
void MappleViewer::invert_selection() {
    Model *model = current_model();
    if (!model)
        return;
    if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (!select)
            select = cloud->add_vertex_property<bool>("v:select", false);
        for (auto v : cloud->vertices())
            select[v] = !select[v];
    } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (!select)
            select = mesh->add_face_property<bool>("f:select", false);
        for (auto f : mesh->faces())
            select[f] = !select[f];
    } else
        return;
    if (select_mode_ == SelectMode::OFF)
        set_select_mode(SelectMode::CLICK);
    finish_selection_change(model);
    update();
}

bool MappleViewer::confirm_close() {
    return dialog::message("Quit Mapple", "Close Mapple?", dialog::Choice::yes_no,
                           dialog::Type::question) == dialog::Response::yes;
}

void MappleViewer::confirm_delete_selected() {
    const std::size_t count = selection_count();
    if (count == 0)
        return;
    Model *model = current_model();
    const bool mesh = dynamic_cast<SurfaceMesh *>(model) != nullptr;
    const std::string message = "Delete " + std::to_string(count) +
                                (mesh ? " selected faces?" : " selected points?");
    const dialog::Response response =
            dialog::message("Delete selection", message, dialog::Choice::yes_no, dialog::Type::question);
    if (response == dialog::Response::yes)
        pending_command_ = SelectCommand::DELETE_SELECTION;
}

void MappleViewer::delete_selected_primitives() {
    Model *model = current_model();
    if (!model)
        return;

    std::size_t count = 0;
    if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (select) {
            std::vector<SurfaceMesh::Face> doomed;
            for (auto f : mesh->faces())
                if (select[f])
                    doomed.push_back(f);
            for (auto f : doomed)
                mesh->delete_face(f);
            count = doomed.size();
            if (count) {
                mesh->collect_garbage();
                if (mesh->manipulator())
                    mesh->manipulator()->reset();
                // Topology changed: every drawable (faces, edges, borders, vertices)
                // still holds the old buffers until the renderer is invalidated.
                if (mesh->renderer())
                    mesh->renderer()->update();
                LOG(INFO) << count << " faces deleted";
            }
        }
    } else if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (select) {
            std::vector<PointCloud::Vertex> doomed;
            for (auto v : cloud->vertices())
                if (select[v])
                    doomed.push_back(v);
            for (auto v : doomed)
                cloud->delete_vertex(v);
            count = doomed.size();
            if (count) {
                cloud->collect_garbage();
                if (cloud->manipulator())
                    cloud->manipulator()->reset();
                if (cloud->renderer())
                    cloud->renderer()->update();
                LOG(INFO) << count << " points deleted";
            }
        }
    }

    if (count) {
        refresh_selection_after_model_change(model);
        finish_selection_change(model);
        clear_hover();
        update();
    }
}

std::size_t MappleViewer::selection_count() {
    Model *model = current_model();
    if (!model)
        return 0;
    if (!selection_count_dirty_ && counted_model_ == model)
        return selected_count_;

    counted_model_ = model;
    selection_count_dirty_ = false;
    std::size_t count = 0;
    if (auto *cloud = dynamic_cast<PointCloud *>(model)) {
        auto select = cloud->get_vertex_property<bool>("v:select");
        if (select)
            for (auto v : cloud->vertices())
                if (select[v])
                    ++count;
    } else if (auto *mesh = dynamic_cast<SurfaceMesh *>(model)) {
        auto select = mesh->get_face_property<bool>("f:select");
        if (select)
            for (auto f : mesh->faces())
                if (select[f])
                    ++count;
    }
    selected_count_ = count;
    return count;
}

void MappleViewer::refresh_selection_after_model_change(Model *model) {
    SelectionTarget target;
    if (!selection_target(model, target))
        return;
    // An empty selection clears the mask without a size check, so only a model that
    // still has selected elements needs its drawable rebuilt here.
    if (!has_any_selection(model))
        return;
    const bool parts = target.drawables.size() > 1;
    for (Drawable *drawable : target.drawables) {
        // A part rebuilds its own share of the mesh through its update function; a single
        // drawable is re-extracted from the model.
        if (parts)
            drawable->update();
        else
            buffer::update(model, drawable);
    }
}

void MappleViewer::refresh_selection_display(Model *model) {
    SelectionTarget target;
    if (!selection_target(model, target))
        return;

    // Selection is an overlay: the drawable keeps its own coloring and the mask
    // tints the elements marked in f:select/v:select. An empty selection drops the
    // mask, which restores the drawable's appearance without touching its state.
    const bool has_selection = has_any_selection(model);
    const bool has_primitives = !model->points().empty();
    // A mesh drawn with material parts is one drawable per part; a plain mesh has one.
    const bool parts = target.drawables.size() > 1;

    for (Drawable *drawable : target.drawables) {
        // A new (e.g. duplicated) model's single drawable has no primitives yet; the mask
        // is sized per existing primitive, so extract the geometry before applying it.
        if (!parts && has_selection && has_primitives &&
            drawable->num_vertices() == 0 && drawable->num_indices() == 0)
            buffer::update(model, drawable);

        drawable->set_highlight_property(target.location, has_selection ? target.property : "");
        if (parts)
            update_part_highlight_mask(static_cast<SurfaceMesh *>(model),
                                       static_cast<TrianglesDrawable *>(drawable));
        else
            buffer::update_highlight_mask(model, drawable);
    }

    update();
}

void MappleViewer::finish_selection_change(Model *model) {
    if (!model)
        return;
    refresh_selection_display(model);
    invalidate_selection_count();
}

void MappleViewer::forget_model(Model *model) {
    if (!model)
        return;
    if (hover_model_ == model)
        clear_hover();
    scalar_styles_.erase(model);
    highlight_ranges_.erase(model);
    texture_styles_.erase(model);
    vector_fields_.erase(model);
    vector_field_scales_.erase(model);
    active_drawables_.erase(model);
    model_selection_.erase(model);
    if (model_selection_anchor_ == model)
        model_selection_anchor_ = nullptr;
    if (renaming_model_ == model)
        renaming_model_ = nullptr;
    if (counted_model_ == model) {
        counted_model_ = nullptr;
        selection_count_dirty_ = true;
    }
    // The properties window remembers which model it shows; that pointer must not survive
    // the model it names.
    if (properties_model_ == model)
        properties_model_ = nullptr;
}

//------------------------------------------------------------------------
// Distance measurement
//------------------------------------------------------------------------

void MappleViewer::arm_measure() {
    if (measure_armed_) {
        clear_measurement();
        return;
    }
    // Exclusive with the other scene gestures it would compete with for the press.
    cancel_camera_path_tool();
    if (select_mode_ != SelectMode::OFF)
        set_select_mode(SelectMode::OFF);
    clear_measurement(); // a new measurement replaces the previous one
    measure_armed_ = true;
    LOG(INFO) << "measure tool armed: click two points on a visible model surface";
    update();
}

void MappleViewer::measure_click(int x, int y) {
    if (!measure_armed_) // the tool was disarmed between the press and this frame
        return;
    const PickResult hit = pick(x, y);
    if (!hit) {
        LOG(WARNING) << "a measurement point has to be on a visible model surface";
        return;
    }
    if (measure_point_count_ == 0) {
        measure_start_ = hit.position;
        measure_point_count_ = 1;
    } else {
        measure_end_ = hit.position;
        measure_point_count_ = 2;
        measure_distance_ = static_cast<float>((measure_end_ - measure_start_).length());
        measure_armed_ = false; // one shot: the second point completes the measurement
        LOG(INFO) << "distance between the two picked points: " << measure_distance_;
    }
    update();
}

void MappleViewer::clear_measurement() {
    measure_armed_ = false;
    measure_point_count_ = 0;
    measure_distance_ = 0.0f;
    update();
}

//------------------------------------------------------------------------
// Hover readout
//------------------------------------------------------------------------

void MappleViewer::update_hover(int x, int y) {
    hover_stamp_ = std::chrono::steady_clock::now();
    if (!show_pick_readout_ || !point_in_scene(x, y) || selecting_) {
        clear_hover();
        return;
    }

    const PickResult result = pick(x, y);
    if (!result || !result.drawable) {
        clear_hover();
        return;
    }

    // The hover cue is the picked face itself, filled as an overlay. It never touches
    // the drawable's highlight mask, so a selection (or a range configured in the
    // Rendering panel) keeps its tint while the pointer moves.
    std::vector<vec3> face;
    if (select_mode_ == SelectMode::CLICK && result.drawable->type() == Drawable::DT_TRIANGLES) {
        auto *mesh = dynamic_cast<SurfaceMesh *>(result.model.get());
        if (mesh) {
            SurfaceMesh::Face f;
            if (result.face_index >= 0)
                f = SurfaceMesh::Face(result.face_index);
            else
                f = face_from_primitive(mesh, result.primitive);
            if (f.is_valid() && !mesh->is_deleted(f)) {
                // Tessellate like the renderer does; a fan could stray outside a
                // concave face.
                Tessellator tessellator;
                tessellator.begin_polygon(mesh->compute_face_normal(f));
                tessellator.set_winding_rule(Tessellator::WINDING_NONZERO);
                tessellator.begin_contour();
                for (auto h : mesh->halfedges(f))
                    tessellator.add_vertex(mesh->position(mesh->target(h)));
                tessellator.end_contour();
                tessellator.end_polygon();
                const auto &vertices = tessellator.vertices();
                for (const auto &triangle : tessellator.elements())
                    for (unsigned int i : triangle)
                        face.emplace_back(vertices[i]->data());
            }
        }
    }

    bool changed = (face != hover_face_);
    hover_face_.swap(face);
    hover_model_ = result.model.get();

    const std::string name = result.model ? file_system::simple_name(result.model->name()) : "drawable";
    char buffer[256];
    if (result.drawable->type() == Drawable::DT_TRIANGLES && result.face_index >= 0)
        std::snprintf(buffer, sizeof(buffer), "%s | face %d | (%.4f, %.4f, %.4f)", name.c_str(),
                      result.face_index, result.position.x, result.position.y, result.position.z);
    else if (result.drawable->type() == Drawable::DT_POINTS)
        std::snprintf(buffer, sizeof(buffer), "%s | point %u | (%.4f, %.4f, %.4f)", name.c_str(),
                      result.primitive, result.position.x, result.position.y, result.position.z);
    else
        std::snprintf(buffer, sizeof(buffer), "%s | (%.4f, %.4f, %.4f)", name.c_str(),
                      result.position.x, result.position.y, result.position.z);
    if (hover_text_ != buffer) {
        hover_text_ = buffer;
        changed = true;
    }

    if (changed)
        update();
}

void MappleViewer::clear_hover() {
    bool changed = !hover_face_.empty();
    hover_face_.clear();
    hover_model_ = nullptr;
    if (!hover_text_.empty()) {
        hover_text_.clear();
        changed = true;
    }
    if (changed)
        update();
}

void MappleViewer::append_selection_overlay(std::vector<graphics::DrawCommand> &commands) const {
    if (!selecting_)
        return;
    int fw_px = 0, fh_px = 0;
    framebuffer_size(fw_px, fh_px);
    const unsigned fw = static_cast<unsigned>(fw_px);
    const unsigned fh = static_cast<unsigned>(fh_px);
    if (fw == 0 || fh == 0)
        return;

    // Mouse coordinates are logical window units; the overlay draws in framebuffer
    // pixels, and a one-logical-pixel ribbon is dpi device pixels wide.
    const float dpi = dpi_scaling();
    const vec4 color = setting::highlight_color;

    if (select_mode_ == SelectMode::RECT) {
        // Place the wire on texel centers (see Viewer's zoom-region hint) so the
        // thin outline resolves to a solid color along both shared boundaries.
        const Rect rect((std::min(select_start_.x, select_end_.x) + 0.5f) * dpi,
                        (std::max(select_start_.x, select_end_.x) + 0.5f) * dpi,
                        (std::min(select_start_.y, select_end_.y) + 0.5f) * dpi,
                        (std::max(select_start_.y, select_end_.y) + 0.5f) * dpi);
        commands.push_back(graphics::shape::draw_quad_filled(
                rect, vec4(color.x, color.y, color.z, 0.15f), fw, fh));
        commands.push_back(graphics::shape::draw_quad_wire(rect, color, fw, fh, dpi));
    } else if (select_mode_ == SelectMode::LASSO && lasso_.size() >= 2) {
        std::vector<vec2> segments;
        segments.reserve(lasso_.size() * 2 + 2);
        for (std::size_t i = 1; i < lasso_.size(); ++i) {
            segments.emplace_back(lasso_[i - 1] * dpi);
            segments.emplace_back(lasso_[i] * dpi);
        }
        // Close the loop: the picker treats the points as a polygon, so show the
        // segment that joins the last point back to the first.
        segments.emplace_back(lasso_.back() * dpi);
        segments.emplace_back(lasso_.front() * dpi);
        commands.push_back(graphics::shape::draw_lines_2d(segments, color, fw, fh, dpi));
    }
}

void MappleViewer::append_hover_overlay(std::vector<graphics::DrawCommand> &commands) const {
    if (hover_face_.empty())
        return;
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    if (fw <= 0 || fh <= 0)
        return;

    // The face is submitted in world space with the camera's transform, so the GPU
    // projects it exactly like the scene triangles it covers. Projecting on the CPU
    // and submitting NDC positions differs by float rounding, which at grazing
    // angles and large coordinates is enough to lose the depth test on Vulkan.
    // The depth is then pulled slightly toward the eye by the same relative gap
    // (0.3% of 1 - z) that separates coplanar edges from filled faces; this never
    // writes scene depth or picking IDs.
    constexpr float gap = 0.003f;
    mat4 mvp = camera()->model_view_projection_matrix();
    for (int col = 0; col < 4; ++col)
        mvp(2, col) = (1.0f + gap) * mvp(2, col) - gap * mvp(3, col);

    const vec4 tint(setting::highlight_color.xyz(), 0.35f);
    std::vector<graphics::Vertex> vertices;
    vertices.reserve(hover_face_.size());
    for (const auto &p : hover_face_) {
        graphics::Vertex vertex;
        vertex.position = p;
        vertex.color = tint;
        vertices.push_back(vertex);
    }
    graphics::DrawCommand result;
    result.geometry = std::make_shared<graphics::Geometry>(std::move(vertices));
    result.model_view_projection = mvp;
    result.overlay = result.overlay_depth_test = true;
    commands.push_back(std::move(result));
}

void MappleViewer::append_measure_overlay(std::vector<graphics::DrawCommand> &commands) const {
    if (measure_point_count_ == 0)
        return;
    int fw_px = 0, fh_px = 0;
    framebuffer_size(fw_px, fh_px);
    const unsigned fw = static_cast<unsigned>(fw_px);
    const unsigned fh = static_cast<unsigned>(fh_px);
    if (fw == 0 || fh == 0)
        return;

    // Pure blue, distinct from the red selection/hover highlight. Same coordinate
    // contract as the selection overlay: logical values in, framebuffer pixels out.
    const float dpi = dpi_scaling();
    const vec4 color(0.0f, 0.0f, 1.0f, 1.0f);
    auto project = [this, dpi](const vec3 &point, vec2 &screen) {
        vec2 logical;
        if (!project_to_screen(camera(), point, logical))
            return false;
        screen = logical * dpi;
        return true;
    };

    vec2 start, end;
    const bool start_visible = project(measure_start_, start);
    const bool end_visible = measure_point_count_ == 2 && project(measure_end_, end);
    if (start_visible && end_visible)
        commands.push_back(graphics::shape::draw_lines_2d({start, end}, color, fw, fh, 2.0f * dpi));

    auto marker = [&commands, color, fw, fh, dpi](const vec2 &at) {
        const float half = 3.5f * dpi;
        commands.push_back(graphics::shape::draw_quad_filled(
                Rect(at.x - half, at.x + half, at.y - half, at.y + half), color, fw, fh));
    };
    if (start_visible)
        marker(start);
    if (end_visible)
        marker(end);

    // Once the second point is set, print the distance at the middle of the segment.
    if (start_visible && end_visible && measure_point_count_ == 2) {
        if (!measure_text_engine_ && !measure_text_font_tried_) {
            measure_text_font_tried_ = true;
            try {
                std::unique_ptr<graphics::TextLayoutEngine> engine(new graphics::TextLayoutEngine);
                engine->add_font(file_system::append_path(resource::directory(),
                                                          "fonts/en_Roboto-Medium.ttf"));
                measure_text_engine_ = std::move(engine);
            } catch (const std::exception &e) {
                LOG(WARNING) << "distance label font unavailable: " << e.what();
            }
        }
        if (measure_text_engine_) {
            char label[64];
            std::snprintf(label, sizeof(label), "%.4f", measure_distance_);
            const vec2 center = 0.5f * (start + end);
            graphics::TextOptions options;
            options.size = 18.0f * dpi;
            options.color = color;
            // Center the ink bounds, not the line box, on the segment midpoint.
            graphics::TextLayout measured = measure_text_engine_->layout(label, fw, fh, options);
            options.x = center.x - 0.5f * (measured.bounds.x_min() + measured.bounds.x_max());
            options.y = center.y - 0.5f * (measured.bounds.y_min() + measured.bounds.y_max());
            graphics::TextLayout laid_out = measure_text_engine_->layout(label, fw, fh, options);
            commands.insert(commands.end(), laid_out.commands.begin(), laid_out.commands.end());
        }
    }
}

void MappleViewer::append_scene_axes_overlay(std::vector<graphics::DrawCommand> &commands) const {
    // A path on screen is a path being planned or edited, and one of its choices is which
    // way its up points: the reference for that answer is the three world axes through the
    // scene's center, the in-scene counterpart of the corner triad the Viewer draws elsewhere.
    // Replaying and recording show the scene alone, as they do with the glyphs, the polyline and
    // the aim segments: the triad is drawn again by itself once the path stops or the recording
    // ends, because it is rebuilt here every frame rather than switched off.
    if (!show_camera_path_ || (kfi_ && (kfi_->is_interpolation_started() || recording_video())))
        return;
    int fw_px = 0, fh_px = 0;
    framebuffer_size(fw_px, fh_px);
    const auto fw = static_cast<unsigned>(fw_px);
    const auto fh = static_cast<unsigned>(fh_px);
    if (fw == 0 || fh == 0)
        return;

    // The very box the up rule resolves from, so the triad and the window's readout describe
    // one scene; while no model was measured the camera's own scene parameters stand in.
    const Box3 box = camera_path_ ? camera_path_->scene_box() : Box3();
    const float reach = box.is_valid() ? 0.5f * std::max({box.range(0), box.range(1), box.range(2)})
                                       : camera()->scene_radius();
    if (!(reach > 0.0f) || !std::isfinite(reach))
        return;
    const vec3 center = box.is_valid() ? box.center() : camera()->scene_center();

    const vec3 axes[3] = {vec3(1.0f, 0.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f), vec3(0.0f, 0.0f, 1.0f)};
    // The gizmo arrows' colors, so the reference and the arrows that move a keyframe read
    // as one set.
    const vec3 axis_colors[3] = {vec3(1.0f, 0.0f, 0.0f),
                                 vec3(0.0f, 1.0f, 0.0f),
                                 vec3(0.0f, 0.0f, 1.0f)};
    const vec3 tail_color(0.5f);

    // The three axes share one command: the line helper colors every segment on its own.
    // Each is a full line through the center, the far half dimmed so the bright arm and its
    // head still say which way the axis points.
    const vec3 view = camera()->view_direction();
    const float head = 0.1f * reach;
    std::vector<vec3> segments, colors;
    for (int i = 0; i < 3; ++i) {
        const vec3 &axis = axes[i];
        const vec3 tip = center + axis * reach;
        segments.insert(segments.end(), {center - axis * reach, center, center, tip});
        colors.insert(colors.end(), 2, tail_color);
        colors.insert(colors.end(), 2, axis_colors[i]);
        // An arrowhead seen end-on is a blob: its wings need the axis to have a screen side.
        vec3 side = cross(axis, view);
        if (side.length2() > 1e-8f) {
            side = normalize(side) * (head * 0.5f);
            const vec3 back = tip - axis * head;
            segments.insert(segments.end(), {tip, back + side, tip, back - side});
            colors.insert(colors.end(), 4, axis_colors[i]);
        }
    }

    graphics::DrawCommand command = graphics::shape::draw_lines_3d(
            segments, colors, camera()->model_view_projection_matrix(), fw, fh,
            2.5f * dpi_scaling());
    // Occluded like the geometry around it, so the triad lies in the scene rather than over
    // it. It stays thin and translucent because it is a cue for the axes' directions, never
    // something to place or move a keyframe by.
    command.overlay_depth_test = true;
    command.color = vec4(1.0f, 1.0f, 1.0f, 0.7f);
    commands.push_back(command);
}

void MappleViewer::append_path_stroke_overlay(std::vector<graphics::DrawCommand> &commands) const {
    const bool stroke = tracing_route_ && route_stroke_screen_.size() >= 2;
    if (!stroke)
        return;
    int fw_px = 0, fh_px = 0;
    framebuffer_size(fw_px, fh_px);
    const unsigned fw = static_cast<unsigned>(fw_px);
    const unsigned fh = static_cast<unsigned>(fh_px);
    if (fw == 0 || fh == 0)
        return;

    // Same coordinate contract as the selection overlay: logical units in, a
    // one-logical-pixel ribbon in framebuffer pixels out.
    const float dpi = dpi_scaling();
    if (stroke) {
        std::vector<vec2> segments;
        segments.reserve(route_stroke_screen_.size() * 2);
        for (std::size_t i = 1; i < route_stroke_screen_.size(); ++i) {
            segments.emplace_back(route_stroke_screen_[i - 1] * dpi);
            segments.emplace_back(route_stroke_screen_[i] * dpi);
        }
        commands.push_back(graphics::shape::draw_lines_2d(segments, setting::highlight_color, fw, fh, dpi));
    }
}

void MappleViewer::append_manipulator_frame(std::vector<graphics::DrawCommand> &commands) const {
    // Every visible model with a pending transformation shows its box, so several
    // manipulated models can be seen at once. The box is only that indicator: Alt, the
    // clipping plane and the Camera Path window do not change it.
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    if (fw <= 0 || fh <= 0)
        return;
    for (const auto &model : models()) {
        if (!model || !model->renderer() || !model->renderer()->is_visible())
            continue;
        Manipulator *manipulator = model->manipulator();
        if (!manipulator || manipulator->matrix() == mat4::identity())
            continue;
        graphics::DrawCommand command = manipulator->draw_frame(camera(), fw, fh, dpi_scaling());
        if (command.geometry)
            commands.push_back(command);
    }
}
