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


#include "paint_canvas.h"

#include <algorithm>
#include <limits>
#include <typeinfo>
#include <stdexcept>

#include <QKeyEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QApplication>
#include <QClipboard>
#include <QStatusBar>

#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/graph.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/drawable_renderer.h>
#include <easy3d/renderer/render_device.h>
#include <easy3d/renderer/backends/opengl/opengl_util.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/renderer/frustum.h>
#include <easy3d/renderer/backends/clipping.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/keyframe_interpolator.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/buffer.h>
#include <easy3d/util/resource.h>
#include <easy3d/gui/picker_point_cloud.h>
#include <easy3d/gui/picker_surface_mesh.h>
#include <easy3d/gui/picker_model.h>
#include <easy3d/gui/picker.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/string.h>
#include <easy3d/util/line_stream.h>
#include <easy3d/util/dialog.h>
#include <easy3d/util/setting.h>

#include "main_window.h"
#include "walk_through.h"


using namespace easy3d;

static struct Init {
    Init() { setting::background_color = vec4(1, 1, 1, 1); }
} init;


namespace {

    // Qt leaves an already-current paint context alone; other callers' contexts and
    // offscreen acquisitions are restored or released even when rendering throws.
    class CurrentContextGuard {
    public:
        explicit CurrentContextGuard(QOpenGLWidget *widget)
            : widget_(widget), previous_(QOpenGLContext::currentContext()),
              previous_surface_(previous_ ? previous_->surface() : nullptr),
              acquired_(previous_ != widget_->context()) {
            if (acquired_) {
                widget_->makeCurrent();
                if (QOpenGLContext::currentContext() != widget_->context())
                    throw std::runtime_error("could not make the Qt OpenGL context current");
            }
        }

        ~CurrentContextGuard() {
            if (acquired_)
                widget_->doneCurrent();
            if (previous_ && previous_surface_ && QOpenGLContext::currentContext() != previous_)
                previous_->makeCurrent(previous_surface_);
        }

    private:
        QOpenGLWidget *widget_;
        QOpenGLContext *previous_;
        QSurface *previous_surface_;
        bool acquired_;
    };

    // Light-space data for the declarative shadow frame. Mapple-Qt has no access to
    // Viewer's private effect builder, so it assembles the same portable commands here.
    struct SettingsShadowFrame {
        mat4 shadow_matrix;
        std::vector<vec3> background_corners;
        vec4 background_color = vec4(0);
        unsigned shadow_map_size = 1024;
        float darkness = 0;
        float softness = 0;
        float light_near = 1;
        float light_far = 2;
    };

    bool compute_settings_shadow_frame(const Camera &camera, const ShadowSettings &settings,
                                       SettingsShadowFrame &data) {
        if (!settings.enabled)
            return false;

        Frustum camera_frustum(Frustum::PERSPECTIVE);
        camera_frustum.set_perspective(float(camera.field_of_view()) + 0.2f,
                                       float(camera.aspect_ratio()),
                                       float(camera.z_near()), float(camera.z_far()));
        const vec3 &position = camera.position();
        camera_frustum.orient(position, position + camera.view_direction(), camera.up_vector());

        Frustum light_frustum(Frustum::PERSPECTIVE);
        const vec3 &center = camera.scene_center();
        const mat3 transform = transform::normal_matrix(inverse(camera.model_view_matrix()));
        vec3 direction = normalize(transform * vec3(-vec3(setting::light_position)));
        const float radius = camera.scene_radius();
        const vec3 light_position = center - direction * radius * std::max(1.1f, settings.light_distance);
        light_frustum.orient(light_position, center, transform * vec3(0, 1, 0));

        float max_z = -std::numeric_limits<float>::max();
        float min_z = std::numeric_limits<float>::max();
        const mat4 light_view = light_frustum.view_matrix();
        const vec4 center_in_light = light_view * vec4(center, 1.0f);
        max_z = std::max(max_z, center_in_light.z + radius);
        min_z = std::min(min_z, center_in_light.z - radius);
        if (!settings.virtual_background) {
            for (const auto &point : camera_frustum.vertices()) {
                const vec4 projected = light_view * vec4(point, 1.0f);
                min_z = std::min(min_z, projected.z);
            }
        }
        float near_distance = -max_z;
        float far_distance = -min_z;
        far_distance = std::min(far_distance, near_distance + radius * 10.0f);

        float max_x = -std::numeric_limits<float>::max();
        float max_y = -std::numeric_limits<float>::max();
        light_frustum.set_ortho(-1.0f, 1.0f, -1.0f, 1.0f, near_distance, far_distance);
        const mat4 initial_shadow_matrix = light_frustum.projection_matrix() * light_view;
        const vec4 center_projected = initial_shadow_matrix * vec4(center, 1.0f);
        max_x = std::max(max_x, center_projected.x + radius);
        max_y = std::max(max_y, center_projected.y + radius);
        near_distance = std::max(near_distance, 0.001f);
        light_frustum.set_frustum(max_x * 2.0f, max_y * 2.0f, near_distance, far_distance);

        if (settings.virtual_background) {
            const vec3 normal = normalize(transform * vec3(setting::light_position));
            const float offset = radius * 0.002f;
            const vec3 background_center = light_frustum.far_center() + normal * offset;
            const vec3 up = light_frustum.up_vector();
            const vec3 dx = normalize(cross(up, normal)) * light_frustum.far_width();
            const vec3 dy = normalize(up) * light_frustum.far_width();
            data.background_corners = {background_center - dx - dy, background_center + dx - dy,
                                       background_center + dx + dy, background_center - dx + dy};
        } else
            data.background_corners.clear();

        const mat4 clip_to_texture(
                vec4(0.5f, 0.0f, 0.0f, 0.0f),
                vec4(0.0f, 0.5f, 0.0f, 0.0f),
                vec4(0.0f, 0.0f, 0.5f, 0.0f),
                vec4(0.5f, 0.5f, 0.5f, 1.0f)
        );
        data.shadow_matrix = clip_to_texture * light_frustum.projection_matrix() * light_view;
        data.background_color = settings.virtual_background_color;
        data.shadow_map_size = settings.map_size;
        data.darkness = settings.darkness;
        data.softness = settings.softness;
        data.light_near = light_frustum.near_distance();
        data.light_far = light_frustum.far_distance();
        return true;
    }

    void append_settings_effects(std::vector<graphics::DrawCommand> &commands, const Camera &camera,
                                 unsigned width, unsigned height, const RenderSettings &settings) {
        if (width == 0 || height == 0 || commands.empty())
            return;
        if (settings.shadow.enabled) {
            SettingsShadowFrame data;
            if (compute_settings_shadow_frame(camera, settings.shadow, data)) {
                const mat4 clip_to_shadow = data.shadow_matrix * inverse(camera.model_view_projection_matrix());
                for (auto &command : commands) {
                    if (command.overlay || !command.geometry ||
                        command.geometry->topology() != graphics::Topology::triangles)
                        continue;
                    command.shadow_caster = true;
                    command.shadow_matrix = clip_to_shadow;
                    command.shadow_map_size = data.shadow_map_size;
                }
                if (!data.background_corners.empty()) {
                    std::vector<graphics::Vertex> vertices(4);
                    for (unsigned i = 0; i < 4; ++i)
                        vertices[i].position = data.background_corners[i];
                    graphics::DrawCommand background;
                    background.geometry = std::make_shared<graphics::Geometry>(
                            std::move(vertices), std::vector<uint32_t>{0, 1, 2, 0, 2, 3});
                    background.color = data.background_color;
                    background.object_id = UINT32_MAX;
                    background.model_view_projection = camera.model_view_projection_matrix();
                    background.shadow_background = true;
                    background.shadow_matrix = clip_to_shadow;
                    background.shadow_map_size = data.shadow_map_size;
                    commands.push_back(std::move(background));
                }
                commands.insert(commands.begin(),
                                graphics::shape::draw_shadow(width, height, clip_to_shadow, data.darkness,
                                                             data.softness, data.light_near, data.light_far,
                                                             data.shadow_map_size));
            }
        }
        if (settings.ambient_occlusion.enabled) {
            const auto &ao = settings.ambient_occlusion;
            const float radius = std::max(camera.scene_radius() * ao.radius_ratio, 1e-4f);
            commands.insert(commands.begin(), graphics::shape::draw_ambient_occlusion(
                    width, height, radius, ao.bias, ao.intensity, camera.projection_matrix()));
        }
        if (settings.eye_dome_lighting) {
            float z_near, z_far;
            if (camera.type() == Camera::PERSPECTIVE) {
                z_near = camera.z_near();
                z_far = camera.z_far();
            } else {
                const float radius = camera.scene_radius();
                z_near = 2.0f * radius;
                z_far = 10.0f * radius;
            }
            commands.insert(commands.begin(), graphics::shape::draw_eye_dome_lighting(
                    width, height, z_near, z_far, 2.0f * camera.scene_radius()));
        }
    }

    std::vector<graphics::DrawCommand> clipping_guide_commands(const Camera &camera, unsigned width,
                                                               unsigned height) {
        const ClippingPlane &plane = *ClippingPlane::instance();
        if (!plane.is_enabled() || !plane.is_visible() || width == 0 || height == 0 || !plane.manipulator())
            return {};
        const float radius = plane.scene_radius();
        const std::vector<vec3> corners{vec3(-radius, -radius, 0), vec3(radius, -radius, 0),
                                        vec3(radius, radius, 0), vec3(-radius, radius, 0)};
        std::vector<graphics::Vertex> vertices;
        for (unsigned i : {0u, 1u, 2u, 0u, 2u, 3u}) {
            graphics::Vertex vertex;
            vertex.position = corners[i];
            vertices.push_back(vertex);
        }
        const mat4 mvp = camera.model_view_projection_matrix() * plane.manipulator()->frame()->matrix();
        graphics::DrawCommand fill;
        fill.geometry = std::make_shared<graphics::Geometry>(std::move(vertices));
        fill.model_view_projection = mvp;
        fill.color = plane.color();
        fill.object_id = UINT32_MAX;
        fill.overlay = fill.overlay_depth_test = true;

        const std::vector<vec3> edges{corners[0], corners[1], corners[1], corners[2],
                                      corners[2], corners[3], corners[3], corners[0]};
        auto wire = graphics::shape::draw_lines_3d(edges, std::vector<vec3>(8, vec3(1)), mvp,
                                                   width, height);
        wire.color = plane.color();
        wire.object_id = UINT32_MAX;
        return {fill, wire};
    }

