// SPDX-License-Identifier: GPL-3.0-or-later
#include "splat_model.h"
#include "splat_renderer.h"

#include <easy3d/core/mat.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/renderer/render_device.h>
#ifdef EASY3D_TEST_OPENGL
#include <easy3d/util/initializer.h>
#include <easy3d/viewer/offscreen.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace easy3d;

namespace {

constexpr int kWidth = 128;
constexpr int kHeight = 96;
constexpr float kFovY = 3.14159265358979323846f * 0.25f;
constexpr float kNear = 0.1f;
constexpr float kFar = 100.0f;
const std::string kReferenceDir = EASYSPLAT_REFERENCE_DIR;

void check(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}

// Remove a test file when the scope ends, including on an exception.
struct TempFile {
    explicit TempFile(const std::string &file) : path(file) {}
    ~TempFile() { std::remove(path.c_str()); }
    std::string path;
};

mat4 make_view(const vec3 &camera) {
    return mat4::translation(-camera);
}

mat4 make_projection(int width = kWidth, int height = kHeight) {
    const float aspect = float(width) / float(height);
    const float f = 1.0f / std::tan(kFovY * 0.5f);
    mat4 projection(0.0f);
    projection(0, 0) = f / aspect;
    projection(1, 1) = f;
    projection(2, 2) = (kNear + kFar) / (kNear - kFar);
    projection(2, 3) = 2.0f * kNear * kFar / (kNear - kFar);
    projection(3, 2) = -1.0f;
    projection(3, 3) = 0.0f;
    return projection;
}

graphics::DrawCommand make_scene_quad(float z, const vec4 &color, std::uint32_t id = 0) {
    std::vector<graphics::Vertex> vertices(4);
    const float xs[4] = {-1.0f, 0.0f, 0.0f, -1.0f}; // left half of the target
    const float ys[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
    for (int i = 0; i < 4; ++i) {
        vertices[i].position = vec3(xs[i], ys[i], z);
        vertices[i].color = color;
    }
    graphics::DrawCommand command;
    command.geometry = std::make_shared<graphics::Geometry>(
            std::move(vertices), std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
    command.color = color;
    command.object_id = id;
    return command;
}

bool load_reference(std::vector<std::array<double, 12>> &rows, const std::string &name) {
    std::ifstream input(kReferenceDir + "/" + name + ".txt");
    if (!input)
        return false;
    rows.clear();
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream stream(line);
        std::array<double, 12> row;
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (!(stream >> row[i]))
                return false;
        }
        rows.push_back(row);
    }
    return !rows.empty();
}

bool load_png(std::vector<unsigned char> &rgba, const std::string &path,
              int expected_width, int expected_height) {
    int width = 0, height = 0, channels = 0;
    if (!ImageIO::load(path, rgba, width, height, channels, 4, false))
        return false;
    return width == expected_width && height == expected_height &&
           rgba.size() == static_cast<std::size_t>(width) * height * 4;
}

bool load_reference_image(std::vector<unsigned char> &rgba, const std::string &name,
                          int expected_width, int expected_height) {
    return load_png(rgba, kReferenceDir + "/" + name + ".png", expected_width, expected_height);
}

std::string point_message(const std::string &name, const std::string &message) {
    return name + ": " + message;
}

struct Geometry2D {
    double cx, cy;
    double cov_xx, cov_xy, cov_yy;
};

Geometry2D geometry_from_corners(double p0x, double p0y, double p1x, double p1y,
                                 double p2x, double p2y, double p3x, double p3y) {
    const double cx = 0.5 * (p0x + p2x);
    const double cy = 0.5 * (p0y + p2y);
    const double ax1x = 0.25 * (p2x - p0x + p1x - p3x);
    const double ax1y = 0.25 * (p2y - p0y + p1y - p3y);
    const double ax2x = 0.25 * (p2x - p0x - p1x + p3x);
    const double ax2y = 0.25 * (p2y - p0y - p1y + p3y);
    return {cx, cy,
            ax1x * ax1x + ax2x * ax2x,
            ax1x * ax1y + ax2x * ax2y,
            ax1y * ax1y + ax2y * ax2y};
}

void check_image_match(const graphics::FrameImage &frame, const std::vector<unsigned char> &reference,
                       int width, int height, const std::string &name) {
    const std::size_t pixels = static_cast<std::size_t>(width) * height;
    double sum = 0.0;
    int max_diff = 0;
    std::size_t over_8 = 0;
    for (std::size_t p = 0; p < pixels; ++p) {
        for (int c = 0; c < 3; ++c) {
            const int diff = std::abs(int(frame.rgba[p * 4 + c]) - int(reference[p * 4 + c]));
            sum += diff;
            max_diff = std::max(max_diff, diff);
            if (diff > 8)
                ++over_8;
        }
    }
    const double mean = sum / double(pixels * 3);
    std::cout << "  image " << name << ": mean=" << mean
              << " max=" << max_diff << " over8=" << over_8 << '\n';
    check(mean <= 1.0, point_message(name, "rendered image mean error with reference is too high"));
    check(max_diff <= 12, point_message(name, "rendered image max error with reference is too high"));
    check(over_8 == 0, point_message(name, "pixels differ strongly from reference"));
}

void check_frames_match(const graphics::FrameImage &frame, const graphics::FrameImage &expected,
                        const std::string &name) {
    check(frame.width == expected.width && frame.height == expected.height &&
          frame.rgba.size() == expected.rgba.size(),
          point_message(name, "frame dimensions differ"));
    const std::size_t pixels = static_cast<std::size_t>(frame.width) * frame.height;
    double sum = 0.0;
    int max_diff = 0;
    std::size_t over_8 = 0;
    for (std::size_t p = 0; p < pixels; ++p) {
        for (int c = 0; c < 3; ++c) {
            const int diff = std::abs(int(frame.rgba[p * 4 + c]) - int(expected.rgba[p * 4 + c]));
            sum += diff;
            max_diff = std::max(max_diff, diff);
            if (diff > 8)
                ++over_8;
        }
    }
    const double mean = sum / double(pixels * 3);
    std::cout << "  frame " << name << ": mean=" << mean
              << " max=" << max_diff << " over8=" << over_8 << '\n';
    check(mean <= 1.0, point_message(name, "GPU frame mean error against CPU frame is too high"));
    check(max_diff <= 12, point_message(name, "GPU frame max error against CPU frame is too high"));
    check(over_8 == 0, point_message(name, "GPU frame differs strongly from CPU frame"));
}

void check_reference_case(graphics::RenderDevice &device, const std::string &name,
                          const std::string &ply_name, const vec3 &camera,
                          const vec3 &background, int width, int height,
                          bool use_external_reference) {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/" + ply_name, error),
          point_message(name, "load failed: " + error));
    check(model.skipped_splat_count() == 0, point_message(name, "reference scene skipped splats"));

    std::vector<std::array<double, 12>> rows;
    const std::string table_name = name == "sh0_dark" ? "sh0" : name;
    check(load_reference(rows, table_name), point_message(name, "cannot read reference math table"));

