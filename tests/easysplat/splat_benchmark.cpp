// SPDX-License-Identifier: GPL-3.0-or-later
#include "splat_model.h"
#include "splat_renderer.h"
#include "splat_timing.h"

#include <easy3d/core/mat.h>
#include <easy3d/renderer/render_device.h>
#ifdef EASY3D_TEST_OPENGL
#include <easy3d/util/initializer.h>
#include <easy3d/viewer/offscreen.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "easy3d/util/resource.h"

using namespace easy3d;

namespace {

constexpr int kWidth = 1280;
constexpr int kHeight = 720;
constexpr float kFovY = 3.14159265358979323846f * 0.25f;
constexpr float kNear = 0.1f;
constexpr float kFar = 100.0f;

using splat_timing::elapsed_ms;

mat4 make_view(const vec3 &camera) {
    return mat4::translation(-camera);
}

mat4 make_projection(int width, int height) {
    const float aspect = float(width) / float(height);
    const float f = 1.0f / std::tan(kFovY * 0.5f);
    mat4 projection(0.0f);
    projection(0, 0) = f / aspect;
    projection(1, 1) = f;
    projection(2, 2) = (kNear + kFar) / (kNear - kFar);
    projection(2, 3) = 2.0f * kNear * kFar / (kNear - kFar);
    projection(3, 2) = -1.0f;
    return projection;
}

long peak_rss_kb() {
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("VmHWM:", 0) == 0) {
            std::istringstream stream(line.substr(6));
            long value = 0;
            stream >> value;
            return value;
        }
    }
    return 0;
}

std::string arg_value(int argc, char **argv, const std::string &name, const std::string &fallback) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (argv[i] == name)
            return argv[i + 1];
    }
    return fallback;
}

} // namespace

