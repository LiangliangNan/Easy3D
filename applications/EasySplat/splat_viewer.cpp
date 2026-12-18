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


#include "splat_viewer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <easy3d/renderer/camera.h>
#include <easy3d/util/dialogs.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/resource.h>

namespace {

std::string view_file_path(const std::string &scene_path) {
    return easy3d::file_system::replace_extension(scene_path, "txt");
}

struct SavedCameraView {
    easy3d::vec3 position = easy3d::vec3(0.0f);
    easy3d::vec3 target = easy3d::vec3(0.0f);
    easy3d::vec3 up = easy3d::vec3(0.0f);
    float fov_degrees = 45.0f;
};

bool read_vec3(std::istringstream &stream, easy3d::vec3 &value) {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!(stream >> x >> y >> z) || !std::isfinite(x) || !std::isfinite(y) ||
        !std::isfinite(z))
        return false;
    value = easy3d::vec3(x, y, z);
    return true;
}

bool save_view_file(const std::string &scene_path, const easy3d::Camera *camera) {
    if (scene_path.empty() || !camera)
        return false;
    const easy3d::vec3 position = camera->position();
    const easy3d::vec3 target = position + camera->view_direction();
    const easy3d::vec3 up = camera->up_vector();
    std::ofstream output(view_file_path(scene_path));
    if (!output)
        return false;
    output << std::setprecision(9)
           << "position " << position.x << ' ' << position.y << ' ' << position.z << '\n'
           << "target " << target.x << ' ' << target.y << ' ' << target.z << '\n'
           << "up " << up.x << ' ' << up.y << ' ' << up.z << '\n'
           << "fov " << camera->field_of_view() * 180.0f / M_PI << '\n';
    output.close();
    return output.good();
}

easy3d::vec3 usable_up_vector(const easy3d::vec3 &up, const easy3d::vec3 &view_direction) {
    easy3d::vec3 usable_up = up;
    if (usable_up.length2() < 1e-10f)
        usable_up = easy3d::vec3(0.0f, -1.0f, 0.0f);
    if (easy3d::cross(view_direction, usable_up).length2() < 1e-10f) {
        usable_up = std::abs(view_direction.y) < 0.9f * view_direction.length()
                ? easy3d::vec3(0.0f, -1.0f, 0.0f) : easy3d::vec3(0.0f, 0.0f, 1.0f);
        if (easy3d::cross(view_direction, usable_up).length2() < 1e-10f)
            usable_up = easy3d::vec3(1.0f, 0.0f, 0.0f);
    }
    return usable_up;
}

bool load_view_file(const std::string &scene_path, SavedCameraView &view) {
    const std::string path = view_file_path(scene_path);
    std::ifstream input(path);
    if (!input)
        return false;
    SavedCameraView parsed;
    bool has_position = false, has_target = false, has_up = false, has_fov = false;
    bool valid = true;
    std::string line;
    while (valid && std::getline(input, line)) {
        std::istringstream stream(line);
        std::string key;
        if (!(stream >> key) || key[0] == '#')
            continue;
        if (key == "position") {
            if (!read_vec3(stream, parsed.position))
                valid = false;
            else
                has_position = true;
        } else if (key == "target") {
            if (!read_vec3(stream, parsed.target))
                valid = false;
            else
                has_target = true;
        } else if (key == "up") {
            if (!read_vec3(stream, parsed.up))
                valid = false;
            else
                has_up = true;
        } else if (key == "fov") {
            if (!(stream >> parsed.fov_degrees) || !std::isfinite(parsed.fov_degrees))
                valid = false;
            else
                has_fov = true;
        }
    }
    if (valid && has_position && has_target && has_up && has_fov &&
        parsed.fov_degrees >= 1.0f && parsed.fov_degrees <= 179.0f) {
        const float target_distance2 = (parsed.target - parsed.position).length2();
        const float up_length2 = parsed.up.length2();
        if (std::isfinite(target_distance2) && target_distance2 >= 1e-10f &&
            std::isfinite(up_length2) && up_length2 >= 1e-10f) {
            view = parsed;
            return true;
        }
    }
    LOG(WARNING) << "EasySplat: ignoring invalid camera view file " << path;
    return false;
}
} // namespace

