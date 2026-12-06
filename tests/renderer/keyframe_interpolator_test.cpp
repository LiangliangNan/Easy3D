// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>
#include <string>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <easy3d/core/types.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/keyframe_interpolator.h>
#include <easy3d/renderer/keyframe_interpolator_new.h>
#include <easy3d/renderer/manipulated_camera_frame.h>

#include "../test.h"

using namespace easy3d;
using easy3d::test::require;

namespace {

constexpr float kTolerance = 1e-4f;

bool close_to(float a, float b, float tolerance = kTolerance) { return std::abs(a - b) <= tolerance; }

bool close_to(const vec3 &a, const vec3 &b, float tolerance = kTolerance) {
    return distance(a, b) <= tolerance;
}

float angle_between(const quat &a, const quat &b) {
    return 2.0f * std::acos(std::min(1.0f, std::abs(quat::dot(a, b))));
}

// An orbit pose: on a circle of `radius` around `centre`, turning around it, rolled by
// `roll` radians about its own view direction.
Frame orbit_frame(float angle, float radius, float roll, const vec3 &centre = vec3(0.0f)) {
    const vec3 position = centre + vec3(radius * std::cos(angle), radius * std::sin(angle), 0.0f);
    const vec3 forward = normalize(centre - position);
    const vec3 right = normalize(cross(forward, vec3(0.0f, 0.0f, 1.0f)));
    const vec3 up = cross(right, forward);
    Mat3<float> basis;
    basis(0, 0) = right.x; basis(1, 0) = right.y; basis(2, 0) = right.z;
    basis(0, 1) = up.x;    basis(1, 1) = up.y;    basis(2, 1) = up.z;
    basis(0, 2) = -forward.x; basis(1, 2) = -forward.y; basis(2, 2) = -forward.z;
    quat orientation(basis);
    if (roll != 0.0f)
        orientation = quat(forward, roll) * orientation;
    return Frame(position, orientation);
}

// The angle between where a frame looks and `target`: the subject's drift across the image.
float aim_error(const Frame &frame, const vec3 &target) {
    const vec3 forward = normalize(frame.orientation().rotate(vec3(0.0f, 0.0f, -1.0f)));
    const vec3 to_target = target - frame.position();
    if (length(to_target) < 1e-6f)
        return 0.0f;
    const vec3 unit = normalize(to_target);
    // atan2 rather than acos: the sine half of the pair survives the rounding that swamps a
    // dot product of two nearly equal directions.
    return std::atan2(length(cross(forward, unit)), dot(forward, unit));
}

// How far a frame is rolled about its own view direction, against `world_up` being up.
float roll_of(const Frame &frame, const vec3 &world_up) {
    const vec3 forward = normalize(frame.orientation().rotate(vec3(0.0f, 0.0f, -1.0f)));
    const vec3 up = normalize(frame.orientation().rotate(vec3(0.0f, 1.0f, 0.0f)));
    const vec3 reference = normalize(world_up - forward * dot(world_up, forward));
    return std::atan2(dot(cross(reference, up), forward), dot(reference, up));
}

// A path along +x with one keyframe per second, all poses keeping the identity
// orientation, so a frame's position alone says where in time the camera is.
void make_path(KeyframeInterpolator &kfi, int count, float step) {
    for (int i = 0; i < count; ++i) {
        Frame frame;
        frame.set_position_and_orientation(vec3(static_cast<float>(i), 0.0f, 0.0f), quat());
        require(kfi.add_keyframe(frame, static_cast<float>(i) * step), "a keyframe was rejected");
    }
}

void make_circle_path(KeyframeInterpolator &kfi, int segments, bool close) {
    const float pi = 3.14159265358979323846f;
    Frame first;
    for (int i = 0; i < segments; ++i) {
        const float angle = 2.0f * pi * static_cast<float>(i) / static_cast<float>(segments);
        Camera camera;
        camera.set_position(vec3(10.0f * std::cos(angle), 10.0f * std::sin(angle), 0.0f));
        camera.set_up_vector(vec3(0.0f, 0.0f, 1.0f));
        camera.look_at(vec3(0.0f));
        if (i == 0)
            first = *camera.frame();
        require(kfi.add_keyframe(*camera.frame(), static_cast<float>(i)), "a circle keyframe was rejected");
    }
    if (close)
        require(kfi.add_keyframe(first, static_cast<float>(segments)), "the circle closing keyframe was rejected");
}

// The interpolated frames as positions, with the per-frame time step the samples use.
std::vector<vec3> sample_positions(KeyframeInterpolator &kfi, float &interval) {
    interval = kfi.interpolation_speed() * static_cast<float>(kfi.interpolation_period()) / 1000.0f;
    const std::vector<Frame> &frames = kfi.interpolate();
    std::vector<vec3> positions;
    positions.reserve(frames.size());
    for (const Frame &f : frames)
        positions.push_back(f.position());
    return positions;
}

// The sample at a given path time (the interpolator samples every `interval`).
vec3 position_at(const std::vector<vec3> &positions, float interval, float time) {
    const auto index = static_cast<std::size_t>(std::lround(time / interval));
    if (index >= positions.size())
        throw std::runtime_error("the path is shorter than the requested time");
    return positions[index];
}

} // namespace