int main(int argc, char **argv) {
    const std::string ply = arg_value(argc, argv, "--ply", resource::directory() + "/data/3dgs_fly.ply");
    const int frames = std::atoi(arg_value(argc, argv, "--frames", "5").c_str());
    const int width = std::atoi(arg_value(argc, argv, "--width", "1280").c_str());
    const int height = std::atoi(arg_value(argc, argv, "--height", "720").c_str());
    const std::string requested_device = arg_value(argc, argv, "--device", "");
    const std::string requested_mode = arg_value(argc, argv, "--mode", "");

    try {
#ifdef EASY3D_TEST_OPENGL
        initialize(false, false, false);
        OffScreen host(1, 1);
        std::unique_ptr<graphics::RenderDevice> device = graphics::create_device();
#else
        graphics::RenderDeviceOptions device_options;
        device_options.device_name = requested_device;
        std::unique_ptr<graphics::RenderDevice> device = graphics::create_device(device_options);
#endif
        using Clock = std::chrono::steady_clock;

        SplatModel model;
        SplatRenderer::Mode mode = SplatRenderer::preferred_mode(*device);
        if (requested_mode == "cpu")
            mode = SplatRenderer::Mode::cpu_reference;
        else if (requested_mode == "gpu")
            mode = SplatRenderer::Mode::gpu;
        SplatRenderer renderer(mode);
        std::string error;
        const auto load_start = Clock::now();
        const bool loaded = model.load_splat_ply(ply, error);
        const auto load_end = Clock::now();
        if (!loaded) {
            std::cerr << "load failed: " << error << '\n';
            return 1;
        }

        const mat4 projection = make_projection(width, height);
        const vec3 camera0(0.0f, 0.0f, 3.0f);
        graphics::RenderOptions options;
        options.background = vec4(1.0f);
        options.samples = 1;
        options.readback = graphics::FrameReadback::color;

        std::vector<graphics::DrawCommand> commands;
        const auto first_update_start = Clock::now();
        renderer.update_overlay(model, width, height, make_view(camera0), projection, camera0, commands);
        const auto first_update_end = Clock::now();
        const auto first_render_start = Clock::now();
        graphics::FrameImage frame = device->render(width, height, commands, options);
        const auto first_render_end = Clock::now();
        const double first_upload_ms = device->last_upload_ms();
        const double first_frame_ms = elapsed_ms(first_update_start, first_render_end);

        double update_total_ms = 0.0;
        double render_total_ms = 0.0;
        double upload_total_ms = 0.0;
        double projection_total_ms = 0.0;
        double sh_total_ms = 0.0;
        double sort_total_ms = 0.0;
        double geometry_total_ms = 0.0;
        for (int f = 0; f < frames; ++f) {
            const float angle = 0.15f * float(f + 1);
            const vec3 camera(0.35f * std::sin(angle), 0.2f * std::sin(angle * 0.7f), 3.0f);
            const auto update_start = Clock::now();
            renderer.update_overlay(model, width, height, make_view(camera), projection, camera, commands);
            const auto update_end = Clock::now();
            frame = device->render(width, height, commands, options);
            const auto render_end = Clock::now();
            update_total_ms += elapsed_ms(update_start, update_end);
            render_total_ms += elapsed_ms(update_end, render_end);
            upload_total_ms += device->last_upload_ms();
            const auto &timings = renderer.last_build_timings();
            projection_total_ms += timings.math.projection_ms;
            sh_total_ms += timings.math.sh_ms;
            sort_total_ms += timings.math.sort_ms;
            geometry_total_ms += timings.geometry_ms;
        }

        // Rendering the same command list again measures the backend's cached upload/draw path.
        const int cached_frames = std::max(1, std::min(3, frames));
        const auto cached_start = Clock::now();
        double cached_upload_total_ms = 0.0;
        for (int f = 0; f < cached_frames; ++f) {
            frame = device->render(width, height, commands, options);
            cached_upload_total_ms += device->last_upload_ms();
        }
        const auto cached_end = Clock::now();
        const double cached_render_ms = elapsed_ms(cached_start, cached_end) / cached_frames;
        const double cached_upload_ms = cached_upload_total_ms / cached_frames;

        // Presentation path without color readback: measures on-screen frame cost.
        options.readback = graphics::FrameReadback::none;
        const int presentation_frames = std::max(1, std::min(3, frames));
        const auto presentation_start = Clock::now();
        for (int f = 0; f < presentation_frames; ++f)
            frame = device->render(width, height, commands, options);
        const auto presentation_end = Clock::now();
        const double presentation_ms = elapsed_ms(presentation_start, presentation_end) / presentation_frames;

        const double updates = std::max(1, frames);
        std::cout << std::fixed << std::setprecision(3)
                  << "scene=" << ply
                  << " device=\"" << device->name() << "\""
                  << " driver=\"" << device->driver_version() << "\""
                  << " mode=" << (mode == SplatRenderer::Mode::gpu ? "gpu" : "cpu")
                  << " splats=" << model.splat_count()
                  << " model_bytes=" << model.memory_usage_bytes()
                  << " sh_degree=" << model.sh_degree()
                  << " width=" << width
                  << " height=" << height
                  << " load_ms=" << elapsed_ms(load_start, load_end)
                  << " first_frame_ms=" << first_frame_ms
                  << " first_update_ms=" << elapsed_ms(first_update_start, first_update_end)
                  << " first_render_ms=" << elapsed_ms(first_render_start, first_render_end)
                  << " first_upload_ms=" << first_upload_ms
                  << " camera_update_ms=" << (update_total_ms + render_total_ms) / updates
                  << " update_ms=" << update_total_ms / updates
                  << " render_ms=" << render_total_ms / updates
                  << " upload_ms=" << upload_total_ms / updates
                  << " projection_ms=" << projection_total_ms / updates
                  << " sh_ms=" << sh_total_ms / updates
                  << " sort_ms=" << sort_total_ms / updates
                  << " geometry_ms=" << geometry_total_ms / updates
                  << " cached_render_ms=" << cached_render_ms
                  << " cached_upload_ms=" << cached_upload_ms
                  << " presentation_ms=" << presentation_ms
                  << " rss_peak_kb=" << peak_rss_kb()
                  << '\n';
        return frame.width == std::uint32_t(width) ? 0 : 2;
    } catch (const std::exception &e) {
        std::cerr << "benchmark failed: " << e.what() << '\n';
        return 1;
    }
}
