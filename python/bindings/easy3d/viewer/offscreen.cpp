// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/viewer/viewer.h>
#include <easy3d/core/model.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/drawable.h>
#include <easy3d/renderer/render_settings.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
namespace py = pybind11;
namespace {
struct PyOffScreen : easy3d::OffScreen {
    using easy3d::OffScreen::OffScreen;
    easy3d::Model* add_model(const std::string& file, bool create, bool fit_scene) override {
        PYBIND11_OVERRIDE(easy3d::Model*, easy3d::OffScreen, add_model, file, create, fit_scene);
    }
    easy3d::Model* add_model(std::shared_ptr<easy3d::Model> model, bool create, bool fit_scene) override {
        PYBIND11_OVERRIDE(easy3d::Model*, easy3d::OffScreen, add_model, model, create, fit_scene);
    }
    easy3d::Drawable* add_drawable(std::shared_ptr<easy3d::Drawable> drawable) override {
        PYBIND11_OVERRIDE(easy3d::Drawable*, easy3d::OffScreen, add_drawable, drawable);
    }
};
}

void bind_easy3d_viewer_offscreen(py::module_& m) {
    using namespace easy3d;
    py::class_<OffScreen, std::shared_ptr<OffScreen>, PyOffScreen>(m, "OffScreen", "Backend-neutral offscreen rendering")
            .def(py::init([](int width, int height, const DeviceOptions& options) {
                return std::make_shared<PyOffScreen>(width, height, options);
            }), py::arg("width") = 800, py::arg("height") = 600, py::arg("options") = DeviceOptions{})
            .def("camera", [](OffScreen& self) { return self.camera(); }, py::return_value_policy::reference_internal)
            .def("width", [](const OffScreen& self) { return self.width(); })
            .def("height", [](const OffScreen& self) { return self.height(); })
            .def("framebuffer_width", [](const OffScreen& self) { return self.framebuffer_width(); })
            .def("framebuffer_height", [](const OffScreen& self) { return self.framebuffer_height(); })
            .def("dpi_scaling", &OffScreen::dpi_scaling)
            .def("resize", &OffScreen::resize, py::arg("width"), py::arg("height"))
            .def("set_background_color", [](OffScreen& self, const vec4& color) { self.set_background_color(color); }, py::arg("color"))
            .def("background_color", [](const OffScreen& self) -> const vec4& { return self.background_color(); },
                 py::return_value_policy::reference_internal)
            .def("render", &OffScreen::render, py::arg("file_name"), py::arg("scaling") = 1.f,
                 py::arg("samples") = 4, py::arg("back_ground") = 0, py::arg("expand") = true)
            .def("add_model", [](OffScreen& self, const std::string& file, bool create, bool fit_scene) {
                auto* added = self.add_model(file, create, fit_scene);
                for (const auto& model : self.models()) if (model.get() == added) return model;
                return std::shared_ptr<Model>();
            }, py::arg("file_name"), py::arg("create_drawables") = true, py::arg("fit_scene") = true)
            .def("add_model", [](OffScreen& self, std::shared_ptr<Model> model, bool create, bool fit_scene) {
                return self.add_model(model, create, fit_scene) ? model : nullptr;
            }, py::arg("model"), py::arg("create_drawables") = true, py::arg("fit_scene") = true)
            .def("delete_model", [](OffScreen& self, Model* model) { return self.delete_model(model); }, py::arg("model"))
            .def("models", [](const OffScreen& self) { return self.models(); },
                 py::return_value_policy::automatic)
            .def("current_model", [](const OffScreen& self) { return self.current_model(); },
                 py::return_value_policy::reference_internal)
            .def("add_drawable", [](OffScreen& self, std::shared_ptr<Drawable> drawable) {
                return self.add_drawable(drawable) ? drawable : nullptr;
            }, py::arg("drawable"), py::return_value_policy::automatic)
            .def("delete_drawable", [](OffScreen& self, Drawable* drawable) { return self.delete_drawable(drawable); },
                 py::arg("drawable"))
            .def("drawables", [](const OffScreen& self) { return self.drawables(); },
                 py::return_value_policy::automatic)
            .def("clear_scene", [](OffScreen& self) { self.clear_scene(); })
            .def("fit_screen", [](OffScreen& self, const Model* model) { self.fit_screen(model); }, py::arg("model") = nullptr)
            .def("world_to_window", [](const OffScreen& self, const vec3& point) { return self.world_to_window(point); }, py::arg("point"))
            .def("window_to_world", [](const OffScreen& self, const vec3& window) { return self.window_to_world(window); },
                 py::arg("window"))
            .def("world_to_pixel", [](const OffScreen& self, const vec3& point) { return self.world_to_pixel(point); }, py::arg("point"))
            .def("pixel_to_world", [](const OffScreen& self, int x, int y, float depth) { return self.pixel_to_world(x, y, depth); },
                 py::arg("x"), py::arg("y"), py::arg("depth"))
            .def("point_under_pixel", [](const OffScreen& self, int x, int y) {
                bool found = false;
                auto point = self.point_under_pixel(x, y, found);
                return py::make_tuple(point, found);
            }, py::arg("x"), py::arg("y"))
            .def("pick", [](const OffScreen& self, int x, int y) { return self.pick(x, y); }, py::arg("x"), py::arg("y"))
            .def("capture", [](const OffScreen& self) { return self.capture(); })
            .def("capture", [](const OffScreen& self, unsigned samples) { return self.capture(samples); }, py::arg("samples"))
            .def("capture", [](const OffScreen& self, unsigned samples, graphics::FrameReadback readback) {
                return self.capture(samples, readback);
            }, py::arg("samples"), py::arg("readback"))
            .def("device", [](const OffScreen& self) -> const graphics::RenderDevice& { return self.device(); },
                 py::return_value_policy::reference_internal)
            .def("set_overlays", [](OffScreen& self, std::vector<graphics::DrawCommand> commands, bool foreground) {
                self.set_overlays(std::move(commands), foreground);
            }, py::arg("commands"), py::arg("foreground") = false)
            .def("clipping_planes", [](const OffScreen& self) { return self.clipping_planes(); })
            .def("set_clipping_planes", [](OffScreen& self, const std::vector<vec4>& planes) {
                self.set_clipping_planes(planes);
            }, py::arg("planes"))
            .def("render_settings", [](const OffScreen& self) -> const RenderSettings& { return self.render_settings(); },
                 py::return_value_policy::reference_internal)
            .def("set_render_settings", [](OffScreen& self, const RenderSettings& settings) {
                self.set_render_settings(settings);
            }, py::arg("settings"))
            .def("point_resource", [](const OffScreen& self, Drawable* drawable) { return self.point_resource(drawable); },
                 py::arg("drawable"))
            .def("select_points", [](const OffScreen& self, const graphics::PointSelectionRequest& request) {
                return self.select_points(request);
            }, py::arg("request"));
}
