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


#ifndef EASY3D_RENDERER_BACKENDS_OPENGL_RENDER_DEVICE_H
#define EASY3D_RENDERER_BACKENDS_OPENGL_RENDER_DEVICE_H

#include <easy3d/renderer/backends/presentation_device.h>
#include <memory>

namespace easy3d {
    namespace graphics {

        // Private backend implementation. Not part of the installed public API.
        class OpenGLDevice
            : public detail::PresentationDevice {
        public:
            OpenGLDevice();
            ~OpenGLDevice() override;

            Backend backend() const override;
            const std::string &name() const override;
            const std::string &driver_version() const override;
            DeviceCapabilities capabilities() const override;
            std::uint32_t supported_sample_counts(PointStyle style = PointStyle::plain) const override;
            std::uint32_t supported_sample_counts(LineStyle style) const override;
            FrameImage render(std::uint32_t width,
                              std::uint32_t height,
                              const std::vector<DrawCommand> &commands,
                              const RenderOptions &options = {}) override;
            ScenePixel sample_pixel(std::uint32_t width,
                                    std::uint32_t height,
                                    const std::vector<DrawCommand> &commands,
                                    std::uint32_t x,
                                    std::uint32_t y) override;
            std::vector<FrameImage::Id> sample_ids(std::uint32_t width,
                                                   std::uint32_t height,
                                                   const std::vector<DrawCommand> &commands,
                                                   std::uint32_t x,
                                                   std::uint32_t y,
                                                   std::uint32_t region_width,
                                                   std::uint32_t region_height) override;
            bool present(std::uint32_t width,
                         std::uint32_t height,
                         const std::vector<DrawCommand> &commands,
                         const RenderOptions &options = {}) override;
            unsigned validation_errors() const override;
            std::vector<std::uint32_t> select_points(const PointSelectionRequest &request) override;
            std::uint64_t point_upload_count() const override;
            double last_upload_ms() const override;
            std::uint32_t oit_dropped_fragments() const override;

        private:
            struct Impl;
            std::unique_ptr<Impl> impl_;
        };

    } // namespace graphics
} // namespace easy3d

#endif