    const mat4 view = make_view(camera);
    const mat4 projection = make_projection(width, height);
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, width, height, view, projection, camera, commands),
          point_message(name, "overlay did not rebuild"));
    check(commands.size() == 1 && commands[0].geometry,
          point_message(name, "expected one overlay command"));
    check(commands[0].overlay && commands[0].overlay_depth_test,
          point_message(name, "splat overlay must enable scene depth testing"));
    check(commands[0].geometry->vertices().size() == rows.size() * 4,
          point_message(name, "unexpected visible splat count"));

    const auto &vertices = commands[0].geometry->vertices();
    double max_center_error = 0.0;
    double max_covariance_error = 0.0;
    double max_color_error = 0.0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto &row = rows[i];
        // Compare the projected center and 2D covariance reconstructed from the
        // quad axes. Eigenvector order and sign are arbitrary for near-isotropic
        // splats, while the footprint and image are identical.
        const Geometry2D expected = geometry_from_corners(
                row[0], row[1], row[2], row[3], row[4], row[5], row[6], row[7]);

        const vec3 &q0 = vertices[i * 4 + 0].position;
        const vec3 &q1 = vertices[i * 4 + 1].position;
        const vec3 &q2 = vertices[i * 4 + 2].position;
        const vec3 &q3 = vertices[i * 4 + 3].position;
        const Geometry2D actual = geometry_from_corners(
                q0.x, q0.y, q1.x, q1.y, q2.x, q2.y, q3.x, q3.y);
        max_center_error = std::max(max_center_error, std::abs(actual.cx - expected.cx));
        max_center_error = std::max(max_center_error, std::abs(actual.cy - expected.cy));
        max_covariance_error = std::max(max_covariance_error, std::abs(actual.cov_xx - expected.cov_xx));
        max_covariance_error = std::max(max_covariance_error, std::abs(actual.cov_xy - expected.cov_xy));
        max_covariance_error = std::max(max_covariance_error, std::abs(actual.cov_yy - expected.cov_yy));

        const vec4 color = vertices[i * 4].color;
        max_color_error = std::max(max_color_error, std::abs(double(color.x) - row[8]));
        max_color_error = std::max(max_color_error, std::abs(double(color.y) - row[9]));
        max_color_error = std::max(max_color_error, std::abs(double(color.z) - row[10]));
        max_color_error = std::max(max_color_error, std::abs(double(color.w) - row[11]));
        check(std::isfinite(q0.z) && std::isfinite(q1.z) && std::isfinite(q2.z) && std::isfinite(q3.z),
              point_message(name, "non-finite screen depth"));
    }
    std::cout << "  math " << name << ": center=" << max_center_error
              << " covariance=" << max_covariance_error << " color=" << max_color_error << '\n';
    check(max_center_error < 0.02, point_message(name, "quad center differs from reference"));
    check(max_covariance_error < 0.01, point_message(name, "quad covariance differs from reference"));
    check(max_color_error < 0.001, point_message(name, "SH/opacity differs from reference"));

    graphics::RenderOptions options;
    options.background = vec4(background.x, background.y, background.z, 1.0f);
    options.samples = 1;
    options.readback = graphics::FrameReadback::color;
    const graphics::FrameImage frame = device.render(width, height, commands, options);
    check(frame.width == std::uint32_t(width) && frame.height == std::uint32_t(height) &&
          frame.rgba.size() == static_cast<std::size_t>(width) * height * 4,
          point_message(name, "rendered frame has wrong dimensions"));

    std::vector<unsigned char> reference;
    check(load_reference_image(reference, name, width, height),
          point_message(name, "cannot read reference image"));
    check_image_match(frame, reference, width, height, name);

    // The original CUDA rasterizer cannot define the stable tie-break, the
    // original near-plane cull, or the SuperSplat screen-size clamp. Those
    // three cases are compared only with the CPU reference.
    const bool has_external = use_external_reference &&
                              name != "tie" && name != "near_plane" && name != "large_radius";
    std::vector<unsigned char> external;
    if (has_external) {
        check(load_png(external, std::string(EASYSPLAT_EXTERNAL_REFERENCE_DIR) + "/" + name + ".png",
                       width, height),
              point_message(name, "cannot read original-rasterizer reference image"));
        check_image_match(frame, external, width, height, name + "_external_cpu");
    }

    if (device.capabilities().splat) {
        SplatRenderer gpu_renderer;
        std::vector<graphics::DrawCommand> gpu_commands;
        check(gpu_renderer.update_overlay(model, width, height, view, projection, camera, gpu_commands),
              point_message(name + "_gpu", "GPU overlay did not build"));
        check(gpu_commands.size() == 1 && gpu_commands[0].splats,
              point_message(name + "_gpu", "expected one GPU splat command"));
        const graphics::FrameImage gpu_frame = device.render(width, height, gpu_commands, options);
        check_image_match(gpu_frame, reference, width, height, name + "_gpu");
        if (has_external)
            check_image_match(gpu_frame, external, width, height, name + "_external_gpu");
    }
}

