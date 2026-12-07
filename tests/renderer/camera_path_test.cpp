// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <easy3d/core/point_cloud.h>
#include <easy3d/core/surface_mesh.h>
#include <easy3d/renderer/camera.h>
#include "../../applications/Mapple/camera_path/camera_path.h"
#include <easy3d/renderer/keyframe_interpolator.h>
#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/renderer.h>

#include "../test.h"

using namespace easy3d;
using mapple::CameraPath;
using easy3d::test::require;

namespace {

bool close_to(float a, float b, float tolerance = 1e-3f) { return std::abs(a - b) <= tolerance; }

bool close_to(const vec3 &a, const vec3 &b, float tolerance = 1e-3f) {
    return distance(a, b) <= tolerance;
}

// A box of vertices is enough: the builders only need the bounds of the visible
// models, not their geometry.
std::shared_ptr<SurfaceMesh> make_box_model(float half_extent) {
    auto mesh = std::make_shared<SurfaceMesh>();
    mesh->add_vertex(vec3(-half_extent));
    mesh->add_vertex(vec3(half_extent));
    mesh->set_renderer(std::make_shared<Renderer>(mesh.get(), false));
    return mesh;
}

// Camera looking straight down, so the camera up is the horizontal -Z (an exact
// orthonormal pose): the path's up is world +Y while the view's up is -Z, which is what
// separates the two rules.
void aim_down(Camera &camera) {
    camera.set_position(vec3(0.0f, 30.0f, 0.0f));
    camera.set_view_direction(vec3(0.0f, -1.0f, 0.0f));
    camera.set_up_vector(vec3(0.0f, 0.0f, -1.0f));
}

const vec3 local_up(0.0f, 1.0f, 0.0f);
const vec3 local_right(1.0f, 0.0f, 0.0f);
const vec3 local_forward(0.0f, 0.0f, -1.0f);

vec3 flight_roll_reference(const std::vector<Frame> &frames, std::size_t i,
                           const vec3 &view, const vec3 &up) {
    if (i == 0 || up.length2() <= 1e-12f ||
        cross(view, up).length2() >= 1e-12f * view.length2())
        return up;
    const Frame &previous = frames[i - 1];
    const vec3 previous_up = previous.orientation().rotate(local_up);
    if (cross(view, previous_up).length2() >= 1e-12f * view.length2() * previous_up.length2())
        return previous_up;
    return previous.orientation().rotate(local_right);
}

} // namespace

