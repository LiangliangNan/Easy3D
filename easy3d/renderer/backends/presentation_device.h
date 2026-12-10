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


#ifndef EASY3D_RENDERER_BACKENDS_PRESENTATION_DEVICE_H
#define EASY3D_RENDERER_BACKENDS_PRESENTATION_DEVICE_H

#include <easy3d/renderer/render_device.h>

namespace easy3d {
    namespace graphics {
        namespace detail {

            /**
             * \brief Internal host-facing extension for windowed presentation.
             * \details This interface is deliberately outside the public RenderDevice
             *      contract. Windowed Viewer hosts configure a presentable device through
             *      their private backend adapter and cast to this interface only there.
             */
            class PresentationDevice : public RenderDevice {
            public:
                /// Queue a frame on the configured surface without CPU readback.
                /// \param width Framebuffer width in pixels; zero fails.
                /// \param height Framebuffer height in pixels; zero fails.
                /// \param commands Draw commands for this frame, in submission order.
                /// \param options Frame options; defaults render an opaque background.
                /// \return True when the frame was submitted and presented, false when the
                ///         surface is temporarily unavailable (for example out of date or
                ///         zero-sized) and the frame should be retried.
                virtual bool present(std::uint32_t width,
                                     std::uint32_t height,
                                     const std::vector<DrawCommand> &commands,
                                     const RenderOptions &options = {}) = 0;
            };

        } // namespace detail
    } // namespace graphics
} // namespace easy3d

#endif
