#include <easy3d/renderer/render_device.h>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <array>
#include <cstring>

namespace py = pybind11;
using namespace easy3d;

namespace {
template <typename T>
py::array_t<T> read_only_array(const T* data, std::size_t size,
                               const std::vector<py::ssize_t>& shape) {
    py::array_t<T> array(size ? shape : std::vector<py::ssize_t>{0});
    if (size)
        std::memcpy(array.mutable_data(), data, size * sizeof(T));
    array.attr("setflags")(py::arg("write") = false);
    return array;
}

template <typename T>
py::array_t<T> read_only_array(const std::vector<T>& data,
                               const std::vector<py::ssize_t>& shape) {
    return read_only_array(data.data(), data.size(), shape);
}
}

void bind_easy3d_renderer_graphics(py::module_& m) {
    using namespace easy3d::graphics;

    py::enum_<Backend>(m, "Backend")
            .value("opengl", Backend::opengl).value("vulkan", Backend::vulkan);
    py::enum_<Topology>(m, "Topology")
            .value("triangles", Topology::triangles).value("lines", Topology::lines).value("points", Topology::points);
    py::enum_<TextureWrap>(m, "TextureWrap")
            .value("clamp_to_edge", TextureWrap::clamp_to_edge).value("repeat", TextureWrap::repeat);
    py::enum_<TextureFilter>(m, "TextureFilter")
            .value("nearest", TextureFilter::nearest).value("linear", TextureFilter::linear);
    py::enum_<PointStyle>(m, "PointStyle")
            .value("plain", PointStyle::plain).value("sphere", PointStyle::sphere).value("surfel", PointStyle::surfel);
    py::enum_<LineStyle>(m, "LineStyle")
            .value("plain", LineStyle::plain).value("cylinder", LineStyle::cylinder).value("cone", LineStyle::cone);
    py::enum_<TransparencyMethod>(m, "TransparencyMethod")
            .value("sorted", TransparencyMethod::sorted).value("average", TransparencyMethod::average)
            .value("peeling", TransparencyMethod::peeling).value("linked_lists", TransparencyMethod::linked_lists);
    py::enum_<FrameReadback>(m, "FrameReadback")
            .value("color", FrameReadback::color).value("color_depth_ids", FrameReadback::color_depth_ids);

    py::class_<PointData, std::shared_ptr<PointData>>(m, "PointData")
            .def(py::init<std::vector<vec3>, std::vector<std::uint32_t>, std::uint32_t>(),
                 py::arg("positions"), py::arg("source_ids") = std::vector<std::uint32_t>{}, py::arg("source_count") = 0)
            .def("positions", &PointData::positions, py::return_value_policy::reference_internal)
            .def("source_ids", &PointData::source_ids, py::return_value_policy::reference_internal)
            .def("source_count", &PointData::source_count);

    py::class_<Vertex>(m, "Vertex")
            .def(py::init([] { return Vertex{}; }))
            .def_readwrite("position", &Vertex::position)
            .def_readwrite("normal", &Vertex::normal)
            .def_readwrite("color", &Vertex::color)
            .def_readwrite("texcoord", &Vertex::texcoord)
            .def_readwrite("highlight", &Vertex::highlight);

    py::class_<Geometry, std::shared_ptr<Geometry>>(m, "Geometry")
            .def(py::init([](std::vector<Vertex> vertices, std::vector<std::uint32_t> indices,
                             Topology topology, std::vector<std::uint32_t> primitive_ids,
                             std::shared_ptr<const PointData> point_data) {
                return std::make_shared<Geometry>(std::move(vertices), std::move(indices), topology,
                                                  std::move(primitive_ids), std::move(point_data));
            }), py::arg("vertices"), py::arg("indices") = std::vector<std::uint32_t>{},
                py::arg("topology") = Topology::triangles,
                py::arg("primitive_ids") = std::vector<std::uint32_t>{}, py::arg("point_data") = nullptr)
            .def("vertices", &Geometry::vertices, py::return_value_policy::reference_internal)
            .def("indices", &Geometry::indices, py::return_value_policy::reference_internal)
            .def("primitive_ids", &Geometry::primitive_ids, py::return_value_policy::reference_internal)
            .def("topology", &Geometry::topology)
            .def("point_data", &Geometry::point_data);

    py::class_<Sampler>(m, "Sampler")
            .def(py::init([] { return Sampler{}; }))
            .def_readwrite("wrap", &Sampler::wrap)
            .def_readwrite("filter", &Sampler::filter);

    py::class_<Image, std::shared_ptr<Image>>(m, "Image")
            .def(py::init([](std::uint32_t width, std::uint32_t height,
                             std::vector<unsigned char> rgba, Sampler sampler) {
                return std::make_shared<Image>(width, height, std::move(rgba), sampler);
            }), py::arg("width"), py::arg("height"), py::arg("rgba"), py::arg("sampler") = Sampler{})
            .def("width", &Image::width).def("height", &Image::height)
            .def("rgba", &Image::rgba, py::return_value_policy::reference_internal)
            .def("sampler", &Image::sampler, py::return_value_policy::reference_internal);

    py::class_<DrawCommand>(m, "DrawCommand")
            .def(py::init([] { return DrawCommand{}; }))
            .def_readwrite("geometry", &DrawCommand::geometry)
            .def_readwrite("texture", &DrawCommand::texture)
            .def_readwrite("model_view_projection", &DrawCommand::model_view_projection)
            .def_readwrite("normal_matrix", &DrawCommand::normal_matrix)
            .def_readwrite("color", &DrawCommand::color)
            .def_readwrite("object_id", &DrawCommand::object_id)
            .def_property("viewport",
                          [](const DrawCommand &c) {
                              return py::make_tuple(c.viewport[0], c.viewport[1], c.viewport[2], c.viewport[3]);
                          },
                          [](DrawCommand &c, const std::array<int, 4> &v) {
                              c.viewport = ivec4(v[0], v[1], v[2], v[3]);
                          })
            .def_readwrite("lighting", &DrawCommand::lighting)
            .def_readwrite("material_lighting", &DrawCommand::material_lighting)
            .def_readwrite("lighting_two_sides", &DrawCommand::lighting_two_sides)
            .def_readwrite("distinct_back_color", &DrawCommand::distinct_back_color)
            .def_readwrite("model", &DrawCommand::model)
            .def_readwrite("eye", &DrawCommand::eye)
            .def_readwrite("light", &DrawCommand::light)
            .def_readwrite("ambient", &DrawCommand::ambient)
            .def_readwrite("specular", &DrawCommand::specular)
            .def_readwrite("back_color", &DrawCommand::back_color)
            .def_readwrite("shininess", &DrawCommand::shininess)
            .def_readwrite("overlay", &DrawCommand::overlay)
            .def_readwrite("overlay_depth_test", &DrawCommand::overlay_depth_test)
            .def_readwrite("overlay_independent_depth", &DrawCommand::overlay_independent_depth)
            .def_readwrite("scene_depth_texture", &DrawCommand::scene_depth_texture)
            .def_readwrite("transparent", &DrawCommand::transparent)
            .def_readwrite("eye_dome_lighting", &DrawCommand::eye_dome_lighting)
            .def_readwrite("ambient_occlusion", &DrawCommand::ambient_occlusion)
            .def_readwrite("shadow_caster", &DrawCommand::shadow_caster)
            .def_readwrite("shadow_background", &DrawCommand::shadow_background)
            .def_readwrite("shadow", &DrawCommand::shadow)
            .def_readwrite("shadow_matrix", &DrawCommand::shadow_matrix)
            .def_readwrite("shadow_map_size", &DrawCommand::shadow_map_size)
            .def_readwrite("clipping_planes", &DrawCommand::clipping_planes)
            .def_readwrite("object_clipping_planes", &DrawCommand::object_clipping_planes)
            .def_readwrite("discard_clipped_primitives", &DrawCommand::discard_clipped_primitives)
            .def_readwrite("point_style", &DrawCommand::point_style)
            .def_readwrite("point_size", &DrawCommand::point_size)
            .def_readwrite("sphere_radius", &DrawCommand::sphere_radius)
            .def_readwrite("sphere_light", &DrawCommand::sphere_light)
            .def_readwrite("model_view", &DrawCommand::model_view)
            .def_readwrite("projection", &DrawCommand::projection)
            .def_readwrite("line_style", &DrawCommand::line_style)
            .def_readwrite("line_radius", &DrawCommand::line_radius)
            .def_readwrite("line_width", &DrawCommand::line_width)
            .def_readwrite("line_screen_space_width", &DrawCommand::line_screen_space_width)
            .def_readwrite("depth_bias", &DrawCommand::depth_bias)
            .def("set_depth_range", &DrawCommand::set_depth_range, py::arg("range"))
            .def("depth_range", &DrawCommand::depth_range);

    py::class_<FrameImage::Id>(m, "FrameImageId")
            .def(py::init([] { return FrameImage::Id{}; }))
            .def_readwrite("object", &FrameImage::Id::object)
            .def_readwrite("primitive", &FrameImage::Id::primitive);

    py::class_<FrameImage>(m, "FrameImage")
            .def(py::init([] { return FrameImage{}; }))
            .def_readonly("width", &FrameImage::width)
            .def_readonly("height", &FrameImage::height)
            .def_property_readonly("rgba", [](const FrameImage& self) {
                return read_only_array(self.rgba, {self.height, self.width, 4});
            })
            .def_property_readonly("depth", [](const FrameImage& self) {
                return read_only_array(self.depth, {self.height, self.width});
            })
            .def_property_readonly("ids", [](const FrameImage& self) {
                std::vector<std::uint32_t> ids;
                ids.reserve(self.ids.size() * 2);
                for (const auto& id : self.ids) {
                    ids.push_back(id.object);
                    ids.push_back(id.primitive);
                }
                return read_only_array(ids, {self.height, self.width, 2});
            });

    py::class_<ScenePixel>(m, "ScenePixel")
            .def(py::init([] { return ScenePixel{}; }))
            .def_readwrite("id", &ScenePixel::id)
            .def_readwrite("depth", &ScenePixel::depth);
    py::class_<RenderOptions>(m, "RenderOptions")
            .def(py::init([] { return RenderOptions{}; }))
            .def_readwrite("background", &RenderOptions::background)
            .def_readwrite("samples", &RenderOptions::samples)
            .def_readwrite("transparency", &RenderOptions::transparency)
            .def_readwrite("peel_layers", &RenderOptions::peel_layers)
            .def_readwrite("readback", &RenderOptions::readback);
    py::class_<easy3d::graphics::DeviceCapabilities>(m, "DeviceCapabilities")
            .def(py::init([] { return easy3d::graphics::DeviceCapabilities{}; }))
            .def_readwrite("shadow", &easy3d::graphics::DeviceCapabilities::shadow)
            .def_readwrite("ambient_occlusion", &easy3d::graphics::DeviceCapabilities::ambient_occlusion)
            .def_readwrite("eye_dome_lighting", &easy3d::graphics::DeviceCapabilities::eye_dome_lighting)
            .def_readwrite("transparency_methods", &easy3d::graphics::DeviceCapabilities::transparency_methods)
            .def_readwrite("native_large_points", &easy3d::graphics::DeviceCapabilities::native_large_points);
    py::class_<PointSelectionRequest>(m, "PointSelectionRequest")
            .def(py::init([] { return PointSelectionRequest{}; }))
            .def_readwrite("points", &PointSelectionRequest::points)
            .def_readwrite("polygon", &PointSelectionRequest::polygon)
            .def_readwrite("words", &PointSelectionRequest::words)
            .def_readwrite("model_view_projection", &PointSelectionRequest::model_view_projection)
            .def_readwrite("width", &PointSelectionRequest::width)
            .def_readwrite("height", &PointSelectionRequest::height)
            .def_readwrite("deselect", &PointSelectionRequest::deselect)
            .def_readwrite("local_clipping_planes", &PointSelectionRequest::local_clipping_planes);

    // Host DeviceOptions already uses the unqualified Python name.
    py::class_<easy3d::graphics::DeviceOptions>(m, "GraphicsDeviceOptions")
            .def(py::init<>())
            .def_readwrite("validation", &easy3d::graphics::DeviceOptions::validation)
            .def_readwrite("sync_validation", &easy3d::graphics::DeviceOptions::sync_validation)
            .def_readwrite("profiling", &easy3d::graphics::DeviceOptions::profiling)
            .def_readwrite("device_name", &easy3d::graphics::DeviceOptions::device_name)
            .def_readwrite("use_native_large_points", &easy3d::graphics::DeviceOptions::use_native_large_points);

    py::class_<RenderDevice, std::unique_ptr<RenderDevice>>(m, "RenderDevice")
            .def("backend", &RenderDevice::backend)
            .def("name", &RenderDevice::name)
            .def("capabilities", &RenderDevice::capabilities)
            .def("driver_version", &RenderDevice::driver_version)
            .def("supported_sample_counts", py::overload_cast<PointStyle>(&RenderDevice::supported_sample_counts, py::const_),
                 py::arg("style") = PointStyle::plain)
            .def("supported_sample_counts", py::overload_cast<LineStyle>(&RenderDevice::supported_sample_counts, py::const_),
                 py::arg("style"))
            .def("render", &RenderDevice::render, py::arg("width"), py::arg("height"), py::arg("commands"),
                 py::arg("options") = RenderOptions{})
            .def("sample_pixel", &RenderDevice::sample_pixel, py::arg("width"), py::arg("height"),
                 py::arg("commands"), py::arg("x"), py::arg("y"))
            .def("sample_ids", &RenderDevice::sample_ids, py::arg("width"), py::arg("height"),
                 py::arg("commands"), py::arg("x"), py::arg("y"), py::arg("region_width"), py::arg("region_height"))
            .def("validation_errors", &RenderDevice::validation_errors)
            .def("select_points", &RenderDevice::select_points, py::arg("request"))
            .def("point_upload_count", &RenderDevice::point_upload_count)
            .def("oit_dropped_fragments", &RenderDevice::oit_dropped_fragments);

    m.def("create_graphics_device", &create_device, py::arg("options") = easy3d::graphics::DeviceOptions{});
    m.def("normalize_clipping_planes", &normalize_clipping_planes, py::arg("planes"));
    m.def("screen_space_projection", &screen_space_projection, py::arg("width"), py::arg("height"));
}
