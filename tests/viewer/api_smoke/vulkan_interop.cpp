// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/renderer/backends/vulkan/surface.h>

#include <memory>
#include <type_traits>

namespace {

    using InteropSurface = easy3d::graphics::backends::vulkan::VulkanSurface;
    using InteropFactory = std::unique_ptr<easy3d::graphics::RenderDevice> (*)(
        const InteropSurface &, const easy3d::graphics::RenderDeviceOptions &);

    static_assert(std::is_same<decltype(&easy3d::graphics::backends::vulkan::create_vulkan_window_device),
                               InteropFactory>::value,
                  "Vulkan interop window factory signature changed");

} // namespace

int main() {
    InteropFactory volatile interop_factory = &easy3d::graphics::backends::vulkan::create_vulkan_window_device;
    (void) interop_factory;
    return 0;
}