void test_reference_cases(graphics::RenderDevice &device) {
    struct ReferenceCase {
        const char *name;
        const char *ply;
        vec3 camera;
        vec3 background;
        int width;
        int height;
    };
    const vec3 white(1.0f, 1.0f, 1.0f);
    const ReferenceCase cases[] = {
            {"sh0", "sh0.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"sh0_dark", "sh0.ply", vec3(0.0f, 0.0f, 4.0f), vec3(0.05f, 0.1f, 0.2f), kWidth, kHeight},
            {"clamp", "clamp.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"sh1", "sh1.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"sh2", "sh2.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"sh3_a", "sh3.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"sh3_b", "sh3.ply", vec3(0.8f, -0.6f, 4.0f), white, kWidth, kHeight},
            {"rotated", "rotated.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"overlap", "overlap.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"tie", "tie.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"overlap_portrait", "overlap.ply", vec3(0.0f, 0.0f, 4.0f), white, 80, 128},
            {"rotated_wide", "rotated.ply", vec3(0.0f, 0.0f, 4.0f), white, 160, 72},
            {"near_plane", "near_plane.ply", vec3(0.0f, 0.0f, 4.05f), white, kWidth, kHeight},
            {"large_radius", "large_radius.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"alpha_edge", "alpha_edge.ply", vec3(0.0f, 0.0f, 4.0f), white, kWidth, kHeight},
            {"background_light", "overlap.ply", vec3(0.0f, 0.0f, 4.0f), vec3(0.85f, 0.82f, 0.72f), kWidth, kHeight},
            {"background_dark", "overlap.ply", vec3(0.0f, 0.0f, 4.0f), vec3(0.02f, 0.04f, 0.08f), kWidth, kHeight},
    };
    const std::string external_dir = EASYSPLAT_EXTERNAL_REFERENCE_DIR;
    const bool use_external_reference =
            std::ifstream(external_dir + "/sh0.png", std::ios::binary).good();
    if (use_external_reference)
        std::cout << "  external reference: original CUDA rasterizer images in "
                  << external_dir << '\n';
    else
        std::cout << "  external reference: not generated (build target "
                     "easysplat_external_reference enables it)\n";
    for (const ReferenceCase &item : cases)
        check_reference_case(device, item.name, item.ply, item.camera, item.background,
                             item.width, item.height, use_external_reference);
}

bool reference_pick_splat(const splat_math::SplatData &splats, const splat_math::FrameView &frame,
                          const vec2 &pixel, float &depth_01) {
    if (splats.empty() || !(frame.width > 0.0f) || !(frame.height > 0.0f) ||
        !std::isfinite(pixel.x) || !std::isfinite(pixel.y) ||
        pixel.x < 0.0f || pixel.y < 0.0f || pixel.x >= frame.width || pixel.y >= frame.height)
        return false;
    const float edge = std::exp(-4.5f);
    bool found = false;
    float best_depth = 0.0f;
    float best_ndc_z = 0.0f;
    for (std::size_t i = 0; i < splats.size(); ++i) {
        splat_math::ProjectedSplat projected;
        if (!splat_math::project_splat(splats, i, frame, projected))
            continue;
        if (found && projected.depth >= best_depth)
            continue;
        const float dx = pixel.x - projected.center.x;
        const float dy = pixel.y - projected.center.y;
        const float det = projected.axis1.x * projected.axis2.y - projected.axis1.y * projected.axis2.x;
        if (!std::isfinite(det) || std::abs(det) < 1e-12f)
            continue;
        const float u = (dx * projected.axis2.y - dy * projected.axis2.x) / det;
        const float v = (projected.axis1.x * dy - projected.axis1.y * dx) / det;
        const float r2 = u * u + v * v;
        if (!(r2 < 1.0f))
            continue;
        const float alpha = projected.opacity * (std::exp(-4.5f * r2) - edge) / (1.0f - edge);
        if (!(alpha >= 1.0f / 255.0f))
            continue;
        best_depth = projected.depth;
        best_ndc_z = projected.ndc_z;
        found = true;
    }
    if (!found)
        return false;
    depth_01 = best_ndc_z * 0.5f + 0.5f;
    return std::isfinite(depth_01) && depth_01 >= 0.0f && depth_01 <= 1.0f;
}

void test_splat_picking() {
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const splat_math::FrameView frame = splat_math::make_frame_view(
            kWidth, kHeight, make_view(camera), make_projection(), camera);
    const vec2 center(64.5f, 48.5f);
    float depth = 0.0f;

    splat_math::SplatData data;
    data.positions = {vec3(0.0f, 0.0f, 3.0f), vec3(0.0f, 0.0f, 2.0f), vec3(1.2f, 0.0f, 3.0f)};
    data.covariances.resize(3);
    for (auto &covariance : data.covariances) {
        covariance.xx = 0.04f;
        covariance.yy = 0.04f;
        covariance.zz = 0.04f;
    }
    data.opacities = {1.0f, 1.0f, 1.0f};
    splat_math::ProjectedSplat near_splat, far_splat;
    check(splat_math::project_splat(data, 0, frame, near_splat), "near pick fixture did not project");
    check(splat_math::project_splat(data, 1, frame, far_splat), "far pick fixture did not project");
    check(splat_math::pick_splat(data, frame, center, depth), "splat picking missed the center splats");
    check(std::abs(depth - (near_splat.ndc_z * 0.5f + 0.5f)) < 1e-4f,
          "splat picking did not choose the frontmost splat");

    data.opacities[0] = 0.0f;
    check(splat_math::pick_splat(data, frame, center, depth), "splat picking missed the far splat");
    check(std::abs(depth - (far_splat.ndc_z * 0.5f + 0.5f)) < 1e-4f,
          "splat picking did not choose the far splat after hiding the near splat");
    check(!splat_math::pick_splat(data, frame, vec2(0.5f, 0.5f), depth),
          "splat picking hit a pixel with no covering splat");
    check(!splat_math::pick_splat(data, frame, vec2(-1.0f, 0.5f), depth),
          "splat picking accepted an out-of-range pixel");
    check(!splat_math::pick_splat(data, frame, vec2(float(kWidth), 0.5f), depth) &&
          !splat_math::pick_splat(data, frame, vec2(0.5f, float(kHeight)), depth),
          "splat picking accepted a pixel on the far edge");
    check(!splat_math::pick_splat(data, frame, vec2(std::numeric_limits<float>::quiet_NaN(), 0.5f), depth),
          "splat picking accepted a non-finite pixel");
    splat_math::FrameView empty_frame = frame;
    empty_frame.width = 0.0f;
    check(!splat_math::pick_splat(data, empty_frame, center, depth),
          "splat picking accepted an empty frame");
    splat_math::SplatData empty;
    check(!splat_math::pick_splat(empty, frame, center, depth), "splat picking hit in an empty scene");

    const auto make_cov = [](float xx, float xy, float xz, float yy, float yz, float zz) {
        splat_math::SymmetricCovariance covariance;
        covariance.xx = xx;
        covariance.xy = xy;
        covariance.xz = xz;
        covariance.yy = yy;
        covariance.yz = yz;
        covariance.zz = zz;
        return covariance;
    };

    // Alpha cutoff: a splat pixel just inside the quad corner is too faint to pick.
    splat_math::SplatData single;
    single.positions = {vec3(0.0f, 0.0f, 3.0f)};
    single.covariances = {make_cov(0.0025f, 0.0f, 0.0f, 0.0025f, 0.0f, 0.0025f)};
    single.opacities = {1.0f};
    splat_math::ProjectedSplat single_splat;
    check(splat_math::project_splat(single, 0, frame, single_splat), "alpha pick fixture did not project");
    check(splat_math::pick_splat(single, frame,
                                 single_splat.center + single_splat.axis1 * 0.8f, depth),
          "splat picking missed an opaque part of the splat");
    check(!splat_math::pick_splat(single, frame,
                                  single_splat.center + single_splat.axis1 * 0.99f, depth),
          "splat picking accepted a splat corner below the alpha cutoff");

    // Varied fixture: check the optimized picker against a simple full-scan reference.
    splat_math::SplatData varied;
    varied.positions = {
            vec3(0.4f, -0.3f, 2.6f), vec3(-0.6f, 0.4f, 3.2f), vec3(0.0f, 0.0f, 0.5f),
            vec3(-0.9f, -0.5f, 1.5f), vec3(0.7f, 0.6f, 3.5f), vec3(0.315f, -0.177f, 3.0f),
            vec3(0.1f, 0.1f, 5.0f), vec3(0.2f, -0.2f, 3.0f)};
    varied.covariances = {
            make_cov(0.12f, 0.08f, 0.02f, 0.12f, -0.01f, 0.03f),
            make_cov(0.30f, 0.0f, 0.0f, 0.02f, 0.0f, 0.02f),
            make_cov(0.5f, 0.0f, 0.0f, 0.5f, 0.0f, 0.5f),
            make_cov(0.02f, 0.0f, 0.0f, 0.02f, 0.0f, 0.02f),
            make_cov(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
            make_cov(0.04f, 0.0f, 0.0f, 0.04f, 0.0f, 0.04f),
            make_cov(0.04f, 0.0f, 0.0f, 0.04f, 0.0f, 0.04f),
            make_cov(0.06f, 0.05f, 0.0f, 0.06f, 0.0f, 0.04f)};
    varied.opacities = {0.8f, 1.0f, 0.6f, 0.15f, 1.0f, 1.0f, 0.00005f, 0.4f};
    for (int aa = 0; aa < 2; ++aa) {
        varied.antialiased = (aa != 0);
        for (int y = 0; y < kHeight; y += 4) {
            for (int x = 0; x < kWidth; x += 4) {
                const vec2 pixel(float(x) + 0.5f, float(y) + 0.5f);
                float actual_depth = 0.0f, expected_depth = 0.0f;
                const bool actual = splat_math::pick_splat(varied, frame, pixel, actual_depth);
                const bool expected = reference_pick_splat(varied, frame, pixel, expected_depth);
                check(actual == expected, "optimized splat picker disagrees with the full-scan reference");
                if (actual)
                    check(std::abs(actual_depth - expected_depth) < 1e-4f,
                          "optimized splat picker depth disagrees with the full-scan reference");
            }
        }
    }
}

void test_sh_degree_control() {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh3.ply", error), "SH degree fixture failed to load");
    check(model.sh_degree() == 3 && model.active_sh_degree() == 3, "SH degree not detected");

    const vec3 camera(0.0f, 0.0f, 4.0f);
    const mat4 view = make_view(camera);
    const mat4 projection = make_projection();
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, commands), "initial overlay failed");
    const vec4 full_color = commands[0].geometry->vertices()[0].color;

    model.set_sh_degree(0);
    check(model.active_sh_degree() == 0, "SH degree control did not select degree 0");
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, commands),
          "changing SH degree did not invalidate the overlay");
    const vec4 dc_color = commands[0].geometry->vertices()[0].color;
    // sh3 fixture has f_dc = (0.1, -0.2, 0.3), so DC-only RGB is 0.5 + C0 * f_dc.
    const float c0 = 0.28209479177387814f;
    check(std::abs(dc_color.x - (0.5f + c0 * 0.1f)) < 1e-4f &&
          std::abs(dc_color.y - (0.5f + c0 * -0.2f)) < 1e-4f &&
          std::abs(dc_color.z - (0.5f + c0 * 0.3f)) < 1e-4f,
          "degree 0 color does not match DC coefficients");
    check(std::abs(dc_color.x - full_color.x) + std::abs(dc_color.y - full_color.y) +
          std::abs(dc_color.z - full_color.z) > 1e-3f,
          "SH degree change did not change view-dependent color");

    model.set_sh_degree(2);
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, commands),
          "SH degree 2 did not invalidate overlay");
    check(model.active_sh_degree() == 2, "SH degree 2 was not selected");
    model.set_sh_degree(99);
    check(model.active_sh_degree() == 3, "SH degree was not clamped to the loaded maximum");
    model.set_sh_degree(-5);
    check(model.active_sh_degree() == 0, "SH degree was not clamped to zero");
}

void test_cache_and_resize() {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh3.ply", error), "cache fixture failed to load");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const mat4 view = make_view(camera);
    const mat4 projection = make_projection();
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, commands), "first build failed");
    check(!renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, commands),
          "unchanged frame rebuilt overlay");

    // Same view and projection, but a changed SH viewpoint must rebuild.
    const vec3 camera2(0.8f, -0.6f, 4.0f);
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera2, commands),
          "camera position change was ignored by the overlay cache");

    check(renderer.update_overlay(model, kWidth * 2, kHeight * 2, view, projection, camera2, commands),
          "framebuffer resize did not rebuild overlay");
    check(!commands.empty() && commands[0].geometry->vertices().size() == 4,
          "resized overlay geometry is invalid");
    if (!commands.empty() && commands[0].geometry) {
        const vec3 &p0 = commands[0].geometry->vertices()[0].position;
        check(std::isfinite(p0.x) && std::isfinite(p0.y), "resized quad is not finite");
    }

    // A zero-width frame returns no commands but keeps the last valid cache.
    check(!renderer.update_overlay(model, 0, kHeight, view, projection, camera2, commands) &&
          commands.empty(), "zero-width frame produced a command");
    check(!renderer.update_overlay(model, kWidth * 2, kHeight * 2, view, projection, camera2, commands),
          "zero-width frame invalidated the last valid overlay cache");
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera2, commands),
          "viewport size change did not rebuild the overlay");
}

