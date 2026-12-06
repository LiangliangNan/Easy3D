// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/renderer/constraint.h>
#include <easy3d/renderer/frustum.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>
using namespace easy3d;

namespace {
    bool close_to(float a, float b) { return std::abs(a - b) <= 1e-5f * std::max(1.0f, std::abs(b)); }
}

// The frustum and the axis/plane constraint are pure CPU geometry: no device or context is needed.
int main() {
    int failures = 0;

    failures += test::run("frustum extents and axes", [] {
        Frustum ortho(Frustum::ORTHO);
        ortho.orient(vec3(0.0f, 0.0f, 5.0f), vec3(0.0f), vec3(0.0f, 1.0f, 0.0f));
        ortho.set_frustum(4.0f, 2.0f, 0.5f, 10.0f);
        test::require(close_to(ortho.near_width(), 2.0f), "the near width is not half the requested width");
        test::require(close_to(ortho.near_height(), 1.0f), "the near height is not half the requested height");
        test::require(close_to(ortho.far_width(), 2.0f), "the far width is not half the requested width");
        test::require(close_to(ortho.far_height(), 1.0f), "the far height is not half the requested height");

        const std::vector<vec3> corners = ortho.vertices();
        test::require(corners.size() == 8, "a frustum does not have eight corners");
        float span_x = 0.0f, span_y = 0.0f;
        for (const auto &c : corners) {
            span_x = std::max(span_x, std::abs(c.x));
            span_y = std::max(span_y, std::abs(c.y));
        }
        test::require(close_to(span_x, 2.0f) && close_to(span_y, 1.0f),
                      "the frustum corners do not span the requested extents");

        // each accessor must report the axis it is named after
        const vec3 up = ortho.up_vector();
        const vec3 right = ortho.right_vector();
        test::require(close_to(up.y, 1.0f) && close_to(up.x, 0.0f), "up_vector() did not return the up axis");
        test::require(close_to(right.x, 1.0f) && close_to(right.y, 0.0f), "right_vector() did not return the right axis");

        // a square frustum has a square near plane, whatever the aspect helper says
        Frustum perspective(Frustum::PERSPECTIVE);
        perspective.orient(vec3(0.0f, 0.0f, 5.0f), vec3(0.0f), vec3(0.0f, 1.0f, 0.0f));
        perspective.set_frustum(4.0f, 4.0f, 1.0f, 10.0f);
        test::require(close_to(perspective.near_width(), perspective.near_height()),
                      "a square frustum does not have a square near plane");

        // a degenerate height must not turn the extents into inf/NaN
        ortho.set_frustum(4.0f, 0.0f, 0.5f, 10.0f);
        test::require(std::isfinite(ortho.near_width()) && std::isfinite(ortho.near_height()),
                      "a zero frustum height produced non-finite extents");
    });

    failures += test::run("axis plane constraint rejects a PLANE rotation", [] {
        LocalConstraint constraint;
        constraint.set_rotation_constraint_type(AxisPlaneConstraint::AXIS);
        constraint.set_rotation_constraint_direction(vec3(0.0f, 0.0f, 1.0f));
        test::require(constraint.rotation_constraint_type() == AxisPlaneConstraint::AXIS,
                      "a valid rotation constraint was rejected");
        // PLANE is meaningless for rotations: the request must be ignored, not stored
        constraint.set_rotation_constraint_type(AxisPlaneConstraint::PLANE);
        test::require(constraint.rotation_constraint_type() == AxisPlaneConstraint::AXIS,
                      "the PLANE type was accepted as a rotation constraint");
    });

    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
