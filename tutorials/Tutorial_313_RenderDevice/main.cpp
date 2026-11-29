/** \cond LICENSE
 * Copyright (C) 2015 Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering of 3D data.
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
 * along with Easy3D. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

#include <easy3d/renderer/render_device.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/initializer.h>
#include <easy3d/viewer/offscreen.h>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

/**
 * \example Tutorial_313_RenderDevice
 *
 * Submit backend-independent draw commands directly to a RenderDevice.
 *
 * Viewer and OffScreen are the normal high-level entry points. Applications that
 * need explicit control over geometry, transforms, viewports, or readback can
 * instead build graphics::Geometry snapshots and graphics::DrawCommand objects
 * and pass them to graphics::RenderDevice::render(). No backend-selection macro
 * or native graphics handle appears in client code.
 *
 * This example creates an OffScreen host to provide the configured backend and,
 * on OpenGL, a current context. It then draws a triangle in framebuffer pixel
 * coordinates and saves the returned FrameImage. The same source builds with
 * either backend.
 *
 * \include{lineno} Tutorial_313_RenderDevice/main.cpp
 *
 * \see RenderDevice, Geometry, DrawCommand, FrameImage, OffScreen
 */

int main() {
    easy3d::initialize();

    // The host supplies the configured backend and keeps its context alive.
    easy3d::OffScreen host(128, 128);
    auto device = easy3d::graphics::create_device();

    std::vector<easy3d::graphics::Vertex> vertices(3);
    vertices[0].position = easy3d::vec3(24, 104, 0);
    vertices[1].position = easy3d::vec3(104, 104, 0);
    vertices[2].position = easy3d::vec3(64, 24, 0);
    auto geometry = std::make_shared<const easy3d::graphics::Geometry>(
        vertices, std::vector<std::uint32_t>{0, 1, 2}, easy3d::graphics::Topology::triangles);

    easy3d::graphics::DrawCommand command;
    command.geometry = geometry;
    command.model_view_projection = easy3d::graphics::screen_space_projection(128, 128);
    command.color = easy3d::vec4(0.2f, 0.7f, 1.0f, 1.0f);
    command.object_id = 7;

    easy3d::graphics::RenderOptions options;
    options.background = easy3d::vec4(0, 0, 0, 1);
    options.samples = 1;
    const auto frame = device->render(128, 128, {command}, options);
    if (!easy3d::ImageIO::save("render_device.png", frame.rgba, frame.width, frame.height, 4, true)) {
        std::cerr << "failed to save render_device.png" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "triangle rendered with " << device->name() << std::endl;
    return EXIT_SUCCESS;
}