int main() {
    return easy3d::test::run("camera path generation", [] {
        auto box = make_box_model(5.0f);
        Camera camera;
        aim_down(camera);
        camera.set_scene_center(vec3(0.0f));
        camera.set_scene_radius(1.0f);
        KeyframeInterpolator kfi(camera.frame());
        CameraPath builder(&camera, &kfi);
        // A flight station is the lifted camera position and the ground foot it rose
        // from; the default aim looks at the ground ahead along the track.
        auto make_stations = [](const std::vector<vec3> &positions, const vec3 &lift_up) {
            std::vector<CameraPath::FlightStation> stations;
            stations.reserve(positions.size());
            for (const vec3 &p : positions)
                stations.push_back(CameraPath::FlightStation{p, p - lift_up});
            return stations;
        };
        // Fix the spacing the route and flight counts below are written against instead of
        // depending on the default: 0.2 of the 10-unit scene is 2 world units, the same
        // for the walk and the flight.
        builder.set_keyframe_spacing_in_scene_heights(0.2f);
        require(close_to(builder.keyframe_spacing_in_scene_heights(), 0.2f),
                "the keyframe spacing was not stored");

        // --- scene bounds and eye height ---------------------------------
        builder.set_scene({});
        require(!builder.scene_box().is_valid(), "an empty scene produced valid bounds");

        auto hidden = make_box_model(5.0f);
        hidden->renderer()->set_visible(false);
        builder.set_scene({hidden});
        require(!builder.scene_box().is_valid(), "hidden models contributed to the bounds");

        builder.set_scene({box});
        require(builder.scene_box().is_valid(), "the visible model produced no bounds");
        require(close_to(builder.scene_box().min_point(), vec3(-5.0f)) &&
                close_to(builder.scene_box().max_point(), vec3(5.0f)),
                "the scene box does not match the model bounds");
        // Auto: the box is 10 x 10 x 10, so every extent ties and X wins; the named axes and
        // the view rule resolve exactly, and the scene height is measured along the up.
        require(close_to(builder.ground_up_direction(), vec3(1.0f, 0.0f, 0.0f)),
                "Auto did not resolve the scene box's shortest extent");
        builder.set_ground_up_axis(CameraPath::GroundUpAxis::View);
        require(close_to(builder.ground_up_direction(), vec3(0.0f, 0.0f, -1.0f)),
                "the view rule is not the camera's up direction");
        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Y);
        require(close_to(builder.ground_up_direction(), vec3(0.0f, 1.0f, 0.0f)),
                "the +Y rule did not resolve to +Y");
        // A flat scene (wide and deep, shallow in Y) stands on +Y: Y is its shortest extent.
        auto flat = std::make_shared<SurfaceMesh>();
        for (int i = 0; i < 8; ++i) // the corners of a 40 x 10 x 40 box
            flat->add_vertex(vec3((i & 1) ? 20.0f : -20.0f, (i & 2) ? 5.0f : -5.0f, (i & 4) ? 20.0f : -20.0f));
        flat->set_renderer(std::make_shared<Renderer>(flat.get(), false));
        builder.set_scene({flat});
        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Auto);
        require(close_to(builder.ground_up_direction(), vec3(0.0f, 1.0f, 0.0f)),
                "Auto did not stand a flat scene on its shortest extent");
        // A tall scene (10 x 40 x 10) is equally shallow in X and Z, so the shortest extent
        // ties and X wins, the same way the box's own accessor resolves ties.
        auto tall = std::make_shared<SurfaceMesh>();
        for (int i = 0; i < 8; ++i) // the corners of a 10 x 40 x 10 box
            tall->add_vertex(vec3((i & 1) ? 5.0f : -5.0f, (i & 2) ? 20.0f : -20.0f, (i & 4) ? 5.0f : -5.0f));
        tall->set_renderer(std::make_shared<Renderer>(tall.get(), false));
        builder.set_scene({tall});
        require(close_to(builder.ground_up_direction(), vec3(1.0f, 0.0f, 0.0f)),
                "Auto did not resolve a tied shortest extent the way the box does");
        builder.set_scene({box});
        // 0.2 scene heights along the up direction, whose scene extent is 10.
        require(close_to(builder.eye_height_in_world_units(), 2.0f), "the eye height in world units is wrong");

        // --- a flat route --------------------------------------------------
        // Back to the 10 x 10 x 10 cube, whose three extents tie and so gives Auto no answer:
        // the rule is pinned to +Y below, and the eye height above is 2 world units along it.
        builder.set_scene({box});
        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Y);
        std::vector<vec3> flat_stroke;
        for (int i = 0; i <= 8; ++i)
            flat_stroke.emplace_back(static_cast<float>(i) - 4.0f, -5.0f, 0.0f);
        const std::size_t flat_count = builder.generate_ground_route(flat_stroke);
        require(flat_count == 5, "the flat route was not resampled at the scene spacing");
        require(kfi.number_of_keyframes() == flat_count, "the route poses did not reach the interpolator");
        for (std::size_t i = 0; i < flat_count; ++i) {
            const Frame f = kfi.keyframe(i);
            require(close_to(f.position().y, -3.0f) && close_to(f.position().z, 0.0f),
                    "a flat route pose is not one eye height above its foot");
            require(close_to(f.orientation().rotate(local_up), vec3(0.0f, 1.0f, 0.0f), 1e-4f),
                    "a flat route pose does not stand upright");
            require(close_to(f.orientation().rotate(local_forward), vec3(1.0f, 0.0f, 0.0f), 1e-4f),
                    "a flat route pose does not aim along the route");
        }

        // --- a height change lifts every pose by one distance along the up ---
        // An app that rebuilds a block after an eye height change places the poses the user moved
        // against the rebuilt route, so a moved pose rises by exactly what the regenerated ones
        // do: raising the height by a fraction of the scene height moves every pose of the block
        // by that fraction of the scene height, along the up.
        {
            const vec3 up = builder.ground_up_direction();
            const std::vector<vec3> feet{vec3(-2.0f, -5.0f, 0.0f), vec3(2.0f, -5.0f, 0.0f)};
            const float built = builder.eye_height_in_scene_heights();
            const float low_height = builder.eye_height_in_world_units();
            const std::vector<Frame> low = builder.ground_frames(feet, up, low_height);
            builder.set_eye_height_in_scene_heights(built + 0.3f);
            const float high_height = builder.eye_height_in_world_units();
            const std::vector<Frame> high = builder.ground_frames(feet, up, high_height);
            builder.set_eye_height_in_scene_heights(built);
            const vec3 lift = up * (high_height - low_height);
            require(!low.empty() && low.size() == high.size(),
                    "the height-change fixture produced no poses");
            for (std::size_t i = 0; i < low.size(); ++i) {
                require(close_to(high[i].position() - low[i].position(), lift, 1e-4f),
                        "a changed eye height did not lift every pose by the same distance");
            }
        }

        // --- a diagonal route: the heading follows it, nothing tilts -------
        // The stroke climbs in Z, one of the two axes across the path's +Y up, so the ground
        // under it never rises. The stroke further down climbs along +Y itself, which is
        // where the slope rule is exercised.
        std::vector<vec3> diagonal_stroke;
        for (int i = 0; i <= 8; ++i)
            diagonal_stroke.emplace_back(static_cast<float>(i) - 4.0f, -5.0f, static_cast<float>(i));
        const std::size_t diagonal_count = builder.generate_ground_route(diagonal_stroke);
        // 8 units across and 8 deeper is 11.31 units of stroke, so a 2-unit spacing gives
        // round(11.31 / 2) = 6 intervals, i.e. 7 poses.
        require(diagonal_count == 7, "the diagonal route was not resampled at the scene spacing");
        for (std::size_t i = flat_count; i < flat_count + diagonal_count; ++i) {
            const Frame f = kfi.keyframe(i);
            const vec3 pose_up = f.orientation().rotate(local_up);
            require(close_to(pose_up, vec3(0.0f, 1.0f, 0.0f), 1e-4f),
                    "a diagonal pose does not stand on the path's one up direction");
            const vec3 foot = f.position() - pose_up * builder.eye_height_in_world_units();
            require(close_to(foot.y, -5.0f), "a diagonal pose does not rise from its stroke point");
            require(close_to(foot.z, foot.x + 4.0f, 1e-3f), "a diagonal pose left the stroke");
            const vec3 heading = f.orientation().rotate(local_forward);
            require(close_to(dot(heading, pose_up), 0.0f, 1e-4f), "the heading is not level on the diagonal");
            require(close_to(heading, normalize(vec3(1.0f, 0.0f, 1.0f)), 1e-3f),
                    "the heading does not follow the route");
        }

        // --- a track that climbs along the up: Follow slopes on -------------
        // The diagonal stroke above climbs in Z, which is across the path's +Y up, so the
        // slope rule cannot change a pose on it. This stroke climbs along +Y itself, and that
        // is where following the ground shows: every pose stands over its own foot.
        std::vector<vec3> climb_stroke;
        for (int i = 0; i <= 8; ++i)
            climb_stroke.emplace_back(static_cast<float>(i) - 4.0f, -5.0f + 0.5f * static_cast<float>(i), 0.0f);
        require(builder.follow_ground_slopes(), "a new builder did not follow the slopes");
        // 8 across and 4 up is 8.94 units of stroke, so a 2-unit spacing gives
        // round(8.94 / 2) = 4 intervals, i.e. 5 poses standing at x = -4, -2, 0, 2, 4.
        const std::size_t climbed_count = builder.generate_ground_route(climb_stroke);
        require(climbed_count == 5, "the climbing route was not resampled at the scene spacing");
        const std::size_t climbed_first = flat_count + diagonal_count;
        for (std::size_t i = 0; i < climbed_count; ++i) {
            const Frame f = kfi.keyframe(climbed_first + i);
            // The feet climb one unit for every two they travel, and each eye stands 2 above
            // its own foot: from (-4, -5) up to (4, -1).
            require(close_to(f.position().x, -4.0f + 2.0f * static_cast<float>(i)) &&
                            close_to(f.position().y, -3.0f + static_cast<float>(i)),
                    "a climbing pose did not rise with the ground under it");
            require(close_to(f.orientation().rotate(local_forward), vec3(1.0f, 0.0f, 0.0f), 1e-4f),
                    "a climbing pose does not look along the level part of the route");
        }

        // --- the same track with the rule off --------------------------------
        // One altitude for the whole track: the first foot's plus one eye height, however far
        // the ground has climbed beneath it.
        builder.set_follow_ground_slopes(false);
        require(!builder.follow_ground_slopes(), "the slope rule was not stored");
        const std::size_t level_count = builder.generate_ground_route(climb_stroke);
        require(level_count == climbed_count, "the level route changed the keyframe count");
        const std::size_t level_first = climbed_first + climbed_count;
        for (std::size_t i = 0; i < level_count; ++i) {
            const Frame f = kfi.keyframe(level_first + i);
            require(close_to(f.position().y, -3.0f), "a level route pose did not keep the first altitude");
            require(close_to(f.orientation().rotate(local_up), vec3(0.0f, 1.0f, 0.0f), 1e-4f),
                    "a level route pose is not upright");
        }
        // Flight stations lift off the same altitude, and keep their own ground feet: here the
        // feet climb while the stations hold one height.
        const std::vector<CameraPath::FlightStation> level_stations =
                builder.flight_stations(climb_stroke);
        require(!level_stations.empty(), "the level flight produced no stations");
        const float level_altitude = level_stations.front().position.y;
        for (std::size_t i = 0; i < level_stations.size(); ++i) {
            require(close_to(level_stations[i].position.y, level_altitude, 1e-4f),
                    "a level flight station changed its altitude");
            require(close_to(level_stations[i].foot.x, -4.0f + 2.0f * static_cast<float>(i)) &&
                            close_to(level_stations[i].foot.y, -5.0f + static_cast<float>(i)),
                    "a level flight station lost its ground foot");
        }

        // Steep elevation changes must not space a level camera track by ground-stroke
        // length. Test the same geometry along two different up directions.
        auto check_lifted_track_spacing = [&](CameraPath::GroundUpAxis axis, const vec3 &up) {
            builder.set_ground_up_axis(axis);
            const std::vector<vec3> stroke = axis == CameraPath::GroundUpAxis::Y
                    ? std::vector<vec3>{vec3(0.0f, -5.0f, 0.0f), vec3(2.0f, -1.0f, 0.0f),
                                        vec3(4.0f, -5.0f, 0.0f)}
                    : std::vector<vec3>{vec3(0.0f, 0.0f, -5.0f), vec3(2.0f, 0.0f, -1.0f),
                                        vec3(4.0f, 0.0f, -5.0f)};
            const float eye = builder.eye_height_in_world_units();
            const float flight = builder.flight_height_in_world_units();

            builder.set_follow_ground_slopes(false);
            const std::size_t level_walk_first = kfi.number_of_keyframes();
            require(builder.generate_ground_route(stroke) == 3,
                    "terrain elevation changed the level walk's keyframe count");
            for (std::size_t i = 0; i < 3; ++i) {
                const Frame pose = kfi.keyframe(level_walk_first + i);
                const vec3 foot = stroke[i];
                const vec3 position = foot - up * dot(foot, up) + up * (dot(stroke.front(), up) + eye);
                require(close_to(pose.position(), position),
                        "a level walk did not use the lifted camera position");
            }
            const auto level_flight = builder.flight_stations(stroke);
            require(level_flight.size() == 3, "terrain elevation changed the level flight's station count");
            for (std::size_t i = 0; i < level_flight.size(); ++i) {
                const vec3 position = stroke[i] - up * dot(stroke[i], up) +
                                      up * (dot(stroke.front(), up) + flight);
                require(close_to(level_flight[i].position, position) &&
                                close_to(level_flight[i].foot, stroke[i]),
                        "a level flight did not pair its station with its original foot");
            }

            builder.set_follow_ground_slopes(true);
            const std::vector<vec3> samples = {
                    stroke[0], (stroke[0] + stroke[1]) * 0.5f, stroke[1],
                    (stroke[1] + stroke[2]) * 0.5f, stroke[2]};
            const std::size_t slope_walk_first = kfi.number_of_keyframes();
            require(builder.generate_ground_route(stroke) == samples.size(),
                    "the slope-following walk did not use the lifted track's length");
            for (std::size_t i = 0; i < samples.size(); ++i) {
                const Frame pose = kfi.keyframe(slope_walk_first + i);
                require(close_to(pose.position(), samples[i] + up * eye) &&
                                close_to(pose.position() - pose.orientation().rotate(local_up) * eye, samples[i]),
                        "a slope-following walk lost its camera position or terrain foot");
                if (i > 0) {
                    require(close_to(distance(pose.position(), kfi.keyframe(slope_walk_first + i - 1).position()),
                                     distance(stroke[0], stroke[1]) * 0.5f),
                            "slope-following walk poses are not equally spaced on the camera track");
                }
            }
            const auto slope_flight = builder.flight_stations(stroke);
            require(slope_flight.size() == samples.size(),
                    "the slope-following flight did not use the lifted track's length");
            for (std::size_t i = 0; i < samples.size(); ++i) {
                require(close_to(slope_flight[i].position, samples[i] + up * flight) &&
                                close_to(slope_flight[i].foot, samples[i]),
                        "a slope-following flight lost its camera position or terrain foot");
                if (i > 0) {
                    require(close_to(distance(slope_flight[i].position, slope_flight[i - 1].position),
                                     distance(stroke[0], stroke[1]) * 0.5f),
                            "slope-following flight stations are not equally spaced on the camera track");
                }
            }
        };
        check_lifted_track_spacing(CameraPath::GroundUpAxis::Y, vec3(0.0f, 1.0f, 0.0f));
        check_lifted_track_spacing(CameraPath::GroundUpAxis::Z, vec3(0.0f, 0.0f, 1.0f));
        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Y);
        builder.set_follow_ground_slopes(true);

        // --- a point cloud: no faces, no normals, the same path -----------
        // A point-cloud pick has no face to read a normal from, which is exactly why the up
        // cannot come from one; the route through the same points must be identical.
        auto cloud = std::make_shared<PointCloud>();
        for (const vec3 &p : flat_stroke)
            cloud->add_vertex(p);
        cloud->set_renderer(std::make_shared<Renderer>(cloud.get(), false));
        builder.set_scene({cloud});
        require(close_to(builder.ground_up_direction(), vec3(1.0f, 0.0f, 0.0f)) ||
                close_to(builder.ground_up_direction(), vec3(0.0f, 1.0f, 0.0f)),
                "Auto failed on a point cloud");
        builder.set_scene({box});
        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Y);
        const std::size_t cloud_first = kfi.number_of_keyframes();
        const std::size_t cloud_count = builder.generate_ground_route(flat_stroke);
        require(cloud_count == flat_count, "the point-cloud route changed the keyframe count");
        for (std::size_t i = 0; i < flat_count; ++i) {
            const Frame a = kfi.keyframe(i);
            const Frame b = kfi.keyframe(cloud_first + i);
            require(close_to(a.position(), b.position()) &&
                    close_to(a.orientation().rotate(local_up), b.orientation().rotate(local_up)),
                    "the route through a point cloud differs from the mesh route");
        }

        // --- equal steps along a stroke of odd length -----------------------
        // The spacing rounds the stroke into whole intervals: 7 units at a 1.5-unit
        // spacing (0.15 scene heights of a 10-unit scene) is five intervals of 1.4, and the poses
        // stay on the stroke's ends, so no consecutive pair is cramped.
        std::vector<vec3> odd_stroke;
        for (int i = 0; i <= 7; ++i)
            odd_stroke.emplace_back(static_cast<float>(i), -5.0f, 0.0f);
        builder.set_keyframe_spacing_in_scene_heights(0.15f);
        const std::size_t odd_first = kfi.number_of_keyframes();
        const std::size_t odd_count = builder.generate_ground_route(odd_stroke);
        builder.set_keyframe_spacing_in_scene_heights(0.2f);
        require(odd_count == 6, "the odd-length route was not divided into equal intervals");
        for (std::size_t i = 0; i < odd_count; ++i) {
            const Frame f = kfi.keyframe(odd_first + i);
            require(close_to(f.position().x, 1.4f * static_cast<float>(i)) && close_to(f.position().y, -3.0f) &&
                    close_to(f.position().z, 0.0f),
                    "an odd-length route pose is not at an equal arc-length step");
        }

        // --- degenerate inputs ---------------------------------------------
        require(builder.generate_ground_route({vec3(0.0f)}) == 0, "a single-point stroke was accepted");
        builder.set_eye_height_in_scene_heights(0.0f);
        require(builder.generate_ground_route(flat_stroke) == 0, "a zero eye height was accepted");
        builder.set_eye_height_in_scene_heights(0.2f);
        require(builder.ground_frames({vec3(0.0f)}, vec3(0.0f, 1.0f, 0.0f), 1.0f).empty(),
                "ground_frames accepted a single foot");
        require(builder.ground_frames({vec3(0.0f), vec3(1.0f)}, vec3(0.0f), 1.0f).empty(),
                "ground_frames accepted a degenerate up");
        require(builder.flight_frames(make_stations({vec3(0.0f), vec3(1.0f)}, vec3(0.0f, 1.0f, 0.0f)),
                                      {vec3(1.0f)}, vec3(0.0f, 1.0f, 0.0f)).empty(),
                "flight_frames accepted unpaired targets");

        // --- turntable orbit -----------------------------------------------
        // The orbit poses below are written against a turntable that is level and sits exactly at
        // the scene diagonal, so pin the two orbit offsets instead of depending on the defaults.
        kfi.delete_path();
        builder.set_orbit_radius_offset_in_object_heights(0.0f);
        builder.set_orbit_vertical_offset_in_object_heights(0.0f);
        const Line3 axis = Line3::from_point_and_direction(vec3(0.0f), vec3(0.0f, 0.0f, -1.0f));
        const std::vector<Frame> orbit = builder.orbit_frames(axis, vec3(0.0f));
        const float diagonal = builder.scene_box().diagonal_length();
        require(static_cast<int>(orbit.size()) == builder.keyframes_per_loop() + 1,
                "the orbit does not make one closed circuit at the requested density");
        require(orbit.front().position() == orbit.back().position() &&
                        orbit.front().orientation().rotate(local_up) == orbit.back().orientation().rotate(local_up) &&
                        orbit.front().orientation().rotate(local_forward) ==
                        orbit.back().orientation().rotate(local_forward),
                "the orbit's closing keyframe is not exactly identical to its first");
        for (const Frame &f : orbit) {
            const vec3 pos = f.position();
            require(close_to(pos.z, 0.0f), "a level orbit pose left the horizontal plane");
            require(close_to(std::sqrt(pos.x * pos.x + pos.y * pos.y), diagonal, 1e-2f),
                    "an orbit pose is not at the scene diagonal from the axis");
            require(close_to(f.orientation().rotate(local_up), vec3(0.0f, 0.0f, 1.0f), 1e-3f),
                    "a turntable orbit pose does not have the axis as its up");
            require(close_to(dot(f.orientation().rotate(local_forward), vec3(pos.x, pos.y, 0.0f)), -diagonal, 1e-2f),
                    "an orbit pose does not look at the axis");
        }

        // The two offsets are what lift the turntable off the level plane and pull it back, which
        // is what the shipped defaults use. One object height here is the 10-unit scene extent
        // along the axis.
        builder.set_orbit_vertical_offset_in_object_heights(0.1f);
        builder.set_orbit_radius_offset_in_object_heights(0.5f);
        const Frame raised = builder.orbit_frames(axis, vec3(0.0f)).front();
        require(close_to(raised.position().z, 1.0f), "the vertical offset did not lift the orbit");
        require(close_to(std::sqrt(raised.position().x * raised.position().x +
                               raised.position().y * raised.position().y), diagonal + 5.0f, 1e-2f),
                "the radius offset did not pull the orbit back");
        builder.set_orbit_vertical_offset_in_object_heights(0.0f);
        builder.set_orbit_radius_offset_in_object_heights(0.0f);

        builder.set_keyframes_per_loop(1);
        require(builder.orbit_frames(axis, vec3(0.0f)).empty(),
                "an orbit too short to store its closing keyframe was accepted");
        builder.set_keyframes_per_loop(10);

        const std::size_t added = builder.generate_orbit(axis, vec3(0.0f));
        require(added == orbit.size(), "generate_orbit did not append the orbit poses");
        require(kfi.number_of_keyframes() == added, "the orbit poses did not reach the interpolator");
        require(kfi.keyframe(0).position() == kfi.keyframe(added - 1).position() &&
                        kfi.keyframe(0).orientation().rotate(local_up) ==
                        kfi.keyframe(added - 1).orientation().rotate(local_up) &&
                        kfi.keyframe(0).orientation().rotate(local_forward) ==
                        kfi.keyframe(added - 1).orientation().rotate(local_forward),
                "the interpolator did not retain the orbit's exact closing keyframe");
        require(camera.scene_radius() >= diagonal, "the camera radius was not grown to hold the orbit");
        require(kfi.is_path_periodic(), "a generated whole-path orbit did not enable periodic interpolation");

        kfi.delete_path();
        Frame manual;
        manual.set_position(vec3(1000.0f, 1000.0f, 1000.0f));
        require(kfi.add_keyframe(manual), "the manual keyframe was rejected");
        builder.generate_orbit(axis, vec3(0.0f));
        require(!kfi.is_path_periodic(), "appending an orbit made the whole existing path periodic");
        kfi.delete_path();

        // --- flight poses ---------------------------------------------------
        // A track that never turns back: three stations one step apart in X, the third
        // climbing. A track that doubles back (the second station behind the first) can make
        // the first default aim parallel to the roll reference, which has no horizon to keep.
        const std::vector<vec3> positions = {vec3(0.0f, 0.0f, 10.0f), vec3(10.0f, 0.0f, 10.0f),
                                             vec3(20.0f, 10.0f, 10.0f)};
        const vec3 world_up(0.0f, 1.0f, 0.0f);
        const std::vector<CameraPath::FlightStation> flight_stations =
                make_stations(positions, world_up);
        const std::vector<vec3> targets = {vec3(0.0f), vec3(0.0f), vec3(0.0f)};
        const std::vector<Frame> flight = builder.flight_frames(flight_stations, targets, world_up);
        require(flight.size() == positions.size(), "flight_frames dropped stations");
        for (std::size_t i = 0; i < flight.size(); ++i) {
            require(close_to(flight[i].position(), positions[i]), "a flight pose is not at its station");
            require(close_to(flight[i].orientation().rotate(local_forward),
                         normalize(targets[i] - positions[i]), 1e-4f),
                    "a flight pose does not aim at its target");
        }

        const std::vector<vec3> zero_up_targets = {positions[0] + vec3(1.0f, 0.0f, 0.0f),
                                                   positions[1] + vec3(0.0f, 1.0f, 0.0f),
                                                   positions[2] + vec3(1.0f, 0.0f, 0.0f)};
        const std::vector<Frame> zero_up_flight =
                builder.flight_frames(flight_stations, zero_up_targets, vec3(0.0f));
        const vec3 fallback_up(0.0f, 0.0f, 1.0f);
        for (std::size_t i = 0; i < zero_up_flight.size(); ++i) {
            const vec3 view = normalize(zero_up_targets[i] - positions[i]);
            const vec3 cam_up = normalize(cross(normalize(cross(view, fallback_up)), view));
            require(close_to(zero_up_flight[i].orientation().rotate(local_up), cam_up, 1e-4f),
                    "a degenerate flight up did not retain its deterministic fallback");
        }

        // --- the flight's default aim: ground ahead, with inherited tail roll ---
        // make_stations() lifts by a unit vector, so every station is one unit above its
        // foot. Station i aims at station i+2's foot lowered by that unit; the last two aim
        // as far ahead as the track has. The final view is straight down, so it inherits the
        // previous station's camera up instead of choosing an arbitrary roll.
        const std::vector<Frame> down = builder.flight_frames(flight_stations, {}, world_up);
        require(down.size() == positions.size(), "the default-aimed flight dropped stations");
        for (std::size_t i = 0; i < down.size(); ++i) {
            require(close_to(down[i].position(), positions[i]), "a default-aimed flight pose is not at its station");
            const vec3 ahead_foot = flight_stations[std::min(i + 2, flight_stations.size() - 1)].foot;
            const float height = dot(positions[i] - flight_stations[i].foot, world_up);
            const vec3 target = ahead_foot - world_up * height;
            const vec3 view = normalize(target - positions[i]);
            require(close_to(down[i].orientation().rotate(local_forward), view, 1e-4f),
                    "a default-aimed flight pose does not look at the ground ahead");
            const vec3 roll_up = flight_roll_reference(down, i, view, world_up);
            const vec3 cam_up = normalize(cross(normalize(cross(view, roll_up)), view));
            require(close_to(down[i].orientation().rotate(local_up), cam_up, 1e-4f),
                    "a default-aimed flight pose does not keep a known roll");
        }
        require(close_to(down.back().orientation().rotate(local_forward), -world_up, 1e-4f),
                "the final flight station did not keep looking straight down");
        const vec3 previous_up = down[down.size() - 2].orientation().rotate(local_up);
        const vec3 projected_up = normalize(previous_up - world_up * dot(previous_up, world_up));
        require(close_to(down.back().orientation().rotate(local_up), projected_up, 1e-4f),
                "the final flight station did not inherit the previous station's roll");

        // The look-ahead is the caller's: one station ahead looks nearer.
        const std::vector<Frame> one_ahead = builder.flight_frames(flight_stations, {}, world_up, 1);
        const vec3 one_ahead_target = flight_stations[1].foot - world_up;
        require(close_to(one_ahead[0].orientation().rotate(local_forward),
                         normalize(one_ahead_target - positions[0]), 1e-4f),
                "the flight look-ahead was ignored");
        const vec3 one_ahead_previous_up = one_ahead[one_ahead.size() - 2].orientation().rotate(local_up);
        const vec3 one_ahead_projected_up =
                normalize(one_ahead_previous_up - world_up * dot(one_ahead_previous_up, world_up));
        require(close_to(one_ahead.back().orientation().rotate(local_up), one_ahead_projected_up, 1e-4f),
                "a one-station look-ahead did not inherit the previous roll");

        // Consecutive views along up keep carrying the last known camera up forward.
        const std::vector<vec3> vertical_tail_positions = {vec3(0.0f, 0.0f, 0.0f),
                                                           vec3(10.0f, 0.0f, 0.0f),
                                                           vec3(10.0f, 10.0f, 0.0f)};
        const std::vector<Frame> vertical_tail = builder.flight_frames(
                make_stations(vertical_tail_positions, world_up), {}, world_up);
        require(close_to(vertical_tail[1].orientation().rotate(local_forward), world_up, 1e-4f) &&
                 close_to(vertical_tail[2].orientation().rotate(local_forward), -world_up, 1e-4f),
                "a vertical flight tail changed its aim direction");
        const vec3 first_vertical_up = vertical_tail[0].orientation().rotate(local_up);
        const vec3 projected_vertical_up = normalize(first_vertical_up - world_up * dot(first_vertical_up, world_up));
        require(close_to(vertical_tail[1].orientation().rotate(local_up), projected_vertical_up, 1e-4f) &&
                 close_to(vertical_tail[2].orientation().rotate(local_up),
                          vertical_tail[1].orientation().rotate(local_up), 1e-4f),
                "consecutive vertical flight views lost the last known roll");

        // A coincident explicit target is the documented straight-down fallback, not an aligned
        // view: a preceding known roll must not change its deterministic camera up.
        const std::vector<vec3> explicit_positions = {vec3(0.0f), vec3(10.0f, 0.0f, 0.0f),
                                                      vec3(20.0f, 0.0f, 0.0f)};
        const std::vector<CameraPath::FlightStation> explicit_stations =
                make_stations(explicit_positions, world_up);
        const std::vector<Frame> coincident_first = builder.flight_frames(
                {explicit_stations[1], explicit_stations[2]},
                {explicit_positions[1], explicit_positions[2] + world_up}, world_up);
        const std::vector<Frame> coincident_after_roll = builder.flight_frames(
                explicit_stations,
                {explicit_positions[0] + vec3(10.0f, 10.0f, 0.0f), explicit_positions[1],
                 explicit_positions[2] + world_up}, world_up);
        require(close_to(coincident_after_roll[1].orientation().rotate(local_forward), -world_up, 1e-4f),
                "a coincident flight target did not retain its straight-down fallback");
        require(close_to(coincident_after_roll[1].orientation().rotate(local_up),
                         coincident_first.front().orientation().rotate(local_up), 1e-4f),
                "a coincident flight target inherited an unrelated roll");
        require(close_to(coincident_after_roll[2].orientation().rotate(local_up),
                         coincident_after_roll[1].orientation().rotate(local_up), 1e-4f),
                "an aligned explicit flight target did not inherit the previous roll");

        const std::vector<vec3> aligned_targets = {explicit_positions[0] + world_up,
                                                   explicit_positions[1] + world_up,
                                                   explicit_positions[2] + world_up};
        const std::vector<Frame> aligned = builder.flight_frames(explicit_stations, aligned_targets, world_up);
        const vec3 aligned_first_up = aligned.front().orientation().rotate(local_up);
        require(close_to(aligned.front().orientation().rotate(local_forward), world_up, 1e-4f) &&
                 close_to(length(aligned_first_up), 1.0f, 1e-4f) &&
                 close_to(dot(aligned_first_up, world_up), 0.0f, 1e-4f),
                "the first aligned flight station lost its deterministic fallback");
        const vec3 aligned_projected_up = normalize(aligned_first_up - world_up * dot(aligned_first_up, world_up));
        require(close_to(aligned[1].orientation().rotate(local_up), aligned_projected_up, 1e-4f) &&
                 close_to(aligned[2].orientation().rotate(local_up),
                          aligned[1].orientation().rotate(local_up), 1e-4f),
                "aligned explicit flight targets did not carry the last known roll");

        // A tilted lift changes only the stations' height above their feet: the aim stays the
        // ground ahead and the roll stays on the supplied up, so the lift cannot bank the
        // flight. The height is measured along the up, not along the lift.
        const vec3 tilted_lift = normalize(vec3(0.0f, 3.0f, 1.0f));
        const std::vector<CameraPath::FlightStation> tilted_stations =
                make_stations(positions, tilted_lift);
        const std::vector<Frame> tilted_down = builder.flight_frames(tilted_stations, {}, world_up);
        require(tilted_down.size() == positions.size(), "the tilted default-aimed flight dropped stations");
        for (std::size_t i = 0; i < tilted_down.size(); ++i) {
            const vec3 ahead_foot = tilted_stations[std::min(i + 2, tilted_stations.size() - 1)].foot;
            const float height = dot(positions[i] - tilted_stations[i].foot, world_up);
            const vec3 view = normalize(ahead_foot - world_up * height - positions[i]);
            const vec3 roll_up = flight_roll_reference(tilted_down, i, view, world_up);
            const vec3 cam_up = normalize(cross(normalize(cross(view, roll_up)), view));
            require(close_to(tilted_down[i].orientation().rotate(local_up), cam_up, 1e-4f),
                    "a tilted lift banked the flight");
        }

        // --- re-aiming default poses ----------------------------------------
        kfi.delete_path();
        const std::vector<Frame> default_orbit = builder.orbit_frames(axis, vec3(0.0f));
        const std::vector<vec3> orbit_targets(default_orbit.size(), vec3(0.0f, 0.0f, 3.0f));
        const std::vector<Frame> reaimed = builder.aimed_frames(default_orbit, orbit_targets);
        require(reaimed.size() == default_orbit.size(), "aimed_frames dropped poses");
        for (std::size_t i = 0; i < reaimed.size(); ++i) {
            require(close_to(reaimed[i].position(), default_orbit[i].position()), "an aimed pose moved");
            const vec3 view = normalize(orbit_targets[i] - reaimed[i].position());
            require(close_to(reaimed[i].orientation().rotate(local_forward), view, 1e-4f),
                    "an aimed pose does not look at its target");
            const vec3 roll_up = default_orbit[i].orientation().rotate(local_up);
            require(close_to(reaimed[i].orientation().rotate(vec3(1.0f, 0.0f, 0.0f)),
                         normalize(cross(view, roll_up)), 1e-3f),
                    "an aimed pose lost its own up as the roll reference");
        }
        require(builder.aimed_frames(default_orbit, {vec3(0.0f)}).empty(),
                "aimed_frames accepted unpaired targets");
        require(builder.aimed_frames(default_orbit, orbit_targets, {vec3(0.0f, 1.0f, 0.0f)}).empty(),
                "aimed_frames accepted unpaired roll references");

        // A flight re-aimed level: the supplied roll reference keeps the horizon level.
        std::vector<vec3> level_targets;
        for (const vec3 &p : positions)
            level_targets.emplace_back(100.0f, p.y, p.z);
        const std::vector<vec3> level_ups(positions.size(), vec3(0.0f, 1.0f, 0.0f));
        const std::vector<Frame> level = builder.aimed_frames(down, level_targets, level_ups);
        require(level.size() == positions.size(), "the aimed flight dropped stations");
        for (std::size_t i = 0; i < level.size(); ++i) {
            require(close_to(level[i].orientation().rotate(local_forward), vec3(1.0f, 0.0f, 0.0f), 1e-4f),
                    "an aimed flight pose does not look at its target");
            require(close_to(level[i].orientation().rotate(local_up), vec3(0.0f, 1.0f, 0.0f), 1e-4f),
                    "an aimed flight pose does not use the supplied roll reference");
        }

        // --- an interactive flight: stations, aim, keyframes -----------------
        // The flight height is relative to the scene height: 4.0 times the 10-unit
        // extent along the path's up (+Y) is 40 world units. The spacing is the scene's, not
        // the flight's, so the 8-unit stroke at 2 world units is four intervals, i.e. 5
        // stations - the same count the walking route gets over it.
        require(close_to(builder.flight_height_in_world_units(), 40.0f), "the flight height in world units is wrong");
        const std::vector<CameraPath::FlightStation> traced = builder.flight_stations(flat_stroke);
        require(traced.size() == 5, "the flight track was not resampled at the scene spacing");
        for (const auto &s : traced) {
            require(close_to(s.position.y, 35.0f) && close_to(s.position.z, 0.0f),
                    "a flight station is not one flight height above its foot");
            require(close_to(s.foot.y, -5.0f) && close_to(s.foot.z, 0.0f), "a flight station lost its foot");
        }
        // The same equal-step rule as the walking route: both ends are stations and the
        // steps between them are equal.
        require(close_to(traced.front().foot, vec3(-4.0f, -5.0f, 0.0f)) &&
                close_to(traced.back().foot, vec3(4.0f, -5.0f, 0.0f)),
                "the flight track does not start and end on the stroke");
        require(close_to(traced[1].foot, vec3(-2.0f, -5.0f, 0.0f)) &&
                close_to(traced[3].foot, vec3(2.0f, -5.0f, 0.0f)),
                "the flight track is not sampled at equal distances along the stroke");

        // The stations rise along the path's up, whatever the stroke's own heights do.
        // The slope stroke is 11.31 units long, so at 2 world units it is 6 intervals.
        const std::vector<CameraPath::FlightStation> over_diagonal = builder.flight_stations(diagonal_stroke);
        require(over_diagonal.size() == 7, "the diagonal flight track was not resampled at the scene spacing");
        for (std::size_t i = 0; i < over_diagonal.size(); ++i) {
            require(close_to(over_diagonal[i].position, over_diagonal[i].foot + vec3(0.0f, 1.0f, 0.0f) * 40.0f),
                    "a diagonal flight station does not rise along the path's up");
            require(close_to(over_diagonal[i].foot.y, -5.0f), "a diagonal flight station left its stroke");
        }

        builder.set_flight_height_in_scene_heights(0.0f);
        require(builder.flight_stations(flat_stroke).empty(), "a zero flight height was accepted");
        builder.set_flight_height_in_scene_heights(0.5f);
        require(builder.flight_stations({vec3(0.0f)}).empty(), "a single-point flight track was accepted");

        const std::vector<vec3> aim_stroke = {vec3(0.0f, 0.0f, 10.0f), vec3(10.0f, 0.0f, 10.0f)};
        require(builder.aim_targets({}, std::vector<Frame>(3)).empty() &&
                builder.aim_targets(aim_stroke, {}).empty(),
                "an empty aim produced targets");
        // A pose takes the stroke's point at its own fraction of the poses' path length: poses
        // equally far apart take equally spaced points.
        const quat upright(vec3(0.0f, 1.0f, 0.0f), 0.0f);
        std::vector<Frame> evenly;
        for (int i = 0; i <= 4; ++i)
            evenly.emplace_back(vec3(static_cast<float>(i), 0.0f, 0.0f), upright);
        const std::vector<vec3> spaced = builder.aim_targets(aim_stroke, evenly);
        require(spaced.size() == 5 && close_to(spaced.front(), aim_stroke.front()) &&
                close_to(spaced.back(), aim_stroke.back()) && close_to(spaced[2], vec3(5.0f, 0.0f, 10.0f)),
                "the aim targets are not spaced along the aim stroke");
        // A pose that moves further along the path spreads the poses before it over less of the
        // stroke: 1, 1, 5 and 3 unit steps along the path put the second pose a tenth of the way
        // along it and the fourth seven tenths.
        std::vector<Frame> uneven = evenly;
        uneven[3].set_position(vec3(7.0f, 0.0f, 0.0f));
        const std::vector<vec3> uneven_targets = builder.aim_targets(aim_stroke, uneven);
        require(close_to(uneven_targets[1], vec3(1.0f, 0.0f, 10.0f)) &&
                close_to(uneven_targets[2], vec3(2.0f, 0.0f, 10.0f)) &&
                close_to(uneven_targets[3], vec3(7.0f, 0.0f, 10.0f)),
                "an aim target does not follow the poses' own path length");
        const std::vector<vec3> clicked = builder.aim_targets({vec3(1.0f, 2.0f, 3.0f)}, evenly);
        require(clicked.size() == 5 && close_to(clicked[3], vec3(1.0f, 2.0f, 3.0f)),
                "a clicked aim does not repeat its point for every pose");

        kfi.delete_path();
        // A level flight: the outer stations look across the path's up (+Y), so the roll
        // reference is the camera up exactly. The middle one looks along it and inherits the
        // previous station's camera up because the path up cannot define its roll.
        const std::vector<vec3> flying = {vec3(-10.0f, 0.0f, 0.0f), vec3(0.0f, 0.0f, 0.0f),
                                          vec3(10.0f, 10.0f, 0.0f)};
        const std::vector<vec3> aimed_at = {vec3(0.0f, 0.0f, 0.0f), vec3(0.0f, 10.0f, 0.0f),
                                            vec3(20.0f, 10.0f, 0.0f)};
        const std::vector<CameraPath::FlightStation> flying_stations = make_stations(flying, world_up);
        const std::size_t flight_keys = builder.generate_flight(flying_stations, aimed_at);
        require(flight_keys == flying.size(), "generate_flight dropped stations");
        require(kfi.number_of_keyframes() == flight_keys, "the flight poses did not reach the interpolator");
        std::vector<Frame> generated_flight;
        generated_flight.reserve(flight_keys);
        for (std::size_t i = 0; i < flight_keys; ++i)
            generated_flight.push_back(kfi.keyframe(i));
        for (std::size_t i = 0; i < flight_keys; ++i) {
            const Frame f = kfi.keyframe(i);
            require(close_to(f.position(), flying[i]), "a flight keyframe is not at its station");
            require(close_to(f.orientation().rotate(local_forward), normalize(aimed_at[i] - flying[i]), 1e-4f),
                    "a flight keyframe does not aim at its target");
            // The path up supplies the roll reference unless the view is aligned with it;
            // then the previous camera basis carries the last known roll forward.
            const vec3 flight_view = normalize(aimed_at[i] - flying[i]);
            const vec3 flight_up = builder.ground_up_direction();
            const vec3 flight_roll_up = flight_roll_reference(generated_flight, i, flight_view, flight_up);
            const vec3 flight_cam_up =
                    normalize(cross(normalize(cross(flight_view, flight_roll_up)), flight_view));
            require(close_to(f.orientation().rotate(local_up), flight_cam_up, 1e-4f),
                    "a flight keyframe does not keep a known roll reference");
        }
        // The aim of each station is recorded as its keyframe's target, so the pose keeps
        // looking at that point after it is moved.
        for (std::size_t i = 0; i < flight_keys; ++i)
            require(kfi.keyframe_has_target(i) && close_to(kfi.keyframe_target(i), aimed_at[i], 1e-4f),
                    "a flight keyframe did not record the aim it was given");
        kfi.delete_path();
        require(builder.generate_flight(flying_stations, {}) == flying.size(),
                "the default-aimed flight did not reach the interpolator");
        std::vector<Frame> generated_default_flight;
        generated_default_flight.reserve(flying.size());
        for (std::size_t i = 0; i < flying.size(); ++i)
            generated_default_flight.push_back(kfi.keyframe(i));
        for (std::size_t i = 0; i < flying.size(); ++i) {
            const Frame f = generated_default_flight[i];
            const vec3 view = f.orientation().rotate(local_forward);
            const vec3 up_ref = builder.ground_up_direction();
            const vec3 roll_up = flight_roll_reference(generated_default_flight, i, view, up_ref);
            const vec3 cam_up = normalize(cross(normalize(cross(view, roll_up)), view));
            require(close_to(f.orientation().rotate(local_up), cam_up, 1e-4f),
                    "a generated default-aimed flight pose does not keep the path's up as its roll");
            // The ground-ahead look is the mode's default, not an aim: it records no target.
            require(!kfi.keyframe_has_target(i),
                    "a default-aimed flight keyframe recorded a target no user defined");
        }
        require(builder.generate_flight(flying_stations, {vec3(0.0f)}) == 0,
                "generate_flight accepted unpaired aims");

        // --- reproducible sources and their settings influence -----------------
        auto same_frames = [](const std::vector<Frame> &a, const std::vector<Frame> &b) {
            if (a.size() != b.size())
                return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (!close_to(a[i].position(), b[i].position(), 1e-4f) ||
                    !close_to(a[i].orientation().rotate(local_up), b[i].orientation().rotate(local_up), 1e-4f) ||
                    !close_to(a[i].orientation().rotate(local_forward),
                              b[i].orientation().rotate(local_forward), 1e-4f))
                    return false;
            }
            return true;
        };

        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Y);
        builder.set_keyframe_spacing_in_scene_heights(0.2f);
        builder.set_follow_ground_slopes(true);
        builder.set_flight_height_in_scene_heights(0.5f);

        // A Walk is resampled as one route: its strokes are joined before the sampling, so the
        // spacing runs along the whole path between its first and last foot instead of restarting
        // at every stroke.
        kfi.delete_path();
        std::vector<vec3> joined_stroke = flat_stroke;
        joined_stroke.insert(joined_stroke.end(), diagonal_stroke.begin(), diagonal_stroke.end());
        builder.generate_ground_route(joined_stroke);
        std::vector<Frame> expected_walk;
        for (std::size_t i = 0; i < kfi.number_of_keyframes(); ++i)
            expected_walk.push_back(kfi.keyframe(i));
        const CameraPath::Source walk = CameraPath::Source::walk({flat_stroke, diagonal_stroke});
        const std::vector<Frame> rebuilt_walk = builder.frames_of(walk);
        require(same_frames(rebuilt_walk, expected_walk),
                "frames_of did not reproduce the walking routes");
        // A route the user never aimed carries no aim: neither the generating function nor a
        // rebuild from its source may claim one.
        {
            std::vector<vec3> built_aims;
            require(builder.frames_of(walk, built_aims).size() == expected_walk.size() &&
                            built_aims.empty(),
                    "an unaimed walking source reported a target");
            for (std::size_t i = 0; i < kfi.number_of_keyframes(); ++i)
                require(!kfi.keyframe_has_target(i),
                        "generate_ground_route recorded a target no user defined");
        }

        // A Flight joins its strokes before resampling, so the gap between two drags is flown
        // rather than treated as a break in the route.
        const std::vector<vec3> first_half(flat_stroke.begin(), flat_stroke.begin() + 5);
        const std::vector<vec3> second_half(flat_stroke.begin() + 5, flat_stroke.end());
        CameraPath::Source flight_source;
        flight_source.kind = CameraPath::Source::Kind::Flight;
        flight_source.strokes = {first_half, second_half};
        const std::vector<CameraPath::FlightStation> source_stations =
                builder.flight_stations(flat_stroke);
        const std::vector<Frame> expected_flight =
                builder.flight_frames(source_stations, {}, builder.ground_up_direction());
        require(same_frames(builder.frames_of(flight_source), expected_flight),
                "frames_of did not reproduce the joined flight track");

        // An Orbit stores the picked anchor and re-resolves its axis from the current Up rule.
        const vec3 orbit_anchor(1.0f, -5.0f, 2.0f);
        const vec3 orbit_center(0.0f, 1.0f, 0.0f);
        const CameraPath::Source orbit_source =
                CameraPath::Source::orbit(orbit_anchor, orbit_center);
        const Line3 source_axis = Line3::from_point_and_direction(
                orbit_anchor, -builder.ground_up_direction());
        std::vector<Frame> expected_orbit = builder.orbit_frames(source_axis, orbit_center);
        require(same_frames(builder.frames_of(orbit_source), expected_orbit),
                "frames_of did not reproduce the closed orbit from its anchor");

        // Raw aims are part of the source, not a one-off edit of the generated orientations.
        CameraPath::Source aimed_walk = walk;
        aimed_walk.aims = {vec3(0.0f, 0.0f, 3.0f)};
        const std::vector<vec3> walk_targets =
                builder.aim_targets(aimed_walk.aims, rebuilt_walk);
        require(same_frames(builder.frames_of(aimed_walk),
                            builder.aimed_frames(rebuilt_walk, walk_targets)),
                "frames_of did not keep the walk's raw aim");
        CameraPath::Source aimed_flight = flight_source;
        aimed_flight.aims = {vec3(0.0f, 0.0f, 10.0f), vec3(10.0f, 0.0f, 10.0f)};
        const std::vector<vec3> flight_targets =
                builder.aim_targets(aimed_flight.aims, expected_flight);
        const std::vector<vec3> flight_roll_ups(expected_flight.size(), builder.ground_up_direction());
        require(same_frames(builder.frames_of(aimed_flight),
                            builder.aimed_frames(expected_flight, flight_targets, flight_roll_ups)),
                "frames_of did not keep the flight's raw aim and roll reference");
        CameraPath::Source aimed_orbit = orbit_source;
        aimed_orbit.aims = {vec3(-2.0f, 0.0f, 3.0f), vec3(2.0f, 0.0f, 3.0f)};
        const std::vector<vec3> orbit_aims =
                builder.aim_targets(aimed_orbit.aims, expected_orbit);
        require(same_frames(builder.frames_of(aimed_orbit),
                            builder.aimed_frames(expected_orbit, orbit_aims)),
                "frames_of did not keep the orbit's raw aim over its stored poses");

        const CameraPath::Settings built = builder.settings();
        require(!builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                !builder.settings_changed_for(orbit_source, built),
                "unchanged settings reported a stale source");
        require(!builder.settings_changed_for(CameraPath::Source{}, built),
                "a source with no mode reported a settings change");

        builder.set_eye_height_in_scene_heights(built.eye_height_in_scene_heights + 0.1f);
        require(builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                !builder.settings_changed_for(orbit_source, built),
                "eye height influenced a mode other than Walk");
        builder.set_eye_height_in_scene_heights(built.eye_height_in_scene_heights);

        builder.set_flight_height_in_scene_heights(built.flight_height_in_scene_heights + 0.1f);
        require(!builder.settings_changed_for(walk, built) &&
                builder.settings_changed_for(flight_source, built) &&
                !builder.settings_changed_for(orbit_source, built),
                "flight height influenced a mode other than Flight");
        builder.set_flight_height_in_scene_heights(built.flight_height_in_scene_heights);

        builder.set_keyframe_spacing_in_scene_heights(built.keyframe_spacing_in_scene_heights + 0.1f);
        require(builder.settings_changed_for(walk, built) &&
                builder.settings_changed_for(flight_source, built) &&
                !builder.settings_changed_for(orbit_source, built),
                "keyframe spacing did not influence exactly the two ground tracks");
        builder.set_keyframe_spacing_in_scene_heights(built.keyframe_spacing_in_scene_heights);

        builder.set_follow_ground_slopes(!built.follow_ground_slopes);
        require(builder.settings_changed_for(walk, built) &&
                builder.settings_changed_for(flight_source, built) &&
                !builder.settings_changed_for(orbit_source, built),
                "the slope rule influenced a mode other than Walk or Flight");
        builder.set_follow_ground_slopes(built.follow_ground_slopes);

        builder.set_ground_up_axis(CameraPath::GroundUpAxis::Z);
        require(builder.settings_changed_for(walk, built) &&
                builder.settings_changed_for(flight_source, built) &&
                builder.settings_changed_for(orbit_source, built),
                "the Up rule did not influence every generated mode");
        builder.set_ground_up_axis(built.ground_up_axis);

        builder.set_orbit_radius_offset_in_object_heights(
                built.orbit_radius_offset_in_object_heights + 0.1f);
        require(!builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                builder.settings_changed_for(orbit_source, built),
                "orbit radius influenced a mode other than Orbit");
        builder.set_orbit_radius_offset_in_object_heights(built.orbit_radius_offset_in_object_heights);

        builder.set_orbit_vertical_offset_in_object_heights(
                built.orbit_vertical_offset_in_object_heights + 0.1f);
        require(!builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                builder.settings_changed_for(orbit_source, built),
                "orbit vertical offset influenced a mode other than Orbit");
        builder.set_orbit_vertical_offset_in_object_heights(built.orbit_vertical_offset_in_object_heights);

        builder.set_pitch_degrees(built.pitch_degrees + 1.0f);
        require(!builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                builder.settings_changed_for(orbit_source, built),
                "orbit pitch influenced a mode other than Orbit");
        builder.set_pitch_degrees(built.pitch_degrees);

        builder.set_keyframes_per_loop(built.keyframes_per_loop + 1);
        require(!builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                builder.settings_changed_for(orbit_source, built),
                "orbit loop density influenced a mode other than Orbit");
        builder.set_keyframes_per_loop(built.keyframes_per_loop);
        require(!builder.settings_changed_for(walk, built) &&
                !builder.settings_changed_for(flight_source, built) &&
                !builder.settings_changed_for(orbit_source, built),
                "returning a setting to its built value did not clear the change");

        const std::vector<Frame> walk_built = builder.frames_of(walk);
        const std::vector<Frame> flight_built = builder.frames_of(flight_source);
        const std::vector<Frame> orbit_built = builder.frames_of(orbit_source);

        builder.set_eye_height_in_scene_heights(built.eye_height_in_scene_heights + 0.1f);
        require(!same_frames(walk_built, builder.frames_of(walk)) &&
                same_frames(flight_built, builder.frames_of(flight_source)) &&
                same_frames(orbit_built, builder.frames_of(orbit_source)),
                "changing eye height did not regenerate exactly the Walk poses");
        builder.set_eye_height_in_scene_heights(built.eye_height_in_scene_heights);

        builder.set_keyframe_spacing_in_scene_heights(built.keyframe_spacing_in_scene_heights + 0.1f);
        const std::vector<Frame> respaced_walk = builder.frames_of(walk);
        require(!same_frames(walk_built, respaced_walk) &&
                !same_frames(flight_built, builder.frames_of(flight_source)) &&
                same_frames(orbit_built, builder.frames_of(orbit_source)),
                "changing spacing did not regenerate exactly the ground-track poses");
        const std::vector<vec3> respaced_aims =
                builder.aim_targets(aimed_walk.aims, respaced_walk);
        require(same_frames(builder.frames_of(aimed_walk),
                            builder.aimed_frames(respaced_walk, respaced_aims)),
                "raw aims were not resampled after the generated pose count changed");
        builder.set_keyframe_spacing_in_scene_heights(built.keyframe_spacing_in_scene_heights);

        builder.set_keyframes_per_loop(built.keyframes_per_loop + 1);
        const std::vector<Frame> respaced_orbit = builder.frames_of(orbit_source);
        require(same_frames(walk_built, builder.frames_of(walk)) &&
                same_frames(flight_built, builder.frames_of(flight_source)) &&
                !same_frames(orbit_built, respaced_orbit),
                "changing orbit density did not regenerate exactly the Orbit poses");
        const std::vector<vec3> respaced_orbit_aims =
                builder.aim_targets(aimed_orbit.aims, respaced_orbit);
        require(same_frames(builder.frames_of(aimed_orbit),
                            builder.aimed_frames(respaced_orbit, respaced_orbit_aims)),
                "raw orbit aims were not resampled after the generated pose count changed");
        builder.set_keyframes_per_loop(built.keyframes_per_loop);

        // --- a target exists only where the user aimed -------------------------
        // A click on a surface or a sketched stroke is the only way to define an aim, and a
        // target is what keeps that aim when the pose is moved or the path rebuilt. Every
        // reported point lies on its own pose's view ray, so recording it changes no pose.
        auto on_its_ray = [](const std::vector<Frame> &poses, const std::vector<vec3> &aims) {
            if (poses.empty() || aims.size() != poses.size())
                return false;
            for (std::size_t i = 0; i < poses.size(); ++i) {
                const vec3 view = poses[i].orientation().rotate(local_forward);
                const vec3 to_aim = aims[i] - poses[i].position();
                if (to_aim.length2() <= 1e-8f || dot(normalize(to_aim), view) < 0.99999f)
                    return false;
            }
            return true;
        };

        {
            // Aiming changes where the poses look and nothing else: every pose keeps its position -
            // the ones an insertion or a respacing added included - and is turned onto the point of
            // the aim stroke its own path length reaches, so no keyframe is dropped and none moves.
            const std::vector<Frame> base = builder.frames_of(walk);
            require(base.size() >= 3, "the walk path is too short for the aim test");
            const auto middle = base.size() / 2;
            std::vector<Frame> inserted = base;
            inserted.insert(inserted.begin() + static_cast<std::ptrdiff_t>(middle), base[middle]);
            const std::vector<vec3> stroke = {vec3(0.0f, 0.0f, 30.0f), vec3(30.0f, 0.0f, 30.0f)};
            std::vector<vec3> targets;
            std::vector<vec3> grown_targets;
            const std::vector<Frame> aimed = builder.aim_frames(walk, base, stroke, targets);
            const std::vector<Frame> grown = builder.aim_frames(walk, inserted, stroke, grown_targets);
            require(aimed.size() == base.size() && grown.size() == inserted.size(),
                    "aiming dropped a keyframe of the path");
            for (std::size_t i = 0; i < base.size(); ++i) {
                require(close_to(aimed[i].position(), base[i].position()), "aiming moved a pose");
            }
            require(on_its_ray(aimed, targets) && close_to(targets.front(), stroke.front()) &&
                            close_to(targets.back(), stroke.back()),
                    "an aimed pose does not look at the point its path length reaches");
            // The inserted pose stands where its neighbour did, so it takes the same point, and the
            // poses after it keep the points they had: an insertion re-deals nothing.
            require(close_to(grown_targets[middle], targets[middle]) &&
                            close_to(grown_targets[middle + 1], targets[middle]),
                    "an inserted keyframe re-dealt the aims");
            for (std::size_t i = middle + 1; i < base.size(); ++i)
                require(close_to(grown_targets[i + 1], targets[i]),
                        "an insertion re-dealt the aim of a later keyframe");
            std::vector<vec3> empty_targets;
            require(same_frames(builder.aim_frames(walk, base, {}, empty_targets), base) &&
                            empty_targets.empty(),
                    "an empty aim stroke turned the poses");
        }
        {
            // The aim follows the length of the path the camera plays, and not the density at which
            // the interpolator samples it: one path with a sharp detour, aimed at 15 and at 240
            // frames per second and at half and double speed, has to put every keyframe at the same
            // point of the stroke - and not where the straight keyframe segments put it.
            kfi.delete_path();
            const quat upright(vec3(0.0f, 1.0f, 0.0f), 0.0f);
            const std::vector<vec3> corners = {vec3(0.0f, 0.0f, 0.0f), vec3(1.0f, 0.0f, 0.0f),
                                               vec3(2.0f, 1.0f, 0.0f), vec3(3.0f, 0.0f, 0.0f),
                                               vec3(4.0f, 0.0f, 0.0f)};
            for (std::size_t i = 0; i < corners.size(); ++i)
                kfi.add_keyframe(Frame(corners[i], upright), static_cast<float>(i));
            std::vector<Frame> poses;
            for (std::size_t i = 0; i < kfi.number_of_keyframes(); ++i)
                poses.push_back(kfi.keyframe(i));
            const std::vector<vec3> stroke = {vec3(0.0f, 0.0f, 10.0f), vec3(10.0f, 0.0f, 10.0f)};

            const int rates[] = {15, 30, 60, 120, 240, 60, 60};
            const float speeds[] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 2.0f};
            std::vector<float> reference;
            std::vector<vec3> reference_targets;
            float drift = 0.0f;
            float aim_drift = 0.0f;
            for (std::size_t s = 0; s < 7; ++s) {
                kfi.set_frame_rate(rates[s]);
                kfi.set_interpolation_speed(speeds[s]);
                const std::vector<float> fractions =
                        builder.played_fractions(0, static_cast<int>(poses.size()) - 1);
                require(fractions.size() == poses.size(),
                        "the played fractions do not cover the path");
                require(close_to(fractions.front(), 0.0f, 1e-5f) &&
                                close_to(fractions.back(), 1.0f, 1e-5f),
                        "the played fractions do not run from the path's start to its end");
                for (std::size_t i = 1; i < fractions.size(); ++i)
                    require(fractions[i] > fractions[i - 1],
                            "the played fractions do not rise along the path");

                std::vector<vec3> targets;
                builder.aim_frames(walk, poses, stroke, fractions, targets);
                require(targets.size() == poses.size(), "the aim dropped a pose");
                if (reference.empty()) {
                    reference = fractions;
                    reference_targets = targets;
                    continue;
                }
                for (std::size_t i = 0; i < targets.size(); ++i) {
                    drift = std::max(drift, std::fabs(fractions[i] - reference[i]));
                    aim_drift = std::max(aim_drift, distance(targets[i], reference_targets[i]));
                }
            }
            // Measured: at worst 0.008 units of this 10-unit stroke between 15 and 240 frames per
            // second, and under 0.003 from 60 up, which is a pixel on screen. What is left is the
            // sampled curve cutting across its own bends - the finer the samples, the longer the
            // curve they draw - and not the pose-to-sample matching the measurement used to do.
            if (aim_drift >= 0.02f || drift >= 2e-3f)
                LOG(WARNING) << "aim drift " << aim_drift << " units of the stroke, fraction drift "
                             << drift;
            require(aim_drift < 0.02f && drift < 2e-3f,
                    "the aim follows the interpolator's sampling density");

            // The measure is the driven curve and not the segments between the poses: the sharp
            // detour makes the two disagree.
            const std::vector<float> straight = CameraPath::path_fractions(poses);
            float apart = 0.0f;
            for (std::size_t i = 0; i < reference.size(); ++i)
                apart = std::max(apart, std::fabs(reference[i] - straight[i]));
            if (apart <= 5e-4f)
                LOG(WARNING) << "the played and straight fractions differ by " << apart;
            require(apart > 5e-4f,
                    "the aim measured the straight keyframe segments, not the played curve");
            kfi.delete_path();
        }
        {
            // A walk the user never aimed: looking along the route is the mode's default, so
            // its poses keep no target and the interpolator derives their subject.
            std::vector<vec3> aims;
            const std::vector<Frame> poses = builder.frames_of(walk, aims);
            require(!poses.empty() && aims.empty(),
                    "an unaimed walking source reported a target");
            require(same_frames(poses, builder.frames_of(walk)),
                    "reporting the aims changed the walking poses");
        }
        {
            // The same for a flight's look at the ground ahead.
            std::vector<vec3> aims;
            const std::vector<Frame> poses = builder.frames_of(flight_source, aims);
            require(!poses.empty() && aims.empty(),
                    "an unaimed flight source reported a target");
            require(same_frames(poses, builder.frames_of(flight_source)),
                    "reporting the aims changed the flight poses");
        }
        {
            std::vector<vec3> aims;
            const std::vector<Frame> poses = builder.frames_of(orbit_source, aims);
            require(!poses.empty() && aims.empty(),
                    "an orbit without traced aims reported targets it does not need");
        }
        {
            // Tuning the spacing resamples the path as it is played: the poses are spread at equal
            // distance along the curve between its first and last pose, and those two stay put.
            const quat upright(vec3(0.0f, 1.0f, 0.0f), 0.0f);
            std::vector<Frame> straight;
            for (int i = 0; i <= 10; ++i)
                straight.emplace_back(vec3(static_cast<float>(i) * 0.5f, 0.0f, 0.0f), upright);
            const std::vector<Frame> respaced = CameraPath::resample_curve(straight, 1.0f);
            require(respaced.size() == 6,
                    "a 5-unit path at a 1-unit spacing did not give six poses");
            require(close_to(respaced.front().position(), straight.front().position()) &&
                            close_to(respaced.back().position(), straight.back().position()),
                    "a respacing moved an end of the path");
            for (std::size_t i = 1; i < respaced.size(); ++i) {
                require(close_to(distance(respaced[i].position(), respaced[i - 1].position()),
                                 1.0f, 1e-4f),
                        "a respaced path is not equally spaced");
            }

            // The distance is measured along the curve, so a bend is followed instead of cut and
            // the path still ends where it ended.
            const std::vector<Frame> corner = {Frame(vec3(0, 0, 0), upright),
                                               Frame(vec3(2, 0, 0), upright),
                                               Frame(vec3(2, 2, 0), upright)};
            const std::vector<Frame> bent = CameraPath::resample_curve(corner, 1.0f);
            require(bent.size() == 5, "a bent path was not measured along its length");
            require(close_to(bent.front().position(), vec3(0, 0, 0)) &&
                            close_to(bent.back().position(), vec3(2, 2, 0)),
                    "a respacing moved an end of the bent path");
            require(close_to(bent[2].position(), vec3(2, 0, 0)),
                    "the pose at the bend did not stay on the path");

            // The two poses a respacing keeps are the first and last element of the path: appending
            // one makes it the new back keyframe, exactly as a vector's last element is the one
            // appended.
            std::vector<Frame> extended = straight;
            extended.emplace_back(vec3(5.0f, 3.0f, 0.0f), upright);
            const std::vector<Frame> respaced_extended =
                    CameraPath::resample_curve(extended, 1.0f);
            require(close_to(respaced_extended.front().position(), extended.front().position()) &&
                            close_to(respaced_extended.back().position(), extended.back().position()),
                    "a respacing did not keep the first and last pose of the path");
            require(respaced_extended.size() > 2 &&
                            close_to(respaced_extended.back().position(), vec3(5.0f, 3.0f, 0.0f)),
                    "the appended pose is not the back keyframe the respacing keeps");

            // The camera keeps turning the way it travelled: a pose between two others carries the
            // orientation between theirs.
            const std::vector<Frame> turning = {
                    Frame(vec3(0, 0, 0), upright),
                    Frame(vec3(4, 0, 0), quat(vec3(0, 1, 0), 1.57079633f))};
            const std::vector<Frame> half_turned = CameraPath::resample_curve(turning, 2.0f);
            require(half_turned.size() == 3, "a two-pose path at half its length gave no middle pose");
            require(close_to(half_turned[1].orientation() * vec3(0, 0, 1),
                             vec3(0.7071068f, 0.0f, 0.7071068f), 1e-3f),
                    "a respaced pose did not keep the orientation the curve had there");
        }
        {
            std::vector<vec3> aims;
            const std::vector<Frame> poses = builder.frames_of(aimed_walk, aims);
            require(aims.size() == poses.size() && !aims.empty(),
                    "a traced aim was not reported as a target per pose");
            require(close_to(aims.front(), aimed_walk.aims.front(), 1e-4f) &&
                    close_to(aims.back(), aimed_walk.aims.back(), 1e-4f),
                    "the reported aims are not the traced aim stroke");
            require(on_its_ray(poses, aims),
                    "a re-aimed walking pose is not on its target's ray");
            require(!same_frames(poses, builder.frames_of(walk)),
                    "the traced aim did not turn the walking poses");
        }
    });
}
