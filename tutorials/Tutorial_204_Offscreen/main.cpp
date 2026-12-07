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

#include <easy3d/viewer/offscreen.h>
#include <easy3d/core/model.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/render_device.h>
#include <easy3d/util/initializer.h>
#include <easy3d/util/resource.h>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

/**
 * \page tutorial_204 Tutorial 204: Offscreen Rendering
 *
 * Rendering a model straight to an image file with no window, using the OffScreen renderer.
 *
 * <b>Overview</b>
 *
 * Sometimes you want a picture of a scene without any user interaction — for batch processing,
 * automated thumbnails, or headless servers with no display. OffScreen provides the same scene
 * management and rendering pipeline as Viewer but draws into an offscreen framebuffer and
 * writes the result to an image file instead of presenting it in a window. This tutorial loads
 * the Stanford bunny, gives it a flat color, and saves a PNG.
 *
 * <b>The technique</b>
 *
 * Offscreen rendering means the GPU draws into a framebuffer object (a texture-backed render
 * target) rather than the default on-screen framebuffer. The geometry, camera, and shading are
 * identical to interactive rendering; only the destination differs. After the draw, the pixels
 * are read back from the GPU and encoded to an image file. OffScreen subclasses Viewer
 * (privately) so it reuses add_model(), the camera, and the draw path, but it never opens a
 * window or runs an event loop — render() performs a single capture. Optional supersampling
 * (the samples argument) and scaling let you trade speed for image quality.
 *
 * <b>Easy3D API</b>
 *
 * - OffScreen: construct it with a pixel width/height; add_model() loads geometry; render()
 *   draws the scene and saves it to the given filename, returning true on success.
 * - Renderer / TrianglesDrawable: get_triangles_drawable("faces") fetches the surface drawable;
 *   set_uniform_coloring() assigns a constant material color.
 *
 * <b>Low-level rendering with RenderDevice</b>
 *
 * Applications that need explicit control over geometry, transforms, viewports, or readback can
 * skip the scene graph and submit backend-independent draw commands directly: build a
 * graphics::Geometry and graphics::DrawCommand and pass them to graphics::RenderDevice::render(),
 * which returns a FrameImage. No backend-selection macro or native graphics handle appears in
 * client code. The second half of this tutorial draws a triangle in framebuffer pixel
 * coordinates this way. The OffScreen object keeps the configured backend (and, on OpenGL, a
 * current context) alive while the device is used.
 *
 * <b>Running it</b>
 *
 * This example is non-interactive: it prints "surface rendering saved to 'offscreen.png'" and
 * "triangle rendered with ..." and exits, leaving offscreen.png and render_device.png in the
 * working directory. No window appears.
 *
 * \include{lineno} Tutorial_204_Offscreen/main.cpp
 *
 * \see OffScreen, RenderDevice, Geometry, DrawCommand, FrameImage, Viewer, TrianglesDrawable, Tutorial_201_Viewer_default
 */

int main(int argc, char **argv) {
    // Bootstrap Easy3D (logging, resource directory, ...). Must come first.
    easy3d::initialize();

    // Create a headless renderer with an 800 x 600 pixel canvas (no window is opened).
    easy3d::OffScreen renderer(800, 600);

    // Load the bunny mesh; add_model() returns nullptr if the file is missing or invalid.
    const std::string filename = easy3d::resource::directory() + "/data/bunny.ply";
    auto *mesh = renderer.add_model(filename);
    if (!mesh) {
        std::cerr << "model not found or failed to load: " << filename << std::endl;
        return EXIT_FAILURE;
    }

    // Give the surface a flat light-blue material so the saved image has a uniform color.
    auto *faces = mesh->renderer()->get_triangles_drawable("faces", true);
    if (faces)
        faces->set_uniform_coloring(easy3d::vec4(0.7f, 0.85f, 1, 1));

    // Render one frame offscreen and write it to disk; render() returns true on success.
    if (!renderer.render("offscreen.png")) {
        std::cerr << "offscreen rendering failed" << std::endl;
        return EXIT_FAILURE;
    }
    std::cout << "surface rendering saved to 'offscreen.png'" << std::endl;

    // ----------------------------------------------------------------------------------------------------------------

    // Low-level path: submit a draw command straight to a RenderDevice. The OffScreen object above
    // already provides the backend (and context); the device renders a 128 x 128 triangle given in
    // framebuffer pixel coordinates and returns the pixels as a FrameImage (top row first).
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
    if (!easy3d::ImageIO::save("offscreen-render_device.png", frame.rgba, frame.width, frame.height, 4, false)) {
        std::cerr << "failed to save render_device.png" << std::endl;
        return EXIT_FAILURE;
    }
    std::cout << "triangle rendered with " << device->name() << "; rendering saved to 'offscreen-render_device.png'" << std::endl;
    return EXIT_SUCCESS;
}
