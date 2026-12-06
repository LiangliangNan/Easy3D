// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/types.h>
#include <easy3d/core/box.h>
#include <easy3d/core/rect.h>
#include <easy3d/core/segment.h>
#include <easy3d/core/line.h>
#include <easy3d/core/plane.h>
#include <cmath>

using namespace easy3d;

int main() { return test::run("bounding boxes, rectangles and line/plane primitives",[] {
    // --- a box is only valid when every axis has a non-empty extent
    Box3 empty;
    test::require(!empty.is_valid(),"a default-constructed box must be invalid");
    test::require(!empty.center().x && !empty.diagonal_length(),"an invalid box has no center or diagonal");
    empty.grow(vec3(0,0,0));
    empty.grow(vec3(1,2,3));
    test::require(empty.is_valid(),"a box grown from points must be valid");
    test::require(empty.min_point().x==0 && empty.min_point().y==0 && empty.min_point().z==0,"box min corner differs");
    test::require(empty.max_point().x==1 && empty.max_point().y==2 && empty.max_point().z==3,"box max corner differs");
    test::require(empty.range(1)==2 && empty.max_range_axis()==2 && empty.min_range_axis()==0,"box extents differ");
    test::require(empty.center().y==1,"box center differs");

    // the intersection of boxes that overlap in two axes and are disjoint in the third is empty
    Box3 first(vec3(0,0,0), vec3(1,1,1));
    Box3 disjoint(vec3(0.5f,2,0.5f), vec3(1.5f,3,1.5f));
    test::require(!geom::box_intersection(first,disjoint).is_valid(),"the intersection of disjoint boxes must be invalid");
    Box3 overlapping(vec3(0.5f,0.5f,0.5f), vec3(1.5f,1.5f,1.5f));
    Box3 inter = geom::box_intersection(first,overlapping);
    test::require(inter.is_valid() && inter.min_point().x==0.5f && inter.max_point().x==1,"the intersection of overlapping boxes differs");
    Box3 uni = geom::box_union(first,overlapping);
    test::require(uni.min_point().x==0 && uni.max_point().x==1.5f,"the union of two boxes differs");
    test::require(first.contains(vec3(0.5f,0.5f,0.5f)),"the box must contain an interior point");
    test::require(!first.contains(vec3(2,0.5f,0.5f)),"the box must not contain an exterior point");
    test::require(first.intersects(overlapping) && !first.intersects(disjoint),"box intersection predicates differ");

    // --- rectangle: unordered corners are normalized, y grows downwards
    GenericRect<float> rect(vec2(3,0), vec2(1,2));
    test::require(rect.x_min()==1 && rect.x_max()==3 && rect.y_min()==0 && rect.y_max()==2,"rectangle corners differ");
    test::require(rect.width()==2 && rect.height()==2,"rectangle size differs");
    test::require(rect.center().x==2 && rect.center().y==1,"rectangle center differs");
    test::require(rect.top_left().x==1 && rect.top_left().y==0,"rectangle top-left corner differs");
    test::require(rect.bottom_right().x==3 && rect.bottom_right().y==2,"rectangle bottom-right corner differs");
    GenericRect<float> rect2(0.f, 10.f, 5.f, 20.f);   // xmin, xmax, ymin, ymax
    test::require(rect2.width()==10 && rect2.height()==15,"rectangle constructed from coordinates differs");

    // --- segment: projection, inside test and clamped distance
    GenericSegment<3,float> seg(vec3(0,0,0), vec3(2,0,0));
    test::require(seg.projected_inside(vec3(1,1,0)),"the projection of an interior point must be inside");
    test::require(!seg.projected_inside(vec3(3,0,0)),"the projection of an exterior point must be outside");
    vec3 proj = seg.projection(vec3(1,1,0));
    test::require(proj.x==1 && proj.y==0 && proj.z==0,"segment projection differs");
    test::require(std::abs(seg.squared_distance(vec3(1,1,0))-1.f)<1e-6f,"distance to the supporting line differs");
    test::require(std::abs(seg.squared_distance(vec3(-1,0,0))-1.f)<1e-6f,"distance to the source end differs");
    test::require(std::abs(seg.squared_distance(vec3(3,0,0))-1.f)<1e-6f,"distance to the target end differs");

    // --- line: normalized direction, distance, and perpendicular feet of skew lines
    auto line = GenericLine<3,float>::from_two_points(vec3(0,0,0), vec3(0,2,0));
    test::require(std::abs(line.direction().length()-1.f)<1e-6f,"a line direction must be normalized");
    test::require(std::abs(line.squared_distance(vec3(1,0,0))-1.f)<1e-6f,"distance to a line differs");
    auto axis_x = GenericLine<3,float>::from_two_points(vec3(0,0,0), vec3(1,0,0));
    auto axis_y = GenericLine<3,float>::from_point_and_direction(vec3(0,1,1), vec3(0,1,0));
    vec3 foot_a, foot_b;
    test::require(axis_x.feet(axis_y,foot_a,foot_b),"skew lines must have perpendicular feet");
    test::require(std::abs(foot_a.x)<1e-6f && std::abs(foot_a.y)<1e-6f && std::abs(foot_a.z)<1e-6f,"first perpendicular foot differs");
    test::require(std::abs(foot_b.x)<1e-6f && std::abs(foot_b.y)<1e-6f && std::abs(foot_b.z-1.f)<1e-6f,"second perpendicular foot differs");
    auto parallel = GenericLine<3,float>::from_point_and_direction(vec3(0,0,1), vec3(1,0,0));
    test::require(!axis_x.feet(parallel,foot_a,foot_b),"parallel lines must not report perpendicular feet");

    // --- plane: the default constructor yields the deterministic (invalid) zero plane
    GenericPlane<float> zero_plane;
    test::require(zero_plane.a()==0 && zero_plane.b()==0 && zero_plane.c()==0 && zero_plane.d()==0,
                  "a default-constructed plane must be zero-initialized");
    GenericPlane<float> xy_plane(vec3(0,0,0), vec3(0,0,1));
    test::require(std::abs(xy_plane.squared_distance(vec3(0,0,5))-25.f)<1e-4f,"distance to a plane differs");
    test::require(std::abs(xy_plane.projection(vec3(1,2,5)).z)<1e-4f,"plane projection differs");
}); }
