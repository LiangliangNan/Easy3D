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


#ifndef EASY3D_RENDERER_KEYFRAME_INTERPOLATOR_NEW_H
#define EASY3D_RENDERER_KEYFRAME_INTERPOLATOR_NEW_H

#include <algorithm>
#include <cmath>
#include <vector>

#include <easy3d/renderer/keyframe_interpolator.h>


namespace easy3d {

    /**
     * \brief A KeyframeInterpolator that samples its path the way ply-visualizer
     *      (github.com/kleinicke/ply-visualizer, engine/src/film/keyframes.ts) does, for A/B
     *      comparison with KeyframeInterpolator.
     * \class KeyframeInterpolator_NEW easy3d/renderer/keyframe_interpolator_new.h
     *
     * \details Only the poses between keyframes change; a single construction changes the
     *      interpolation of an application while everything else is inherited:
     *
     *      \code
     *          kfi_.reset(new KeyframeInterpolator_NEW(camera->frame()));
     *      \endcode
     *
     *      The scheme is
     *
     *      - positions along a uniform Catmull-Rom spline read at each segment's own
     *        parameter (C1, and it can overshoot on sharp turns);
     *      - a segment eased over its whole length when the camera rests at one of its ends
     *        (a dwell there, or an open path's own end): smoothstep when both ends rest,
     *        u^2(2-u) or 1-v^2(2-v) when one does, linear when the camera flies through;
     *      - orientations a per-segment slerp, so they never overshoot but change angular
     *        speed at every keyframe;
     *      - a pure orbit swung along its arc, keeping the radius it was captured at.
     *
     *      Playback, seek, dwell, periodic paths, .kf io, the path and camera glyphs and the
     *      signals are inherited unchanged. interpolation_method() is ignored (the reference
     *      has no fitting mode) and so is set_speed_profile() (it has no ramp-cruise-ramp
     *      shape). A pose stores no look-at target and no field of view, so the target is not
     *      interpolated (the orbit centre is inferred from the two view rays) and the FOV does
     *      not animate.
     */
    class KeyframeInterpolator_NEW : public KeyframeInterpolator {
    public:
        explicit KeyframeInterpolator_NEW(Frame *frame = nullptr) : KeyframeInterpolator(frame) {}

        ~KeyframeInterpolator_NEW() override = default;

    protected:
        void compute_interpolated_path(std::vector<Frame> &samples, int num_frames, float interval) override {
            samples.clear();
            if (number_of_keyframes() == 0)
                return;

            const float total = total_duration();
            samples.reserve(num_frames);
            for (int k = 0; k < num_frames; ++k) {
                const float t = (k + 1 == num_frames) ? total
                                                      : std::min(static_cast<float>(k) * interval, total);
                samples.push_back(pose_at(t));
            }
        }

    private:
        /**
         * \brief The pose at \p time seconds along the path.
         * \details The timeline is every keyframe's dwell followed by the travel to the next
         *      keyframe, and \p time beyond the end holds the last keyframe. A periodic path
         *      must be closed by repeating its first pose as the last keyframe; the spline then
         *      wraps and the seam is crossed at speed. A path that is not closed that way, or
         *      that has fewer than four keyframes, is sampled as an open one.
         */
        Frame pose_at(float time) const {
            const std::size_t n = number_of_keyframes();
            // A loop needs a closed path of at least four poses; anything else is an open one.
            const bool wraps = is_path_periodic() && n >= 4 && closes();

            float remaining = std::max(0.0f, time);
            for (std::size_t i = 0; i < n; ++i) {
                const float dwell = std::max(0.0f, keyframe_dwell(i));
                if (remaining < dwell)
                    return {keyframe_position(i), keyframe_orientation(i).normalized()};
                remaining -= dwell;
                if (i + 1 == n)
                    break;

                const float travel = std::max(0.0f, keyframe_time(i + 1) - keyframe_time(i));
                if (remaining < travel) {
                    const float raw = travel > 0.0f ? remaining / travel : 1.0f;
                    // Ease only where the camera rests: a dwell at either end, or the open
                    // path's own ends. A dwell-0 keyframe is flown through at speed.
                    const bool ease_in = keyframe_dwell(i) > 0.0f || (i == 0 && !wraps);
                    const bool ease_out = keyframe_dwell(i + 1) > 0.0f || (!wraps && i + 1 == n - 1);
                    const float u = segment_ease(raw, ease_in, ease_out);

                    vec3 position = catmull_rom(i, u, wraps);
                    vec3 arc;
                    if (orbit_position(i, u, arc))
                        position = arc;
                    return {position,
                            quat::slerp(keyframe_orientation(i), keyframe_orientation(i + 1), u).normalized()};
                }
                remaining -= travel;
            }

            return {keyframe_position(n - 1), keyframe_orientation(n - 1).normalized()};
        }

