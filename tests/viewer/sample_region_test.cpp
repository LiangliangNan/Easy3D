// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/viewer/viewer.h>
#include <easy3d/viewer/offscreen.h>
#include <easy3d/renderer/render_device.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

using namespace easy3d;
using namespace easy3d::graphics;
using test::require;

namespace {

    // A depth-varying quad filling the top-left screen quadrant. The target is
    // 16x12, so it covers columns 0..7 and rows 0..5 and leaves background on
    // the right and bottom.
    DrawCommand upper_left_quad() {
        std::vector<Vertex> vertices(4);
        vertices[0].position = vec3(-1.0f, 1.0f, -0.5f);
        vertices[1].position = vec3(0.0f, 1.0f, 0.5f);
        vertices[2].position = vec3(0.0f, 0.0f, 0.5f);
        vertices[3].position = vec3(-1.0f, 0.0f, -0.5f);
        DrawCommand command;
        command.geometry = std::make_shared<Geometry>(
                std::move(vertices), std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3},
                Topology::triangles, std::vector<std::uint32_t>{71, 72});
        command.color = vec4(0.2f, 0.7f, 1.0f, 1.0f);
        command.object_id = 23;
        return command;
    }

    void sample_depth_region(RenderDevice &device) {
        const std::uint32_t width = 16, height = 12;
        const DrawCommand scene = upper_left_quad();
        RenderOptions frame_options;
        frame_options.background = vec4(0);
        const FrameImage frame = device.render(width, height, {scene}, frame_options);

        // The region crosses the geometry edges: it has both hit pixels and
        // background pixels, and its row/column order is visible in the depth.
        const std::uint32_t x = 5, y = 3, region_width = 6, region_height = 5;
        const SceneSample region =
                device.sample_region(width, height, {scene}, x, y, region_width, region_height, true);
        require(region.width == region_width && region.height == region_height,
                "sample_region returned wrong dimensions");
        const std::size_t count = std::size_t(region_width) * region_height;
        require(region.ids.size() == count && region.depth.size() == count,
                "sample_region returned wrong ID or depth sizes");

        unsigned hits = 0, background = 0;
        float min_depth = 1.0f, max_depth = 0.0f;
        for (std::uint32_t row = 0; row < region_height; ++row) {
            for (std::uint32_t column = 0; column < region_width; ++column) {
                const std::size_t index = std::size_t(row) * region_width + column;
                const std::size_t frame_index = std::size_t(y + row) * width + (x + column);
                const FrameImage::Id &id = frame.ids[frame_index];
                require(region.ids[index].object == id.object && region.ids[index].primitive == id.primitive,
                        "sample_region IDs differ from the frame or are not top-row first");
                require(std::isfinite(region.depth[index]) && region.depth[index] >= 0.0f &&
                        region.depth[index] <= 1.0f,
                        "sample_region depth is outside [0,1]");
                require(std::abs(region.depth[index] - frame.depth[frame_index]) <= 1e-5f,
                        "sample_region depth differs from the rendered frame or is not top-row first");
                if (id.object == UINT32_MAX)
                    ++background;
                else {
                    ++hits;
                    min_depth = std::min(min_depth, region.depth[index]);
                    max_depth = std::max(max_depth, region.depth[index]);
                }
            }
        }
        require(hits > 0 && background > 0,
                "sample_region did not cover both geometry and background");
        require(max_depth - min_depth > 1e-3f,
                "sampled depth was constant and did not verify region order");
        require(device.validation_errors() == 0, "sample_region validation errors");
    }

} // namespace

int main(int argc, char **) {
    return test::run("sample_region depth over a region larger than one pixel", [&] {
        DeviceOptions host_options;
        RenderDeviceOptions device_options;
#ifdef EASY3D_HAS_VULKAN
        host_options.validation = host_options.sync_validation = argc > 1;
        device_options.validation = device_options.sync_validation = argc > 1;
#endif
        // The OpenGL device borrows the host's current context.
        OffScreen host(16, 12, host_options);
        auto device = create_device(device_options);
        sample_depth_region(*device);
    });
}
