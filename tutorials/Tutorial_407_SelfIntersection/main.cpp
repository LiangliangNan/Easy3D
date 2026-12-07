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

#include "viewer.h"
#include <easy3d/util/initializer.h>

/**
 * \page tutorial_407 Tutorial 407: Self Intersection
 *
 * Detecting the self-intersections of a single mesh, with the intersecting faces highlighted.
 *
 * <b>Overview</b>
 *
 * This tutorial builds a tube that follows a figure-eight curve. Both branches of the curve pass
 * through the origin, so the tube necessarily intersects itself there. The animation lifts one
 * branch away from the other and brings it back, which untangles the surface and then entangles it
 * again. The faces involved are detected and painted red, so the intersections can be watched as
 * they disappear and reappear, while the rest of the surface stays in its base color. Pressing
 * 'space' pauses the animation so that a particular state can be inspected.
 *
 * <b>The technique</b>
 *
 * A self-intersection is the collision of a mesh with itself, so the collision machinery of
 * Tutorial_406_CollisionDetection applies: both meshes are simply the same mesh seen with an
 * identity transformation. Collider::detect_self_intersection() does exactly that and then filters
 * the result, because a mesh collides with itself everywhere: every face is reported against
 * itself, and every pair of faces sharing an edge touches along that edge by construction. Both
 * kinds are noise here, so they are removed. Each remaining pair is reported once, with the face
 * of the smaller index first, so the caller can paint or process both faces without worrying
 * about duplicated or mirrored pairs. Note that the filtering also hides a fold between two faces
 * that share a vertex; such a fold is a local defect that is better handled by the topology-based
 * tools (e.g., Surfacer::detect_self_intersections(), which uses CGAL).
 *
 * Because the function has no state, it rebuilds the AABB tree on every call. That is fine for the
 * few thousand triangles animated here, and convenient when the mesh changes: the positions of the
 * tube are recomputed in place and the surface is re-tested on every tick. For a static mesh of
 * many millions of triangles, call it once rather than per frame.
 *
 * <b>Easy3D API</b>
 *
 * - Collider::detect_self_intersection(): returns the self-intersecting face pairs of a triangle
 *   mesh.
 * - SurfaceMesh: points() exposes the vertex positions, so a deforming mesh is updated in place
 *   and update_vertex_normals() keeps the shading correct.
 * - SurfaceMesh face properties + State::COLOR_PROPERTY: per-face colors drive the visualization;
 *   Viewer::animation_func_ / set_animation() run the demo animation.
 *
 * <b>Running it</b>
 *
 * On start, the two branches of the tube cross and the intersecting faces are red. The animation
 * then separates the branches, the red faces disappear, and the branches are brought back together.
 * Press 'space' (or F2) to pause/resume. Use the mouse to rotate and zoom.
 *
 * \include{lineno} Tutorial_407_SelfIntersection/main.cpp
 * The header file of the viewer class:
 * \include{lineno} Tutorial_407_SelfIntersection/viewer.h
 * The source file of the viewer class:
 * \include{lineno} Tutorial_407_SelfIntersection/viewer.cpp
 *
 * \see Collider, SurfaceMesh, Tutorial_406_CollisionDetection
 */

using namespace easy3d;

int main(int argc, char **argv) {
    // initialize Easy3D.
    initialize();

    TutorialSelfIntersection viewer(EXAMPLE_TITLE);

    // run the viewer
    return viewer.run();
}
