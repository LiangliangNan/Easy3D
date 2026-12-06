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

#include <easy3d/viewer/grid_viewer.h>
#include <easy3d/core/model.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/drawable.h>
#include <easy3d/renderer/drawable_points.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/dialog.h>
#include <easy3d/util/logging.h>
#include <easy3d/fileio/image_io.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <easy3d/viewer/backends/glfw_runtime.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>

namespace easy3d {
namespace {
// Top-left pixel bounds. Integer boundaries cover odd/HiDPI extents without gaps.
ivec4 cell_bounds(int row, int col, int rows, int cols, int width, int height) {
    const int x = col * width / cols, y = row * height / rows;
    return ivec4(x, y, (col + 1) * width / cols - x, (row + 1) * height / rows - y);
}

// Endpoints of the internal grid boundaries of a width x height target. A cell
// boundary is an integer pixel edge; the divider is centered on the first pixel
// of the next cell (edge + 0.5) so its coverage does not depend on rasterization.
std::vector<vec2> division_lines(int rows, int cols, int width, int height) {
    std::vector<vec2> points;
    for (int r = 1; r < rows; ++r) {
        const float y = static_cast<float>(r * height / rows) + 0.5f;
        points.push_back(vec2(0, y));
        points.push_back(vec2(static_cast<float>(width), y));
    }
    for (int c = 1; c < cols; ++c) {
        const float x = static_cast<float>(c * width / cols) + 0.5f;
        points.push_back(vec2(x, 0));
        points.push_back(vec2(x, static_cast<float>(height)));
    }
    return points;
}

float division_line_width(int target_width, int logical_width) {
    return logical_width > 0 ? static_cast<float>(target_width) / static_cast<float>(logical_width) : 1.0f;
}

void configure_cell(Camera &cell, const Camera &source, int width, int height) {
    cell.set_screen_width_and_height(width, height);
    cell.set_projection_matrix(source.projection_matrix());
    cell.set_model_view_matrix(source.model_view_matrix());
}
} // namespace

GridViewer::GridViewer(int rows, int cols, const std::string &title,
                         const WindowOptions &window, const DeviceOptions &options)
    : Viewer(title, window, options) {
    snapshot_hud_ = false;
    set_layout(rows, cols);
}
GridViewer::~GridViewer() = default;

void GridViewer::set_layout(int rows, int cols) {
    if (rows <= 0 || cols <= 0)
        throw std::invalid_argument("multi-view layout must contain a positive, representable number of cells");
    num_rows_ = rows;
    num_cols_ = cols;
    active_row_ = std::min(active_row_, rows - 1);
    active_col_ = std::min(active_col_, cols - 1);
    views_.resize(rows);
    for (auto &row : views_)
        row.resize(cols);
    division_commands_.clear();
    cancel_interaction();
    update_division();
}

void GridViewer::assign(int row, int col, const Model *model) {
    if (row < 0 || row >= num_rows_ || col < 0 || col >= num_cols_ || !model) {
        LOG(ERROR) << "invalid multi-view model assignment";
        return;
    }
    views_[row][col].models.push_back(model);
}
void GridViewer::assign(int row, int col, const Drawable *drawable) {
    if (row < 0 || row >= num_rows_ || col < 0 || col >= num_cols_ || !drawable) {
        LOG(ERROR) << "invalid multi-view drawable assignment";
        return;
    }
    const_cast<Drawable *>(drawable)->set_visible(true);
    views_[row][col].drawables.push_back(drawable);
}

void GridViewer::set_division_visible(bool visible) {
    division_visible_ = visible;
    update();
}
bool GridViewer::division_visible() const {
    return division_visible_;
}

void GridViewer::init() {
    Viewer::init();
    update_division();
}
void GridViewer::post_resize(int, int) {
    update_division();
}
void GridViewer::update_division() {
    if (views_.empty())
        return;
    int w = 0, h = 0;
    viewer_size(w, h);
    const auto active = cell_bounds(active_row_, active_col_, num_rows_, num_cols_, w, h);
    camera()->set_screen_width_and_height(active.z, active.w);
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    for (int r = 0; r < num_rows_; ++r)
        for (int c = 0; c < num_cols_; ++c)
            views_[r][c].viewport = cell_bounds(r, c, num_rows_, num_cols_, fw, fh);
    division_width_ = division_height_ = 0;
    division_commands_.clear();
}

bool GridViewer::delete_model(Model *model) {
    auto owned = std::find_if(models_.begin(), models_.end(), [&](const std::shared_ptr<Model> &m) {
        return m.get() == model;
    });
    if (owned == models_.end())
        return false;
    std::vector<const Drawable *> removed;
    if (model->renderer()) {
        for (const auto &d : model->renderer()->points_drawables())
            removed.push_back(d.get());
        for (const auto &d : model->renderer()->lines_drawables())
            removed.push_back(d.get());
        for (const auto &d : model->renderer()->triangles_drawables())
            removed.push_back(d.get());
    }
    if (!Viewer::delete_model(model))
        return false;
    for (auto &row : views_)
        for (auto &view : row) {
            view.models.erase(std::remove(view.models.begin(), view.models.end(), model), view.models.end());
            view.drawables.erase(std::remove_if(view.drawables.begin(), view.drawables.end(), [&](const Drawable *d) {
                return std::find(removed.begin(), removed.end(), d) != removed.end();
            }), view.drawables.end());
        }
    return true;
}
bool GridViewer::delete_drawable(Drawable *drawable) {
    if (!Viewer::delete_drawable(drawable))
        return false;
    for (auto &row : views_)
        for (auto &view : row)
            view.drawables.erase(std::remove(view.drawables.begin(), view.drawables.end(), drawable),
                                 view.drawables.end());
    return true;
}
void GridViewer::clear_scene() {
    for (auto &row : views_)
        for (auto &view : row) {
            view.models.clear();
            view.drawables.clear();
        }
    Viewer::clear_scene();
}

vec3 GridViewer::world_to_window(const vec3 &world) const {
    int w = 0, h = 0;
    viewer_size(w, h);
    const auto vp = cell_bounds(active_row_, active_col_, num_rows_, num_cols_, w, h);
    Camera cell(*camera());
    cell.frame()->set_pivot_point(camera()->pivot_point());
    configure_cell(cell, *camera(), vp.z, vp.w);
    const int viewport[] = {vp.x, vp.y, vp.z, vp.w};
    return transform::project(world, cell.model_view_projection_matrix(), viewport, false);
}
vec3 GridViewer::window_to_world(const vec3 &window) const {
    int w = 0, h = 0;
    viewer_size(w, h);
    if (!std::isfinite(window.x) || !std::isfinite(window.y) || !std::isfinite(window.z) ||
        w <= 0 || h <= 0)
        throw std::invalid_argument("invalid multi-view unprojection");
    int row = num_rows_ - 1, col = num_cols_ - 1;
    for (int r = 0; r < num_rows_; ++r)
        if (window.y < static_cast<float>((r + 1) * h / num_rows_)) {
            row = r;
            break;
        }
    for (int c = 0; c < num_cols_; ++c)
        if (window.x < static_cast<float>((c + 1) * w / num_cols_)) {
            col = c;
            break;
        }
    const auto vp = cell_bounds(row, col, num_rows_, num_cols_, w, h);
    Camera cell(*camera());
    cell.frame()->set_pivot_point(camera()->pivot_point());
    configure_cell(cell, *camera(), vp.z, vp.w);
    const int viewport[] = {vp.x, vp.y, vp.z, vp.w};
    return transform::unproject(window, cell.model_view_projection_matrix(), viewport, false);
}

bool GridViewer::read_scene_depth(int x, int y, const Camera &snapshot, float &depth) const {
    int width = 0, height = 0;
    framebuffer_size(width, height);
    if (x < 0 || y < 0 || x >= width || y >= height)
        return false;
    detail::QueryContext context_guard(window_);
    auto commands = draw_commands(snapshot, width, height, nullptr);
    commands.erase(std::remove_if(commands.begin(), commands.end(), [](const graphics::DrawCommand &command) {
        return command.overlay;
    }), commands.end());
    // sample_pixel() refreshes the device's query cache; the public const accessor
    // intentionally hides that mutable implementation detail.
    auto &query = const_cast<graphics::RenderDevice &>(device());
    const auto pixel = query.sample_pixel(
        uint32_t(width), uint32_t(height), commands, uint32_t(x), uint32_t(y));
    depth = pixel.depth;
    return pixel.id.object != UINT32_MAX;
}

vec3 GridViewer::point_under_pixel(int x, int y, bool &found) const {
    found = false;
    int px = 0, py = 0;
    if (!window_pixel(x, y, px, py))
        return vec3(0);
    float depth = 1;
    if (!read_scene_depth(px, py, *camera(), depth) || !std::isfinite(depth) || depth < 0 || depth >= 1)
        return vec3(0);
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    int w = 0, h = 0;
    viewer_size(w, h);
    const vec3 window(float(transform::scale_coordinate(px + .5f, fw, w)),
                      float(transform::scale_coordinate(py + .5f, fh, h)), depth);
    found = true;
    return window_to_world(window);
}

std::vector<graphics::DrawCommand> GridViewer::draw_commands(const Camera &cam, int width, int height,
                                                              std::vector<DrawSource> *sources,
                                                              bool /*include_hidden_models*/) const {
    std::vector<graphics::DrawCommand> result;
    std::vector<DrawSource> ignored;
    auto &mapped = sources ? *sources : ignored;
    const bool tiled = snapshot_active_ && overlay_tile_.z > 0 && overlay_tile_.w > 0;
    const ivec2 output_size = tiled ? snapshot_output_size() : ivec2(width, height);
    if (output_size.x <= 0 || output_size.y <= 0)
        throw std::runtime_error("multi-view snapshot has empty output dimensions");
    int logical_w = 0, logical_h = 0;
    viewer_size(logical_w, logical_h);
    const auto append = [&](graphics::DrawCommand command, ivec4 viewport) {
        if (tiled && !Viewer::remap_command_to_tile(command, viewport, overlay_tile_))
            return;
        command.viewport = tiled ? command.viewport : viewport;
        result.push_back(std::move(command));
    };
    for (int r = 0; r < num_rows_; ++r)
        for (int c = 0; c < num_cols_; ++c) {
            const ivec4 vp = cell_bounds(r, c, num_rows_, num_cols_, output_size.x, output_size.y);
            if (vp.z <= 0 || vp.w <= 0)
                continue;
            // Logical cell bounds keep impostor sizing DPI-independent; the target
            // cell width drives plain point/line scaling in Viewer::draw_commands().
            const auto lv = cell_bounds(r, c, num_rows_, num_cols_, logical_w, logical_h);
            Camera cell(cam);
            cell.frame()->set_pivot_point(cam.pivot_point());
            configure_cell(cell, snapshot_active_ ? *camera() : cam, lv.z, lv.w);
            std::vector<DrawSource> local;
            // A drawable can be assigned to a cell independently of its parent
            // model, so collect hidden model drawables too and let the per-cell
            // assignment below decide which ones belong in this view.
            const auto commands = Viewer::draw_commands(cell, vp.z, vp.w, &local, true);
            const auto &view = views_[r][c];
            for (auto command : commands) {
                if (command.object_id != UINT32_MAX) {
                    const auto &source = local.at(command.object_id);
                    const bool assigned_model = source.model && source.model->renderer()->is_visible() &&
                        std::find(view.models.begin(), view.models.end(), source.model.get()) != view.models.end();
                    if (!assigned_model &&
                        std::find(view.drawables.begin(), view.drawables.end(), source.drawable.get()) ==
                            view.drawables.end())
                        continue;
                    if (mapped.size() >= UINT32_MAX)
                        throw std::length_error("too many multi-view picking sources");
                    if (sources) {
                        command.object_id = static_cast<uint32_t>(mapped.size());
                        mapped.push_back(source);
                    } else if (source.model)
                        command.object_id = static_cast<uint32_t>(std::find(models_.begin(), models_.end(),
                                                                            source.model) - models_.begin());
                    else
                        command.object_id = static_cast<uint32_t>(
                            models_.size() + static_cast<std::size_t>(std::find(drawables_.begin(), drawables_.end(),
                                                                               source.drawable) - drawables_.begin()));
                }
                append(std::move(command), vp);
            }
        }

    if (division_visible_) {
        if (division_commands_.empty() || division_width_ != output_size.x || division_height_ != output_size.y) {
            const auto points = division_lines(num_rows_, num_cols_, output_size.x, output_size.y);
            division_commands_.clear();
            if (!points.empty())
                division_commands_.push_back(graphics::shape::draw_lines_2d(
                    points, vec4(0, 0, 0, 1), output_size.x, output_size.y,
                    division_line_width(output_size.x, logical_w)));
            division_width_ = output_size.x;
            division_height_ = output_size.y;
        }
        for (auto command : division_commands_)
            append(std::move(command), ivec4(0, 0, output_size.x, output_size.y));
    }
    return result;
}

bool GridViewer::mouse_press_event(int x, int y, int button, int modifiers) {
    int w = 0, h = 0;
    viewer_size(w, h);
    for (int r = 0; r < num_rows_; ++r)
        for (int c = 0; c < num_cols_; ++c) {
            const auto vp = cell_bounds(r, c, num_rows_, num_cols_, w, h);
            if (x >= vp.x && y >= vp.y && x < vp.x + vp.z && y < vp.y + vp.w) {
                active_row_ = r;
                active_col_ = c;
                interaction_origin_ = ivec2(vp.x, vp.y);
                camera()->set_screen_width_and_height(vp.z, vp.w);
                return Viewer::mouse_press_event(x, y, button, modifiers);
            }
        }
    return false;
}

bool GridViewer::snapshot() const {
    std::string name = current_model() ? file_system::replace_extension(current_model()->name(), "png")
                                       : "untitled.png";
    const auto file = dialog::save("Please choose a file name", name,
                                   {"Image Files (*.png *.jpg *.bmp *.tga)", "*.png *.jpg *.bmp *.tga",
                                    "All Files (*.*)", "*"}, true);
    return !file.empty() && snapshot(file, 1, samples(), 0);
}

bool GridViewer::snapshot(const std::string &file, float scale, int count, int bg, bool expand) const {
    detail::QueryContext context_guard(window_);
    // Cell partitioning multiplies a target dimension by a row/column index, so the
    // target must stay inside int with the layout factor included.
    const int max_target_width = std::numeric_limits<int>::max() / num_cols_;
    const int max_target_height = std::numeric_limits<int>::max() / num_rows_;
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    if (!std::isfinite(scale) || scale <= 0 || count <= 0 || count > 64 || (count & (count - 1)) ||
        bg < 0 || bg > 2 || fw * static_cast<double>(scale) > max_target_width ||
        fh * static_cast<double>(scale) > max_target_height) {
        LOG(WARNING) << "invalid multi-view snapshot request";
        return false;
    }
    try {
        auto *self = const_cast<GridViewer *>(this);
        if (!initialized_) {
            self->init();
            self->initialized_ = true;
        }
        count = int(supported_sample_count(count));
        const int w = static_cast<int>(std::ceil(fw * static_cast<double>(scale)));
        const int h = static_cast<int>(std::ceil(fh * static_cast<double>(scale)));
        const vec4 background = bg == 0 ? background_color() : bg == 1 ? vec4(1) : vec4(0, 0, 0, 0);

        const double z_near = camera()->z_near(), z_far = camera()->z_far();
        float x = 0.0f, y = 0.0f;
        if (camera()->type() == Camera::PERSPECTIVE) {
            y = float(z_near * std::tan(camera()->field_of_view() * 0.5));
            x = float(camera()->aspect_ratio() * y);
        } else
            camera()->get_ortho_width_height(x, y);
        const double output_aspect = (static_cast<double>(w) / num_cols_) /
                                     (static_cast<double>(h) / num_rows_);
        if ((expand && output_aspect > static_cast<double>(x) / y) ||
            (!expand && output_aspect < static_cast<double>(x) / y))
            x = float(output_aspect * y);
        else
            y = float(x / output_aspect);
        const mat4 projection = camera()->type() == Camera::PERSPECTIVE
                                    ? transform::frustum(-x, x, -y, y, float(z_near), float(z_far))
                                    : transform::ortho(-x, x, -y, y, float(z_near), float(z_far));
        constexpr int max_tile_size = 8192;
        // Depth-effects sample neighboring pixels, so each target includes a halo
        // that is cropped away after rendering.
        const RenderSettings settings = presentation_render_settings();
        // The eye-dome lighting pass samples up to `radius` pixels away, and rounding up plus
        // one pixel keeps a tile's shading continuous with its neighbors.
        int halo = settings.eye_dome_lighting.enabled
                       ? int(std::ceil(settings.eye_dome_lighting.radius)) + 1
                       : 0;
        if (settings.ambient_occlusion.enabled) {
            const float scene_radius = std::max(camera()->scene_radius(), 1e-6f);
            const float radius = std::max(scene_radius * settings.ambient_occlusion.radius_ratio, 1e-4f);
            float pixel_radius = 0;
            if (camera()->type() == Camera::PERSPECTIVE) {
                const float distance = (camera()->position() - camera()->scene_center()).norm();
                const float nearest = std::max(distance - scene_radius, camera()->z_near());
                pixel_radius = radius * float(h / num_rows_) * std::abs(projection(1, 1)) /
                               (2.0f * nearest);
            } else
                pixel_radius = radius * float(h / num_rows_) * std::abs(projection(1, 1)) * 0.5f;
            halo = std::max(halo, int(std::ceil(pixel_radius)) + 4);
        }
        if (halo * 2 >= max_tile_size)
            throw std::runtime_error("screen-space effect radius exceeds the portable snapshot tile capacity");
        const int tile_w = std::min(w, max_tile_size - 2 * halo);
        const int tile_h = std::min(h, max_tile_size - 2 * halo);
        std::vector<unsigned char> rgba(size_t(w) * size_t(h) * 4, 0);

        struct SnapshotScope {
            GridViewer *viewer;
            bool old_active;
            ivec4 old_tile;
            ~SnapshotScope() {
                viewer->snapshot_active_ = old_active;
                viewer->overlay_tile_ = old_tile;
            }
        } scope{self, snapshot_active_, overlay_tile_};
        self->snapshot_active_ = true;
        const int columns = (w + tile_w - 1) / tile_w, rows = (h + tile_h - 1) / tile_h;
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < columns; ++col) {
                const int tile_x = col * tile_w, tile_y = row * tile_h;
                const int tw = std::min(tile_w, w - tile_x), th = std::min(tile_h, h - tile_y);
                const int target_x = std::max(0, tile_x - halo), target_y = std::max(0, tile_y - halo);
                const int target_right = std::min(w, tile_x + tw + halo);
                const int target_bottom = std::min(h, tile_y + th + halo);
                const int target_w = target_right - target_x, target_h = target_bottom - target_y;
                overlay_tile_ = ivec4(target_x, target_y, target_w, target_h);
                const auto frame = render_snapshot_frame(w, h, projection, background, unsigned(count));
                if (frame.rgba.size() != size_t(target_w) * size_t(target_h) * 4)
                    throw std::runtime_error("multi-view snapshot tile did not match the requested size");
                const int crop_x = tile_x - target_x, crop_y = tile_y - target_y;
                for (int y = 0; y < th; ++y) {
                    const unsigned char *src = frame.rgba.data() +
                                               size_t(crop_y + y) * size_t(target_w) * 4 + size_t(crop_x) * 4;
                    unsigned char *dst = rgba.data() + size_t(tile_y + y) * size_t(w) * 4 + size_t(tile_x) * 4;
                    std::copy(src, src + size_t(tw) * 4, dst);
                }
            }
        }
        overlay_tile_ = ivec4(0);

        if (bg == 2) {
            for (size_t i = 0; i < rgba.size(); i += 4) {
                const unsigned alpha = rgba[i + 3];
                if (alpha && alpha < 255)
                    for (unsigned c = 0; c < 3; ++c)
                        rgba[i + c] = static_cast<unsigned char>(std::min(255u,
                            (unsigned(rgba[i + c]) * 255 + alpha / 2) / alpha));
            }
        }
        return ImageIO::save(file, rgba, w, h, 4);
    } catch (const std::exception &e) {
        LOG(ERROR) << "Multi-view snapshot failed: " << e.what();
        return false;
    }
}

} // namespace easy3d