    graphics::TransparencyMethod transparency_method_from_index(int method) {
        switch (method) {
            case 0: return graphics::TransparencyMethod::average;
            case 1: return graphics::TransparencyMethod::peeling;
            default: return graphics::TransparencyMethod::linked_lists;
        }
    }

} // namespace


PaintCanvas::PaintCanvas(MainWindow* window)
        : QOpenGLWidget(window)
        , window_(window)
        , texter_(nullptr)
        , show_easy3d_logo_(true)
        , show_frame_rate_(false)
        , dpi_scaling_(1.0)
        , samples_(0)
        , camera_(nullptr)
        , background_color_(setting::background_color)
        , pressed_button_(Qt::NoButton)
        , modifiers_(Qt::NoModifier)
        , mouse_current_pos_(0, 0)
        , mouse_pressed_pos_(0, 0)
        , pressed_key_(-1)
        , show_manip_sphere_(false)
        , drawable_axes_(nullptr)
        , model_picker_(nullptr)
        , allow_select_model_(false)
        , surface_mesh_picker_(nullptr)
        , show_primitive_id_under_mouse_(false)
        , show_primitive_property_under_mouse_(false)
        , picked_face_index_(-1)
        , point_cloud_picker_(nullptr)
        , picked_vertex_index_(-1)
        , show_coordinates_under_mouse_(false)
        , model_idx_(-1)
{
    // like Qt::StrongFocus plus the widget accepts focus by using the mouse wheel.
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    camera_.reset(new Camera);
    camera_->set_type(Camera::PERSPECTIVE);
    camera_->set_up_vector(vec3(0, 0, 1)); // Z pointing up
    camera_->set_view_direction(vec3(-1, 0, 0)); // X pointing out
    camera_->show_entire_scene();

    easy3d::connect(&camera_->frame_modified, this, static_cast<void (PaintCanvas::*)(void)>(&PaintCanvas::update));

    walk_through_.reset(new WalkThrough(camera_.get()));
    applyEffectParameters();
 }


PaintCanvas::~PaintCanvas() {
    // Make sure the context is current and then explicitly
    // destroy all underlying OpenGL resources.
    makeCurrent();

    cleanup();

    doneCurrent();
}


void PaintCanvas::cleanup() {
    device_.reset();
    drawable_renderer_.reset();
    presenter_.release();
    models_.clear();

    // Observers of camera_ must go first: WalkThrough and the pickers keep a raw camera pointer.
    walk_through_.reset();
    model_picker_.reset();
    surface_mesh_picker_.reset();
    point_cloud_picker_.reset();
    camera_.reset();
    drawable_axes_.reset();
}


void PaintCanvas::init() {
}


void PaintCanvas::initializeGL() {
    QOpenGLWidget::initializeGL();
    initializeOpenGLFunctions();

    // Qt initializes QOpenGLFunctions for this widget, but Easy3D's OpenGL
    // backend uses GLEW's global function pointers. Load them while the
    // widget's context is current; otherwise the first device render calls a
    // null function pointer.
    if (!OpenglUtil::init())
        throw std::runtime_error("failed to load OpenGL functions for Easy3D");

    if (!hasOpenGLFeature(QOpenGLFunctions::Multisample))
        throw std::runtime_error("Multisample not supported on this machine!!! Mapple may not run properly");
    if (!hasOpenGLFeature(QOpenGLFunctions::Framebuffers))
        throw std::runtime_error(
                "Framebuffer Object is not supported on this machine!!! Mapple may not run properly");

    int major_requested = QSurfaceFormat::defaultFormat().majorVersion();
    int minor_requested = QSurfaceFormat::defaultFormat().minorVersion();
    VLOG(1) << "OpenGL vendor: " << glGetString(GL_VENDOR);
    VLOG(1) << "OpenGL renderer: " << glGetString(GL_RENDERER);
    VLOG(1) << "OpenGL version requested: " << major_requested << "." << minor_requested;
    VLOG(1) << "OpenGL version received: " << glGetString(GL_VERSION);
    VLOG(1) << "GLSL version received: " << glGetString(GL_SHADING_LANGUAGE_VERSION);

    int major = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    int minor = 0;
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor < 32) {
        throw std::runtime_error("Mapple requires at least OpenGL 3.2");
    }

    drawable_renderer_.reset(new graphics::DrawableRenderer);
    device_ = graphics::create_device();

#if (QT_VERSION >= QT_VERSION_CHECK(5, 6, 0))
    dpi_scaling_ = static_cast<float>(devicePixelRatioF());
#else
    dpi_scaling_ = static_cast<float>(devicePixelRatio());
#endif
    VLOG(1) << "DPI scaling: " << dpiScaling();

    // This won't work because QOpenGLWidget draws everything in framebuffer and
    // the framebuffer has not been created in the initializeGL() method. We
    // will query the actual samples in the paintGL() method.
    //int samples_received = 0;
    //glgetintegerv(gl_samples, &samples_received);

    // create the text overlay and load default fonts
    texter_.reset(new TextOverlay);
    texter_->add_font(resource::directory() + "/fonts/en_Earth-Normal.ttf");
    texter_->add_font(resource::directory() + "/fonts/en_Roboto-Medium.ttf");

    // Calls user defined method.
    init();

    timer_.start();
}


void PaintCanvas::resizeGL(int w, int h) {
    QOpenGLWidget::resizeGL(w, h);

    // The viewport is set up by QOpenGLWidget before drawing.
    // So I don't need to set up.
    // glViewport(0, 0, static_cast<int>(w * highdpi_), static_cast<int>(h * highdpi_));

    camera()->set_screen_width_and_height(w, h);
}


void PaintCanvas::setBackgroundColor(const vec4 &c) {
    background_color_ = c;
    // The portable frame renderer clears with background_color_; the shadow pass reads
    // the same color from RenderSettings instead of owning a native effect object.
    applyEffectParameters();
    update();
}


void PaintCanvas::showEasy3DLogo(bool b) {
    show_easy3d_logo_ = b;
    update();
}


void PaintCanvas::showFrameRate(bool b) {
    show_frame_rate_ = b;
    update();
}


void PaintCanvas::showAxes(bool b) {
    if (drawable_axes_) {
        drawable_axes_->set_visible(b);
        update();
    }
}


void PaintCanvas::showPrimitiveIDUnderMouse(bool b) {
    show_primitive_id_under_mouse_ = b;
    picked_face_index_ = -1;

    if (auto mesh = dynamic_cast<SurfaceMesh *>(currentModel())) {
        auto drawable = mesh->renderer()->get_triangles_drawable("faces");
        buffer::update_highlight_mask(drawable, -1, -1);
    }
    if (auto cloud = dynamic_cast<PointCloud *>(currentModel())) {
        auto drawable = cloud->renderer()->get_points_drawable("vertices");
        buffer::update_highlight_mask(drawable, -1, -1);
    }
    update();
}


void PaintCanvas::showPrimitivePropertyUnderMouse(bool b) {
    show_primitive_property_under_mouse_ = b;
    if (show_primitive_property_under_mouse_ && show_coordinates_under_mouse_)
        show_coordinates_under_mouse_ = false;

    picked_face_index_ = -1;
    if (auto mesh = dynamic_cast<SurfaceMesh *>(currentModel())) {
        auto drawable = mesh->renderer()->get_triangles_drawable("faces");
        buffer::update_highlight_mask(drawable, -1, -1);
    }
    if (auto cloud = dynamic_cast<PointCloud *>(currentModel())) {
        auto drawable = cloud->renderer()->get_points_drawable("vertices");
        buffer::update_highlight_mask(drawable, -1, -1);
    }
    update();
}


void PaintCanvas::showCoordinatesUnderMouse(bool b) {
    show_coordinates_under_mouse_ = b;
    if (show_primitive_property_under_mouse_ && show_coordinates_under_mouse_)
        show_primitive_property_under_mouse_ = false;

    window_->statusBar()->showMessage(show_coordinates_under_mouse_ ? "XYZ = [-, -, -]" : QString(), 0);
}


