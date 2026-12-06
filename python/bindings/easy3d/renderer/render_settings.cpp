#include <easy3d/renderer/render_settings.h>

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;
using namespace easy3d;

void bind_easy3d_renderer_render_settings(py::module_& m) {
    py::class_<ShadowSettings>(m, "ShadowSettings")
            .def(py::init([] { return ShadowSettings{}; }))
            .def_readwrite("enabled", &ShadowSettings::enabled)
            .def_readwrite("map_size", &ShadowSettings::map_size)
            .def_readwrite("light_distance", &ShadowSettings::light_distance)
            .def_readwrite("darkness", &ShadowSettings::darkness)
            .def_readwrite("softness", &ShadowSettings::softness)
            .def_readwrite("virtual_background", &ShadowSettings::virtual_background)
            .def_readwrite("virtual_background_color", &ShadowSettings::virtual_background_color);
    py::class_<AmbientOcclusionSettings>(m, "AmbientOcclusionSettings")
            .def(py::init([] { return AmbientOcclusionSettings{}; }))
            .def_readwrite("enabled", &AmbientOcclusionSettings::enabled)
            .def_readwrite("radius_ratio", &AmbientOcclusionSettings::radius_ratio)
            .def_readwrite("bias", &AmbientOcclusionSettings::bias)
            .def_readwrite("intensity", &AmbientOcclusionSettings::intensity);
    py::class_<EyeDomeLightingSettings>(m, "EyeDomeLightingSettings")
            .def(py::init([] { return EyeDomeLightingSettings{}; }))
            .def_readwrite("enabled", &EyeDomeLightingSettings::enabled)
            .def_readwrite("strength", &EyeDomeLightingSettings::strength)
            .def_readwrite("radius", &EyeDomeLightingSettings::radius);
    py::class_<TransparencySettings>(m, "TransparencySettings")
            .def(py::init([] { return TransparencySettings{}; }))
            .def_readwrite("enabled", &TransparencySettings::enabled)
            .def_readwrite("method", &TransparencySettings::method)
            .def_readwrite("layers", &TransparencySettings::layers);
    py::class_<RenderSettings>(m, "RenderSettings")
            .def(py::init([] { return RenderSettings{}; }))
            .def_readwrite("shadow", &RenderSettings::shadow)
            .def_readwrite("ambient_occlusion", &RenderSettings::ambient_occlusion)
            .def_readwrite("eye_dome_lighting", &RenderSettings::eye_dome_lighting)
            .def_readwrite("transparency", &RenderSettings::transparency)
            .def_readwrite("clipping_planes", &RenderSettings::clipping_planes);
    m.def("validate_render_settings", py::overload_cast<const RenderSettings&>(&validate_render_settings),
          py::arg("settings"));
    m.def("validate_render_settings", py::overload_cast<const RenderSettings&, const graphics::DeviceCapabilities&>(&validate_render_settings),
          py::arg("settings"), py::arg("capabilities"));
}
