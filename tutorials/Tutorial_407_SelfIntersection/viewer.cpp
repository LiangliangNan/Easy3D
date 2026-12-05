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
#include <cmath>

#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/state.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/algo/collider.h>

using namespace easy3d;

// \cond

namespace {

    // A tube swept along a figure-eight curve. Both branches of the curve pass through the origin,
    // so the tube intersects itself there. The "lift" raises one branch and lowers the other; once
    // the branches are far enough apart, the surface no longer intersects itself. The curve lies in
    // the yz-plane, which is the plane the default camera looks at, and the lift is along x, i.e.
    // towards and away from the viewer.
    const int kNu = 120;       // segments along the curve
    const int kNr = 12;        // segments around the tube
    const float kTwoPi = 6.28318530717958647692f;
    const float kRadius = .12f;   // radius of the tube
    const float kMaxLift = .2f;   // the branches stop touching at about .14, so they stay close
    const float kGrowth = .004f;  // per tick (0.04 per second): a slow, easy-to-follow motion

    vec3 curve_point(float t, float lift) {
        return vec3(lift * std::cos(t), std::sin(t), std::sin(t) * std::cos(t));
    }

    vec3 curve_tangent(float t, float lift) {
        const float e = .001f;
        return normalize(curve_point(t + e, lift) - curve_point(t - e, lift));
    }

    // Position of the ring vertex (i, j) of the tube. The tube is swept with a frame that keeps a
    // fixed reference direction, so it does not twist arbitrarily along the curve. The reference is
    // the normal of the curve's plane: it is never parallel to a tangent, so the frame is always
    // well defined.
    vec3 tube_point(int i, int j, float lift) {
        const float t = kTwoPi * i / kNu;
        const vec3 tangent = curve_tangent(t, lift);
        const vec3 reference(1, 0, 0);  // normal of the yz-plane the curve lies in
        vec3 normal = reference - tangent * dot(reference, tangent);
        normal = normalize(normal);
        const vec3 binormal = cross(tangent, normal);
        const float phi = kTwoPi * j / kNr;
        return curve_point(t, lift) + kRadius * (std::cos(phi) * normal + std::sin(phi) * binormal);
    }

    void update_geometry(SurfaceMesh *mesh, float lift) {
        auto &points = mesh->points();
        for (int i = 0; i < kNu; ++i)
            for (int j = 0; j < kNr; ++j)
                points[i * kNr + j] = tube_point(i, j, lift);
    }

    void build_tube(SurfaceMesh *mesh, float lift) {
        for (int i = 0; i < kNu; ++i)
            for (int j = 0; j < kNr; ++j)
                mesh->add_vertex(tube_point(i, j, lift));
        for (int i = 0; i < kNu; ++i)
            for (int j = 0; j < kNr; ++j) {
                const int i1 = (i + 1) % kNu;
                const int j1 = (j + 1) % kNr;
                const auto v00 = SurfaceMesh::Vertex(i * kNr + j);
                const auto v10 = SurfaceMesh::Vertex(i1 * kNr + j);
                const auto v11 = SurfaceMesh::Vertex(i1 * kNr + j1);
                const auto v01 = SurfaceMesh::Vertex(i * kNr + j1);
                // (i, j) grows along the tangent and then along the binormal, so this winding is
                // the one that makes the faces point away from the tube's axis.
                mesh->add_triangle(v00, v11, v10);
                mesh->add_triangle(v00, v01, v11);
            }
    }

} // namespace


TutorialSelfIntersection::TutorialSelfIntersection(const std::string &title)
    : Viewer(title), lift_(0), growth_(kGrowth) {
    manual_ =
        "--------------- Self-Intersection Viewer usage ---------------\n"
        "The tube follows a figure-eight curve. Both of its branches\n"
        "pass through the same point, so the tube intersects itself\n"
        "there (those faces are painted red). The animation lifts one\n"
        "branch away from the other: the red faces vanish as the\n"
        "surface gets untangled, and return when it is brought back.\n"
        "    - 'space' (or F2): pause/resume the animation\n"
        "    - mouse: rotate and zoom\n"
        "--------------------------------------------------------------\n";
    hint_ =
        "Press 'space' to pause/resume animation\n"
        "Red faces are the ones intersecting each other";

    mesh_ = std::make_shared<SurfaceMesh>();
    mesh_->set_name("Self-intersecting tube");
    build_tube(mesh_.get(), lift_);
    mesh_->update_vertex_normals();
    add_model(mesh_);

    // All faces start in the base color; intersecting faces are painted red (see detect()).
    mesh_->add_face_property<vec3>("face_color", vec3(.8f, 1, .8f));
    mesh_->renderer()->get_triangles_drawable("faces")->set_coloring(
        State::COLOR_PROPERTY, State::FACE, "face_color");

    detect();  // the two branches of the tube cross at the start

    animation_func_ = [this](Viewer *) {
        advance();
        return true;
    };
    next_tick_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    set_animation(true);
}


TutorialSelfIntersection::~TutorialSelfIntersection() {
    set_animation(false);
    animation_func_ = {};
}


void TutorialSelfIntersection::advance() {
    if (!mesh_)
        return;

    const auto now = std::chrono::steady_clock::now();
    if (now < next_tick_)
        return;
    next_tick_ = now + std::chrono::milliseconds(100); // no catch-up burst after a pause/minimize

    // Separate the crossing branches, then bring them back together: the self-intersections
    // disappear and reappear.
    lift_ += growth_;
    if (lift_ > kMaxLift) {
        lift_ = kMaxLift;
        growth_ = -growth_;
    }
    else if (lift_ < 0) {
        lift_ = 0;
        growth_ = -growth_;
    }

    update_geometry(mesh_.get(), lift_);
    mesh_->update_vertex_normals();  // the surface deforms, so its normals (and shading) change
    detect();
}


void TutorialSelfIntersection::detect() {
    if (!mesh_)
        return;

    // The detection is a static function: it builds an AABB tree for the mesh on every call, which
    // is affordable for the few thousand triangles animated here.
    const auto pairs = Collider::detect_self_intersection(mesh_.get());

    auto colors = mesh_->get_face_property<vec3>("face_color");
    colors.vector().assign(mesh_->n_faces(), vec3(.8f, 1, .8f));
    for (const auto &pair : pairs) {
        colors[pair.first] = vec3(1, 0, 0);
        colors[pair.second] = vec3(1, 0, 0);
    }
    mesh_->renderer()->update();
    update();
}


bool TutorialSelfIntersection::key_press_event(int key, int modifiers) {
    if ((key == KEY_SPACE || key == KEY_F2) && modifiers == 0) {
        set_animation(!is_animating());
        if (is_animating())
            next_tick_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
        return true;
    }
    return Viewer::key_press_event(key, modifiers);
}

// \endcond