void PaintCanvas::mousePressEvent(QMouseEvent *e) {
    pressed_button_ = e->button();
    modifiers_ = e->modifiers();
    mouse_current_pos_ = e->pos();
    mouse_pressed_pos_ = e->pos();

    if (tool_manager()->current_tool()) {
        tools::ToolButton bt = tools::NO_BUTTON;
        if (e->button() == Qt::LeftButton)
            bt = tools::LEFT_BUTTON;
        else if (e->button() == Qt::RightButton)
            bt = tools::RIGHT_BUTTON;
        else if (e->button() == Qt::MiddleButton)
            bt = tools::MIDDLE_BUTTON;
        if (bt != tools::NO_BUTTON) {
            makeCurrent();
            tool_manager()->press(bt, e->pos().x(), e->pos().y());
            doneCurrent();
        }
    }
    else {
        if (e->modifiers() == Qt::AltModifier) {
            bool found = false;
            const vec3 p = pointUnderPixel(e->pos(), found);
            if (found && (walkThrough()->status() == WalkThrough::WALKING_MODE) &&
                (!walkThrough()->interpolator()->is_interpolation_started()))
            {
                walkThrough()->walk_to(p);
                update();
            }
            else if (walkThrough()->status() == WalkThrough::ROTATE_AROUND_AXIS)
            {
                if (walkThrough()->interpolator()->number_of_keyframes() > 0) {
                    auto answer = dialog::message("Rotate camera around axis", "Overwrite the existing camera path?", dialog::Choice::ok_cancel, dialog::Type::warning);
                    if (answer == dialog::Response::cancel)
                        return;
                    else if (answer == dialog::Response::ok)
                        walkThrough()->interpolator()->delete_path();
                }

                Picker picker(camera_.get());
                const Line3 line = picker.picking_line(e->pos().x(), e->pos().y());
                walkThrough()->generate_camera_path(line);
                update();
            }
            else if (walkThrough()->status() == WalkThrough::FREE_MODE) {
                LOG(WARNING) << "press 'K' to add a keyframe in the free mode";
            }
        } else {
            if ((e->button() == Qt::LeftButton || e->button() == Qt::RightButton) && e->modifiers() != Qt::AltModifier && e->modifiers() != Qt::ControlModifier)
                show_manip_sphere_ = true;

            if (e->modifiers() == Qt::NoModifier && e->button() == Qt::LeftButton &&
                walkThrough()->status() == WalkThrough::STOPPED && allow_select_model_) {
                if (!model_picker_)
                    model_picker_.reset(new ModelPicker(camera_.get()));
                makeCurrent();
                auto model = model_picker_->pick(models(), e->pos().x(), e->pos().y());
                doneCurrent();
                if (model) {
                    setCurrentModel(model);
                    window_->updateUi();
                }
                // select the picked model (if picked) and deselect others
                for (auto m : models_)
                    m->renderer()->set_selected(m.get() == model);
            }

            else {
                camera_->frame()->action_start();

                if (pressed_key_ == Qt::Key_Z || e->modifiers() == Qt::ShiftModifier) {
                    if (e->button() == Qt::LeftButton) {
                        bool found = false;
                        const vec3 &p = pointUnderPixel(e->pos(), found);
                        if (found) {
                            camera_->set_pivot_point(p);
                            if (pressed_key_ == Qt::Key_Z && e->modifiers() == Qt::NoModifier)
                                camera()->interpolate_to_look_at(p);
                        } else
                            camera_->set_pivot_point(camera_->scene_center());
                    } else if (e->button() == Qt::RightButton) {
                        camera_->set_pivot_point(camera_->scene_center());
                        if (pressed_key_ == Qt::Key_Z && e->modifiers() == Qt::NoModifier)
                            camera()->interpolate_to_fit_scene();
                    }
                }
            }
            update();
        }
    }

    QOpenGLWidget::mousePressEvent(e);
}


void PaintCanvas::mouseReleaseEvent(QMouseEvent *e) {
    if (tool_manager()->current_tool()) {
        tools::ToolButton bt = tools::NO_BUTTON;
        if (e->button() == Qt::LeftButton) {
            bt = tools::LEFT_BUTTON;
        }
        else if (e->button() == Qt::RightButton)
            bt = tools::RIGHT_BUTTON;
        else if (e->button() == Qt::MiddleButton)
            bt = tools::MIDDLE_BUTTON;
        if (bt != tools::NO_BUTTON) {
            makeCurrent();
            tool_manager()->release(bt, e->pos().x(), e->pos().y());
            doneCurrent();
            window_->updateRenderingPanel();
        }
        update();
    }
    else if (pressed_button_ == Qt::LeftButton && e->modifiers() == Qt::ControlModifier) { // ZOOM_ON_REGION
        int xmin = std::min(mouse_pressed_pos_.x(), e->pos().x());
        int xmax = std::max(mouse_pressed_pos_.x(), e->pos().x());
        int ymin = std::min(mouse_pressed_pos_.y(), e->pos().y());
        int ymax = std::max(mouse_pressed_pos_.y(), e->pos().y());
        camera_->fit_screen_region(xmin, ymin, xmax, ymax);
    }
    else {
        if (e->button() == Qt::LeftButton || e->button() == Qt::RightButton)
            show_manip_sphere_ = false;
        camera_->frame()->action_end();
        update();
    }

    pressed_button_ = Qt::NoButton;
    modifiers_ = Qt::NoModifier;
    mouse_current_pos_ = e->pos();

    QOpenGLWidget::mouseReleaseEvent(e);
}


namespace internal {
    template<typename MODEL>
    std::string get_vertex_scalar_property(MODEL *model, typename MODEL::Vertex v, const std::string &name) {
        auto prop_float = model->template get_vertex_property<float>(name);
        if (prop_float) return std::to_string(prop_float[v]);
        auto prop_double = model->template get_vertex_property<double>(name);
        if (prop_double) return std::to_string(prop_double[v]);
        auto prop_int = model->template get_vertex_property<int>(name);
        if (prop_int) return std::to_string(prop_int[v]);
        auto prop_uint = model->template get_vertex_property<unsigned int>(name);
        if (prop_uint) return std::to_string(prop_uint[v]);
        auto prop_char = model->template get_vertex_property<char>(name);
        if (prop_char) return std::to_string(prop_char[v]);
        auto prop_uchar = model->template get_vertex_property<unsigned char>(name);
        if (prop_uchar) return std::to_string(prop_uchar[v]);
        auto prop_bool = model->template get_vertex_property<bool>(name);
        if (prop_bool) return std::to_string(prop_bool[v]);
        return "no scalar property is being visualized";
    }


    template<typename MODEL>
    std::string get_face_scalar_property(MODEL *model, typename MODEL::Face f, const std::string &name) {
        auto prop_float = model->template get_face_property<float>(name);
        if (prop_float) return std::to_string(prop_float[f]);
        auto prop_double = model->template get_face_property<double>(name);
        if (prop_double) return std::to_string(prop_double[f]);
        auto prop_int = model->template get_face_property<int>(name);
        if (prop_int) return std::to_string(prop_int[f]);
        auto prop_uint = model->template get_face_property<unsigned int>(name);
        if (prop_uint) return std::to_string(prop_uint[f]);
        auto prop_char = model->template get_face_property<char>(name);
        if (prop_char) return std::to_string(prop_char[f]);
        auto prop_uchar = model->template get_face_property<unsigned char>(name);
        if (prop_uchar) return std::to_string(prop_uchar[f]);
        auto prop_bool = model->template get_face_property<bool>(name);
        if (prop_bool) return std::to_string(prop_bool[f]);
        return "no scalar property is being visualized";
    }
}


void PaintCanvas::mouseMoveEvent(QMouseEvent *e) {
    int x = e->pos().x(), y = e->pos().y();
    if (x < 0 || x > width() || y < 0 || y > height() || walkThrough()->interpolator()->is_interpolation_started()) {
        e->ignore();
        return;
    }

    if (tool_manager()->current_tool()) {
        pressed_button_ = Qt::NoButton;
        tools::ToolButton bt = tools::NO_BUTTON;
        if (e->buttons() == Qt::LeftButton) {
            pressed_button_ = Qt::LeftButton;
            bt = tools::LEFT_BUTTON;
        }
        else if (e->buttons() == Qt::RightButton) {
            pressed_button_ = Qt::RightButton;
            bt = tools::RIGHT_BUTTON;
        }
        else if (e->buttons() == Qt::MiddleButton) {
            pressed_button_ = Qt::MiddleButton;
            bt = tools::MIDDLE_BUTTON;
        }

        makeCurrent();
        tool_manager()->move(bt, e->pos().x(), e->pos().y());
        doneCurrent();
        update();
    }
    else {
        // control modifier is reserved for zooming on region
        if (pressed_button_ != Qt::NoButton && modifiers_ != Qt::ControlModifier) {
            ManipulatedFrame *frame = camera()->frame();
            if (e->modifiers() == Qt::AltModifier) {
                if (ClippingPlane::instance()->is_enabled())
                    frame = ClippingPlane::instance()->manipulator()->frame();
                else if (currentModel() && currentModel()->renderer()->is_selected()) {
                    frame = currentModel()->manipulator()->frame();
                }
            }

            int dx = x - mouse_current_pos_.x();
            int dy = y - mouse_current_pos_.y();
            auto axis = ManipulatedFrame::NONE;
            if (pressed_key_ == Qt::Key_X) axis = ManipulatedFrame::HORIZONTAL;
            else if (pressed_key_ == Qt::Key_Y) axis = ManipulatedFrame::VERTICAL;
            else if (pressed_key_ == Qt::Key_O) axis = ManipulatedFrame::ORTHOGONAL;
            if (pressed_button_ == Qt::LeftButton)
                frame->action_rotate(x, y, dx, dy, camera_.get(), axis);
            else if (pressed_button_ == Qt::RightButton)
                frame->action_translate(x, y, dx, dy, camera_.get(), axis);
            else if (pressed_button_ == Qt::MiddleButton) {
                if (dy != 0 && frame == camera_->frame()) // zoom is intended for camera manipulation only
                    frame->action_zoom(dy > 0 ? 1 : -1, camera_.get());
            }
        }
    }

    if (show_primitive_id_under_mouse_ || show_primitive_property_under_mouse_) { // then need to pick primitives
        picked_face_index_ = -1;
        picked_vertex_index_ = -1;
        if (dynamic_cast<SurfaceMesh *>(currentModel())) {
            auto mesh = dynamic_cast<SurfaceMesh *>(currentModel());
            if (!surface_mesh_picker_)
                surface_mesh_picker_.reset(new SurfaceMeshPicker(camera_.get()));
            makeCurrent();
            auto picked_face = surface_mesh_picker_->pick_face(mesh, e->pos().x(), e->pos().y());
            doneCurrent();
            picked_face_index_ = picked_face.idx();

            // highlight the picked face in the model 
            // always treat the model as a general polygonal mesh.
            auto drawable = mesh->renderer()->get_triangles_drawable("faces");
            auto triangle_range = mesh->get_face_property<std::pair<int, int> >("f:triangle_range");
            if (triangle_range && picked_face.is_valid()) {
                const auto& range = triangle_range[picked_face];
                buffer::update_highlight_mask(drawable, range.first, range.second);
            }
            else
                buffer::update_highlight_mask(drawable, -1, -1);
            update();
        }
        else if (dynamic_cast<PointCloud *>(currentModel())) {
            auto cloud = dynamic_cast<PointCloud *>(currentModel());
            if (!point_cloud_picker_)
                point_cloud_picker_.reset(new PointCloudPicker(camera_.get()));
            makeCurrent();
            picked_vertex_index_ = point_cloud_picker_->pick_vertex(cloud, e->pos().x(), e->pos().y()).idx();
            doneCurrent();

            auto drawable = cloud->renderer()->get_points_drawable("vertices");
            if (picked_vertex_index_ >= 0) // highlight the picked vertex
                buffer::update_highlight_mask(drawable, picked_vertex_index_, picked_vertex_index_);
            else
                buffer::update_highlight_mask(drawable, -1, -1);
            update();
        }

        if (show_primitive_property_under_mouse_) {
            if (picked_vertex_index_ >= 0) { // picked point cloud vertex
                auto drawable = currentModel()->renderer()->get_points_drawable("vertices");
                if (drawable->coloring_method() == easy3d::State::SCALAR_FIELD) {
                    const std::string& name = drawable->property_name();
                    auto vertex = PointCloud::Vertex(picked_vertex_index_);
                    auto cloud = dynamic_cast<PointCloud *>(currentModel());
                    const std::string value_str = internal::get_vertex_scalar_property(cloud, vertex, name);
                    std::stringstream stream;
                    stream << "'" << name << "' on " << vertex << ": " << value_str;
                    window_->statusBar()->showMessage(QString::fromStdString(stream.str()), 2000);
                }
                else
                    window_->statusBar()->showMessage("no scalar property is being visualized", 2000);
            }
            else if (picked_face_index_ >= 0) { // picked surface mesh face
                auto drawable = currentModel()->renderer()->get_triangles_drawable("faces");
                if (drawable->coloring_method() == easy3d::State::SCALAR_FIELD && drawable->property_location() == easy3d::State::FACE) {
                    const std::string& name = drawable->property_name();
                    auto face = SurfaceMesh::Face(picked_face_index_);
                    auto mesh = dynamic_cast<SurfaceMesh *>(currentModel());
                    const std::string value_str = internal::get_face_scalar_property(mesh, face, name);
                    std::stringstream stream;
                    stream << "'" << name << "' on " << face << ": " << value_str;
                    window_->statusBar()->showMessage(QString::fromStdString(stream.str()), 2000);
                }
                else
                    window_->statusBar()->showMessage("no scalar property is being visualized", 2000);
            }
            else
                window_->statusBar()->showMessage("no primitive found under mouse", 2000);
        }
    }

    if (show_coordinates_under_mouse_) {
        bool found = false;
        const easy3d::vec3 p = pointUnderPixel(e->pos(), found);
        QString coords= "XYZ = [-, -, -]";
        if (found)
            coords = QString("XYZ = [%1, %2, %3]").arg(p.x).arg(p.y).arg(p.z);
        window_->statusBar()->showMessage(coords, 2000);
    }

    mouse_current_pos_ = e->pos();
    QOpenGLWidget::mouseMoveEvent(e);

    if (pressed_button_ == Qt::LeftButton && modifiers_ == Qt::ControlModifier) // zoom on region
        update();
}