SplatViewer::SplatViewer(const std::string &title)
    : Viewer(title),
      renderer_(SplatRenderer::preferred_mode(device())),
      load_running_(false),
      load_cancel_(false),
      load_done_(false),
      load_success_(false),
      load_done_count_(0),
      load_total_count_(0) {
    // set_background_color(easy3d::vec4(0.06f, 0.06f, 0.07f, 1.0f));
    set_background_color(easy3d::vec4(1.0f, 1.0f, 1.0f, 1.0f));
    show_frame_rate_ = true;
    frame_rate_start_ = std::chrono::steady_clock::now();
    frame_rate_frames_ = 0;
    framerate_ = "fps: -- (-- ms/frame)";
    const std::string manual =
            "EasySplat controls:\n"
            "  Ctrl+O:             open a PLY scene\n"
            "  C:                  cancel a running load\n"
            "  F:                  fit the opaque splats to the view\n"
            "  1, 2, 3, 4:         select SH degree (0-3)\n"
            "  B:                  toggle white/dark background\n"
            "  Left drag:          rotate the camera\n"
            "  Right drag:         pan the camera\n"
            "  Middle drag/wheel:  zoom\n"
            "  Shift + left click: set the orbit pivot to the splat under the cursor\n"
            "  Shift + right click: reset the orbit pivot to the scene center\n"
            "  Ctrl+F:             toggle the frame-rate HUD\n"
            "  F1:                 print this help\n";
    set_usage(manual);
    if (renderer_.mode() != SplatRenderer::Mode::gpu)
        LOG(WARNING) << "EasySplat: GPU splat rendering is unavailable; using the CPU reference renderer";

    // bind_shortcut needs a callback that takes a viewer and returns bool.
    bind_shortcut([this](easy3d::Viewer *) {
        fit_camera();
        update();
        return true;
    }, KEY_F);
    bind_shortcut([this](easy3d::Viewer *) {
        if (!load_running_.load())
            return false;
        load_cancel_.store(true);
        LOG(INFO) << "EasySplat: cancelling load";
        return true;
    }, KEY_C);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(0);
        update_status();
        update();
        return true;
    }, KEY_1);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(1);
        update_status();
        update();
        return true;
    }, KEY_2);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(2);
        update_status();
        update();
        return true;
    }, KEY_3);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(3);
        update_status();
        update();
        return true;
    }, KEY_4);
    bind_shortcut([this](easy3d::Viewer *) {
        dark_background_ = !dark_background_;
        set_background_color(dark_background_ ? easy3d::vec4(0.06f, 0.06f, 0.07f, 1.0f)
                                              : easy3d::vec4(1.0f, 1.0f, 1.0f, 1.0f));
        update();
        return true;
    }, KEY_B);
    update_status();
}

SplatViewer::~SplatViewer() {
    save_current_view();
    cancel_and_join_loader();
}

void SplatViewer::set_startup_camera(const SplatCameraOptions &options) {
    startup_camera_ = options;
    has_startup_camera_ = options.has_position || options.has_target ||
                          options.has_up || options.has_fov;
}

void SplatViewer::cancel_and_join_loader() {
    load_cancel_.store(true);
    if (loader_thread_.joinable())
        loader_thread_.join();
    load_running_.store(false);
    load_done_.store(false);
}

