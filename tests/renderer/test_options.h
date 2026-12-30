// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef EASY3D_TESTS_RENDERER_TEST_OPTIONS_H
#define EASY3D_TESTS_RENDERER_TEST_OPTIONS_H

#include <easy3d/renderer/render_device.h>

#include <memory>

namespace easy3d {
    namespace graphics {

        // Test-only shorthand for the former positional render arguments. Keeping the
        // old defaults (white background, single sample, sorted transparency, four
        // peel layers, full readback) makes each converted call's intent explicit.
        inline RenderOptions frame_options(
                const vec4 &background = vec4(1),
                unsigned samples = 1,
                TransparencyMethod transparency = TransparencyMethod::sorted,
                unsigned peel_layers = 4,
                FrameReadback readback = FrameReadback::color_depth_ids) {
            RenderOptions options;
            options.background = background;
            options.samples = samples;
            options.transparency = transparency;
            options.peel_layers = peel_layers;
            options.readback = readback;
            return options;
        }

        // Test-only factory adapter: the validation flags used by the backend tests map
        // onto RenderDeviceOptions instead of the removed backend-specific factory parameters.
        inline std::unique_ptr<RenderDevice> test_device(bool validation = false) {
            RenderDeviceOptions options;
            options.validation = validation;
            options.sync_validation = validation;
            return create_device(options);
        }

    } // namespace graphics
} // namespace easy3d

#endif // EASY3D_TESTS_RENDERER_TEST_OPTIONS_H
