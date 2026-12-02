// SPDX-License-Identifier: GPL-3.0-or-later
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
