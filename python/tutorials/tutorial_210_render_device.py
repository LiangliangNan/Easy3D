"""
210: Low-level rendering
========================

Build immutable CPU geometry and submit a DrawCommand through RenderDevice.
Create an OffScreen host first so OpenGL builds have a current context; Vulkan
builds use their own device. The command model is identical on both backends.
"""

import sys

sys.path.append("../../cmake-build-release/lib/python")  # Adjust to your build path.

import easy3d

easy3d.initialize(False)

# Supplies the current OpenGL context when the library was built with OpenGL.
canvas = easy3d.OffScreen(512, 512)

vertices = []
for position in ((-0.8, -0.8, 0), (0.8, -0.8, 0), (0, 0.8, 0)):
    vertex = easy3d.Vertex()
    vertex.position = easy3d.vec3(*position)
    vertices.append(vertex)
geometry = easy3d.Geometry(vertices, [], easy3d.Topology.triangles, [7])

command = easy3d.DrawCommand()
command.geometry = geometry
command.color = easy3d.vec4(0.2, 0.7, 1.0, 1.0)
command.object_id = 7
command.lighting = False

options = easy3d.RenderOptions()
options.background = easy3d.vec4(0, 0, 0, 1)
options.samples = 1

device = easy3d.create_graphics_device(easy3d.GraphicsDeviceOptions())
print("Backend:", device.backend())
frame = device.render(512, 512, [command], options)
print("RGBA:", frame.rgba.shape, "Depth:", frame.depth.shape, "IDs:", frame.ids.shape)

# FrameImage arrays are read-only, host-independent NumPy copies.
assert frame.rgba[256, 256, 0] > 0
object_id, primitive_id = frame.ids[256, 256]
print("IDs under triangle center:", object_id, primitive_id)
ids = device.sample_ids(512, 512, [command], 256, 256, 1, 1)
print("Queried ID:", ids[0].object, ids[0].primitive)

options.readback = easy3d.FrameReadback.color
color_only = device.render(512, 512, [command], options)
assert color_only.depth.size == 0 and color_only.ids.size == 0
print("Color-only readback has no depth or IDs")