void test_tie_break_and_overlap() {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/tie.ply", error), "tie fixture failed to load");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const mat4 view = make_view(camera);
    const mat4 projection = make_projection();
    std::vector<graphics::DrawCommand> first, second;
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, first), "tie build failed");
    const auto &v = first[0].geometry->vertices();
    check(v.size() == 8, "tie fixture should produce two quads");
    // Equal depth keeps PLY order: green (index 0) is submitted first, yellow (index 1) last.
    check(v[0].color.y > v[0].color.x && v[4].color.x > v[4].color.z,
          "equal-depth splats are not in deterministic PLY order");

    // Force a rebuild by moving the camera away and back. The result must be identical.
    renderer.update_overlay(model, kWidth, kHeight, make_view(vec3(0.0f, 0.0f, 5.0f)),
                         make_projection(), vec3(0.0f, 0.0f, 5.0f), second);
    check(renderer.update_overlay(model, kWidth, kHeight, view, projection, camera, second), "tie rebuild failed");
    const auto &v2 = second[0].geometry->vertices();
    check(v.size() == v2.size(), "tie rebuild changed vertex count");
    for (std::size_t i = 0; i < v.size(); ++i) {
        check(v[i].position == v2[i].position && v[i].color == v2[i].color,
              "tie rebuild changed geometry or ordering");
    }
}

void test_validation_and_bounds() {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/validation.ply", error),
          "validation fixture failed to load");
    check(model.splat_count() == 3, "validation fixture valid splat count changed");
    check(model.skipped_splat_count() == 6, "invalid splats were not counted");
    check(model.sh_degree() == 1, "validation fixture SH degree changed");
    check(model.bounds().is_valid(), "bounds are invalid after validation load");
    const vec3 lo = model.bounds().min_point();
    const vec3 hi = model.bounds().max_point();
    check(std::isfinite(lo.x) && std::isfinite(lo.y) && std::isfinite(lo.z) &&
          std::isfinite(hi.x) && std::isfinite(hi.y) && std::isfinite(hi.z),
          "bounds are non-finite after validation load");

    const vec3 camera(0.0f, 0.0f, 4.0f);
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(), camera, commands),
          "validation fixture did not build an overlay");
    check(commands.size() == 1 && commands[0].geometry, "validation overlay missing");
    for (const graphics::Vertex &vertex : commands[0].geometry->vertices()) {
        check(std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y) &&
              std::isfinite(vertex.position.z) && std::isfinite(vertex.color.x) &&
              std::isfinite(vertex.color.y) && std::isfinite(vertex.color.z),
              "validation overlay contains non-finite data");
        const float limit = 3.0f * float(kHeight) / std::sqrt(8.0f) + std::max(kWidth, kHeight);
        check(std::abs(vertex.position.x) <= limit && std::abs(vertex.position.y) <= limit,
              "extreme-scale splat radius was not clamped");
    }

    SplatModel outliers;
    check(outliers.load_splat_ply(kReferenceDir + "/outliers.ply", error),
          "outlier fixture failed to load");
    check(outliers.splat_count() == 301 && outliers.skipped_splat_count() == 0,
          "outlier fixture count changed");
    check(outliers.bounds().is_valid(), "outlier bounds are invalid");
    check(outliers.bounds().max_point().x < 100.0f,
          "single outlier defined the robust scene bounds");
    check(outliers.bounds().min_point().x > -2.0f && outliers.bounds().max_point().x < 2.0f &&
          outliers.bounds().min_point().y > -2.0f && outliers.bounds().max_point().y < 2.0f,
          "robust bounds do not cover the normal splats");

    // A failed reload must leave the previous model data and metadata intact.
    error.clear();
    check(!model.load_splat_ply(kReferenceDir + "/all_invalid.ply", error) && !error.empty(),
          "failed reload should keep an error message");
    check(model.splat_count() == 3 && model.skipped_splat_count() == 6 && model.sh_degree() == 1,
          "failed reload changed the previous model metadata");
    check(model.bounds().min_point() == lo && model.bounds().max_point() == hi,
          "failed reload changed the previous model bounds");

    SplatModel invalid;
    error.clear();
    check(!invalid.load_splat_ply(kReferenceDir + "/all_invalid.ply", error) && !error.empty(),
          "all-invalid PLY should fail with an error");
    check(invalid.empty() && invalid.skipped_splat_count() == 0,
          "failed load on a new model must not update metadata");
    check(invalid.bounds().is_valid(), "empty model must have a valid fallback bounds box");
}

void test_opaque_bounds() {
    const std::string path = kReferenceDir + "/easysplat_opaque_bounds.ply";
    TempFile guard(path);
    {
        std::ofstream out(path, std::ios::binary);
        out << "ply\n"
            << "format binary_little_endian 1.0\n"
            << "element vertex 2\n"
            << "property float x\nproperty float y\nproperty float z\n"
            << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            << "property float opacity\n"
            << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            << "end_header\n";
        const float opaque[14] = {0, 0, 0, 1, 0, 0, 0, -2, -2, -2, 10.0f, 0, 0, 0};
        const float transparent[14] = {1000, 1000, 1000, 1, 0, 0, 0, -1, -1, -1, -10.0f, 0, 0, 0};
        out.write(reinterpret_cast<const char *>(opaque), sizeof(opaque));
        out.write(reinterpret_cast<const char *>(transparent), sizeof(transparent));
        check(out.good(), "failed to write opaque-bounds fixture");
    }
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(path, error), "opaque-bounds fixture failed to load: " + error);
    const vec3 lo = model.bounds().min_point();
    const vec3 hi = model.bounds().max_point();
    check(lo.x > -1.0f && hi.x < 1.0f && lo.y > -1.0f && hi.y < 1.0f &&
          lo.z > -1.0f && hi.z < 1.0f,
          "transparent splat expanded the bounds used for camera fitting");
}

void test_near_plane() {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/near_plane.ply", error), "near fixture failed to load");
    const mat4 projection = make_projection();
    std::vector<graphics::DrawCommand> commands;

    // Center in front of the near plane: visible, with its radius clamped like SuperSplat.
    const vec3 in_front(0.0f, 0.0f, 4.2f);
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(in_front), projection, in_front, commands),
          "near-plane overlay build failed");
    check(commands.size() == 1 && commands[0].geometry, "splat in front of the near plane disappeared");
    for (const graphics::Vertex &vertex : commands[0].geometry->vertices()) {
        check(std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y) &&
              std::isfinite(vertex.position.z), "near-plane quad is not finite");
        const float limit = 3.0f * float(kHeight) / std::sqrt(8.0f) + std::max(kWidth, kHeight);
        check(std::abs(vertex.position.x) <= limit && std::abs(vertex.position.y) <= limit,
              "near-plane splat radius was not clamped");
    }

    // Center at or behind the near plane: culled, like SuperSplat/3DGS. Splats
    // crossing the near plane behind the camera must not become screen blobs.
    const vec3 at_near(0.0f, 0.0f, 4.0f);
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(at_near), projection, at_near, commands),
          "at-near rebuild failed");
    check(commands.empty(), "splat at the near plane was not culled");

    const vec3 just_behind(0.0f, 0.0f, 3.895f);
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(just_behind), projection, just_behind, commands),
          "behind-near rebuild failed");
    check(commands.empty(), "splat whose center crossed the near plane was not culled");

    const vec3 behind(0.0f, 0.0f, 0.0f);
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(behind), projection, behind, commands),
          "behind-camera rebuild failed");
    check(commands.empty(), "splat behind the camera was not culled");
}

