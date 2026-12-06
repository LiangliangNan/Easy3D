- remesh self-intersection on house.obj fails.
  How to reproduce it in Mapple with Vulkan:
   step 1: load resources/data/house.obj
   step 2: Menu Surface Mesh -> Repair -> Detect Self-Intersectons
   step 3: change rendering to uniform color, then it give error "E 06/12/2026 10:33:52.627 viewer.cpp:1266] Viewer failed: drawable attribute count does not match vertices"


- The keyframe interpolation implementation here is quite smooth: https://github.com/kleinicke/ply-visualizer.
  Check how its keyframe interpolation is implemented. How it differs from easy3d::KeyframeInterpolator?
- Use a coding agent to *proofread* the code, documentation, and comments. Perform this before every major release.