void SplatViewer::update_status() {
    std::string text;
    if (load_running_.load()) {
        std::string name;
        {
            std::lock_guard<std::mutex> lock(loader_mutex_);
            name = pending_file_name_;
        }
        const std::size_t total = load_total_count_.load();
        const std::size_t done = load_done_count_.load();
        const int percent = total > 0 ? static_cast<int>((done * 100) / total) : -1;
        text = "Loading " + easy3d::file_system::base_name(name);
        if (percent >= 0)
            text += " (" + std::to_string(percent) + "%)";
        text += " | C cancel";
    } else if (!last_error_.empty()) {
        text = last_error_ == "load cancelled" ? "Load cancelled" : "Load failed: " + last_error_;
        if (!model_.empty()) {
            text += " | showing " + easy3d::file_system::base_name(current_file_);
        }
    } else if (!model_.empty()) {
        text = easy3d::file_system::base_name(current_file_) + " | " +
               std::to_string(model_.splat_count()) + " splats | SH " +
               std::to_string(model_.active_sh_degree()) + "/" +
               std::to_string(model_.sh_degree()) + " | " +
               std::to_string(model_.memory_usage_bytes() / (1024 * 1024)) + " MiB";
        if (model_.skipped_splat_count() > 0)
            text += " | skipped " + std::to_string(model_.skipped_splat_count());
        text += " | 1-4 SH, B background, F fit, C cancel";
    } else {
        text = "EasySplat | no scene | Ctrl+O open PLY";
    }
    // "default" keeps the F1 manual; only the on-screen hint changes.
    set_usage("default", text);
}

bool SplatViewer::load(const std::string &file_name) {
    save_current_view();
    cancel_and_join_loader();
    if (loading_animation_) {
        set_animation(false);
        set_animation_callback(nullptr);
        loading_animation_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(loader_mutex_);
        pending_model_.reset();
        pending_error_.clear();
        pending_file_name_ = file_name;
    }
    reported_percent_ = -1;

    std::string error;
    last_error_.clear();
    if (!model_.load_splat_ply(file_name, error)) {
        has_startup_camera_ = false;
        last_error_ = error;
        update_status();
        LOG(ERROR) << "EasySplat: " << error;
        return false;
    }
    renderer_.invalidate_cache();
    current_file_ = file_name;
    apply_initial_camera(file_name);
    update();
    update_status();
    LOG(INFO) << "EasySplat: loaded " << model_.splat_count() << " splats (SH degree "
              << model_.sh_degree() << ", " << (model_.memory_usage_bytes() / (1024 * 1024))
              << " MiB compact model) from " << file_name;
    if (model_.skipped_splat_count() > 0)
        LOG(WARNING) << "EasySplat: skipped " << model_.skipped_splat_count()
                     << " invalid splat(s) in " << file_name;
    return true;
}

bool SplatViewer::load_async(const std::string &file_name) {
    save_current_view();
    cancel_and_join_loader();
    if (loading_animation_) {
        set_animation(false);
        set_animation_callback(nullptr);
        loading_animation_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(loader_mutex_);
        pending_model_.reset();
        pending_error_.clear();
        pending_file_name_ = file_name;
    }
    load_cancel_.store(false);
    load_done_.store(false);
    load_success_.store(false);
    load_done_count_.store(0);
    load_total_count_.store(0);
    reported_percent_ = -1;
    last_error_.clear();
    load_running_.store(true);
    update_status();

    loader_thread_ = std::thread([this, file_name]() {
        bool ok = false;
        std::string error;
        std::unique_ptr<SplatModel> loaded(new SplatModel());
        try {
            SplatModel::LoadOptions options;
            options.progress = [this](std::size_t done, std::size_t total) {
                load_done_count_.store(done);
                load_total_count_.store(total);
            };
            options.cancelled = [this]() { return load_cancel_.load(); };
            ok = loaded->load_splat_ply(file_name, error, options);
        } catch (const std::exception &e) {
            error = e.what();
            ok = false;
        } catch (...) {
            error = "unknown error";
            ok = false;
        }
        const bool cancelled = load_cancel_.load();
        {
            std::lock_guard<std::mutex> lock(loader_mutex_);
            if (ok && !cancelled) {
                pending_model_ = std::move(loaded);
                pending_error_.clear();
            } else {
                pending_error_ = cancelled ? "load cancelled"
                                           : (error.empty() ? "load failed" : error);
                pending_model_.reset();
            }
        }
        load_success_.store(ok && !cancelled);
        load_done_.store(true);
    });
    return true;
}