void test_loading_options_and_memory() {
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error), "memory fixture sh0 failed to load");
    check(model.sh_degree() == 0 && model.data().sh.size() == 3,
          "SH degree 0 must store only the 3 DC coefficients per splat");
    check(model.memory_usage_bytes() == SplatModel::estimated_memory_bytes(model.splat_count(), 0),
          "compact model memory size differs from the estimate");

    std::size_t last_done = 0, last_total = 0;
    int progress_calls = 0;
    SplatModel::LoadOptions progress_options;
    progress_options.progress = [&](std::size_t done, std::size_t total) {
        last_done = done;
        last_total = total;
        ++progress_calls;
    };
    check(model.load_splat_ply(kReferenceDir + "/sh3.ply", error, progress_options),
          "progress fixture sh3 failed to load");
    check(progress_calls > 0 && last_total == model.splat_count() && last_done == last_total,
          "load progress did not finish at the total splat count");
    check(model.sh_degree() == 3 && model.data().sh.size() == model.splat_count() * 48,
          "SH degree 3 must store 48 coefficients per splat");
    check(model.memory_usage_bytes() == SplatModel::estimated_memory_bytes(model.splat_count(), 3),
          "degree 3 compact model memory size differs from the estimate");

    const std::size_t count_before = model.splat_count();
    const std::uint64_t revision_before = model.revision();
    SplatModel::LoadOptions budget_options(8);
    error.clear();
    check(!model.load_splat_ply(kReferenceDir + "/sh0.ply", error, budget_options) &&
          error.find("budget") != std::string::npos,
          "load over the memory budget did not fail clearly");
    check(model.splat_count() == count_before && model.revision() == revision_before,
          "budget failure changed the previous model");

    SplatModel::LoadOptions cancel_options;
    cancel_options.cancelled = []() { return true; };
    error.clear();
    check(!model.load_splat_ply(kReferenceDir + "/sh0.ply", error, cancel_options) &&
          error.find("cancel") != std::string::npos,
          "cancelled load did not stop or report cancellation");
    check(model.splat_count() == count_before && model.revision() == revision_before,
          "cancelled load changed the previous model");
}

void test_opacity_culling() {
    SplatModel model;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/invisible.ply", error),
          "opacity culling fixture failed to load");
    check(model.splat_count() == 2 && model.skipped_splat_count() == 0,
          "opacity culling fixture should load both finite splats");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(), camera, commands),
          "opacity culling overlay failed");
    check(commands.size() == 1 && commands[0].geometry &&
          commands[0].geometry->vertices().size() == 4,
          "tiny or zero opacity splat was not rejected before geometry creation");
}

void test_opacity_linear_loading() {
    const std::string binary_path = "/tmp/easysplat_opacity_linear_binary.ply";
    const std::string ascii_path = "/tmp/easysplat_opacity_linear_ascii.ply";
    std::string error;

    {
        std::ofstream out(binary_path, std::ios::binary);
        out << "ply\n"
            << "format binary_little_endian 1.0\n"
            << "element vertex 3\n"
            << "property float x\nproperty float y\nproperty float z\n"
            << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            << "property float opacity_linear\n"
            << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            << "end_header\n";
        const float rows[3][14] = {
                {0, 0, 0, 1, 0, 0, 0, -1, -1, -1, 0.25f, 0, 0, 0},
                {1, 0, 0, 1, 0, 0, 0, -1, -1, -1, 1.5f, 0, 0, 0},
                {2, 0, 0, 1, 0, 0, 0, -1, -1, -1, 0.0f, 0, 0, 0}};
        for (const auto &row : rows)
            out.write(reinterpret_cast<const char *>(row), sizeof(row));
        check(out.good(), "failed to write opacity_linear binary fixture");
    }
    SplatModel model;
    check(model.load_splat_ply(binary_path, error),
          "opacity_linear binary PLY failed to load: " + error);
    check(model.splat_count() == 3 && model.skipped_splat_count() == 0,
          "opacity_linear binary fixture changed splat count");
    check(std::abs(model.data().opacities[0] - 0.25f) < 1e-5f,
          "opacity_linear value was not used directly");
    check(std::abs(model.data().opacities[1] - 0.99f) < 1e-5f,
          "opacity_linear above 1 was not clamped to the renderer cap");
    check(model.data().opacities[2] == 0.0f, "zero opacity_linear was not preserved");

    {
        std::ofstream out(ascii_path);
        out << "ply\n"
            << "format ascii 1.0\n"
            << "element vertex 3\n"
            << "property float x\nproperty float y\nproperty float z\n"
            << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            << "property float opacity\nproperty float opacity_linear\n"
            << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            << "end_header\n"
            << "0 0 0 1 0 0 0 -1 -1 -1 0 0.3 0 0 0\n"
            << "1 0 0 1 0 0 0 -1 -1 -1 -10 2.0 0 0 0\n"
            << "2 0 0 1 0 0 0 -1 -1 -1 0 0.6 0 0 0\n";
        check(out.good(), "failed to write opacity_linear ASCII fixture");
    }
    check(model.load_splat_ply(ascii_path, error),
          "opacity_linear ASCII PLY fallback failed to load: " + error);
    check(model.splat_count() == 3 && model.skipped_splat_count() == 0,
          "opacity_linear ASCII fixture changed splat count");
    check(std::abs(model.data().opacities[0] - 0.3f) < 1e-5f,
          "ASCII fallback did not prefer opacity_linear over opacity");
    check(std::abs(model.data().opacities[1] - 0.99f) < 1e-5f,
          "ASCII fallback did not clamp opacity_linear above 1");
    check(std::abs(model.data().opacities[2] - 0.6f) < 1e-5f,
          "ASCII fallback did not read opacity_linear");
    std::remove(binary_path.c_str());
    std::remove(ascii_path.c_str());
}

class NoGpuSplatDevice : public graphics::RenderDevice {
public:
    const std::string &name() const override { return name_; }
    const std::string &driver_version() const override { return driver_; }
    graphics::Backend backend() const override { return graphics::Backend::opengl; }
    graphics::DeviceCapabilities capabilities() const override { return {}; }
    std::uint32_t supported_sample_counts(graphics::PointStyle) const override { return 1; }
    std::uint32_t supported_sample_counts(graphics::LineStyle) const override { return 1; }
    graphics::FrameImage render(std::uint32_t width, std::uint32_t height,
                                const std::vector<graphics::DrawCommand> &,
                                const graphics::RenderOptions &) override {
        graphics::FrameImage frame;
        frame.width = width;
        frame.height = height;
        return frame;
    }
    graphics::ScenePixel sample_pixel(std::uint32_t, std::uint32_t,
                                      const std::vector<graphics::DrawCommand> &,
                                      std::uint32_t, std::uint32_t) override {
        return {};
    }
    std::vector<graphics::FrameImage::Id> sample_ids(
            std::uint32_t, std::uint32_t, const std::vector<graphics::DrawCommand> &,
            std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) override {
        return {};
    }
    unsigned validation_errors() const override { return 0; }
    std::vector<std::uint32_t> select_points(const graphics::PointSelectionRequest &request) override {
        return request.words;
    }
    std::uint64_t point_upload_count() const override { return 0; }
    std::uint32_t oit_dropped_fragments() const override { return 0; }

private:
    std::string name_ = "NoGpuSplatDevice";
    std::string driver_ = "mock";
};

void test_preferred_mode_falls_back_to_cpu_without_gpu_splats() {
    NoGpuSplatDevice device;
    check(!device.capabilities().splat,
          "mock device unexpectedly reports GPU splat support");
    const SplatRenderer::Mode mode = SplatRenderer::preferred_mode(device);
    check(mode == SplatRenderer::Mode::cpu_reference,
          "preferred_mode did not select CPU fallback when GPU splats are unavailable");

    SplatRenderer renderer(mode);
    check(renderer.mode() == SplatRenderer::Mode::cpu_reference,
          "renderer did not use the CPU fallback mode");
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error),
          "fallback fixture failed to load: " + error);
    const vec3 camera(0.0f, 0.0f, 4.0f);
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera),
                                  make_projection(), camera, commands),
          "CPU fallback overlay failed");
    check(commands.size() == 1 && commands[0].geometry && !commands[0].splats &&
          commands[0].geometry->vertices().size() == 4,
          "CPU fallback did not build overlay geometry without a GPU splat command");
}

void test_renderer_model_reuse() {
    SplatModel first, second;
    SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(first.load_splat_ply(kReferenceDir + "/sh0.ply", error), "reuse fixture sh0 failed to load");
    check(second.load_splat_ply(kReferenceDir + "/clamp.ply", error), "reuse fixture clamp failed to load");
    check(first.revision() == second.revision(),
          "reuse fixtures should start with the same revision to exercise model identity");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const mat4 view = make_view(camera);
    const mat4 projection = make_projection();
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(first, kWidth, kHeight, view, projection, camera, commands),
          "initial model overlay failed");
    const vec4 first_color = commands[0].geometry->vertices()[0].color;
    check(renderer.update_overlay(second, kWidth, kHeight, view, projection, camera, commands),
          "reusing renderer for a different model did not rebuild");
    const vec4 second_color = commands[0].geometry->vertices()[0].color;
    check(std::abs(first_color.x - second_color.x) + std::abs(first_color.y - second_color.y) +
          std::abs(first_color.z - second_color.z) + std::abs(first_color.w - second_color.w) > 1e-3f,
          "renderer returned cached commands for a different model");
}

