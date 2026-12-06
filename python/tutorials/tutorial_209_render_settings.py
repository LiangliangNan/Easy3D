"""
209: Portable render settings
=============================

Configure shadow, ambient occlusion, eye-dome lighting, transparency, and
clipping through RenderSettings. These settings work with Viewer, GridViewer,
and OffScreen on either backend; no backend-selection macro is needed.
"""

from pathlib import Path
import sys
import tempfile

sys.path.append("../../cmake-build-release/lib/python")  # Adjust to your build path.

import easy3d

easy3d.initialize(False)

canvas = easy3d.OffScreen(640, 480)
canvas.add_model(easy3d.resource_directory() + "/data/bunny.ply")
canvas.fit_screen()

settings = easy3d.RenderSettings()
settings.shadow.enabled = True
settings.shadow.softness = 0.5
settings.ambient_occlusion.enabled = True
settings.eye_dome_lighting.enabled = True
settings.eye_dome_lighting.strength = 1.0
settings.eye_dome_lighting.radius = 2.5
settings.transparency.enabled = True
settings.transparency.method = easy3d.TransparencyMethod.sorted
settings.clipping_planes = [easy3d.vec4(0, 0, 1, 0)]  # Keep z >= 0.
canvas.set_render_settings(settings)

faces = canvas.models()[0].renderer().get_triangles_drawable("faces")
faces.set_opacity(0.6)  # Used by sorted transparency for triangle drawables.

output_directory = Path(tempfile.mkdtemp(prefix="easy3d_render_settings_"))
output = output_directory / "render_settings.png"
if not canvas.render(str(output)):
    raise RuntimeError("Offscreen rendering failed")
print("Saved", output)

# Capture excludes presentation effects such as shadow, AO, EDL, and
# settings-driven transparency; live frames and file snapshots include them.
frame = canvas.capture()
print("RGBA:", frame.rgba.shape, frame.rgba.dtype)
print("Depth:", frame.depth.shape, frame.depth.dtype)
print("IDs:", frame.ids.shape, frame.ids.dtype)
