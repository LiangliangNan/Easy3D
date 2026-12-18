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


#ifndef EASYSPLAT_SPLAT_VIEWER_H
#define EASYSPLAT_SPLAT_VIEWER_H

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <easy3d/core/types.h>
#include <easy3d/viewer/viewer.h>

#include "splat_renderer.h"

/// Optional camera view from the command line. When any field is set, the
/// scene uses the default fit plus these overrides instead of the saved view.
struct SplatCameraOptions {
    bool has_position = false;
    bool has_target = false;
    bool has_up = false;
    bool has_fov = false;
    easy3d::vec3 position = easy3d::vec3(0.0f);
    easy3d::vec3 target = easy3d::vec3(0.0f);
    easy3d::vec3 up = easy3d::vec3(0.0f, -1.0f, 0.0f);
    float fov_degrees = 45.0f;
};

/**
 * Easy3D viewer wrapper for EasySplat.
 *
 * SplatViewer supplies the Easy3D Viewer, camera, file dialogs, and the final
 * overlay submission. SplatModel owns model data and metadata; SplatRenderer
 * owns overlay math, texture, cache, and commands.
 */
class SplatViewer : public easy3d::Viewer {
public:
    explicit SplatViewer(const std::string &title = "EasySplat");
    ~SplatViewer() override;

    /// Load one 3D Gaussian Splatting PLY file synchronously and set the camera.
    bool load(const std::string &file_name);

    /// Load a PLY file on a worker thread. Progress and cancellation are handled
    /// on the UI thread; the previous model remains visible until commit.
    bool load_async(const std::string &file_name);

    /// Open a PLY file through the native file dialog.
    bool open() override;

    /// Return the world point on the frontmost visible splat under a window pixel.
    easy3d::vec3 point_under_pixel(int x, int y, bool &found) const override;

    /// Set command-line camera overrides. They apply to the next loaded scene.
    void set_startup_camera(const SplatCameraOptions &options);

protected:
    void pre_draw() override;
    bool drop_event(const std::vector<std::string> &filenames) override;

private:
    void fit_camera();
    void apply_camera_pose(const easy3d::vec3 &position, const easy3d::vec3 &target,
                           const easy3d::vec3 &up, float fov_degrees);
    void apply_initial_camera(const std::string &file_name);
    void save_current_view();
    void cancel_and_join_loader();
    void poll_loader();
    void update_status();

    SplatModel model_;
    SplatRenderer renderer_;
    bool dark_background_ = false;
    std::string current_file_;
    std::string last_error_;
    SplatCameraOptions startup_camera_;
    bool has_startup_camera_ = false;

    std::thread loader_thread_;
    mutable std::mutex loader_mutex_;
    std::unique_ptr<SplatModel> pending_model_;
    std::string pending_error_;
    std::string pending_file_name_;
    std::atomic<bool> load_running_;
    std::atomic<bool> load_cancel_;
    std::atomic<bool> load_done_;
    std::atomic<bool> load_success_;
    std::atomic<std::size_t> load_done_count_;
    std::atomic<std::size_t> load_total_count_;
    int reported_percent_ = -1;
    bool loading_animation_ = false;
};

#endif // EASYSPLAT_SPLAT_VIEWER_H