void test_upload_timing(graphics::RenderDevice &device) {
    const bool gpu = device.capabilities().splat;
    SplatModel model;
    SplatRenderer renderer(gpu ? SplatRenderer::Mode::gpu : SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error), "upload fixture failed to load");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    std::vector<graphics::DrawCommand> commands;
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(), camera, commands),
          "upload fixture overlay failed");
    if (gpu)
        check(commands.size() == 1 && commands[0].splats != nullptr, "GPU splat command was not created");
    graphics::RenderOptions options;
    options.background = vec4(1.0f);
    options.samples = 1;
    options.readback = graphics::FrameReadback::color;
    device.render(kWidth, kHeight, commands, options);
    check(device.last_upload_ms() > 0.0, "first overlay render reported no geometry upload");
    device.render(kWidth, kHeight, commands, options);
    check(device.last_upload_ms() == 0.0, "cached overlay render reported geometry upload");
    options.readback = graphics::FrameReadback::none;
    const graphics::FrameImage frame_only = device.render(kWidth, kHeight, commands, options);
    check(frame_only.width == std::uint32_t(kWidth) && frame_only.height == std::uint32_t(kHeight) &&
          frame_only.rgba.empty() && frame_only.depth.empty() && frame_only.ids.empty(),
          "no-readback render did not return an empty frame image");
}

void test_gpu_multiblock_sort(graphics::RenderDevice &device) {
    if (!device.capabilities().splat)
        return;
    const int splat_count = 777;
    const std::string path = "/tmp/easysplat_multiblock_sort.ply";
    {
        std::ofstream out(path, std::ios::binary);
        out << "ply\n"
            << "format binary_little_endian 1.0\n"
            << "element vertex " << splat_count << "\n"
            << "property float x\nproperty float y\nproperty float z\n"
            << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            << "property float opacity\n"
            << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            << "end_header\n";
        for (int i = 0; i < splat_count; ++i) {
            const int group = i / 3;
            const int lane = i % 3;
            const float x = (float(group % 16) / 15.0f) * 1.4f - 0.7f;
            const float y = (float((group / 16) % 17) / 16.0f) * 1.4f - 0.7f;
            const float z = -0.25f + 0.25f * float(lane);
            const float dc[3] = {
                    lane == 0 ? 1.4f : -1.4f,
                    lane == 1 ? 1.4f : -1.4f,
                    lane == 2 ? 1.4f : -1.4f};
            const float row[14] = {x, y, z, 1, 0, 0, 0, -1.4f, -1.4f, -1.4f, 2.0f, dc[0], dc[1], dc[2]};
            out.write(reinterpret_cast<const char *>(row), sizeof(row));
        }
        check(out.good(), "failed to write multi-block sort fixture");
    }
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(path, error), "multi-block sort fixture failed to load: " + error);
    check(model.splat_count() == std::size_t(splat_count),
          "multi-block sort fixture changed splat count");
    const int width = 64, height = 64;
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const mat4 view = make_view(camera);
    const mat4 projection = make_projection(width, height);
    std::vector<graphics::DrawCommand> cpu_commands, gpu_commands;
    SplatRenderer cpu_renderer(SplatRenderer::Mode::cpu_reference);
    SplatRenderer gpu_renderer;
    check(cpu_renderer.update_overlay(model, width, height, view, projection, camera, cpu_commands),
          "multi-block CPU overlay failed");
    check(gpu_renderer.update_overlay(model, width, height, view, projection, camera, gpu_commands) &&
          gpu_commands.size() == 1 && gpu_commands[0].splats,
          "multi-block GPU overlay failed");
    graphics::RenderOptions options;
    options.background = vec4(1.0f);
    options.samples = 1;
    options.readback = graphics::FrameReadback::color;
    const graphics::FrameImage cpu_frame = device.render(width, height, cpu_commands, options);
    const graphics::FrameImage gpu_frame = device.render(width, height, gpu_commands, options);
    check_frames_match(gpu_frame, cpu_frame, "multiblock_sort_gpu");
    std::remove(path.c_str());
}

void test_antialiased_loading_and_rendering(graphics::RenderDevice &device) {
    const std::string standard_path = "/tmp/easysplat_aa_standard.ply";
    const std::string mip_path = "/tmp/easysplat_aa_mip.ply";
    const auto write_fixture = [](const std::string &path, bool mip) {
        std::ofstream out(path, std::ios::binary);
        out << "ply\n"
            << "format binary_little_endian 1.0\n";
        if (mip)
            out << "comment SplatRenderMode: mip\n";
        out << "element vertex 1\n"
            << "property float x\nproperty float y\nproperty float z\n"
            << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            << "property float opacity\n"
            << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            << "end_header\n";
        const float row[14] = {0, 0, 0, 1, 0, 0, 0, -4.5f, -3.8f, -4.2f, 2.0f, 1.0f, -1.0f, 0.5f};
        out.write(reinterpret_cast<const char *>(row), sizeof(row));
        check(out.good(), "failed to write anti-aliased fixture");
    };
    check(!SplatModel().antialiased(), "empty model defaulted to anti-aliased");
    write_fixture(standard_path, false);
    write_fixture(mip_path, true);
    SplatModel standard, mip;
    std::string error;
    check(standard.load_splat_ply(standard_path, error), "standard AA fixture failed to load: " + error);
    check(mip.load_splat_ply(mip_path, error), "mip AA fixture failed to load: " + error);
    check(!standard.antialiased(), "untagged PLY was marked anti-aliased");
    check(mip.antialiased(), "SplatRenderMode: mip was not detected as anti-aliased");

    const int width = 64, height = 64;
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const mat4 view = make_view(camera);
    const mat4 projection = make_projection(width, height);
    SplatRenderer cpu_renderer(SplatRenderer::Mode::cpu_reference);
    std::vector<graphics::DrawCommand> standard_commands, mip_commands;
    check(cpu_renderer.update_overlay(standard, width, height, view, projection, camera, standard_commands) &&
          standard_commands.size() == 1 && standard_commands[0].geometry,
          "standard AA fixture did not build CPU geometry");
    check(cpu_renderer.update_overlay(mip, width, height, view, projection, camera, mip_commands) &&
          mip_commands.size() == 1 && mip_commands[0].geometry,
          "mip AA fixture did not build CPU geometry");
    const auto &sv = standard_commands[0].geometry->vertices();
    const auto &mv = mip_commands[0].geometry->vertices();
    check(sv.size() == 4 && mv.size() == 4, "AA fixture should build one quad each");
    const Geometry2D std_geo = geometry_from_corners(
            sv[0].position.x, sv[0].position.y, sv[1].position.x, sv[1].position.y,
            sv[2].position.x, sv[2].position.y, sv[3].position.x, sv[3].position.y);
    const Geometry2D mip_geo = geometry_from_corners(
            mv[0].position.x, mv[0].position.y, mv[1].position.x, mv[1].position.y,
            mv[2].position.x, mv[2].position.y, mv[3].position.x, mv[3].position.y);
    // Quad axes are 3-sigma extents, so geometry_from_corners returns 9x covariance.
    const double raw_xx = std_geo.cov_xx / 9.0 - 0.3;
    const double raw_xy = std_geo.cov_xy / 9.0;
    const double raw_yy = std_geo.cov_yy / 9.0 - 0.3;
    const double det_orig = raw_xx * raw_yy - raw_xy * raw_xy;
    const double det_aa = (raw_xx + 0.1) * (raw_yy + 0.1) - raw_xy * raw_xy;
    check(det_orig > 0.0 && det_aa > 0.0, "AA fixture covariance is not positive");
    const double factor = std::sqrt(std::max(0.0, det_orig / det_aa));
    check(factor < 0.9, "AA fixture is too large to test opacity compensation");
    check(std::abs(mip_geo.cov_xx - 9.0 * (raw_xx + 0.1)) < 0.05 &&
          std::abs(mip_geo.cov_xy - 9.0 * raw_xy) < 0.05 &&
          std::abs(mip_geo.cov_yy - 9.0 * (raw_yy + 0.1)) < 0.05,
          "anti-aliased filter did not replace the 0.3 px^2 dilation with 0.1 px^2");
    check(std::abs(double(mv[0].color.w) - double(sv[0].color.w) * factor) < 1e-3,
          "anti-aliased opacity compensation differs from sqrt(det / det_blur)");

    if (device.capabilities().splat) {
        SplatRenderer gpu_renderer;
        std::vector<graphics::DrawCommand> gpu_commands;
        check(gpu_renderer.update_overlay(mip, width, height, view, projection, camera, gpu_commands) &&
              gpu_commands.size() == 1 && gpu_commands[0].splats && gpu_commands[0].splats->antialiased(),
              "anti-aliased flag did not reach the GPU splat command");
        graphics::RenderOptions options;
        options.background = vec4(1.0f);
        options.samples = 1;
        options.readback = graphics::FrameReadback::color;
        const graphics::FrameImage cpu_frame = device.render(width, height, mip_commands, options);
        const graphics::FrameImage gpu_frame = device.render(width, height, gpu_commands, options);
        check_frames_match(gpu_frame, cpu_frame, "antialiased_gpu");
    }
    std::remove(standard_path.c_str());
    std::remove(mip_path.c_str());
}