void PaintCanvas::mouseDoubleClickEvent(QMouseEvent *e) {
    mouse_current_pos_ = e->pos();
    QOpenGLWidget::mouseDoubleClickEvent(e);
    update();
}


void PaintCanvas::wheelEvent(QWheelEvent *e) {
    if (walkThrough()->interpolator()->is_interpolation_started())
        return;

    if (tool_manager()->current_tool()) {
        update();
    }
    else {
        const int delta = e->angleDelta().y();
        if (delta <= -1 || delta >= 1) {
            int dy = e->angleDelta().y() > 0 ? 1 : -1;
            camera_->frame()->action_zoom(dy, camera_.get());
        }
    }

    QOpenGLWidget::wheelEvent(e);
}


Model *PaintCanvas::currentModel() {
    if (models_.empty())
        return nullptr;
    if (model_idx_ < models_.size())
        return models_[model_idx_].get();
    return nullptr;
}


void PaintCanvas::setCurrentModel(easy3d::Model *m) {
    for (int i=0; i<models_.size(); ++i) {
        if (models_[i].get() == m) {
            model_idx_ = i;
            return;
        }
    }
}


void PaintCanvas::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Left && e->modifiers() == Qt::KeypadModifier) {
        auto angle = static_cast<float>(1 * M_PI / 180.0); // turn left, 1 degrees each step
        camera_->frame()->action_turn(angle, camera_.get());
    } else if (e->key() == Qt::Key_Right && e->modifiers() == Qt::KeypadModifier) {
        auto angle = static_cast<float>(1 * M_PI / 180.0); // turn right, 1 degrees each step
        camera_->frame()->action_turn(-angle, camera_.get());
    } else if (e->key() == Qt::Key_Up && e->modifiers() == Qt::KeypadModifier) {    // move camera forward
        float step = 0.05f * camera_->scene_radius();
        camera_->frame()->translate(camera_->frame()->inverse_transform_of(vec3(0.0, 0.0, -step)));
    } else if (e->key() == Qt::Key_Down && e->modifiers() == Qt::KeypadModifier) {// move camera backward
        float step = 0.05f * camera_->scene_radius();
        camera_->frame()->translate(camera_->frame()->inverse_transform_of(vec3(0.0, 0.0, step)));
    } else if (e->key() == Qt::Key_Left &&
               e->modifiers() == (Qt::KeypadModifier | Qt::ControlModifier)) {    // move camera left
        float step = 0.05f * camera_->scene_radius();
        camera_->frame()->translate(camera_->frame()->inverse_transform_of(vec3(-step, 0.0, 0.0)));
    } else if (e->key() == Qt::Key_Right &&
               e->modifiers() == (Qt::KeypadModifier | Qt::ControlModifier)) {    // move camera right
        float step = 0.05f * camera_->scene_radius();
        camera_->frame()->translate(camera_->frame()->inverse_transform_of(vec3(step, 0.0, 0.0)));
    } else if (e->key() == Qt::Key_Up &&
               e->modifiers() == (Qt::KeypadModifier | Qt::ControlModifier)) {    // move camera up
        float step = 0.05f * camera_->scene_radius();
        camera_->frame()->translate(camera_->frame()->inverse_transform_of(vec3(0.0, step, 0.0)));
    } else if (e->key() == Qt::Key_Down &&
               e->modifiers() == (Qt::KeypadModifier | Qt::ControlModifier)) {    // move camera down
        float step = 0.05f * camera_->scene_radius();
        camera_->frame()->translate(camera_->frame()->inverse_transform_of(vec3(0.0, -step, 0.0)));
    } else if (e->key() == Qt::Key_C && e->modifiers() == Qt::NoModifier) {
        if (currentModel())
            fitScreen(currentModel());
    }

    else if (e->key() == Qt::Key_K && e->modifiers() == Qt::NoModifier) {
        if (walkThrough()->status() == WalkThrough::FREE_MODE) {
            const vec3 pos = camera()->position();
            const quat q = camera()->orientation();
            walkThrough()->add_keyframe(Frame(pos, q));
        }
        else if (walkThrough()->status() == WalkThrough::WALKING_MODE)
            LOG(WARNING) << "'K' is for the free mode only. Use Alt + Left click to add a keyframe in the walking mode";
    }
    else if (e->key() == Qt::Key_Space && e->modifiers() == Qt::NoModifier) {
        // Aligns camera
        Frame frame;
        frame.set_translation(camera_->pivot_point());
        camera_->frame()->align_with_frame(&frame, true);

        // Aligns frame
        //if (manipulatedFrame())
        //	manipulatedFrame()->align_with_frame(camera_->frame());
    } else if (e->key() == Qt::Key_Minus && e->modifiers() == Qt::ControlModifier)
        camera_->frame()->action_zoom(-1, camera_.get());
    else if (e->key() == Qt::Key_Equal && e->modifiers() == Qt::ControlModifier)
        camera_->frame()->action_zoom(1, camera_.get());

    else if (e->key() == Qt::Key_BracketLeft && e->modifiers() == Qt::NoModifier) {
        for (auto m : models_) {
            for (auto d : m->renderer()->lines_drawables()) {
                float size = d->line_width() - 1.0f;
                if (size < 1)
                    size = 1;
                d->set_line_width(size);
                window_->updateRenderingPanel();
            }
        }
    } else if (e->key() == Qt::Key_BracketRight && e->modifiers() == Qt::NoModifier) {
        for (auto m : models_) {
            for (auto d : m->renderer()->lines_drawables()) {
                float size = d->line_width() + 1.0f;
                d->set_line_width(size);
                window_->updateRenderingPanel();
            }
        }
    } else if (e->key() == Qt::Key_Minus && e->modifiers() == Qt::NoModifier) {
        for (auto m : models_) {
            for (auto d : m->renderer()->points_drawables()) {
                float size = d->point_size() - 1.0f;
                if (size < 1)
                    size = 1;
                d->set_point_size(size);
                window_->updateRenderingPanel();
            }
        }
    } else if (e->key() == Qt::Key_Equal && e->modifiers() == Qt::NoModifier) {
        for (auto m : models_) {
            for (auto d : m->renderer()->points_drawables()) {
                float size = d->point_size() + 1.0f;
                d->set_point_size(size);
                window_->updateRenderingPanel();
            }
        }
    } else if (e->key() == Qt::Key_Comma && e->modifiers() == Qt::NoModifier) {
        int pre_idx = model_idx_;
        if (models_.empty())
            model_idx_ = -1;
        else
            model_idx_ = int((model_idx_ - 1 + models_.size()) % models_.size());
        if (model_idx_ != pre_idx) {
            window_->updateUi();
            if (model_idx_ >= 0)
                LOG(INFO) << "current model: " << model_idx_ << ", " << models_[model_idx_]->name();
        }
    } else if (e->key() == Qt::Key_Period && e->modifiers() == Qt::NoModifier) {
        int pre_idx = model_idx_;
        if (models_.empty())
            model_idx_ = -1;
        else
            model_idx_ = int((model_idx_ + 1) % models_.size());
        if (model_idx_ != pre_idx) {
            window_->updateUi();
            if (model_idx_ >= 0)
				LOG(INFO) << "current model: " << model_idx_ << ", " << models_[model_idx_]->name();
        }
    } else if (e->key() == Qt::Key_Delete && e->modifiers() == Qt::NoModifier) {
        if (currentModel())
            deleteModel(currentModel());
        window_->updateUi();
    } else if (e->key() == Qt::Key_E && e->modifiers() == Qt::NoModifier) {
        if (currentModel()) {
            auto *edges = currentModel()->renderer()->get_lines_drawable("edges");
            if (edges) {
                edges->set_visible(!edges->is_visible());
                window_->updateRenderingPanel();
            }
        }
    } else if (e->key() == Qt::Key_V && e->modifiers() == Qt::NoModifier) {
        if (currentModel()) {
            auto vertices = currentModel()->renderer()->get_points_drawable("vertices");
            if (vertices) {
                vertices->set_visible(!vertices->is_visible());
                window_->updateRenderingPanel();
            }
        }
    }
    else if (e->key() == Qt::Key_B && e->modifiers() == Qt::NoModifier) {
        auto mesh = dynamic_cast<SurfaceMesh*>(currentModel());
        if (mesh) {
            auto borders = mesh->renderer()->get_lines_drawable("borders");
            if (borders) {
                borders->set_visible(!borders->is_visible());
                window_->updateRenderingPanel();
            }
        }
    }
    else if (e->key() == Qt::Key_L && e->modifiers() == Qt::NoModifier) { // locked vertices
        auto mesh = dynamic_cast<SurfaceMesh*>(currentModel());
        if (mesh) {
            auto drawable = mesh->renderer()->get_points_drawable("locks");
            if (drawable) {
                drawable->set_visible(!drawable->is_visible());
                window_->updateRenderingPanel();
            }
        }
    }
    else if (e->key() == Qt::Key_M && e->modifiers() == Qt::NoModifier) {
        if (dynamic_cast<SurfaceMesh *>(currentModel())) {
            auto drawable = currentModel()->renderer()->get_triangles_drawable("faces");
            if (drawable) {
                drawable->set_smooth_shading(!drawable->smooth_shading());
                window_->updateRenderingPanel();
            }
        }
    } else if (e->key() == Qt::Key_D && e->modifiers() == Qt::NoModifier) {
		if (currentModel()) {
		    std::ostream& output = std::cout;

            output << "----------- " << file_system::simple_name(currentModel()->name()) << " -----------\n";
			if (dynamic_cast<SurfaceMesh*>(currentModel())) {
				auto model = dynamic_cast<SurfaceMesh*>(currentModel());
                output << "model is a surface mesh. #face: " << std::to_string(model->n_faces())
						  << ", #vertex: " + std::to_string(model->n_vertices())
						  << ", #edge: " + std::to_string(model->n_edges()) << std::endl;
			}
			else if (dynamic_cast<PointCloud*>(currentModel())) {
				auto model = dynamic_cast<PointCloud*>(currentModel());
                output << "model is a point cloud. #vertex: " + std::to_string(model->n_vertices()) << std::endl;
			}
			else if (dynamic_cast<Graph*>(currentModel())) {
				auto model = dynamic_cast<Graph*>(currentModel());
                output << "model is a graph. #vertex: " + std::to_string(model->n_vertices())
						  << ", #edge: " + std::to_string(model->n_edges()) << std::endl;
			}
			currentModel()->property_stats(output);
		}
    } else if (e->key() == Qt::Key_R && e->modifiers() == Qt::NoModifier) {
        // The unified renderer owns backend pipelines and reloads them itself. Keep the
        // historical shortcut as a documented no-op so existing user workflows still run.
        LOG_N_TIMES(1, INFO) << "'R' shader reload is managed by the render backend";
    }
    else
        pressed_key_ = e->key();

    QOpenGLWidget::keyPressEvent(e);
    update();
}