bool SplatViewer::open() {
    const std::vector<std::string> filters = {
            "3D Gaussian Splatting PLY (*.ply)",
            "All Files (*.*)"
    };
    std::string dir = current_file_.empty()
            ? easy3d::resource::directory() + "/data"
            : easy3d::file_system::parent_directory(current_file_);
    if (!easy3d::file_system::is_directory(dir))
        dir = easy3d::file_system::current_working_directory();
    const std::string file_name = easy3d::dialog::open("Open a 3D Gaussian Splatting PLY", dir, filters);
    if (file_name.empty())
        return false;
    return load_async(file_name);
}

bool SplatViewer::drop_event(const std::vector<std::string> &filenames) {
    for (const std::string &file_name : filenames) {
        if (easy3d::file_system::extension(file_name) == "ply")
            return load_async(file_name);
    }
    return false;
}

easy3d::vec3 SplatViewer::point_under_pixel(int x, int y, bool &found) const {
    found = false;
    if (model_.empty())
        return easy3d::vec3(0.0f);
    int px = 0, py = 0;
    if (!window_pixel(x, y, px, py))
        return easy3d::vec3(0.0f);
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    if (fw <= 0 || fh <= 0)
        return easy3d::vec3(0.0f);
    const easy3d::Camera *cam = camera();
    const splat_math::FrameView frame = splat_math::make_frame_view(
            fw, fh, cam->model_view_matrix(), cam->projection_matrix(), cam->position());
    float depth = 1.0f;
    if (!splat_math::pick_splat(model_.data(), frame,
                                easy3d::vec2(float(px) + 0.5f, float(py) + 0.5f), depth))
        return easy3d::vec3(0.0f);
    try {
        const easy3d::vec3 point = pixel_to_world(px, py, depth);
        found = std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
        return found ? point : easy3d::vec3(0.0f);
    } catch (const std::exception &) {
        return easy3d::vec3(0.0f);
    }
}

void SplatViewer::fit_camera() {
    // SplatModel bounds cover the opaque splats. show_entire_scene() uses the
    // current field of view and aspect ratio to fit those bounds.
    const easy3d::Box3 &bounds = model_.bounds();
    camera()->set_scene_bounding_box(bounds.min_point(), bounds.max_point());
    camera()->set_view_direction(easy3d::vec3(0.0f, 0.0f, -1.0f));
    camera()->set_up_vector(easy3d::vec3(0.0f, -1.0f, 0.0f));
    camera()->show_entire_scene();
}

void SplatViewer::apply_camera_pose(const easy3d::vec3 &position, const easy3d::vec3 &target,
                                    const easy3d::vec3 &up, float fov_degrees) {
    const easy3d::Box3 &bounds = model_.bounds();
    camera()->set_scene_bounding_box(bounds.min_point(), bounds.max_point());
    const float fov = std::min(179.0f, std::max(1.0f, fov_degrees)) * M_PI / 180.0f;
    camera()->set_field_of_view(fov);

    easy3d::vec3 view_direction = target - position;
    if (view_direction.length2() < 1e-10f) {
        const easy3d::vec3 center =
                (bounds.min_point() + bounds.max_point()) * 0.5f;
        view_direction = center - position;
        if (view_direction.length2() < 1e-10f)
            view_direction = easy3d::vec3(0.0f, 0.0f, -1.0f);
    }
    camera()->set_position(position);
    camera()->set_up_vector(usable_up_vector(up, view_direction));
    camera()->look_at(position + view_direction);
}