void test_ply_compatibility() {
    struct VariantCase {
        const char *file;
        int degree;
        vec3 position;
        vec3 dc;
        float opacity_logit;
    };
    const VariantCase cases[] = {
            {"variant_graphdeco_sh3.ply", 3, vec3(0.4f, -0.3f, 0.0f), vec3(0.1f, -0.2f, 0.3f), 1.2f},
            {"variant_postshot_sh3.ply", 3, vec3(-0.2f, 0.1f, 0.3f), vec3(0.2f, 0.1f, -0.1f), 0.5f},
            {"variant_nerfstudio_sh2_ascii.ply", 2, vec3(0.1f, 0.2f, -0.1f), vec3(-0.1f, 0.3f, 0.2f), -0.5f},
            {"variant_brush_sh1.ply", 1, vec3(-0.3f, -0.2f, 0.2f), vec3(0.3f, -0.1f, 0.0f), 0.8f},
            {"variant_nerfstudio_sh0_ascii.ply", 0, vec3(0.0f), vec3(0.5f, -0.5f, 0.25f), 0.0f},
    };
    const int rest_counts[] = {0, 9, 24, 45};
    SplatModel model;
    std::string error;
    for (const VariantCase &item : cases) {
        check(model.load_splat_ply(kReferenceDir + "/" + item.file, error),
              point_message(item.file, "compatibility fixture failed to load: " + error));
        check(model.splat_count() == 1 && model.skipped_splat_count() == 0,
              point_message(item.file, "compatibility fixture count changed"));
        check(model.sh_degree() == item.degree && model.active_sh_degree() == item.degree,
              point_message(item.file, "compatibility fixture SH degree changed"));
        const vec3 &position = model.data().positions[0];
        check((position - item.position).norm() < 1e-5f,
              point_message(item.file, "compatibility fixture position changed"));
        for (int c = 0; c < 3; ++c) {
            check(std::abs(model.data().sh[c] - item.dc[c]) < 1e-5f,
                  point_message(item.file, "compatibility fixture DC changed"));
        }
        const float expected_opacity = 1.0f / (1.0f + std::exp(-item.opacity_logit));
        check(std::abs(model.data().opacities[0] - expected_opacity) < 1e-4f,
              point_message(item.file, "compatibility fixture opacity changed"));
        const int rest_count = rest_counts[item.degree];
        check(model.data().sh.size() == static_cast<std::size_t>(3 + rest_count),
              point_message(item.file, "compatibility fixture SH storage changed"));
        if (rest_count > 0) {
            check(std::abs(model.data().sh[3] - 0.01f) < 1e-5f &&
                  std::abs(model.data().sh[3 + rest_count - 1] - 0.01f * rest_count) < 1e-4f,
                  point_message(item.file, "f_rest ordering changed"));
        }
    }
}

void test_sh_layout_validation() {
    const char *files[] = {
            "sh_missing.ply", "sh_partial_ascii.ply", "sh_noncontiguous.ply",
            "sh_malformed_name.ply", "sh_duplicate.ply",
    };
    for (const char *file : files) {
        SplatModel model;
        std::string error;
        check(!model.load_splat_ply(kReferenceDir + "/" + file, error),
              point_message(file, "malformed SH layout was accepted"));
        check(error.find("spherical harmonic") != std::string::npos ||
              error.find("f_rest") != std::string::npos,
              point_message(file, "SH error message is not clear: " + error));
        check(model.empty(), point_message(file, "malformed SH layout changed the model"));
    }

    // A failed malformed reload must leave a previously loaded model intact.
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error), "SH reload fixture failed");
    check(!model.load_splat_ply(kReferenceDir + "/sh_noncontiguous.ply", error) && !error.empty(),
          "malformed SH reload was accepted");
    check(model.splat_count() == 1 && model.sh_degree() == 0,
          "malformed SH reload changed the previous model");
}

void test_transparent_background_readback(graphics::RenderDevice &device) {
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error), "transparent fixture failed to load");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    const auto modes = {SplatRenderer::Mode::cpu_reference, SplatRenderer::Mode::gpu};
    for (SplatRenderer::Mode mode : modes) {
        if (mode == SplatRenderer::Mode::gpu && !device.capabilities().splat)
            continue;
        SplatRenderer renderer(mode);
        std::vector<graphics::DrawCommand> commands;
        check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(),
                                      camera, commands) && commands.size() == 1,
              "transparent fixture did not build a command");
        graphics::RenderOptions options;
        options.background = vec4(0.0f, 0.0f, 0.0f, 0.0f);
        options.samples = 1;
        options.readback = graphics::FrameReadback::color;
        const graphics::FrameImage frame = device.render(kWidth, kHeight, commands, options);
        check(frame.width == std::uint32_t(kWidth) && frame.height == std::uint32_t(kHeight),
              "transparent frame has wrong dimensions");
        const std::size_t corner = 0;
        const std::size_t center = (std::size_t(kHeight / 2) * kWidth + kWidth / 2) * 4;
        check(frame.rgba[corner + 3] == 0,
              mode == SplatRenderer::Mode::gpu ? "GPU transparent background corner has alpha"
                                               : "CPU transparent background corner has alpha");
        check(frame.rgba[center + 3] > 0,
              mode == SplatRenderer::Mode::gpu ? "GPU splat has no alpha on a transparent background"
                                               : "CPU splat has no alpha on a transparent background");
        check(frame.rgba[center + 0] > 0 || frame.rgba[center + 1] > 0 || frame.rgba[center + 2] > 0,
              mode == SplatRenderer::Mode::gpu ? "GPU splat has no color on a transparent background"
                                               : "CPU splat has no color on a transparent background");
    }
}

void test_repeated_load_and_edge_files() {
    SplatModel model;
    std::string error;
    for (int i = 0; i < 20; ++i) {
        const char *file = (i % 2 == 0) ? "sh3.ply" : "sh0.ply";
        check(model.load_splat_ply(kReferenceDir + "/" + file, error),
              point_message(file, "repeated load failed: " + error));
        check(model.splat_count() == 1, point_message(file, "repeated load count changed"));
        SplatRenderer renderer(SplatRenderer::Mode::cpu_reference);
        std::vector<graphics::DrawCommand> commands;
        const vec3 camera(0.0f, 0.0f, 4.0f);
        check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(),
                                      camera, commands),
              "repeated renderer build failed");
    }

    const std::string empty_path = kReferenceDir + "/easysplat_empty.ply";
    TempFile empty_guard(empty_path);
    {
        std::ofstream out(empty_path, std::ios::binary);
        out << "ply\nformat binary_little_endian 1.0\nelement vertex 0\n"
            << "property float x\nproperty float y\nproperty float z\n"
            << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            << "property float opacity\n"
            << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            << "end_header\n";
    }
    error.clear();
    check(!model.load_splat_ply(empty_path, error) && error.find("no vertices") != std::string::npos,
          "empty PLY did not fail clearly");
    error.clear();
    const std::string missing_path = kReferenceDir + "/easysplat_does_not_exist.ply";
    TempFile missing_guard(missing_path);
    check(!model.load_splat_ply(missing_path, error) && !error.empty(),
          "missing PLY did not fail clearly");
    check(model.splat_count() == 1, "edge-file failures changed the previous model");
}