void PaintCanvas::keyReleaseEvent(QKeyEvent *e) {
    pressed_key_ = -1;

    QOpenGLWidget::keyReleaseEvent(e);
    update();
}


void PaintCanvas::timerEvent(QTimerEvent *e) {
    QOpenGLWidget::timerEvent(e);
    update();
}


void PaintCanvas::closeEvent(QCloseEvent *e) {
    cleanup();
    QOpenGLWidget::closeEvent(e);
}


std::string PaintCanvas::usage() const {
    return  " ------------------------------------------------------------------\n"
            " Mapple usage:                                                     \n"
            " ------------------------------------------------------------------\n"
            "  Fn + Delete:         Delete current model                        \n"
            "  '<' or '>':          Switch between models                       \n"
            " ------------------------------------------------------------------\n"
            "  Left drag:           Rotate the camera                           \n"
            "  Right drag:          Move the camera                             \n"
            "  'x' + Left drag:     Rotate the camera around horizontal axis    \n"
            "  'x' + Right drag:    Move the camera along horizontal axis       \n"
            "  'y' + Left drag:     Rotate the camera around vertical axis      \n"
            "  'y' + Right drag:    Move the camera along vertical axis         \n"
            "  'o' + Left drag:     Rotate the camera around ortho-screen axis  \n"
            "  Middle or Wheel:     Zoom in/out                                 \n"
            "  Ctrl + '+'/'-':      Zoom in/out                                 \n"
            "  Left/Right           Turn camera left/right                      \n"
            "  Ctrl + Left/Right:   Move camera left/right                      \n"
            "  Up/Down:             Move camera forward/backward                \n"
            "  Ctrl + Up/Down:      Move camera up/down                         \n"
            "  Ctrl + 'c':          Copy current view status to clipboard       \n"
            "  Ctrl + 'v':          Restore view status from clipboard          \n"
            " ------------------------------------------------------------------\n"
            "  'f':                 Fit screen (all models)                     \n"
            "  'c':                 Fit screen (current model only)             \n"
            "  'z' + Left click:    Zoom to target point on model               \n"
            "  'z' + Right click:   Zoom o fit screen                           \n"
            "  Shift + Left click:  Define a target point on model              \n"
            "  Shift + Right click: Undefine the target point (if any) on model \n"
            "  Ctrl + Left drag:    Zoom to fit region                          \n"
            " ------------------------------------------------------------------\n"
            "  '-'/'=':             Decrease/Increase point size                \n"
            "  '{'/'}':             Decrease/Increase line width                \n"
            "  'b':                 Toggle borders								\n"
            "  'e':                 Toggle edges							    \n"
            "  'v':                 Toggle vertices                             \n"
            "  'm':                 Toggle smooth shading (for SurfaceMesh)     \n"
            "  'd':                 Print info about drawables and properties   \n"
            " ------------------------------------------------------------------\n";
}


void PaintCanvas::addModel(std::shared_ptr<Model> model) {
    if (!model) {
        LOG(WARNING) << "model is nullptr";
        return;
    }
    for (auto m : models_) {
        if (model.get() == m.get()) {
            LOG(WARNING) << "model '" << file_system::simple_name(model->name()) << "' has already been added to the viewer.";
            return;
        }
    }

    if (model->empty()) {
        LOG(WARNING) << "model does not have vertices. Only complete model can be added to the viewer.";
        return;
    }

    makeCurrent();
    model->set_renderer(std::make_shared<Renderer>(model.get()));
    model->set_manipulator(std::make_shared<Manipulator>(model.get()));
    model->manipulator()->frame()->modified.connect(this, static_cast<void (PaintCanvas::*)(void)>(&PaintCanvas::update));
    doneCurrent();

    models_.push_back(std::move(model));
    model_idx_ = static_cast<int>(models_.size()) - 1; // make the last one current
    adjustSceneRadius();
}


void PaintCanvas::deleteModel(Model *model) {
    if (!model) {
        LOG(WARNING) << "model is nullptr";
        return;
    }

    for (auto it = models_.begin(); it != models_.end(); ++it) {
        if (it->get() == model) {
            const std::string name = model->name();
            makeCurrent();      // make sure the context is current
            models_.erase(it);  // internally the renderer and manipulator will be deleted
            doneCurrent();
            model_idx_ = static_cast<int>(models_.size()) - 1; // make the last one current
            LOG(INFO) << "model deleted: " << name;
            return;
        }
    }

    // if the model was not found
    LOG(WARNING) << "no such model: " << model->name();
}


void PaintCanvas::fitScreen(const easy3d::Model *model) {
    if (!model && models_.empty())
        return;

    Box3 box_models;   // everything within box_models should be visible
    for (auto m : models_) {
        if (m->renderer()->is_visible())
            box_models.grow(m->bounding_box(false));
    }

    Box3 box_scene = box_models;   // everything within box_scene should be visible
    const std::size_t count = walkThrough()->interpolator()->number_of_keyframes();
    for (std::size_t i = 0; i < count; ++i)
        box_scene.grow(walkThrough()->interpolator()->keyframe(i).position());

    Box3 box;// this box will be fitted to the screen
    if (model && model->renderer()->is_visible())
        box = model->bounding_box(false);
    else
        box = box_models;

    if (!box.is_valid())
        return;

    // the proper scene radius (ensure everything within it will be visible) should be max of all distances from box's
    // center to all the vertices of box_scene
    float radius = box.radius();
    const std::vector<vec3> vts = {
            vec3(box_scene.min_coord(0), box_scene.min_coord(1), box_scene.min_coord(2)), // 0
            vec3(box_scene.max_coord(0), box_scene.min_coord(1), box_scene.min_coord(2)), // 1
            vec3(box_scene.max_coord(0), box_scene.max_coord(1), box_scene.min_coord(2)), // 2
            vec3(box_scene.min_coord(0), box_scene.max_coord(1), box_scene.min_coord(2)), // 3
            vec3(box_scene.min_coord(0), box_scene.min_coord(1), box_scene.max_coord(2)), // 4
            vec3(box_scene.max_coord(0), box_scene.min_coord(1), box_scene.max_coord(2)), // 5
            vec3(box_scene.max_coord(0), box_scene.max_coord(1), box_scene.max_coord(2)), // 6
            vec3(box_scene.min_coord(0), box_scene.max_coord(1), box_scene.max_coord(2)), // 7
    };
    for (const auto &p : vts)
        radius = std::max(radius, distance(box.center(), p));

    camera_->set_scene_center(box.center());
    // make it a little bigger to ensure tiny objects (far away from other big objects) are also visible
    camera_->set_scene_radius(radius);
    camera_->fit_bounding_box(box.min_point(), box.max_point());
    update();
}