int main() {
    return easy3d::test::run("keyframe interpolator", [] {
        Camera camera;
        KeyframeInterpolator kfi(camera.frame());
        // 100 fps: the samples land on the tenths of a second these checks use.
        kfi.set_frame_rate(100);

        // --- atomic editing -------------------------------------------------
        Frame first;
        first.set_position(vec3(0, 0, 0));
        Frame second;
        second.set_position(vec3(1, 0, 0));
        kfi.set_path_periodic(true);
        require(kfi.replace_keyframes({first, second, first}, {0, 2, 1}, {1, 0.5f}),
                "atomic replacement rejected an editable loaded-style path");
        require(kfi.number_of_keyframes() == 3 && kfi.keyframe_time(2) == 1 &&
                        close_to(kfi.keyframe_dwell(0), 1) && kfi.is_path_periodic(),
                "atomic replacement did not preserve times, dwells and periodicity");
        require(!kfi.replace_keyframes({first}, {0, 1}, {}),
                "atomic replacement accepted mismatched pose/time counts");
        require(kfi.number_of_keyframes() == 3,
                "a rejected atomic replacement changed the existing path");
        kfi.delete_path();

        // --- dwell time ---------------------------------------------------
        make_path(kfi, 3, 1.0f);
        float interval = 0.0f;
        std::vector<vec3> positions = sample_positions(kfi, interval);
        // 3 keyframes 1 s apart, no dwell: 2 s of travel.
        require(positions.size() == 201, "the path without dwell has the wrong sample count");
        // The camera accelerates from rest at the path's start, so it is short of the halfway
        // point at the halfway time; it must be moving and past the first keyframe.
        require(position_at(positions, interval, 0.5f).x > 0.05f &&
                        position_at(positions, interval, 0.5f).x < 0.5f,
                "the path does not move through its first segment");

        // A 1 s dwell at the middle keyframe holds its pose and lengthens the path.
        kfi.set_keyframe_dwell(1, 1.0f);
        require(close_to(kfi.keyframe_dwell(1), 1.0f), "the dwell time was not stored");
        positions = sample_positions(kfi, interval);
        require(positions.size() == 301, "the dwell time did not lengthen the path");
        for (float t = 1.0f; t <= 1.95f; t += 0.25f) {
            const float x = position_at(positions, interval, t).x;
            if (!close_to(x, 1.0f))
                throw std::runtime_error("the camera moved during a dwell (t = " + std::to_string(t) +
                                         ", x = " + std::to_string(x) + ", sample = " +
                                         std::to_string(std::lround(t / interval)) + ", n = " +
                                         std::to_string(positions.size()) + ", interval = " +
                                         std::to_string(interval) + ", t[0] = " +
                                         std::to_string(positions[0].x) + ", t[1] = " +
                                         std::to_string(positions[1].x) + ", t[100] = " +
                                         std::to_string(positions[100].x) + ")");
        }
        // The travel after the dwell starts where the keyframe is and ends on the last one.
        require(position_at(positions, interval, 2.5f).x > 1.05f,
                "the travel after a dwell does not start at the dwell's end");
        require(close_to(positions.back(), vec3(2.0f, 0.0f, 0.0f)), "the path does not end on the last keyframe");

        // Two keyframes: the end dwells hold their poses too.
        kfi.delete_path();
        make_path(kfi, 2, 1.0f);
        kfi.set_keyframe_dwell(0, 1.0f);
        kfi.set_keyframe_dwell(1, 1.0f);
        positions = sample_positions(kfi, interval);
        require(positions.size() == 301, "the two-keyframe path ignores its dwell times");

        require(close_to(position_at(positions, interval, 0.5f), vec3(0.0f, 0.0f, 0.0f)),
                "the first keyframe does not hold its pose during its dwell");
        require(close_to(position_at(positions, interval, 2.5f), vec3(1.0f, 0.0f, 0.0f)),
                "the last keyframe does not hold its pose during its dwell");

        // --- speed profile ------------------------------------------------
        // The camera runs at one constant speed, with a ramp at each end of every run of travel:
        //   - the first keyframe accelerates from rest up to that speed;
        //   - the last keyframe, and every keyframe that holds a dwell, decelerates to rest;
        //   - the keyframe after a dwell accelerates from rest again.
        // A keyframe that holds no dwell is passed at the constant speed (never a stop), and
        // every dwell is a full stop of exactly its own length.
        const auto per_frame_steps = [&](const std::vector<vec3> &samples) {
            std::vector<float> steps;
            steps.reserve(samples.size());
            for (std::size_t i = 1; i < samples.size(); ++i)
                steps.push_back(distance(samples[i], samples[i - 1]));
            return steps;
        };
        // The step covering the frame that ends at path time t (the sample index nearest t, and
        // at least 1, so t = 0 reads the very first frame's step).
        const auto step_at = [&](const std::vector<float> &steps, float t) {
            const auto index = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(t / interval)));
            if (index == 0 || index > steps.size())
                throw std::runtime_error("no frame step at path time " + std::to_string(t));
            return steps[index - 1];
        };

        // A path with a dwell at its middle keyframe: 4 keyframes 1 s apart, x = 0, 1, 2, 3,
        // and a 1 s dwell at keyframe 1 (x = 1).
        // Timeline: travel 0..1 s (x 0 -> 1), dwell 1..2 s at x = 1, travel 2..3 s (x 1 -> 2),
        // travel 3..4 s (x 2 -> 3). The keyframe at x = 2 holds no dwell, so the camera only
        // passes it. The runs of travel are 0..1 s (x 0 -> 1) and 2..4 s (x 1 -> 3).
        kfi.delete_path();
        require(kfi.number_of_keyframes() == 0, "delete_path left keyframes behind");
        make_path(kfi, 4, 1.0f);
        kfi.set_keyframe_dwell(1, 1.0f);
        positions = sample_positions(kfi, interval);
        require(positions.size() == 401, "the path with one dwell has the wrong sample count");
        {
            const std::vector<float> steps = per_frame_steps(positions);
            // The cruise speed: the pace of the first run, in its middle.
            const float cruise = step_at(steps, 0.5f);
            // The first keyframe accelerates from rest: the first frame is a small fraction of
            // the pace and every frame up to the cruise is longer than the one before it.
            if (!(step_at(steps, 0.01f) < 0.15f * cruise))
                throw std::runtime_error("the path does not start from rest (first frame " +
                                         std::to_string(step_at(steps, 0.01f)) + " against " +
                                         std::to_string(cruise) + ")");
            for (int i = 1; i <= 15; ++i) {
                const float before = step_at(steps, static_cast<float>(i - 1) / 100.0f);
                const float after = step_at(steps, static_cast<float>(i) / 100.0f);
                if (after < before - 1e-5f)
                    throw std::runtime_error("the path does not accelerate away from its first keyframe (t " +
                                             std::to_string(static_cast<float>(i) / 100.0f) + ": " +
                                             std::to_string(before) + " -> " + std::to_string(after) + ")");
            }
            // It reaches the cruise speed well before the dwell and holds it.
            for (float t : {0.3f, 0.5f, 0.7f})
                if (!close_to(step_at(steps, t), cruise, 0.05f * cruise))
                    throw std::runtime_error("the path does not cruise before the dwell (t " +
                                             std::to_string(t) + ", step " +
                                             std::to_string(step_at(steps, t)) + " against " +
                                             std::to_string(cruise) + ")");
            // Into the dwell: the frames shorten, frame by frame, to (almost) nothing.
            for (int i = 75; i < 100; ++i) {
                const float before = step_at(steps, static_cast<float>(i - 1) / 100.0f);
                const float after = step_at(steps, static_cast<float>(i) / 100.0f);
                if (after > before + 1e-4f)
                    throw std::runtime_error("the path does not decelerate into the dwell (t " +
                                             std::to_string(static_cast<float>(i) / 100.0f) + ": " +
                                             std::to_string(before) + " -> " + std::to_string(after) + ")");
            }
            if (!(step_at(steps, 0.99f) < 0.4f * cruise))
                throw std::runtime_error("the path does not come to rest at the dwell (last frame " +
                                         std::to_string(step_at(steps, 0.99f)) + " against " +
                                         std::to_string(cruise) + ")");
            // Arriving at the dwell: no frame of the run may cover much more than the run's own
            // pace. A ramp that covers a different distance than the cruise left over shows up
            // here as one long frame - the camera kicks forward on the way into the dwell - even
            // when every neighbouring frame is shorter than the one before it.
            {
                float travelled = 0.0f, worst = 0.0f;
                std::size_t moving = 0;
                for (float step : steps) {
                    if (step < 1e-4f)   // the dwell itself: the camera holds
                        continue;
                    travelled += step;
                    worst = std::max(worst, step);
                    ++moving;
                }
                const float pace = travelled / static_cast<float>(moving);
                if (worst > 1.3f * pace)
                    throw std::runtime_error("a frame covers " + std::to_string(worst / pace) +
                                             " times the pace of the travel (worst step " +
                                             std::to_string(worst) + " against " +
                                             std::to_string(pace) + "): the speed profile jumps");
            }
            // The dwell is a full stop of exactly its own length.
            for (float t = 1.0f; t <= 2.0f; t += 0.25f) {
                if (distance(position_at(positions, interval, t), vec3(1.0f, 0.0f, 0.0f)) > 1e-4f)
                    throw std::runtime_error("the camera moved during the dwell (t " + std::to_string(t) + ")");
            }
            // Out of the dwell the camera accelerates from rest again, back to the same speed.
            if (!(step_at(steps, 2.01f) < 0.15f * cruise))
                throw std::runtime_error("the path does not leave the dwell from rest (first frame " +
                                         std::to_string(step_at(steps, 2.01f)) + " against " +
                                         std::to_string(cruise) + ")");
            for (int i = 201; i <= 215; ++i) {
                const float before = step_at(steps, static_cast<float>(i - 1) / 100.0f);
                const float after = step_at(steps, static_cast<float>(i) / 100.0f);
                if (after < before - 1e-5f)
                    throw std::runtime_error("the path does not accelerate out of the dwell (t " +
                                             std::to_string(static_cast<float>(i) / 100.0f) + ": " +
                                             std::to_string(before) + " -> " + std::to_string(after) + ")");
            }
            // The keyframe at x = 2 holds no dwell: it is passed at the cruise speed, so the
            // frames either side of it are at the pace and the one that crosses it is not short.
            for (float t : {2.5f, 3.1f})
                if (!close_to(step_at(steps, t), cruise, 0.05f * cruise))
                    throw std::runtime_error("the path does not pass a keyframe without a dwell at its cruise "
                                             "speed (t " + std::to_string(t) + ", step " +
                                             std::to_string(step_at(steps, t)) + " against " +
                                             std::to_string(cruise) + ")");
            if (!(step_at(steps, 3.0f) > 0.9f * cruise))
                throw std::runtime_error("the path stops at a keyframe that holds no dwell (step " +
                                         std::to_string(step_at(steps, 3.0f)) + " against " +
                                         std::to_string(cruise) + ")");
            // The last keyframe decelerates to rest.
            if (!(step_at(steps, 3.99f) < 0.4f * cruise))
                throw std::runtime_error("the path does not end at rest (last frame " +
                                         std::to_string(step_at(steps, 3.99f)) + " against " +
                                         std::to_string(cruise) + ")");
            require(close_to(positions.back().x, 3.0f), "the path does not end on the last keyframe");
        }

        // A path with no dwell at all: one run of travel, so the camera accelerates once at the
        // start, cruises the whole way and decelerates once into the last keyframe.
        kfi.delete_path();
        make_path(kfi, 4, 1.0f);    // x = 0, 1, 2, 3 over 3 s, no dwell
        positions = sample_positions(kfi, interval);
        {
            const std::vector<float> steps = per_frame_steps(positions);
            const float cruise = step_at(steps, 1.5f);
            if (!(step_at(steps, 0.01f) < 0.15f * cruise && step_at(steps, 2.99f) < 0.4f * cruise))
                throw std::runtime_error("the path without dwells does not start and end at rest (first " +
                                         std::to_string(step_at(steps, 0.01f)) + ", last " +
                                         std::to_string(step_at(steps, 2.99f)) + " against " +
                                         std::to_string(cruise) + ")");
            // The keyframes in between hold no dwell and are passed at the cruise speed.
            for (float t : {1.25f, 1.5f, 1.75f})
                if (!close_to(step_at(steps, t), cruise, 0.05f * cruise))
                    throw std::runtime_error("the path without dwells does not cruise past its keyframes (t " +
                                             std::to_string(t) + ", step " +
                                             std::to_string(step_at(steps, t)) + " against " +
                                             std::to_string(cruise) + ")");
            require(close_to(positions.back().x, 3.0f), "the path without dwells does not end on the last keyframe");
        }

        // Every keyframe holding a dwell: each stretch is its own run, so the camera comes to
        // rest at every keyframe and accelerates out of it again.
        kfi.delete_path();
        make_path(kfi, 4, 1.0f);
        for (std::size_t i = 0; i < kfi.number_of_keyframes(); ++i)
            kfi.set_keyframe_dwell(i, 0.5f);
        positions = sample_positions(kfi, interval);
        {
            const std::vector<float> steps = per_frame_steps(positions);
            // Timeline: dwell 0..0.5, travel 0.5..1.5, dwell 1.5..2.0, travel 2.0..3.0, ...
            // The cruise of the first stretch is at its middle.
            const float cruise = step_at(steps, 1.0f);
            for (float t : {0.51f, 1.49f, 2.01f, 2.99f})
                if (!(step_at(steps, t) < 0.4f * cruise))
                    throw std::runtime_error("a stretch between two dwells does not start and end at rest (t " +
                                             std::to_string(t) + ", step " +
                                             std::to_string(step_at(steps, t)) + " against " +
                                             std::to_string(cruise) + ")");
            if (!close_to(step_at(steps, 1.0f), cruise, 0.05f * cruise))
                throw std::runtime_error("a stretch between two dwells does not cruise in its middle (step " +
                                         std::to_string(step_at(steps, 1.0f)) + " against " +
                                         std::to_string(cruise) + ")");
        }

        // --- the switchable whole-segment ease ------------------------------
        // The default is still ramp-cruise-ramp, so every check above holds: the switch only
        // re-shapes the same timeline into the reference implementation's easing - one
        // polynomial over a stop-to-stop segment, no cruise plateau, 1.5x the mean speed in
        // the middle. This is the A/B comparison, not a second default.
        kfi.delete_path();
        require(kfi.speed_profile() == KeyframeInterpolator::RAMP_CRUISE_RAMP,
                "the default speed profile is not ramp-cruise-ramp");
        make_path(kfi, 2, 1.0f);   // x = 0 -> 1 over 1 s, at rest at both ends
        const std::vector<vec3> plain = sample_positions(kfi, interval);
        kfi.set_speed_profile(KeyframeInterpolator::WHOLE_SEGMENT_EASE);
        require(kfi.speed_profile() == KeyframeInterpolator::WHOLE_SEGMENT_EASE,
                "the whole-segment ease was not stored");
        const std::vector<vec3> eased = sample_positions(kfi, interval);
        {
            // The profile changed, so the cached path was rebuilt: same timeline, same ends.
            require(eased.size() == plain.size(),
                    "changing the speed profile changed the sample count");
            require(close_to(eased.front().x, 0.0f) && close_to(eased.back().x, 1.0f),
                    "the whole-segment ease does not start and end on its keyframes");
            const std::vector<float> steps = per_frame_steps(eased);
            const float mean = 1.0f / static_cast<float>(steps.size());
            const float middle = step_at(steps, 0.5f);
            // A smoothstep: at rest at both ends, peaking at 1.5x the mean speed halfway.
            if (!(step_at(steps, 0.02f) < 0.2f * mean && step_at(steps, 0.98f) < 0.2f * mean))
                throw std::runtime_error("the whole-segment ease does not start and end at rest");
            if (std::abs(middle / mean - 1.5f) > 0.03f)
                throw std::runtime_error("the whole-segment ease does not peak at 1.5x the mean speed (peak " +
                                         std::to_string(middle / mean) + ")");
            // No plateau: a quarter and three quarters of the way in it is still well below
            // the middle, where ramp-cruise-ramp would already be holding one speed.
            if (!(step_at(steps, 0.25f) < 0.8f * middle && step_at(steps, 0.75f) < 0.8f * middle))
                throw std::runtime_error("the whole-segment ease reaches a constant speed");
        }

        // A run of travel: passing a keyframe hands over from one segment to the next. The
        // whole-segment ease leaves both at one segment length per travel time, so the speed
        // is continuous there; the ramp profile's cruise is 1/(1 - kRamp/2) lengths per travel
        // time, so it steps up by ~10% where a pass-through segment meets a decelerating one.
        kfi.set_speed_profile(KeyframeInterpolator::RAMP_CRUISE_RAMP);
        kfi.delete_path();
        make_path(kfi, 4, 1.0f);   // x = 0, 1, 2, 3 over 3 s, no dwell
        const std::vector<vec3> cruised = sample_positions(kfi, interval);
        const std::vector<float> cruise_steps = per_frame_steps(cruised);
        kfi.set_speed_profile(KeyframeInterpolator::WHOLE_SEGMENT_EASE);
        const std::vector<vec3> swept = sample_positions(kfi, interval);
        const std::vector<float> smooth_steps = per_frame_steps(swept);
        for (float t : {1.0f, 2.0f}) {   // the two pass-through keyframes
            // The step that lands on the keyframe against the first step after it.
            const auto jump = [&](const std::vector<float> &steps) {
                return std::abs(step_at(steps, t + interval) / step_at(steps, t) - 1.0f);
            };
            const float smooth_jump = jump(smooth_steps);
            const float ramp_jump = jump(cruise_steps);
            if (smooth_jump > 0.02f)
                throw std::runtime_error("the whole-segment ease steps in speed at the keyframe at t " +
                                         std::to_string(t) + " (" + std::to_string(smooth_jump) + ")");
            if (!(ramp_jump > 3.0f * smooth_jump))
                throw std::runtime_error("the profiles do not differ at the pass-through keyframe at t " +
                                         std::to_string(t));
        }
        kfi.set_speed_profile(KeyframeInterpolator::RAMP_CRUISE_RAMP);

        // --- continuity along a many-keyframe path -------------------------
        // A path like a real recording (19 keyframes, ~730 units apart, turning 3-11 degrees
        // at each keyframe) must be sampled smoothly: no sample may be far from its
        // neighbor, and the camera must not jump back towards the previous keyframe at a
        // segment boundary. This is the "video jumps to an earlier view at every keyframe"
        // report, which a per-segment sampling parameter produces.
        kfi.delete_path();
        const float step = 730.0f;
        const float radius = 5000.0f;
        const int count = 19;
        for (int i = 0; i < count; ++i) {
            const float angle = static_cast<float>(i) / static_cast<float>(count - 1) * 3.0f;
            Frame frame;
            frame.set_position_and_orientation(
                    vec3(radius * std::sin(angle), 1440.0f, radius * std::cos(angle)), quat());
            require(kfi.add_keyframe(frame, static_cast<float>(i) * step / 730.0f),
                    "a keyframe of the long path was rejected");
        }
        {
            positions = sample_positions(kfi, interval);
            // The path is ~13 100 units long over 18 seconds; at 100 fps a sample covers ~7
            // units at constant speed; EASE_IN_OUT peaks at twice the pace it averages (the
            // camera is at rest at both ends, so it may cover ~14 units) and CINEMATIC's
            // stronger ease peaks at 2.69x (~19 units).
            // The threshold is relative to the pace the path's own samples have, so it does
            // not depend on how many samples the recording happens to use.
            // A sample that lands on the path's end holds there (the last frame and the curve's
            // own rounding), so it is not a jump: the steps are measured up to the arrival.
            float worst = 0.0f, length = 0.0f;
            std::size_t moving = 0;
            for (std::size_t i = 1; i < positions.size(); ++i) {
                const float d = distance(positions[i], positions[i - 1]);
                if (d < 1e-3f)
                    continue;
                worst = std::max(worst, d);
                length += d;
                ++moving;
            }
            const float mean = length / static_cast<float>(moving);
            if (worst >= 8.0f * mean) {
                std::string msg("the sampled path jumps between frames (worst step " + std::to_string(worst) +
                                ", " + std::to_string(positions.size()) + " samples, " +
                                std::to_string(kfi.total_duration()) + " s)");
                throw std::runtime_error(msg);
            }
            // Monotone progress along the path: the camera never goes back. A step is compared
            // over a span long enough to show its direction, since the eased walk barely moves
            // in the two frames either side of the path's end - and a sample that lands on the
            // end (the last frame, or the curve's own rounding) is left out: it holds, it does
            // not go back.
            for (std::size_t i = 2; i + 4 < positions.size(); ++i) {
                if (distance(positions[i + 2], positions[i]) < 1e-3f || distance(positions[i], positions[i - 2]) < 1e-3f)
                    continue;
                const vec3 back = positions[i] - positions[i - 2];
                const vec3 ahead = positions[i + 2] - positions[i];
                if (!(dot(back, ahead) > 0.0f))
                    throw std::runtime_error("backwards at sample " + std::to_string(i) + " of " +
                                             std::to_string(positions.size()) + "), back " +
                                             std::to_string(distance(back, vec3(0.0f))) + " ahead " +
                                             std::to_string(distance(ahead, vec3(0.0f))) + " at keyframe " +
                                             std::to_string(kfi.number_of_keyframes()));
            }
        }

        // --- entering and leaving a dwell ------------------------------------
        // The sample right before a dwell holds, and the one after the dwell must leave the
        // keyframe at the path's pace: it may not jump (a "freeze then jump" reads as a cut).
        // Measured on a path shaped like domik.kf (19 keyframes 730 units apart, 24 fps, a 1 s
        // dwell at keyframe 5): 0 units for the whole dwell, then 22.95 at 6.04 s against a
        // pace of 33.55. The jump is bounded by the path's length over the video's length.
        kfi.delete_path();
        {
            const int count = 19;
            for (int i = 0; i < count; ++i) {
                const float angle = static_cast<float>(i) * 0.17f;
                Frame frame;
                frame.set_position_and_orientation(
                        vec3(5000.0f * std::sin(angle), 1440.0f, 5000.0f * std::cos(angle)), quat());
                require(kfi.add_keyframe(frame, static_cast<float>(i)), "a keyframe was rejected");
            }
            kfi.set_frame_rate(24);
            kfi.set_keyframe_dwell(5, 1.0f);
            positions = sample_positions(kfi, interval);
            const float total = kfi.total_duration();
            const int frames = static_cast<int>(positions.size());
            // The ideal pace: the path's length over the video's length.
            float length = 0.0f;
            for (std::size_t i = 1; i < positions.size(); ++i)
                length += distance(positions[i], positions[i - 1]);
            const float ideal = length / total / 24.0f;   // per frame
            // The dwell holds from t = 5 s to t = 6 s. The first frame after it may not cover
            // more than twice the path's own pace, and the next ones must be close to it.
            const int dwell_end_frame = static_cast<int>(6.0f * 24.0f);
            for (int k = dwell_end_frame; k < dwell_end_frame + 6; ++k) {
                if (k + 1 >= frames) break;
                const float step = distance(positions[k + 1], positions[k]);
                const float allowed = (k == dwell_end_frame) ? 2.0f * ideal : 1.5f * ideal;
                if (step > allowed)
                    throw std::runtime_error("the camera jumps out of a dwell (step " +
                                             std::to_string(step) + " against an ideal " +
                                             std::to_string(ideal) + ")");
            }
        }

        // --- periodic Orbit closure ------------------------------------------
        // The duplicated endpoint stays in the stored path, but the cubic spline treats the
        // unique poses cyclically: the incoming and outgoing tangents at the seam must agree.
        kfi.delete_path();
        kfi.set_frame_rate(50);
        make_circle_path(kfi, 12, true);
        positions = sample_positions(kfi, interval);
        // The open path stops at its duplicated endpoint: the camera decelerates to rest there and
        // accelerates away again, the pause a loop must not have.
        {
            const float pace = distance(positions[positions.size() / 2 + 1],
                                        positions[positions.size() / 2]);
            const float seam = distance(positions.front(), positions[1]);
            if (!(seam < 0.5f * pace))
                throw std::runtime_error("the open control path does not stop at its duplicated endpoint "
                                         "(first step " + std::to_string(seam) + " against the path's pace " +
                                         std::to_string(pace) + ")");
        }

        const float orientation_closure = std::abs(quat::dot(kfi.keyframe_orientation(0),
                                                            kfi.keyframe_orientation(kfi.number_of_keyframes() - 1)));
        require(close_to(orientation_closure, 1.0f, 1e-5f), "the circle test poses do not close orientationally");
        kfi.set_path_periodic(true);
        require(kfi.is_path_periodic(), "periodic interpolation was not enabled");
        positions = sample_positions(kfi, interval);
        const vec3 incoming = normalize(positions.back() - positions[positions.size() - 2]);
        const vec3 outgoing = normalize(positions[1] - positions.front());
        if (dot(incoming, outgoing) <= 0.999f)
            throw std::runtime_error("the periodic path still has a tangent discontinuity at its seam (dot " +
                                     std::to_string(dot(incoming, outgoing)) + ")");

        // The duplicated pose is one point on the loop, not two playback stops. Both
        // sides must keep the surrounding cruise pace instead of easing to zero twice.
        const float cruise_step = distance(positions[positions.size() / 2 + 1],
                                           positions[positions.size() / 2]);
        if (distance(positions.front(), positions[1]) < 0.75f * cruise_step ||
            distance(positions.back(), positions[positions.size() - 2]) < 0.75f * cruise_step)
            throw std::runtime_error("the periodic path still slows to a stop at its closing pose");

        const std::vector<Frame> &frames = kfi.interpolate();
        for (const Frame &frame : frames)
            require(close_to(frame.orientation().length(), 1.0f, 1e-6f),
                    "interpolation returned a non-unit orientation");
        std::vector<float> angular_steps;
        angular_steps.reserve(frames.size() - 1);
        for (std::size_t i = 1; i < frames.size(); ++i)
            angular_steps.push_back(angle_between(frames[i - 1].orientation(), frames[i].orientation()));
        std::vector<float> sorted_steps = angular_steps;
        std::sort(sorted_steps.begin(), sorted_steps.end());
        const float median_step = sorted_steps[sorted_steps.size() / 2];
        const float smallest_step = sorted_steps.front();
        const float largest_step = sorted_steps.back();
        if (smallest_step < 0.9f * median_step || largest_step > 1.1f * median_step)
            throw std::runtime_error("the periodic orbit rotation stalls or jumps at its seam (steps " +
                                     std::to_string(smallest_step) + ", " + std::to_string(median_step) +
                                     ", " + std::to_string(largest_step) + ")");
        require(close_to(std::abs(quat::dot(frames.front().orientation(), frames.back().orientation())), 1.0f, 1e-5f),
                "periodic interpolation does not close the sampled orientation");

        require(close_to(positions.front(), vec3(10.0f, 0.0f, 0.0f)) &&
                        close_to(positions.back(), vec3(10.0f, 0.0f, 0.0f)),
                "periodic interpolation moved the stored closing pose");
        for (const vec3 &position : positions) {
            const float radius = std::sqrt(position.x * position.x + position.y * position.y);
            if (std::abs(radius - 10.0f) > 0.005f)
                throw std::runtime_error("the periodic orbit is not circular (radius " +
                                         std::to_string(radius) + ")");
        }

        // A requested periodic mode is only an endpoint policy; a path without matching
        // first/last poses must fall back to exactly the ordinary open interpolation.
        kfi.delete_path();
        make_path(kfi, 5, 1.0f);
        kfi.set_path_periodic(true);
        const std::vector<vec3> requested_periodic = sample_positions(kfi, interval);
        kfi.set_path_periodic(false);
        const std::vector<vec3> open = sample_positions(kfi, interval);
        require(requested_periodic.size() == open.size(), "periodic fallback changed the sample count");
        for (std::size_t i = 0; i < open.size(); ++i) {
            if (!close_to(requested_periodic[i], open[i]))
                throw std::runtime_error("an unclosed path used periodic endpoint handling");
        }
        // --- seeking from a selected keyframe -------------------------------
        kfi.delete_path();
        kfi.set_frame_rate(100);
        make_path(kfi, 4, 1.0f);
        kfi.set_keyframe_dwell(1, 1.0f);
        // Timeline positions: keyframe 0 at 0 s, 1 at 1 s, 2 at 3 s, 3 at 4 s.
        kfi.seek_to_keyframe(2);
        require(!kfi.is_interpolation_started() && close_to(camera.position(), vec3(2.0f, 0.0f, 0.0f)) &&
                        close_to(kfi.playback_elapsed(), 3.0f),
                "seeking did not pause exactly at the selected keyframe and timeline position");
        kfi.start_manual_interpolation();
        require(kfi.advance_interpolation() && close_to(camera.position(), vec3(2.0f, 0.0f, 0.0f)) &&
                        close_to(kfi.playback_elapsed(), 3.0f),
                "resuming did not start at the selected keyframe");
        require(kfi.advance_interpolation() && camera.position().x > 2.0f,
                "resuming did not continue beyond the selected keyframe");
        kfi.stop_interpolation();
        const float paused_elapsed = kfi.playback_elapsed();
        const vec3 paused_position = camera.position();
        require(!kfi.advance_interpolation() && close_to(kfi.playback_elapsed(), paused_elapsed) &&
                        close_to(camera.position(), paused_position),
                "pausing moved the playback position");
        kfi.start_manual_interpolation();
        kfi.seek_to_keyframe(1);
        require(!kfi.is_interpolation_started() && close_to(camera.position(), vec3(1.0f, 0.0f, 0.0f)) &&
                        close_to(kfi.playback_elapsed(), 1.0f),
                "seeking during playback did not stop at the requested keyframe");

        // A keyframe need not coincide with a sample. Seeking reports its exact timeline
        // position, and playback continues at the first sample at or after it.
        kfi.delete_path();
        kfi.set_frame_rate(30);
        for (int i = 0; i < 4; ++i) {
            const float times[] = {0.0f, 0.35f, 1.11f, 1.46f};
            Frame frame;
            frame.set_position_and_orientation(vec3(static_cast<float>(i), 0.0f, 0.0f), quat());
            require(kfi.add_keyframe(frame, times[i]), "an unaligned keyframe was rejected");
        }
        kfi.seek_to_keyframe(2);
        require(close_to(camera.position(), vec3(2.0f, 0.0f, 0.0f)) &&
                        close_to(kfi.playback_elapsed(), 1.11f),
                "an unaligned keyframe seek lost its exact position");
        kfi.start_manual_interpolation();
        require(kfi.advance_interpolation() && kfi.playback_elapsed() >= 1.11f &&
                        camera.position().x >= 2.0f,
                "an unaligned seek resumed before the selected keyframe");

        kfi.delete_path();
        require(!kfi.is_path_periodic(), "delete_path kept stale periodic state");

        // Deleting from an empty path is a no-op: it must not pop a keyframe that is not there.
        kfi.delete_last_keyframe();
        Frame extra;
        extra.set_position(vec3(2.0f, 0.0f, 0.0f));
        require(kfi.add_keyframe(extra, 3.0f), "the path was unusable after deleting from an empty one");

        // A replacement may carry times in any order (an edited or loaded path), but a
        // non-finite time cannot be compared at all.
        std::vector<Frame> replacement(2);
        replacement[0].set_position(vec3(0.0f, 0.0f, 0.0f));
        replacement[1].set_position(vec3(1.0f, 0.0f, 0.0f));
        const std::vector<float> no_dwells;
        require(!kfi.replace_keyframes(replacement,
                                       {0.0f, std::numeric_limits<float>::quiet_NaN()}, no_dwells),
                "replace_keyframes() accepted a non-finite timestamp");
        require(kfi.replace_keyframes(replacement, {0.0f, 1.0f}, no_dwells),
                "replace_keyframes() rejected valid timestamps");

        // --- looking at a subject -------------------------------------------
        // The path interpolates the points the keyframes look at, and the camera's up, and
        // builds each pose from them. An orbit then keeps its subject still instead of turning
        // away from it between keyframes and back onto it at the next one.
        {
            kfi.delete_path();
            kfi.set_frame_rate(100);
            const float pi = 3.14159265358979323846f;
            const std::vector<float> failures = {0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f};
            float worst = 0.0f;
            for (float roll : failures) {   // rolls that used to make the drift worse, then better
                kfi.delete_path();
                const int count = 6;
                for (int i = 0; i < count; ++i) {
                    const float angle = 2.0f * pi * static_cast<float>(i) / static_cast<float>(count);
                    require(kfi.add_keyframe(orbit_frame(angle, 10.0f, roll), static_cast<float>(i)),
                            "an orbit keyframe was rejected");
                }
                const std::vector<Frame> &frames = kfi.interpolate();
                float dt = kfi.interpolation_speed() * static_cast<float>(kfi.interpolation_period()) / 1000.0f;
                worst = 0.0f;
                float wobble = 0.0f;
                for (const Frame &frame : frames) {
                    worst = std::max(worst, aim_error(frame, vec3(0.0f)));
                    wobble = std::max(wobble, std::abs(roll_of(frame, vec3(0.0f, 0.0f, 1.0f)) - roll));
                }
                if (worst > 2e-3f)
                    throw std::runtime_error("an orbit turns off its subject between keyframes (worst " +
                                             std::to_string(worst * 57.2957795f) + " degrees)");
                // The roll recorded on the keyframes is the roll between them, without wobble.
                if (wobble > 2e-3f)
                    throw std::runtime_error("the roll wobbles between keyframes (by " +
                                             std::to_string(wobble * 57.2957795f) + " degrees)");
                // The recorded poses are still hit exactly: only the space between them changed.
                for (int i = 0; i < count; ++i) {
                    const std::size_t index = static_cast<std::size_t>(std::lround(static_cast<float>(i) / dt));
                    const Frame recorded = kfi.keyframe(static_cast<std::size_t>(i));
                    if (!close_to(frames.at(index).position(), recorded.position(), 1e-4f) ||
                        angle_between(frames.at(index).orientation(), recorded.orientation()) > 2e-3f)
                        throw std::runtime_error("the interpolation left the pose recorded at keyframe " +
                                                 std::to_string(i));
                }
            }

            // A closed loop too: the seam must not turn away from the subject either.
            kfi.delete_path();
            const int count = 8;
            for (int i = 0; i < count; ++i) {
                const float angle = 2.0f * pi * static_cast<float>(i) / static_cast<float>(count);
                require(kfi.add_keyframe(orbit_frame(angle, 10.0f, 0.0f), static_cast<float>(i)),
                        "a periodic orbit keyframe was rejected");
            }
            require(kfi.add_keyframe(orbit_frame(0.0f, 10.0f, 0.0f), static_cast<float>(count)),
                    "the periodic orbit's closing keyframe was rejected");
            kfi.set_path_periodic(true);
            const std::vector<Frame> &loop = kfi.interpolate();
            worst = 0.0f;
            for (const Frame &frame : loop)
                worst = std::max(worst, aim_error(frame, vec3(0.0f)));
            if (worst > 2e-3f)
                throw std::runtime_error("a periodic orbit turns off its subject between keyframes (worst " +
                                         std::to_string(worst * 57.2957795f) + " degrees)");
            kfi.set_path_periodic(false);

            // A pan: every keyframe looks the same way, so the rays are parallel and there is no
            // point to derive. The aim must stay exactly on them whichever way that is solved.
            kfi.delete_path();
            const quat pan_orientation = quat(vec3(1.0f, 0.0f, 0.0f), 0.3f) *
                                         quat(vec3(0.0f, 1.0f, 0.0f), -1.2f);
            for (int i = 0; i < 5; ++i) {
                Frame frame(vec3(2.0f * static_cast<float>(i), 0.0f, 1.0f), pan_orientation);
                require(kfi.add_keyframe(frame, static_cast<float>(i)), "a pan keyframe was rejected");
            }
            const std::vector<Frame> &pan = kfi.interpolate();
            for (const Frame &frame : pan) {
                if (angle_between(frame.orientation(), pan_orientation) > 2e-3f)
                    throw std::runtime_error("a pan turned between its keyframes (" +
                                             std::to_string(angle_between(frame.orientation(), pan_orientation)) +
                                             " rad)");
            }
            kfi.delete_path();

            // Orbit and pan together over a subject that moves: the keyframes look at different
            // points, so the target of each is kept at its own keyframe, at the subject's
            // distance. The subject must stay where it was in the image, up to what a target
            // spline over a moving point can hold.
            const int mixed = 7;
            for (int i = 0; i < mixed; ++i) {
                const vec3 subject(-3.0f + static_cast<float>(i), 0.0f, 0.0f);
                const float angle = 0.9f * static_cast<float>(i);
                const float radius = 8.0f - 0.4f * static_cast<float>(i);
                const vec3 position = subject + vec3(radius * std::cos(angle), radius * std::sin(angle), 2.0f);
                const vec3 forward = normalize(subject - position);
                const vec3 right = normalize(cross(forward, vec3(0.0f, 0.0f, 1.0f)));
                const vec3 up = cross(right, forward);
                Mat3<float> basis;
                basis(0, 0) = right.x; basis(1, 0) = right.y; basis(2, 0) = right.z;
                basis(0, 1) = up.x;    basis(1, 1) = up.y;    basis(2, 1) = up.z;
                basis(0, 2) = -forward.x; basis(1, 2) = -forward.y; basis(2, 2) = -forward.z;
                require(kfi.add_keyframe(Frame(position, quat(basis)), subject, static_cast<float>(i)),
                        "a mixed orbit keyframe was rejected");
                require(close_to(kfi.keyframe_target(static_cast<std::size_t>(i)), subject, 1e-4f),
                        "a recorded target was not kept");
            }
            const std::vector<Frame> &tracked = kfi.interpolate();
            float dt = kfi.interpolation_speed() * static_cast<float>(kfi.interpolation_period()) / 1000.0f;
            float drift = 0.0f;
            for (std::size_t i = 0; i < tracked.size(); ++i) {
                const float t = static_cast<float>(i) * dt;
                drift = std::max(drift, aim_error(tracked[i], vec3(-3.0f + t, 0.0f, 0.0f)));
            }
            if (drift > 2.0e-2f)
                throw std::runtime_error("a pan over a moving subject drifts off it (worst " +
                                         std::to_string(drift * 57.2957795f) + " degrees)");

            // An explicit target aims the pose at it, is reported back, and survives a file.
            kfi.delete_path();
            const vec3 subject(-1.0f, 3.0f, 0.5f);
            for (int i = 0; i < 4; ++i) {
                const float angle = 0.5f * pi * static_cast<float>(i);
                Frame frame = orbit_frame(angle, 6.0f, 0.0f, subject);
                require(kfi.add_keyframe(frame, subject, float(i)), "a keyframe was rejected");
            }
            std::stringstream saved;
            require(kfi.save_keyframes(saved), "the path with targets could not be saved");
            require(saved.str().find("target:") != std::string::npos,
                    "a target was not written to the file");
            kfi.set_keyframe_target(2, vec3(4.0f, 0.0f, 0.0f));
            require(close_to(kfi.keyframe_target(2), vec3(4.0f, 0.0f, 0.0f), 1e-4f),
                    "set_keyframe_target() was ignored");
            std::stringstream reloaded;
            require(kfi.save_keyframes(reloaded), "the path with an edited target could not be saved");
            kfi.delete_path();
            require(kfi.load_keyframes(reloaded), "the path with targets could not be read back");
            require(close_to(kfi.keyframe_target(2), vec3(4.0f, 0.0f, 0.0f), 1e-4f),
                    "a target was lost in a save and load round trip");
            // The aim passes through the point each keyframe looks at, edited ones included.
            const std::vector<Frame> &aimed = kfi.interpolate();
            const float aim_dt = kfi.interpolation_speed() * static_cast<float>(kfi.interpolation_period()) / 1000.0f;
            for (std::size_t i = 0; i < kfi.number_of_keyframes(); ++i) {
                const std::size_t index =
                        static_cast<std::size_t>(std::lround(static_cast<float>(i) / aim_dt));
                const std::size_t sample = std::min(index, aimed.size() - 1);
                if (aim_error(aimed[sample], kfi.keyframe_target(i)) > 2e-3f)
                    throw std::runtime_error("the interpolation does not aim at the target of keyframe " +
                                             std::to_string(i));
            }

            // A keyframe that only recorded a pose still gets a target on its own view ray,
            // which is what makes an orbit recorded the plain way stay on its subject.
            kfi.delete_path();
            make_circle_path(kfi, 6, false);
            const float reach = distance(kfi.keyframe_target(0), kfi.keyframe_position(0));
            if (!(reach > 1e-3f && std::abs(reach - 10.0f) < 0.5f))
                throw std::runtime_error("a recorded pose did not get a target at the subject's distance (" +
                                         std::to_string(reach) + ")");

            // Sampling finely, the camera must turn at the same rate either side of a keyframe: a
            // pose that steps there is what a viewer sees as a shake, and a playback's own sample
            // grid would land anywhere, so the fine grid is what makes the step show.
            kfi.delete_path();
            kfi.set_frame_rate(1000);
            for (int i = 0; i < 6; ++i) {
                const float angle = 2.0f * pi * static_cast<float>(i) / 6.0f;
                require(kfi.add_keyframe(orbit_frame(angle, 10.0f, 0.5f), static_cast<float>(i)),
                        "an orbit keyframe was rejected");
            }
            {
                const std::vector<Frame> &dense = kfi.interpolate();
                float previous = -1.0f;
                float worst_step = 0.0f;
                for (std::size_t i = 0; i + 1 < dense.size(); ++i) {
                    const vec3 a = normalize(dense[i].orientation().rotate(vec3(0.0f, 0.0f, -1.0f)));
                    const vec3 b = normalize(dense[i + 1].orientation().rotate(vec3(0.0f, 0.0f, -1.0f)));
                    // From its sine and cosine: a dot product alone cannot resolve the angle
                    // between two directions a millisecond apart.
                    const float turn = std::atan2(length(cross(a, b)), dot(a, b));
                    if (previous >= 0.0f)
                        worst_step = std::max(worst_step, std::abs(turn - previous));
                    previous = turn;
                }
                if (worst_step > 5e-4f)   // 0.03 degrees per millisecond
                    throw std::runtime_error("the camera's turn rate steps at a keyframe (by " +
                                             std::to_string(worst_step * 57.2957795f) +
                                             " degrees per millisecond)");
            }

            // A pose that does not look at the target it was given is turned onto it, and a pause
            // at that keyframe pauses in the aimed pose: it must not drop back to the recorded
            // pose and turn again when the travel resumes.
            kfi.delete_path();
            kfi.set_frame_rate(30);
            const vec3 off_axis(0.5f, -0.25f, 0.0f);
            for (int i = 0; i < 4; ++i) {
                const Frame orbit = orbit_frame(0.5f * pi * static_cast<float>(i), 6.0f, 0.0f, off_axis);
                const vec3 forward = normalize(off_axis - orbit.position());
                // every pose looks 1.7 degrees away from the subject it is given
                const quat tilted = quat(normalize(cross(vec3(0.0f, 0.0f, 1.0f), forward)), 0.03f) *
                                    orbit.orientation();
                require(kfi.add_keyframe(Frame(orbit.position(), tilted), off_axis, static_cast<float>(i)),
                        "a keyframe aimed off its subject was rejected");
            }
            kfi.set_keyframe_dwell(1, 0.3f);
            {
                const std::vector<Frame> &held = kfi.interpolate();
                const float held_dt = kfi.interpolation_speed() *
                                      static_cast<float>(kfi.interpolation_period()) / 1000.0f;
                int paused = 0;
                for (std::size_t i = 0; i < held.size(); ++i) {
                    const float t = static_cast<float>(i) * held_dt;
                    if (t < 1.0f || t > 1.3f)
                        continue;
                    ++paused;
                    if (aim_error(held[i], off_axis) > 2e-3f)
                        throw std::runtime_error("the pause at a keyframe dropped back to the recorded pose");
                }
                if (paused < 3)
                    throw std::runtime_error("the pause at a keyframe was not sampled");
            }

            // A camera sitting on its own target has no aim to read: the pose must stay finite.
            kfi.delete_path();
            for (int i = 0; i < 3; ++i) {
                Frame frame(vec3(static_cast<float>(i), 0.0f, 0.0f), quat());
                require(kfi.add_keyframe(frame, frame.position(), static_cast<float>(i)),
                        "a keyframe aimed at its own position was rejected");
            }
            for (const Frame &frame : kfi.interpolate()) {
                const quat &q = frame.orientation();
                const float norm = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
                if (!std::isfinite(norm) || std::abs(norm - 1.0f) > 1e-3f)
                    throw std::runtime_error("an aim of zero produced a bad orientation");
            }

            kfi.delete_path();
            kfi.set_frame_rate(30);
        }

        // --- the ply-visualizer scheme --------------------------------------
        // KeyframeInterpolator_NEW replaces only the sampling: the keyframes, dwell, timeline
        // and sample count are the base class's. What changes is the position curve (uniform
        // Catmull-Rom), the easing (whole-segment, only where the camera rests), the
        // orientation (per-segment slerp) and the orbit rule. These pin the reference's shape
        // on the same fixtures the checks above use.
        KeyframeInterpolator_NEW newer(camera.frame());
        newer.set_frame_rate(100);
        {
            // Two keyframes 1 s apart. The reference's Catmull-Rom with clamped neighbours is
            // not the straight line the library draws (it lags, then overshoots), and
            // segmentEase() lays a smoothstep on top: rest at both ends, and 1.5 * 1.25 = 1.875
            // times the mean speed at the middle.
            make_path(newer, 2, 1.0f);
            const std::vector<vec3> samples = sample_positions(newer, interval);
            require(samples.size() == 101, "the new scheme changed the sample count");
            require(close_to(samples.front(), vec3(0.0f, 0.0f, 0.0f)) &&
                            close_to(samples.back(), vec3(1.0f, 0.0f, 0.0f)),
                    "the new scheme does not start and end on its keyframes");
            const std::vector<float> steps = per_frame_steps(samples);
            const float mean = 1.0f / static_cast<float>(steps.size());
            if (!(step_at(steps, 0.02f) < 0.25f * mean && step_at(steps, 0.98f) < 0.25f * mean))
                throw std::runtime_error("the new scheme does not rest at both ends of a move");
            const float middle = step_at(steps, 0.5f);
            if (std::abs(middle / mean - 1.875f) > 0.06f)
                throw std::runtime_error("the new scheme's peak speed is not the reference's (peak " +
                                         std::to_string(middle / mean) + " times the mean)");
        }
        {
            // Four keyframes, no dwell: one run of travel. A segment that does not rest has
            // slope 1 at both ends, so the speed carries across the pass-through keyframes
            // (the library's ramp profile steps by ~10% at each of them).
            newer.delete_path();
            make_path(newer, 4, 1.0f);
            const std::vector<vec3> samples = sample_positions(newer, interval);
            const std::vector<float> steps = per_frame_steps(samples);
            for (float t : {1.0f, 2.0f}) {
                const float ratio = step_at(steps, t + interval) / step_at(steps, t);
                if (std::abs(ratio - 1.0f) > 0.03f)
                    throw std::runtime_error("the new scheme steps in speed at the pass-through keyframe at t " +
                                             std::to_string(t) + " (ratio " + std::to_string(ratio) + ")");
            }
        }
        {
            // The reference's own orbit fixture: four poses 90 degrees apart on a circle of
            // radius 5, all looking at its centre. A spline would cut inside; the arc holds it.
            newer.delete_path();
            const float pi = 3.14159265358979323846f;
            const float radius = 5.0f;
            for (int i = 0; i < 4; ++i) {
                const float angle = 0.5f * pi * static_cast<float>(i);
                Camera orbit;
                orbit.set_position(vec3(radius * std::cos(angle), radius * std::sin(angle), 0.0f));
                orbit.set_up_vector(vec3(0.0f, 0.0f, 1.0f));
                orbit.look_at(vec3(0.0f));
                require(newer.add_keyframe(*orbit.frame(), static_cast<float>(i)),
                        "an orbit keyframe was rejected by the new scheme");
            }
            const std::vector<vec3> samples = sample_positions(newer, interval);
            float nearest = 1e9f, farthest = 0.0f;
            for (const vec3 &position : samples) {
                nearest = std::min(nearest, length(position));
                farthest = std::max(farthest, length(position));
            }
            if (nearest < radius - 1e-3f || farthest > radius + 1e-3f)
                throw std::runtime_error("the new scheme's orbit does not hold its radius (distance " +
                                         std::to_string(nearest) + " .. " + std::to_string(farthest) + ")");
        }
        {
            // The timeline is inherited: every keyframe is still hit exactly, and a dwell still
            // holds its pose. Only the shape between keyframes changed.
            newer.delete_path();
            make_path(newer, 4, 1.0f);
            newer.set_keyframe_dwell(1, 0.5f);
            const std::vector<vec3> samples = sample_positions(newer, interval);
            for (int i = 0; i < 4; ++i) {
                const float t = static_cast<float>(i) + (i > 0 ? 0.5f : 0.0f);
                require(close_to(position_at(samples, interval, t), vec3(static_cast<float>(i), 0.0f, 0.0f)),
                        "the new scheme does not land on a keyframe");
            }
            for (float t = 1.25f; t < 1.5f; t += 0.05f)
                require(close_to(position_at(samples, interval, t), vec3(1.0f, 0.0f, 0.0f)),
                        "the new scheme does not hold a dwell");
        }
        {
            // A loop is only honored for a path closed by repeating its first pose: the seam is
            // then crossed at speed instead of resting there, as the reference's `loop` does.
            newer.delete_path();
            for (int i = 0; i < 3; ++i) {
                Frame frame;
                frame.set_position_and_orientation(vec3(static_cast<float>(i), 0.0f, 0.0f), quat());
                require(newer.add_keyframe(frame, static_cast<float>(i)), "a loop keyframe was rejected");
            }
            require(newer.add_keyframe(Frame(vec3(0.0f, 0.0f, 0.0f), quat()), 3.0f),
                    "the closing keyframe was rejected");
            const std::vector<vec3> open_samples = sample_positions(newer, interval);
            const float open_seam = distance(position_at(open_samples, interval, 0.02f),
                                             position_at(open_samples, interval, 0.0f));
            newer.set_path_periodic(true);
            const std::vector<vec3> loop_samples = sample_positions(newer, interval);
            const float loop_seam = distance(position_at(loop_samples, interval, 0.02f),
                                             position_at(loop_samples, interval, 0.0f));
            if (!(loop_seam > 3.0f * open_seam))
                throw std::runtime_error("the new scheme rests at a loop's seam (steps " +
                                         std::to_string(open_seam) + ", " + std::to_string(loop_seam) + ")");
        }
    });
}
