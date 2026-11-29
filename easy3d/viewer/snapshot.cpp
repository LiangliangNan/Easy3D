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

#include <easy3d/viewer/viewer.h>
#include <easy3d/viewer/backends/glfw_runtime.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/core/matrix.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/logging.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace easy3d {

    bool Viewer::snapshot(const std::string &file_name, float scaling, int samples,
                          int back_ground, bool expand) const {
        // A conservative portable tile cap keeps extreme outputs within the size a
        // headless device is expected to allocate. Ordinary snapshots use one frame,
        // so screen-space effects stay continuous across the whole image.
        constexpr int max_tile_size = 8192;
#ifndef EASY3D_HAS_VULKAN
        detail::OpenGLContextScope context_guard(window_);
#endif
        auto *host = const_cast<Viewer *>(this);
        if (!initialized_) {
            host->init();
            host->initialized_ = true;
        }
#ifdef EASY3D_HAS_VULKAN
        if (window_)
            update_interaction_overlays();
#endif
        try {
            if (samples <= 0 || samples > 64 || (samples & (samples - 1))) {
                LOG(WARNING) << "sample count must be a power of two from 1 to 64 (1 means no multisampling)";
                return false;
            }
            int fw = framebuffer_width(), fh = framebuffer_height();
            if (!std::isfinite(scaling) || scaling <= 0 || fw <= 0 || fh <= 0 ||
                double(fw) * scaling > std::numeric_limits<int>::max() ||
                double(fh) * scaling > std::numeric_limits<int>::max() ||
                back_ground < 0 || back_ground > 2) {
                LOG(WARNING) << "invalid snapshot scaling/background";
                return false;
            }
            const int w = int(std::ceil(double(fw) * scaling));
            const int h = int(std::ceil(double(fh) * scaling));
            if (w <= 0 || h <= 0) {
                LOG(WARNING) << "scaled snapshot dimensions are zero";
                return false;
            }

            samples = int(supported_sample_count(samples));
            const vec4 background = back_ground == 1 ? vec4(1, 1, 1, 1)
                                    : back_ground == 2 ? vec4(0, 0, 0, 0)
                                                       : vec4(background_color());

            const double aspect = double(fw) / double(fh);
            const double output_aspect = double(w) / double(h);
            const double z_near = camera()->z_near(), z_far = camera()->z_far();
            float x = 0.0f, y = 0.0f;
            if (camera()->type() == Camera::PERSPECTIVE) {
                y = float(z_near * std::tan(camera()->field_of_view() * 0.5));
                x = float(aspect * y);
            } else
                camera()->get_ortho_width_height(x, y);
            if ((expand && output_aspect > aspect) || (!expand && output_aspect < aspect))
                x = float(output_aspect * y);
            else
                y = float(x / output_aspect);

            const int tile_w = std::min(w, max_tile_size);
            const int tile_h = std::min(h, max_tile_size);
            std::vector<unsigned char> rgba(size_t(w) * size_t(h) * 4, 0);

            struct TileReset {
                ivec4 &tile;
                ivec4 old;
                ~TileReset() { tile = old; }
            } reset{overlay_tile_, overlay_tile_};

            const int columns = (w + tile_w - 1) / tile_w;
            const int rows = (h + tile_h - 1) / tile_h;
            for (int row = 0; row < rows; ++row) {
                for (int col = 0; col < columns; ++col) {
                    const int x0 = col * tile_w, y0 = row * tile_h;
                    const int tw = std::min(tile_w, w - x0), th = std::min(tile_h, h - y0);
                    const float left = float(-x + 2.0 * x * double(x0) / double(w));
                    const float right = float(-x + 2.0 * x * double(x0 + tw) / double(w));
                    const float top = float(y - 2.0 * y * double(y0) / double(h));
                    const float bottom = float(y - 2.0 * y * double(y0 + th) / double(h));
                    const mat4 projection = camera()->type() == Camera::PERSPECTIVE
                                                ? transform::frustum(left, right, bottom, top,
                                                                     float(z_near), float(z_far))
                                                : transform::ortho(left, right, bottom, top,
                                                                   float(z_near), float(z_far));
                    overlay_tile_ = ivec4(x0, y0, tw, th);
                    const auto frame = render_snapshot_frame(w, h, projection, background, unsigned(samples));
                    if (frame.rgba.size() != size_t(tw) * size_t(th) * 4)
                        throw std::runtime_error("snapshot tile did not match the requested size");
                    for (int src_y = 0; src_y < th; ++src_y) {
                        const unsigned char *src = frame.rgba.data() + size_t(src_y) * size_t(tw) * 4;
                        unsigned char *dst = rgba.data() + size_t(y0 + src_y) * size_t(w) * 4 + size_t(x0) * 4;
                        std::copy(src, src + size_t(tw) * 4, dst);
                    }
                }
            }

            if (back_ground == 2) {
                // ImageIO expects straight alpha; device blending over transparent
                // black produces premultiplied colors.
                for (size_t i = 0; i < rgba.size(); i += 4) {
                    const unsigned alpha = rgba[i + 3];
                    if (alpha && alpha < 255)
                        for (unsigned c = 0; c < 3; ++c)
                            rgba[i + c] = static_cast<unsigned char>(std::min(255u,
                                (unsigned(rgba[i + c]) * 255 + alpha / 2) / alpha));
                }
            }
            return ImageIO::save(file_name, rgba, w, h, 4);
        } catch (const std::exception &e) {
            overlay_tile_ = ivec4(0);
            LOG(ERROR) << "snapshot failed: " << e.what();
            return false;
        }
    }

} // namespace easy3d