void SplatViewer::apply_initial_camera(const std::string &file_name) {
    const easy3d::Box3 &bounds = model_.bounds();
    const easy3d::vec3 center = (bounds.min_point() + bounds.max_point()) * 0.5f;

    if (has_startup_camera_) {
        const SplatCameraOptions options = startup_camera_;
        has_startup_camera_ = false;
        if (options.has_position) {
            const easy3d::vec3 target = options.has_target ? options.target : center;
            const easy3d::vec3 up = options.has_up ? options.up : easy3d::vec3(0.0f, -1.0f, 0.0f);
            const float fov_degrees = options.has_fov
                    ? options.fov_degrees : camera()->field_of_view() * 180.0f / M_PI;
            apply_camera_pose(options.position, target, up, fov_degrees);
        } else {
            if (options.has_fov)
                camera()->set_field_of_view(options.fov_degrees * M_PI / 180.0f);
            fit_camera();
            if (options.has_target)
                camera()->look_at(options.target);
            if (options.has_up)
                camera()->set_up_vector(usable_up_vector(options.up, camera()->view_direction()));
        }
        LOG(INFO) << "EasySplat: using command-line camera options";
        return;
    }

    SavedCameraView saved;
    if (load_view_file(file_name, saved)) {
        apply_camera_pose(saved.position, saved.target, saved.up, saved.fov_degrees);
        LOG(INFO) << "EasySplat: restored the last camera view for " << file_name;
        return;
    }
    fit_camera();
}

void SplatViewer::save_current_view() {
    if (current_file_.empty() || model_.empty())
        return;
    if (!save_view_file(current_file_, camera()))
        LOG(WARNING) << "EasySplat: could not save the camera view to "
                     << view_file_path(current_file_);
}

void SplatViewer::poll_loader() {
    if (!load_running_.load())
        return;
    if (!load_done_.load()) {
        if (!loading_animation_) {
            set_animation_callback([](easy3d::ViewerBase *) { return true; });
            set_animation(true);
            loading_animation_ = true;
        }
        const std::size_t total = load_total_count_.load();
        const std::size_t done = load_done_count_.load();
        const int percent = total > 0 ? static_cast<int>((done * 100) / total) : -1;
        if (percent != reported_percent_) {
            reported_percent_ = percent;
            std::string name;
            {
                std::lock_guard<std::mutex> lock(loader_mutex_);
                name = pending_file_name_;
            }
            std::string title = "EasySplat - loading " + easy3d::file_system::base_name(name);
            if (percent >= 0)
                title += " (" + std::to_string(percent) + "%)";
            set_title(title);
            update_status();
        }
        return;
    }

    if (loader_thread_.joinable())
        loader_thread_.join();
    load_running_.store(false);
    if (loading_animation_) {
        set_animation(false);
        set_animation_callback(nullptr);
        loading_animation_ = false;
    }

    std::string error;
    std::string file_name;
    std::unique_ptr<SplatModel> loaded;
    {
        std::lock_guard<std::mutex> lock(loader_mutex_);
        error = pending_error_;
        file_name = pending_file_name_;
        loaded = std::move(pending_model_);
    }
    if (load_success_.load() && loaded) {
        model_ = std::move(*loaded);
        renderer_.invalidate_cache();
        current_file_ = file_name;
        last_error_.clear();
        apply_initial_camera(file_name);
        update_status();
        update();
        LOG(INFO) << "EasySplat: loaded " << model_.splat_count() << " splats (SH degree "
                  << model_.sh_degree() << ", " << (model_.memory_usage_bytes() / (1024 * 1024))
                  << " MiB compact model) from " << file_name;
        if (model_.skipped_splat_count() > 0)
            LOG(WARNING) << "EasySplat: skipped " << model_.skipped_splat_count()
                         << " invalid splat(s) in " << file_name;
        set_title("EasySplat");
    } else {
        has_startup_camera_ = false;
        if (error.empty())
            error = "load failed";
        last_error_ = error;
        update_status();
        LOG(ERROR) << "EasySplat: " << error;
        set_title(error == "load cancelled" ? "EasySplat" : "EasySplat - load failed");
    }
    reported_percent_ = -1;
}


void SplatViewer::pre_draw() {
    poll_loader();
    Viewer::pre_draw();

    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);

    std::vector<easy3d::graphics::DrawCommand> commands;
    const bool changed = renderer_.update_overlay(
            model_, fw, fh,
            camera()->model_view_matrix(),
            camera()->projection_matrix(),
            camera()->position(),
            commands);
    if (changed)
        set_overlays(std::move(commands), false);
}
