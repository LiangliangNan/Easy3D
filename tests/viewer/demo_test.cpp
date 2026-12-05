// SPDX-License-Identifier: GPL-3.0-or-later
// The former applications/VulkanViewer demo, kept as a bounded regression. It keeps the
// demo's command line (an optional model, --validation, --frames N, --samples N) and builds
// its default scene from the bundled bunny vertices, so it needs no data files.
#include <easy3d/core/model.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/util/initializer.h>
#include <easy3d/util/resource.h>
#include <easy3d/viewer/viewer.h>

#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace easy3d;

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

// The demo's default scene: the installed demo had to work without any source-tree data
// files, so it built the bunny from the procedural arrays in resource.cpp.
std::shared_ptr<SurfaceMesh> procedural_bunny() {
    auto bunny = std::make_shared<SurfaceMesh>();
    std::vector<SurfaceMesh::Vertex> vertices;
    vertices.reserve(resource::bunny_vertices.size());
    for (const auto &p : resource::bunny_vertices)
        vertices.push_back(bunny->add_vertex(p));
    const auto &indices = resource::bunny_indices;
    require(indices.size() >= 3, "the bundled bunny data is empty");
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
        bunny->add_triangle(vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]]);
    require(bunny->n_faces() > 0, "the procedural bunny has no faces");
    return bunny;
}
} // namespace

int main(int argc, char **argv) {
    try {
        initialize(false, false, false);
        std::string model;
        unsigned frames = 0; // zero runs until the window is closed, as in the demo
        DeviceOptions device;
        int samples = 4;     // the demo's four-sample window
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--validation") {
                device.validation = true;
                device.sync_validation = true;
            } else if (arg == "--frames" || arg == "--samples") {
                const auto message = arg + " requires a positive integer";
                if (++i == argc)
                    throw std::invalid_argument(message);
                const std::string text = argv[i];
                size_t used = 0;
                if (text.empty() || text[0] == '-')
                    throw std::invalid_argument(message);
                const auto value = std::stoul(text, &used);
                if (used != text.size() || !value || value > std::numeric_limits<unsigned>::max())
                    throw std::invalid_argument(message);
                if (arg == "--frames")
                    frames = unsigned(value);
                else
                    samples = int(value);
            } else if (arg == "--help") {
                std::cout << "easy3d_vulkan_demo_test [model] [--validation] [--frames N] [--samples N]\n"
                          << "Left drag: rotate; right drag: pan; middle drag/wheel: zoom; F1: controls; Escape: close.\n";
                return 0;
            } else if (arg.compare(0, 2, "--") == 0) {
                throw std::invalid_argument("unknown option: " + arg);
            } else {
                model = arg;
            }
        }
        WindowOptions window;
        window.samples = samples;
        Viewer viewer("Easy3D Viewer", window, device);
        require(!viewer.device().name().empty(), "the graphics device has no name");
        // A device that cannot do the requested count steps down instead of failing, so the
        // count actually obtained is what is checked.
        require(viewer.samples() >= 1 && (samples <= 0 || viewer.samples() <= samples),
                "the requested sample count was not honoured");
        if (model.empty()) {
            require(viewer.add_model(procedural_bunny()), "the procedural mesh could not be added");
        } else {
            const bool added = viewer.add_model(model);
            require(added, "the model given on the command line could not be loaded");
        }
        viewer.fit_screen();
        require(viewer.run_frames(frames) == 0, "presenting the requested frames failed");
        const auto frame = viewer.capture();
        unsigned covered = 0;
        for (const auto &id : frame.ids)
            covered += id.object != UINT32_MAX;
        require(covered > 0, "the scene did not reach the presented frame");
        require(viewer.device().validation_errors() == 0, "presenting the demo scene reported validation errors");
        std::cout << "Device name: " << viewer.device().name() << ", samples: " << viewer.samples() << '\n';
        std::cout << "PASS: windowed presentation of the data-file-free demo scene\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