void PaintCanvas::fitScreen() {
    fitScreen(nullptr);
}


void PaintCanvas::adjustSceneRadius() {
    Box3 box;
    for (auto m : models_)
        box.grow(m->bounding_box(false));

    const std::size_t count = walkThrough()->interpolator()->number_of_keyframes();
    for (std::size_t i = 0; i < count; ++i)
        box.grow(walkThrough()->interpolator()->keyframe(i).position());

    // attention: the scene center is not changed.
    // Note: This is not accurate and just an estimate. If you see problem in rendering, use the max distance
    //       from the scene center to the eight vertices of the box.
    camera()->set_scene_radius(
            std::max(
                    distance(camera()->scene_center(), box.min_point()),
                    distance(camera()->scene_center(), box.max_point())
                    )
            );
}


vec3 PaintCanvas::pointUnderPixel(const QPoint &p, bool &found) {
    found = false;
    if (!device_ || !drawable_renderer_ || width() <= 0 || height() <= 0)
        return {};

    CurrentContextGuard context_guard(this);
    GLint viewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, viewport);
    const unsigned w = static_cast<unsigned>(std::max(0, viewport[2]));
    const unsigned h = static_cast<unsigned>(std::max(0, viewport[3]));
    if (w == 0 || h == 0)
        return {};

    const float pixel_scale = camera_->screen_width() > 0
            ? float(w) / float(camera_->screen_width()) : 1.0f;
    std::vector<graphics::DrawCommand> commands;
    try {
        // Scene effects and screen text are irrelevant to depth/ID picking. The device
        // excludes overlays from sample_pixel(), so no Qt FBO or glReadPixels is needed.
        buildCommands(*camera_, commands, w, h, pixel_scale, false);
    } catch (const std::exception &error) {
        LOG_N_TIMES(1, WARNING) << "pick command preparation failed: " << error.what();
        return {};
    }

    const auto x = static_cast<unsigned>(std::clamp(int(float(p.x()) * pixel_scale), 0, int(w) - 1));
    const auto y = static_cast<unsigned>(std::clamp(int(float(p.y()) * pixel_scale), 0, int(h) - 1));
    const auto sample = device_->sample_pixel(w, h, commands, x, y);

    found = sample.id.object != UINT32_MAX && sample.depth < 1.0f;
    if (found) {
        const float logical_x = (float(x) + 0.5f) / pixel_scale;
        const float logical_y = (float(y) + 0.5f) / pixel_scale;
        return camera_->unprojected_coordinates_of(vec3(logical_x, logical_y, sample.depth));
    }
    return {};
}


void PaintCanvas::paintGL() {
    static bool queried = false;
    if (!queried) {
        glGetIntegerv(GL_SAMPLES, &samples_);
        const int requested = QSurfaceFormat::defaultFormat().samples();
        int maximum = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &maximum);
        if (requested > 0 && samples_ != requested) {
            if (samples_ == 0)
                LOG(WARNING) << "MSAA is not available (" << requested << " samples requested)";
            else
                LOG(WARNING) << "MSAA is available with " << samples_ << " samples (" << requested
                             << " requested but max support is " << maximum << ")";
        } else
            VLOG(1) << "Samples received: " << samples_ << " (" << requested << " requested, max support is "
                    << maximum << ")";
        queried = true;
    }

    draw();
    Q_EMIT drawFinished();
}


void PaintCanvas::createCornerAxes() {
    if (drawable_axes_)
        return;
    const float base = 0.5f;
    const float head = 0.2f;
    std::vector<vec3> points, normals, colors;
    shape::create_cylinder(0.03, 10, vec3(0, 0, 0), vec3(base, 0, 0), vec3(1, 0, 0), points, normals, colors);
    shape::create_cylinder(0.03, 10, vec3(0, 0, 0), vec3(0, base, 0), vec3(0, 1, 0), points, normals, colors);
    shape::create_cylinder(0.03, 10, vec3(0, 0, 0), vec3(0, 0, base), vec3(0, 0, 1), points, normals, colors);
    shape::create_cone(0.06, 20, vec3(base, 0, 0), vec3(base + head, 0, 0), vec3(1, 0, 0), points, normals,
                       colors);
    shape::create_cone(0.06, 20, vec3(0, base, 0), vec3(0, base + head, 0), vec3(0, 1, 0), points, normals,
                       colors);
    shape::create_cone(0.06, 20, vec3(0, 0, base), vec3(0, 0, base + head), vec3(0, 0, 1), points, normals,
                       colors);
    shape::create_sphere(vec3(0, 0, 0), 0.06, 20, 20, vec3(0, 1, 1), points, normals, colors);
    drawable_axes_ = std::make_shared<TrianglesDrawable>("corner_axes");
    drawable_axes_->update_vertex_buffer(points);
    drawable_axes_->update_normal_buffer(normals);
    drawable_axes_->update_color_buffer(colors);
    drawable_axes_->set_property_coloring(State::VERTEX);
}


void PaintCanvas::appendCornerAxes(std::vector<graphics::DrawCommand> &commands, std::uint32_t id,
                                   unsigned width, unsigned height, float pixel_scale) {
    createCornerAxes();
    if (!drawable_axes_->is_visible() || width == 0 || height == 0)
        return;

    auto command = drawable_renderer_->command(drawable_axes_, id, *camera_, {});
    const mat4 proj = transform::ortho(-1, 1, -1, 1, -1, 1);
    const mat4 view = camera_->orientation().inverse().matrix();
    command.model_view_projection = proj * view;
    command.model_view = view;
    command.projection = proj;
    command.normal_matrix = mat3(view);
    command.model = view;
    command.eye = vec3(0);
    // The HUD is shaded in view space: model/normal_matrix are the view matrix and
    // setting::light_position is already a view-space direction. Transforming it to
    // world space made the lit side depend on the camera orientation.
    command.light = vec3(setting::light_position);
    command.lighting = true;
    command.lighting_two_sides = false;
    command.distinct_back_color = false;
    command.ambient = setting::material_ambient;
    command.specular = setting::material_specular;
    command.shininess = setting::material_shininess;
    command.object_id = UINT32_MAX;
    command.overlay = true;
    command.overlay_independent_depth = true;
    command.set_depth_range(vec2(0.0f, 0.01f));
    const int size = std::max(1, std::min({int(100.0f * pixel_scale), int(width), int(height)}));
    command.viewport = ivec4(0, int(height) - size, size, size);
    commands.push_back(std::move(command));
}


void PaintCanvas::appendPickedFaceAndItsVerticesIDs(std::vector<graphics::DrawCommand> &commands,
                                                    unsigned width, unsigned height, float pixel_scale) {
    auto mesh = dynamic_cast<SurfaceMesh *>(currentModel());
    if (!mesh || picked_face_index_ < 0 || picked_face_index_ >= static_cast<int>(mesh->n_faces()))
        return;

    const float font_size = 15.0f * pixel_scale;
    const mat4 manip = mesh->manipulator()->matrix();

    vec3 face_center(0, 0, 0);
    int valence = 0;
    for (auto v : mesh->vertices(SurfaceMesh::Face(picked_face_index_))) {
        const auto &p = mesh->position(v);
        face_center += p;
        const vec3 proj = camera_->projected_coordinates_of(manip * p);
        texter_->append("v" + std::to_string(v.idx()), proj.x * pixel_scale, proj.y * pixel_scale,
                        font_size, 1, vec3(0, 0, 1), width, height, commands);
        ++valence;
    }
    if (valence == 0)
        return;

    const vec3 proj = camera_->projected_coordinates_of(manip * (face_center / float(valence)));
    texter_->append("f" + std::to_string(picked_face_index_), proj.x * pixel_scale, proj.y * pixel_scale,
                    font_size, 1, vec3(0, 1, 0), width, height, commands);
}


void PaintCanvas::appendPickedVertexID(std::vector<graphics::DrawCommand> &commands,
                                       unsigned width, unsigned height, float pixel_scale) {
    auto cloud = dynamic_cast<PointCloud *>(currentModel());
    if (!cloud || picked_vertex_index_ < 0 || picked_vertex_index_ >= static_cast<int>(cloud->n_vertices()))
        return;

    const mat4 manip = cloud->manipulator()->matrix();
    const vec3 pos = camera_->projected_coordinates_of(manip * cloud->position(PointCloud::Vertex(picked_vertex_index_)));
    texter_->append("v" + std::to_string(picked_vertex_index_), pos.x * pixel_scale, pos.y * pixel_scale,
                    15.0f * pixel_scale, 1, vec3(0, 0, 1), width, height, commands);
}


void PaintCanvas::appendSettingsEffects(std::vector<graphics::DrawCommand> &commands, const Camera &camera,
                                        unsigned width, unsigned height) const {
    try {
        validate_render_settings(render_settings_);
    } catch (const std::exception &error) {
        LOG_N_TIMES(1, WARNING) << "invalid render settings: " << error.what();
        return;
    }
    ::append_settings_effects(commands, camera, width, height, render_settings_);
}


void PaintCanvas::appendClippingGuide(std::vector<graphics::DrawCommand> &commands, const Camera &camera,
                                      unsigned width, unsigned height) const {
    const auto guide = ::clipping_guide_commands(camera, width, height);
    commands.insert(commands.end(), guide.begin(), guide.end());
}


