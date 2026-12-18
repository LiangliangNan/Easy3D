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

#include <easy3d/viewer/viewer.h>

#include "splat_renderer.h"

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

    /// Load one 3D Gaussian Splatting PLY file synchronously and fit the camera.
    bool load(const std::string &file_name);

    /// Load a PLY file on a worker thread. Progress and cancellation are handled
    /// on the UI thread; the previous model remains visible until commit.
    bool load_async(const std::string &file_name);

    /// Open a PLY file through the native file dialog.
    bool open() override;

protected:
    void pre_draw() override;

private:
    void fit_camera();
    void cancel_and_join_loader();
    void poll_loader();

    SplatModel model_;
    SplatRenderer renderer_;
    bool dark_background_ = false;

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