void test_transparent_scene_compositing(graphics::RenderDevice &device) {
    SplatModel model;
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error),
          "transparent scene fixture failed to load");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    graphics::RenderOptions options;
    options.background = vec4(0.0f, 0.0f, 0.0f, 0.0f);
    options.samples = 1;
    options.readback = graphics::FrameReadback::color;

    const std::size_t corner = std::size_t(kWidth - 1) * 4; // outside the left-half quad
    const std::size_t covered = (std::size_t(kHeight / 2) * kWidth + 50) * 4;
    const std::size_t splat_only = (std::size_t(kHeight / 2) * kWidth + 78) * 4;

    graphics::FrameImage cpu_combined;
    const auto modes = {SplatRenderer::Mode::cpu_reference, SplatRenderer::Mode::gpu};
    for (SplatRenderer::Mode mode : modes) {
        if (mode == SplatRenderer::Mode::gpu && !device.capabilities().splat)
            continue;
        const bool gpu = mode == SplatRenderer::Mode::gpu;
        SplatRenderer renderer(mode);
        std::vector<graphics::DrawCommand> splat_commands;
        check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(),
                                      camera, splat_commands),
              gpu ? "GPU transparent scene overlay failed" : "CPU transparent scene overlay failed");

        const graphics::FrameImage alone = device.render(kWidth, kHeight, splat_commands, options);
        check(alone.rgba[corner + 3] == 0,
              gpu ? "GPU transparent background corner has alpha"
                  : "CPU transparent background corner has alpha");
        check(alone.rgba[splat_only + 3] > 0,
              gpu ? "GPU splat tail has no alpha on a transparent background"
                  : "CPU splat tail has no alpha on a transparent background");

        // Scene behind the splat: the splat blends over opaque geometry and keeps
        // full frame alpha. The scene is visible through the splat tail outside the quad.
        graphics::DrawCommand behind = make_scene_quad(0.98f, vec4(0.1f, 0.2f, 0.9f, 1.0f));
        const graphics::FrameImage scene_only = device.render(
                kWidth, kHeight, std::vector<graphics::DrawCommand>{behind}, options);
        std::vector<graphics::DrawCommand> combined_commands{behind, splat_commands[0]};
        graphics::FrameImage combined = device.render(kWidth, kHeight, combined_commands, options);
        check(scene_only.rgba[covered + 3] == 255,
              "transparent background test scene was not opaque");
        check(combined.rgba[corner + 3] == 0,
              gpu ? "GPU transparent scene corner has alpha" : "CPU transparent scene corner has alpha");
        check(combined.rgba[covered + 3] == 255,
              gpu ? "GPU splat over opaque geometry lost frame alpha"
                  : "CPU splat over opaque geometry lost frame alpha");
        check(combined.rgba[covered + 0] > scene_only.rgba[covered + 0] &&
              combined.rgba[covered + 2] < scene_only.rgba[covered + 2],
              gpu ? "GPU splat did not blend over scene geometry"
                  : "CPU splat did not blend over scene geometry");
        check(combined.rgba[splat_only + 3] == alone.rgba[splat_only + 3] &&
              combined.rgba[splat_only + 0] == alone.rgba[splat_only + 0] &&
              combined.rgba[splat_only + 1] == alone.rgba[splat_only + 1] &&
              combined.rgba[splat_only + 2] == alone.rgba[splat_only + 2],
              gpu ? "GPU splat outside scene geometry changed with the scene"
                  : "CPU splat outside scene geometry changed with the scene");

        // Scene in front of the splat: opaque geometry hides the splat and keeps
        // the frame opaque; the splat tail outside the quad still composites.
        graphics::DrawCommand front = make_scene_quad(0.0f, vec4(0.1f, 0.2f, 0.9f, 1.0f));
        const graphics::FrameImage front_only = device.render(
                kWidth, kHeight, std::vector<graphics::DrawCommand>{front}, options);
        std::vector<graphics::DrawCommand> occluded_commands{front, splat_commands[0]};
        const graphics::FrameImage occluded = device.render(kWidth, kHeight, occluded_commands, options);
        check(occluded.rgba[covered + 3] == 255 &&
              occluded.rgba[covered + 0] == front_only.rgba[covered + 0] &&
              occluded.rgba[covered + 1] == front_only.rgba[covered + 1] &&
              occluded.rgba[covered + 2] == front_only.rgba[covered + 2],
              gpu ? "GPU scene geometry did not hide the splat"
                  : "CPU scene geometry did not hide the splat");
        check(occluded.rgba[splat_only + 3] == alone.rgba[splat_only + 3] &&
              occluded.rgba[splat_only + 2] == alone.rgba[splat_only + 2],
              gpu ? "GPU splat tail outside occluding geometry changed"
                  : "CPU splat tail outside occluding geometry changed");

        if (gpu) {
            check_frames_match(combined, cpu_combined, "transparent_scene_gpu_vs_cpu");
        } else {
            cpu_combined = combined;
        }
    }
}

void test_scene_depth_compositing(graphics::RenderDevice &device) {
    SplatModel model;
    SplatRenderer renderer(device.capabilities().splat ? SplatRenderer::Mode::gpu : SplatRenderer::Mode::cpu_reference);
    std::string error;
    check(model.load_splat_ply(kReferenceDir + "/sh0.ply", error), "compositing fixture failed to load");
    const vec3 camera(0.0f, 0.0f, 4.0f);
    std::vector<graphics::DrawCommand> splat_commands;
    check(renderer.update_overlay(model, kWidth, kHeight, make_view(camera), make_projection(), camera, splat_commands),
          "compositing splat overlay failed");

    graphics::RenderOptions options;
    options.background = vec4(1.0f);
    options.samples = 1;
    options.readback = graphics::FrameReadback::color;

    // Scene closer than the splat center (scene depth 0.5, splat depth about 0.976).
    {
        std::vector<graphics::DrawCommand> frame_commands;
        frame_commands.push_back(make_scene_quad(0.0f, vec4(0.1f, 0.2f, 0.9f, 1.0f), 42));
        frame_commands.push_back(splat_commands[0]);
        const graphics::FrameImage frame = device.render(kWidth, kHeight, frame_commands, options);
        const std::size_t left = (std::size_t(kHeight / 2) * kWidth + 10) * 4;
        const std::size_t center = (std::size_t(kHeight / 2) * kWidth + 64) * 4;
        check(frame.rgba[left + 2] > frame.rgba[left + 0],
              "scene occluder did not render in front of the splat");
        check(frame.rgba[center + 0] > frame.rgba[center + 2] + 20,
              "splat behind the scene depth was still composited on top");
    }

    // Scene farther than the splat center: splat must draw over the scene.
    {
        std::vector<graphics::DrawCommand> frame_commands;
        frame_commands.push_back(make_scene_quad(0.98f, vec4(0.9f, 0.9f, 0.1f, 1.0f), 43));
        frame_commands.push_back(splat_commands[0]);
        const graphics::FrameImage frame = device.render(kWidth, kHeight, frame_commands, options);
        const std::size_t center = (std::size_t(kHeight / 2) * kWidth + 64) * 4;
        check(frame.rgba[center + 0] > frame.rgba[center + 2] + 20,
              "splat in front of the scene depth was hidden by the scene");
    }
}

} // namespace

int main(int argc, char **) {
    try {
        const bool validation = argc > 1;
#ifdef EASY3D_TEST_OPENGL
        initialize(false, false, false);
        OffScreen host(1, 1);
        std::unique_ptr<graphics::RenderDevice> device = graphics::create_device();
#else
        graphics::DeviceOptions device_options;
        device_options.validation = validation;
        device_options.sync_validation = validation;
        std::unique_ptr<graphics::RenderDevice> device = graphics::create_device(device_options);
#endif
        test_sh_degree_control();
        test_splat_picking();
        test_cache_and_resize();
        test_tie_break_and_overlap();
        test_validation_and_bounds();
        test_opaque_bounds();
        test_near_plane();
        test_loading_options_and_memory();
        test_opacity_culling();
        test_opacity_linear_loading();
        test_preferred_mode_falls_back_to_cpu_without_gpu_splats();
        test_renderer_model_reuse();
        std::cout << "  reference device: " << device->name() << '\n';
        test_reference_cases(*device);
        test_gpu_multiblock_sort(*device);
        test_antialiased_loading_and_rendering(*device);
        test_scene_depth_compositing(*device);
        test_transparent_scene_compositing(*device);
        test_ply_compatibility();
        test_sh_layout_validation();
        test_transparent_background_readback(*device);
        test_repeated_load_and_edge_files();
        test_upload_timing(*device);
        std::cout << "PASS: easysplat model reference and correctness\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: easysplat model reference and correctness: " << e.what() << '\n';
        return 1;
    }
}