void PaintCanvas::appendHudCommands(std::vector<graphics::DrawCommand> &commands, const Camera &,
                                    unsigned width, unsigned height, float pixel_scale) {
    if (show_easy3d_logo_ && texter_ && texter_->num_fonts() >= 2) {
        texter_->append("Easy3D", 20.0f * pixel_scale, 20.0f * pixel_scale, 15.0f * pixel_scale, 0,
                        vec3(0, 0, 0), width, height, commands);
    }

    if (show_frame_rate_) {
        static unsigned count = 0;
        static double fps = 0.0;
        static QString fps_string("fps: ??");
        const unsigned maximum = 40;
        if (++count == maximum) {
            fps = 1000.0 * maximum / static_cast<double>(timer_.restart());
            fps_string = tr("fps: %1").arg(fps, 0, 'f', ((fps < 10.0) ? 1 : 0));
            count = 0;
        }
        if (texter_ && texter_->num_fonts() >= 2) {
            texter_->append(fps_string.toStdString(), 20.0f * pixel_scale, 50.0f * pixel_scale,
                            16.0f * pixel_scale, 1, vec3(0, 0, 0), width, height, commands);
        }
    }

    if (show_primitive_id_under_mouse_) {
        appendPickedFaceAndItsVerticesIDs(commands, width, height, pixel_scale);
        appendPickedVertexID(commands, width, height, pixel_scale);
    }

    tool_manager()->append_hint(commands, width, height, pixel_scale);
}


graphics::TransparencyMethod PaintCanvas::effectiveTransparencyMethod() const {
    if (!render_settings_.transparency.enabled)
        return graphics::TransparencyMethod::sorted;
    const auto method = render_settings_.transparency.method;
    if (!device_)
        return method;
    const auto &supported = device_->capabilities().transparency_methods;
    if (std::find(supported.begin(), supported.end(), method) == supported.end()) {
        LOG_N_TIMES(1, WARNING) << "the selected transparency method is unavailable; using sorted compositing";
        return graphics::TransparencyMethod::sorted;
    }
    return method;
}


graphics::RenderOptions PaintCanvas::renderOptions(const vec4 &background, unsigned samples,
                                                    graphics::FrameReadback readback) const {
    graphics::RenderOptions options;
    options.background = background;
    options.samples = samples;
    options.readback = readback;
    options.transparency = effectiveTransparencyMethod();
    options.peel_layers = render_settings_.transparency.enabled ? render_settings_.transparency.layers : 4u;
    return options;
}


graphics::FrameImage PaintCanvas::renderFrame(const Camera &camera, unsigned width, unsigned height,
                                             const vec4 &background, unsigned samples, bool include_hud) {
    if (!device_ || width == 0 || height == 0)
        return {};
    CurrentContextGuard context_guard(this);
    std::vector<graphics::DrawCommand> commands;
    const float pixel_scale = camera.screen_width() > 0
            ? float(width) / float(camera.screen_width()) : 1.0f;
    if (!buildCommands(camera, commands, width, height, pixel_scale, include_hud))
        return {};
    return device_->render(width, height, commands, renderOptions(background, samples, graphics::FrameReadback::color));
}


void PaintCanvas::presentPortable(const graphics::FrameImage &frame) {
    presenter_.present(this, frame);
}


bool PaintCanvas::buildCommands(const Camera &camera, std::vector<graphics::DrawCommand> &commands,
                                unsigned width, unsigned height, float pixel_scale, bool include_hud) {
    commands.clear();
    if (!drawable_renderer_ || width == 0 || height == 0)
        return false;

    try {
        const auto planes = graphics::effective_clipping_planes(render_settings_.clipping_planes,
                                                                 *ClippingPlane::instance());
        for (const auto &model : models_) {
            const auto *renderer = model->renderer();
            if (!renderer->is_visible())
                continue;

            bool has_visible_lines = false;
            for (const auto &d : renderer->lines_drawables())
                if (d->is_visible())
                    has_visible_lines = true;

            const auto append = [&](const std::shared_ptr<Drawable> &drawable, bool depth_bias) {
                if (!drawable->is_visible())
                    return;
                const Drawable &value = *drawable;
                const bool supported = typeid(value) == typeid(TrianglesDrawable) ||
                                       typeid(value) == typeid(LinesDrawable) ||
                                       typeid(value) == typeid(PointsDrawable);
                if (!supported)
                    throw std::logic_error("custom drawable requires native rendering");

                auto command = drawable_renderer_->command(drawable, uint32_t(commands.size()), camera, planes,
                                                          renderer->is_selected());
                command.point_size *= pixel_scale;
                command.line_width *= pixel_scale;
                command.depth_bias = depth_bias;
                if (drawable->type() == Drawable::DT_TRIANGLES) {
                    command.set_depth_range(vec2(0.001f, 1.0f));
                    if (render_settings_.transparency.enabled) {
                        if (const auto *triangles = dynamic_cast<const TrianglesDrawable *>(drawable.get())) {
                            command.transparent = true;
                            command.color.w = triangles->opacity();
                        }
                    }
                }
                commands.push_back(std::move(command));
            };

            for (const auto &d : renderer->triangles_drawables())
                append(d, has_visible_lines);
            for (const auto &d : renderer->lines_drawables())
                append(d, false);
            for (const auto &d : renderer->points_drawables())
                append(d, false);
        }

        if (walk_through_ && !walk_through_->interpolator()->is_interpolation_started())
            walk_through_->draw(*drawable_renderer_, commands, uint32_t(commands.size()), pixel_scale);

        appendCornerAxes(commands, UINT32_MAX, width, height, pixel_scale);
        appendClippingGuide(commands, camera, width, height);

        if (pressed_button_ == Qt::LeftButton && modifiers_ == Qt::ControlModifier) {
            const Rect rect(float(std::min(mouse_pressed_pos_.x(), mouse_current_pos_.x())) * pixel_scale,
                            float(std::max(mouse_pressed_pos_.x(), mouse_current_pos_.x())) * pixel_scale,
                            float(std::min(mouse_pressed_pos_.y(), mouse_current_pos_.y())) * pixel_scale,
                            float(std::max(mouse_pressed_pos_.y(), mouse_current_pos_.y())) * pixel_scale);
            if (rect.width() > 0 || rect.height() > 0) {
                commands.push_back(graphics::shape::draw_quad_wire(rect, vec4(0, 0, 1, 1), width, height));
                commands.push_back(graphics::shape::draw_quad_filled(rect, vec4(0, 0, 1, 0.2f), width, height));
            }
        }

        Model *model = currentModel();
        if (model && model->renderer()->is_visible() && model->renderer()->is_selected())
            commands.push_back(model->manipulator()->draw_frame(&camera, int(width), int(height)));
        else if (show_manip_sphere_) {
            const float radius = 150.0f * pixel_scale;
            const mat4 manip = mat4::translation(camera.pivot_point()) *
                               mat4::scale(radius * camera.world_pixel_ratio(camera.pivot_point()));
            commands.push_back(graphics::shape::draw_sphere_big_circles(camera.model_view_projection_matrix(),
                                                                       manip, width, height));
        }

        if (include_hud)
            appendHudCommands(commands, camera, width, height, pixel_scale);
        appendSettingsEffects(commands, camera, width, height);
        return true;
    } catch (const std::exception &error) {
        LOG_N_TIMES(1, WARNING) << "portable command preparation failed: " << error.what();
        commands.clear();
        return false;
    }
}


void PaintCanvas::invertSelection() {
    {
        CurrentContextGuard context(this);
        if (auto *mesh = dynamic_cast<SurfaceMesh *>(currentModel())) {
            auto select = mesh->get_face_property<bool>("f:select");
            if (!select)
                select = mesh->add_face_property<bool>("f:select", false);
            for (auto f : mesh->faces())
                select[f] = !select[f];
            auto *d = mesh->renderer()->get_triangles_drawable("faces");
            if (d) {
                d->set_highlight_property(State::FACE, "f:select");
                buffer::update_highlight_mask(mesh, d);
            }
        } else if (auto *cloud = dynamic_cast<PointCloud *>(currentModel())) {
            auto select = cloud->get_vertex_property<bool>("v:select");
            if (!select)
                select = cloud->add_vertex_property<bool>("v:select", false);
            for (auto v : cloud->vertices())
                select[v] = !select[v];
            auto *d = cloud->renderer()->get_points_drawable("vertices");
            if (d) {
                d->set_highlight_property(State::VERTEX, "v:select");
                buffer::update_highlight_mask(cloud, d);
            }
        }
    }

    window_->updateUi();
    update();
}


void PaintCanvas::deleteSelectedPrimitives() {
    if (auto *mesh = dynamic_cast<SurfaceMesh *>(currentModel())) {
        const auto select_faces = mesh->face_property<bool>("f:select");
        if (!select_faces)
            return;
        std::size_t count = 0;
        for (auto f : mesh->faces()) {
            if (select_faces[f]) {
                mesh->delete_face(f);
                ++count;
            }
        }
        mesh->collect_garbage();
        mesh->manipulator()->reset();
        mesh->renderer()->update();
        LOG(INFO) << count << " faces deleted";
    } else if (auto *cloud = dynamic_cast<PointCloud *>(currentModel())) {
        const auto select_vertices = cloud->vertex_property<bool>("v:select");
        if (!select_vertices)
            return;
        std::size_t count = 0;
        for (auto v : cloud->vertices()) {
            if (select_vertices[v]) {
                cloud->delete_vertex(v);
                ++count;
            }
        }
        cloud->collect_garbage();
        cloud->manipulator()->reset();
        cloud->renderer()->update();
        LOG(INFO) << count << " points deleted";
    }
    window_->updateUi();
    update();
}


void PaintCanvas::setPerspective(bool b) {
    camera_->set_type(b ? Camera::PERSPECTIVE : Camera::ORTHOGRAPHIC);
    update();
}


void PaintCanvas::copyCamera() {
    const vec3 pos = camera()->position();
    const quat q = camera()->orientation();
    qApp->clipboard()->setText(QString("%1 %2 %3 %4 %5 %6 %7")
            .arg(pos[0]).arg(pos[1]).arg(pos[2])
            .arg(q[0]).arg(q[1]).arg(q[2]).arg(q[3]));
}


