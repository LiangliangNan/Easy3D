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

#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <easy3d/renderer/camera.h>
#include <easy3d/util/dialogs.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/resource.h>

namespace {
std::string base_name(const std::string &path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
} // namespace

SplatViewer::SplatViewer(const std::string &title)
    : Viewer(title),
      load_running_(false),
      load_cancel_(false),
      load_done_(false),
      load_success_(false),
      load_done_count_(0),
      load_total_count_(0) {
    // set_background_color(easy3d::vec4(0.06f, 0.06f, 0.07f, 1.0f));
    set_background_color(easy3d::vec4(1.0f, 1.0f, 1.0f, 1.0f));
    set_usage("", "EasySplat: Ctrl+O open PLY, C cancel load, F fit, 1-4 SH degree, B background, drag orbit, wheel zoom");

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
        update();
        return true;
    }, KEY_1);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(1);
        update();
        return true;
    }, KEY_2);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(2);
        update();
        return true;
    }, KEY_3);
    bind_shortcut([this](easy3d::Viewer *) {
        model_.set_sh_degree(3);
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
}

SplatViewer::~SplatViewer() {
    cancel_and_join_loader();
}

void SplatViewer::cancel_and_join_loader() {
    load_cancel_.store(true);
    if (loader_thread_.joinable())
        loader_thread_.join();
    load_running_.store(false);
    load_done_.store(false);
}

bool SplatViewer::load(const std::string &file_name) {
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
    if (!model_.load_splat_ply(file_name, error)) {
        LOG(ERROR) << "EasySplat: " << error;
        return false;
    }
    renderer_.invalidate_cache();
    fit_camera();
    update();
    LOG(INFO) << "EasySplat: loaded " << model_.splat_count() << " splats (SH degree "
              << model_.sh_degree() << ", " << (model_.memory_usage_bytes() / (1024 * 1024))
              << " MiB compact model) from " << file_name;
    if (model_.skipped_splat_count() > 0)
        LOG(WARNING) << "EasySplat: skipped " << model_.skipped_splat_count()
                     << " invalid splat(s) in " << file_name;
    return true;
}

bool SplatViewer::load_async(const std::string &file_name) {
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
    load_running_.store(true);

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
    const std::string dir = easy3d::resource::directory() + "/data";
    const std::string file_name = easy3d::dialog::open("Open a 3D Gaussian Splatting PLY", dir, filters);
    if (file_name.empty())
        return false;
    return load_async(file_name);
}

void SplatViewer::fit_camera() {
    // SplatModel always provides a valid box, including the empty-scene fallback.
    const easy3d::Box3 &bounds = model_.bounds();
    camera()->set_scene_bounding_box(bounds.min_point(), bounds.max_point());
    camera()->set_view_direction(easy3d::vec3(0.0f, 0.0f, -1.0f));
    camera()->set_up_vector(easy3d::vec3(0.0f, -1.0f, 0.0f));
    camera()->show_entire_scene();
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
            std::string title = "EasySplat - loading " + base_name(name);
            if (percent >= 0)
                title += " (" + std::to_string(percent) + "%)";
            set_title(title);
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
        fit_camera();
        update();
        LOG(INFO) << "EasySplat: loaded " << model_.splat_count() << " splats (SH degree "
                  << model_.sh_degree() << ", " << (model_.memory_usage_bytes() / (1024 * 1024))
                  << " MiB compact model) from " << file_name;
        if (model_.skipped_splat_count() > 0)
            LOG(WARNING) << "EasySplat: skipped " << model_.skipped_splat_count()
                         << " invalid splat(s) in " << file_name;
        set_title("EasySplat");
    } else {
        if (error.empty())
            error = "load failed";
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