        // ply-visualizer's segmentEase(): ease only where the camera actually rests. The
        // one-sided cubics have slope 1 at the flowing end, so the speed carries over from
        // the neighbouring segment instead of stepping.
        static float segment_ease(float u, bool ease_in, bool ease_out) {
            if (ease_in && ease_out)
                return u * u * (3.0f - 2.0f * u);   // smoothstep: f'(0) = f'(1) = 0
            if (ease_in)
                return u * u * (2.0f - u);         // f'(0) = 0, f'(1) = 1
            if (ease_out) {
                const float v = 1.0f - u;
                return 1.0f - v * v * (2.0f - v);  // f'(0) = 1, f'(1) = 0
            }
            return u;
        }

        // Uniform Catmull-Rom through the keyframe positions, read at the segment's own
        // parameter as the reference does (no arc-length reparameterization). With `loop`
        // the neighbours wrap around the repeated closing keyframe; otherwise the path's
        // ends clamp, which is what the reference's Math.max/Math.min do.
        vec3 catmull_rom(std::size_t segment, float u, bool loop) const {
            const std::size_t n = number_of_keyframes();
            const auto wrapped = [this, n](long index) -> vec3 {
                const long count = static_cast<long>(n);
                return keyframe_position(static_cast<std::size_t>((index % count + count) % count));
            };
            const vec3 p0 = loop ? wrapped(static_cast<long>(segment) - 1)
                                 : keyframe_position(segment == 0 ? 0 : segment - 1);
            const vec3 p1 = keyframe_position(segment);
            const vec3 p2 = keyframe_position(segment + 1);
            const vec3 p3 = loop ? wrapped(static_cast<long>(segment) + 2)
                                 : keyframe_position(std::min(n - 1, segment + 2));
            const float u2 = u * u;
            const float u3 = u2 * u;
            return (p1 * 2.0f + (p2 - p0) * u + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * u2 +
                    (p1 * 3.0f - p0 - p2 * 3.0f + p3) * u3) * 0.5f;
        }

        // The world-space direction a camera with this orientation looks in.
        static vec3 look_direction(const quat &orientation) {
            return orientation.rotate(vec3(0.0f, 0.0f, -1.0f));
        }

        // The reference slides a pure orbit along its arc; its keyframes store the look-at
        // target, we infer it from where the two view rays come closest (a pose has none).
        // Fills `position` and returns true only for a pure rotation about a shared point.
        bool orbit_position(std::size_t segment, float t, vec3 &position) const {
            const vec3 from = keyframe_position(segment);
            const vec3 to = keyframe_position(segment + 1);
            const vec3 view_from = look_direction(keyframe_orientation(segment));
            const vec3 view_to = look_direction(keyframe_orientation(segment + 1));
            const vec3 chord = to - from;
            const float cosine = dot(view_from, view_to);
            const float parallel = 1.0f - cosine * cosine;
            if (parallel < 1e-4f)   // (nearly) parallel views: a pan or a dolly
                return false;
            const float reach_from = (dot(chord, view_from) - cosine * dot(chord, view_to)) / parallel;
            const float reach_to = (cosine * dot(chord, view_from) - dot(chord, view_to)) / parallel;
            if (reach_from <= 0.0f || reach_to <= 0.0f)   // no shared point ahead of both
                return false;
            const vec3 center_from = from + reach_from * view_from;
            const vec3 center_to = to + reach_to * view_to;
            const float radius = 0.5f * (reach_from + reach_to);
            if (distance(center_from, center_to) > 1e-3f * radius ||
                std::abs(reach_from - reach_to) > 1e-3f * radius)
                return false;
            const vec3 offset_from = (from - center_from) / reach_from;
            const vec3 offset_to = (to - center_to) / reach_to;
            const vec3 axis = cross(offset_from, offset_to);
            const float sine = length(axis);
            if (sine < 1e-6f)   // both cameras at the same place: nothing to swing
                return false;
            const quat swing(axis / sine, std::atan2(sine, dot(offset_from, offset_to)) * t);
            position = (1.0f - t) * center_from + t * center_to +
                       swing.rotate(offset_from) * (reach_from + (reach_to - reach_from) * t);
            return true;
        }

        // The repeated closing pose that makes a path a loop.
        bool closes() const {
            const std::size_t n = number_of_keyframes();
            return distance2(keyframe_position(0), keyframe_position(n - 1)) == 0.0f &&
                   std::abs(std::abs(quat::dot(keyframe_orientation(0), keyframe_orientation(n - 1))) - 1.0f) < 1e-5f;
        }
    };

} // namespace easy3d


#endif // EASY3D_RENDERER_KEYFRAME_INTERPOLATOR_NEW_H