void PaintCanvas::pasteCamera() {
    if (walkThrough()->interpolator()->is_interpolation_started() || walkThrough()->status() != WalkThrough::STOPPED)
        return;

#if (QT_VERSION >= QT_VERSION_CHECK(5, 14, 0))
    const QStringList list = qApp->clipboard()->text().split(" ", Qt::SkipEmptyParts);
#else
    const QStringList list = qApp->clipboard()->text().split(" ", QString::SkipEmptyParts);
#endif
    if (list.size() != 7) {
        LOG(WARNING) << "camera not available in clipboard";
        return;
    }

    vec3 pos;
    for (int i = 0; i < 3; ++i) {
        bool ok;
        pos[i] = list[i].toFloat(&ok);
        if (!ok) {
            LOG(WARNING) << "camera not available in clipboard";
            return;
        }
    }

    quat orient;
    for (int i = 0; i < 4; ++i) {
        bool ok;
        orient[i] = static_cast<float>(list[i + 3].toDouble(&ok));
        if (!ok) {
            LOG(WARNING) << "camera not available in clipboard";
            return;
        }
    }

    Frame new_frame;
    new_frame.set_position(pos);
    new_frame.set_orientation(orient);
    camera()->interpolate_to(&new_frame, 0.5f);
    update();
}


void PaintCanvas::saveState(std::ostream &output) const {
    if (output.fail())
        return;

    output << "<Mapple Viewer State> - Saved on " << string::current_time() << std::endl << std::endl;

    output << "<color>" << std::endl;
    output << "\t backGroundColor: " << backGroundColor() << std::endl;
    output << "</color>" << std::endl << std::endl;

    output << "<windowState>" << std::endl;
    output << "\t state: " << window()->windowState() << std::endl;
    if (window()->windowState() == Qt::WindowNoState) {
        output << "\t size: " << window()->width() << " " << window()->height() << std::endl;
        output << "\t position: " << window()->pos().x() << " " << window()->pos().y() << std::endl;
    }
    output << "</windowState>" << std::endl << std::endl;

    output << "<camera>" << std::endl;
    switch (camera()->type()) {
        case Camera::PERSPECTIVE: output << "\t type: PERSPECTIVE" << std::endl; break;
        case Camera::ORTHOGRAPHIC: output << "\t type: ORTHOGRAPHIC" << std::endl; break;
    }
    output << "\t zClippingCoefficient: " << camera()->z_clipping_coefficient() << std::endl;
    output << "\t zNearCoefficient: " << camera()->z_near_coefficient() << std::endl;
    output << "\t sceneRadius: " << camera()->scene_radius() << std::endl;
    output << "\t fieldOfView: " << camera()->field_of_view() << std::endl;
    output << "\t sceneCenter: " << camera()->scene_center() << std::endl;
    output << "\t position: " << camera()->frame()->position() << std::endl;
    output << "\t orientation: " << camera()->frame()->orientation() << std::endl;
    output << "\t wheelSens: " << camera()->frame()->wheel_sensitivity() << std::endl;
    output << "\t rotSens: " << camera()->frame()->rotation_sensitivity() << std::endl;
    output << "\t zoomSens: " << camera()->frame()->zoom_sensitivity() << std::endl;
    output << "\t transSens: " << camera()->frame()->translation_sensitivity() << std::endl;
    output << "\t zooms_on_pivot_point: " << camera()->frame()->zooms_on_pivot_point() << std::endl;
    output << "\t pivot_point: " << camera()->frame()->pivot_point() << std::endl;
    output << "</camera>" << std::endl << std::endl;
    output << "</Mapple Viewer State>";
}


void PaintCanvas::restoreState(std::istream &input) {
    if (input.fail())
        return;

    easy3d::disconnect_all(&camera_->frame_modified);
    std::string dummy;
    io::LineInputStream in(input);
    while (!input.eof()) {
        in.get_line();
        if (in.current_line()[0] != '<') {
            std::string keyword;
            in >> keyword;
            if (!in.fail()) {
                if (keyword.find("backGroundColor") != std::string::npos ||
                    keyword.find("background") != std::string::npos) {
                    vec3 bc;
                    in >> bc;
                    if (bc.x > 1.0f || bc.y > 1.0f || bc.z > 1.0f)
                        bc /= 255.0f;
                    setBackgroundColor(vec4(bc, 1.0f));
                } else if (keyword.find("state") != std::string::npos) {
                    int state = Qt::WindowNoState;
                    in >> state;
                    window()->setWindowState(Qt::WindowState(state));
                    if (Qt::WindowState(state) == Qt::WindowNoState) {
                        int w = 0, h = 0, x = 0, y = 0;
                        in.get_line();
                        in >> dummy >> w >> h;
                        if (!in.fail() && w > 0 && h > 0)
                            window()->resize(w, h);
                        in.get_line();
                        in >> dummy >> x >> y;
                        if (!in.fail())
                            window()->move(QPoint(x, y));
                        camera()->set_screen_width_and_height(this->width(), this->height());
                    }
                } else if (keyword.find("type") != std::string::npos) {
                    std::string t;
                    in >> t;
                    if (t == "PERSPECTIVE")
                        camera()->set_type(Camera::PERSPECTIVE);
                    else if (t == "ORTHOGRAPHIC")
                        camera()->set_type(Camera::ORTHOGRAPHIC);
                } else if (keyword.find("zClippingCoefficient") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->set_z_clipping_coefficient(v);
                } else if (keyword.find("zNearCoefficient") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->set_z_near_coefficient(v);
                } else if (keyword.find("sceneRadius") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->set_scene_radius(v);
                } else if (keyword.find("fieldOfView") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->set_field_of_view(v);
                } else if (keyword.find("sceneCenter") != std::string::npos) {
                    vec3 p;
                    in >> p;
                    camera()->set_scene_center(p);
                } else if (keyword.find("position") != std::string::npos) {
                    vec3 p;
                    in >> p;
                    camera()->set_position(p);
                } else if (keyword.find("orientation") != std::string::npos) {
                    quat q;
                    in >> q;
                    camera()->set_orientation(q);
                } else if (keyword.find("wheelSens") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->frame()->set_wheel_sensitivity(v);
                } else if (keyword.find("rotSens") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->frame()->set_rotation_sensitivity(v);
                } else if (keyword.find("zoomSens") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->frame()->set_zoom_sensitivity(v);
                } else if (keyword.find("transSens") != std::string::npos) {
                    float v = 0;
                    in >> v;
                    camera()->frame()->set_translation_sensitivity(v);
                } else if (keyword.find("zooms_on_pivot_point") != std::string::npos) {
                    bool v = false;
                    in >> v;
                    camera()->frame()->set_zooms_on_pivot_point(v);
                } else if (keyword.find("pivot_point") != std::string::npos) {
                    vec3 p;
                    in >> p;
                    camera()->set_pivot_point(p);
                } else {
                    dummy = keyword.substr(0, keyword.find(':'));
                    LOG(WARNING) << "view property '" << dummy
                                 << "' is ignored (not recognized by this version of Mapple)";
                }
            }
        }
    }

    easy3d::connect(&camera_->frame_modified, this, static_cast<void (PaintCanvas::*)(void)>(&PaintCanvas::update));
    update();
}


void PaintCanvas::draw() {
    if (!device_ || !drawable_renderer_)
        return;

    GLint viewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, viewport);
    if (viewport[2] <= 0 || viewport[3] <= 0)
        return;

    try {
        const auto frame = renderFrame(*camera_, static_cast<unsigned>(viewport[2]),
                                       static_cast<unsigned>(viewport[3]), background_color_,
                                       static_cast<unsigned>(samples_ > 1 ? samples_ : 1), true);
        if (frame.width == 0 || frame.height == 0)
            return;
        presentPortable(frame);
        drawable_renderer_->prune();
    } catch (const std::exception &error) {
        LOG_N_TIMES(1, ERROR) << "portable frame submission failed: " << error.what();
    }
}


void PaintCanvas::setRenderSettings(const RenderSettings &settings) {
    try {
        validate_render_settings(settings);
    } catch (const std::exception &error) {
        LOG_N_TIMES(1, ERROR) << "invalid render settings: " << error.what();
        return;
    }
    render_settings_ = settings;
    update();
}


void PaintCanvas::applyEffectParameters() {
    // Effects are mutually exclusive in Mapple. Resolve persisted flags with the same
    // priority used by the non-Qt viewer: AO, EDL, shadow, then transparency.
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

    RenderSettings settings = render_settings_;
    settings.shadow.enabled = setting::effect_shadow_enabled;
    settings.shadow.light_distance = std::max(1.1f, setting::effect_shadow_light_distance);
    settings.shadow.softness = std::clamp(setting::effect_shadow_softness, 0.0f, 1.0f);
    settings.shadow.darkness = std::clamp(setting::effect_shadow_darkness, 0.0f, 1.0f);
    settings.shadow.virtual_background = true;
    settings.shadow.virtual_background_color = background_color_;

    settings.ambient_occlusion.enabled = setting::effect_ao_enabled;
    settings.ambient_occlusion.radius_ratio = std::max(0.001f, setting::effect_ao_radius_ratio);
    settings.ambient_occlusion.intensity = std::clamp(setting::effect_ao_intensity, 0.0f, 1.0f);
    settings.ambient_occlusion.bias = std::max(0.0f, setting::effect_ao_bias);
    settings.eye_dome_lighting = setting::effect_edl_enabled;

    settings.transparency.enabled = setting::effect_transparency_enabled;
    settings.transparency.method = transparency_method_from_index(setting::effect_transparency_method);
    const int layers = setting::effect_transparency_method == 2
                       ? setting::effect_transparency_fragments
                       : setting::effect_transparency_peels;
    settings.transparency.layers = static_cast<unsigned>(std::max(1, layers));

    setRenderSettings(settings);
}


void PaintCanvas::enableAo(bool b) {
    setting::effect_ao_enabled = b;
    applyEffectParameters();
}


void PaintCanvas::enableShadow(bool b) {
    setting::effect_shadow_enabled = b;
    applyEffectParameters();
}


void PaintCanvas::enableTransparency(bool b) {
    setting::effect_transparency_enabled = b;
    applyEffectParameters();
}


void PaintCanvas::enableEyeDomeLighting(bool b) {
    setting::effect_edl_enabled = b;
    applyEffectParameters();
}
