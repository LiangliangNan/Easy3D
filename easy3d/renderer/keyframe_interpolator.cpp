/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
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

#include <easy3d/renderer/keyframe_interpolator.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <limits>
#include <stdexcept>
#include <cmath>
#include <iomanip>
#include <sstream>

#include <easy3d/renderer/frame.h>
#include <easy3d/renderer/drawable_lines.h>
#include <easy3d/renderer/drawable_triangles.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/renderer/camera.h>   // for drawing the camera path drawables
#include <easy3d/core/mat.h>
#include <easy3d/core/spline_curve_fitting.h>
#include <easy3d/core/spline_curve_interpolation.h>
#include <easy3d/util/string.h>  // for formatting time string


namespace easy3d {

    namespace {

        // Natural cubic spline over unique points plus an implicit return to the first point.
        // The cyclic tridiagonal system is solved with a Sherman-Morrison correction.
        class PeriodicSplineCurveInterpolation {
        public:
            void set_data(const std::vector<float> &parameters, const std::vector<vec3> &points) {
                parameters_ = parameters;
                points_ = points;
                const int count = static_cast<int>(points.size() - 1);
                intervals_.resize(static_cast<std::size_t>(count));
                slopes_.resize(static_cast<std::size_t>(count));
                for (int i = 0; i < count; ++i) {
                    intervals_[static_cast<std::size_t>(i)] =
                            parameters[static_cast<std::size_t>(i + 1)] - parameters[static_cast<std::size_t>(i)];
                    slopes_[static_cast<std::size_t>(i)] =
                            (points[static_cast<std::size_t>(i + 1)] - points[static_cast<std::size_t>(i)]) /
                            intervals_[static_cast<std::size_t>(i)];
                }

                BandMatrix<float> matrix(count, 1, 1);
                std::vector<vec3> rhs(static_cast<std::size_t>(count));
                for (int i = 0; i < count; ++i) {
                    const std::size_t index = static_cast<std::size_t>(i);
                    const std::size_t previous = static_cast<std::size_t>((i + count - 1) % count);
                    const float before = intervals_[previous];
                    const float after = intervals_[index];
                    if (i > 0)
                        matrix(i, i - 1) = before;
                    matrix(i, i) = 2.0f * (before + after);
                    if (i + 1 < count)
                        matrix(i, i + 1) = after;
                    rhs[index] = 3.0f * (slopes_[index] - slopes_[previous]);
                }

                const float closing = intervals_.back();
                const float gamma = -2.0f * closing;
                matrix(0, 0) -= gamma;
                matrix(count - 1, count - 1) -= closing * closing / gamma;
                matrix.lu_decompose();

                std::vector<float> correction_rhs(static_cast<std::size_t>(count), 0.0f);
                correction_rhs.front() = gamma;
                correction_rhs.back() = closing;
                const std::vector<float> correction = matrix.lu_solve(correction_rhs, true);

                second_.assign(static_cast<std::size_t>(count), vec3());
                for (int component = 0; component < 3; ++component) {
                    std::vector<float> values(static_cast<std::size_t>(count));
                    for (int i = 0; i < count; ++i)
                        values[static_cast<std::size_t>(i)] = rhs[static_cast<std::size_t>(i)][component];
                    const std::vector<float> solved = matrix.lu_solve(values, true);
                    const float factor = (solved.front() - 0.5f * solved.back()) /
                                         (1.0f + correction.front() - 0.5f * correction.back());
                    for (int i = 0; i < count; ++i)
                        second_[static_cast<std::size_t>(i)][component] =
                                solved[static_cast<std::size_t>(i)] - factor * correction[static_cast<std::size_t>(i)];
                }
            }

            vec3 eval(float parameter) const {
                if (parameter <= parameters_.front())
                    return points_.front();
                if (parameter >= parameters_.back())
                    return points_.back();

                const auto next = std::lower_bound(parameters_.begin() + 1, parameters_.end(), parameter);
                const std::size_t segment = static_cast<std::size_t>(next - parameters_.begin() - 1);
                if (parameter == *next)
                    return points_[segment + 1];

                const std::size_t after = (segment + 1) % second_.size();
                const float interval = intervals_[segment];
                const float offset = parameter - parameters_[segment];
                const vec3 a = (second_[after] - second_[segment]) / (3.0f * interval);
                const vec3 c = slopes_[segment] - interval * (2.0f * second_[segment] + second_[after]) / 3.0f;
                return ((a * offset + second_[segment]) * offset + c) * offset + points_[segment];
            }

        private:
            std::vector<float> parameters_;
            std::vector<vec3> points_;
            std::vector<float> intervals_;
            std::vector<vec3> slopes_;
            std::vector<vec3> second_;
        };


        // The focus heuristics below are stated in degrees, the numbers people juggle.
        const float kDegToRad = 0.017453292519943295f;

    }


    KeyframeInterpolator::KeyframeInterpolator(Frame *frame)
            : frame_(frame)
            , fps_(30)
            , interpolation_method_(INTERPOLATION)
            , speed_profile_(RAMP_CRUISE_RAMP)
            , interpolation_speed_(1.0f)
            , interpolation_started_(false)
            , last_stopped_index_(0)
            , pathIsValid_(false)
    {
    }


    KeyframeInterpolator::~KeyframeInterpolator() {
        stop_interpolation(); // join the playback thread before the path and the frame go away
        delete_path();
    }


    bool KeyframeInterpolator::add_keyframe(const Frame &frame) {
        // interval of each consecutive keyframes is 1.0 sec.
        float time = 0.0f;
        if (keyframes_.empty())
            time = 0.0;
        else
            time = keyframes_.back().time() + 1.0f;

        return add_keyframe(frame, time);
    }


    bool KeyframeInterpolator::add_keyframe(const Frame &frame, float time) {
        if ((!keyframes_.empty()) && (keyframes_.back().time() >= time)) {
            LOG(ERROR) << "time is not monotone";
            return false;
        }
        else {
            // detect and eliminate duplicated camera positions
            if (!keyframes_.empty()) {
                const float sd = distance2(keyframes_.back().position(), frame.position());
                if (sd < epsilon_sqr<float>()) {
                    LOG(WARNING) << "could not add keyframe: camera position too close to the previous one (distance: "
                                 << std::sqrt(sd) << ")";
                    return false;
                }
            }

            keyframes_.emplace_back(frame, time);
            pathIsValid_ = false;
            last_stopped_index_ = 0;
            playback_elapsed_ = 0.0f;
            stop_interpolation();
            return true;
        }
    }


    bool KeyframeInterpolator::add_keyframe(const Frame &frame, const vec3 &target, float time) {
        if (!add_keyframe(frame, time))
            return false;
        keyframes_.back().set_target(target);
        return true;
    }


    void KeyframeInterpolator::delete_last_keyframe() {
        stop_interpolation();
        if (keyframes_.empty())
            return;
        keyframes_.pop_back();
        pathIsValid_ = false;
        last_stopped_index_ = 0;
        playback_elapsed_ = 0.0f;
    }


    bool KeyframeInterpolator::replace_keyframes(const std::vector<Frame> &frames,
                                                 const std::vector<float> &times,
                                                 const std::vector<float> &dwells) {
        if (frames.size() != times.size() || dwells.size() > frames.size())
            return false;
        // A replacement may arrive in any order (an edited or loaded path is re-ordered by the
        // caller), but a non-finite time cannot be compared at all and would poison the
        // arc-length table.
        for (std::size_t i = 0; i < times.size(); ++i) {
            if (!std::isfinite(times[i])) {
                LOG(ERROR) << "keyframe time " << i << " is not a finite number";
                return false;
            }
        }
        std::vector<Keyframe> replacement;
        replacement.reserve(frames.size());
        for (std::size_t i = 0; i < frames.size(); ++i) {
            replacement.emplace_back(frames[i], times[i]);
            if (i < dwells.size())
                replacement.back().set_dwell_time(dwells[i]);
        }
        stop_interpolation();
        keyframes_ = std::move(replacement);
        interpolated_path_.clear();
        pathIsValid_ = false;
        last_stopped_index_ = 0;
        playback_elapsed_ = 0.0f;
        return true;
    }


    void KeyframeInterpolator::set_keyframe_time(std::size_t index, float t) {
        stop_interpolation();
        keyframes_.at(index).set_time(t);
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_keyframe_position(std::size_t index, const vec3& pos) {
        stop_interpolation();
        keyframes_.at(index).set_position(pos);
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_keyframe_orientation(std::size_t index, const quat& q) {
        stop_interpolation();
        keyframes_.at(index).set_orientation(q);
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_keyframe_target(std::size_t index, const vec3& target) {
        stop_interpolation();
        keyframes_.at(index).set_target(target);
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_keyframe_dwell(std::size_t index, float seconds) {
        stop_interpolation();
        keyframes_.at(index).set_dwell_time(seconds);
        pathIsValid_ = false;
    }


    float KeyframeInterpolator::keyframe_dwell(std::size_t index) const {
        return keyframes_.at(index).dwell_time();
    }


    void KeyframeInterpolator::delete_path() {
        stop_interpolation();
        keyframes_.clear();
        interpolated_path_.clear();
        pathIsValid_ = false;
        path_is_periodic_ = false;
        last_stopped_index_ = 0;
    }


    Frame KeyframeInterpolator::keyframe(std::size_t index) const {
        const Keyframe& kf = keyframes_.at(index);
        return {kf.position(), kf.orientation()};
    }


    float KeyframeInterpolator::keyframe_time(std::size_t index) const {
        return keyframes_.at(index).time();
    }


    const vec3& KeyframeInterpolator::keyframe_position(std::size_t index) const {
        return keyframes_.at(index).position();
    }


    const quat& KeyframeInterpolator::keyframe_orientation(std::size_t index) const {
        return keyframes_.at(index).orientation();
    }


    vec3 KeyframeInterpolator::keyframe_target(std::size_t index) const {
        const Keyframe &kf = keyframes_.at(index);
        if (kf.has_target())
            return kf.target();
        return resolved_targets()[index];
    }


    bool KeyframeInterpolator::keyframe_has_target(std::size_t index) const {
        return keyframes_.at(index).has_target();
    }


    float KeyframeInterpolator::duration() const {
        return last_time() - first_time();
    }


    float KeyframeInterpolator::first_time() const {
        if (keyframes_.empty())
            return 0.0f;
        return keyframes_.front().time();
    }


    float KeyframeInterpolator::last_time() const {
        if (keyframes_.empty())
            return 0.0f;
        return keyframes_.back().time();
    }


    float KeyframeInterpolator::playback_elapsed() const {
        if (!pathIsValid_ || interpolated_path_.empty())
            return 0.0f;
        return std::max(0.0f, std::min(playback_elapsed_, total_duration()));
    }


    void  KeyframeInterpolator::set_interpolation_method(Method m) {
        interpolation_method_ = m;
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_interpolation_speed(float speed) {
        if (!std::isfinite(speed) || speed<=0) throw std::invalid_argument("interpolation speed must be positive and finite");
        stop_interpolation();
        interpolation_speed_ = speed;
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_frame_rate(int fps) {
        if (fps<=0 || fps>1000) throw std::invalid_argument("interpolation frame rate must be in 1..1000");
        stop_interpolation();
        fps_ = fps;
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_path_periodic(bool periodic) {
        if (path_is_periodic_ == periodic)
            return;
        stop_interpolation();
        path_is_periodic_ = periodic;
        pathIsValid_ = false;
    }


    void KeyframeInterpolator::set_speed_profile(SpeedProfile profile) {
        if (profile == speed_profile_)
            return;
        stop_interpolation();
        speed_profile_ = profile;
        pathIsValid_ = false;   // the samples are reshaped on the next interpolate()
    }


    void KeyframeInterpolator::start_interpolation() {
        if (manual_playback_) stop_interpolation();
        manual_playback_ = false;

        if (keyframes_.empty())
            return;

        // Never run two playbacks at once: this joins a worker that is still running.
        stop_interpolation();

        if (!pathIsValid_)
            interpolate();
        if (interpolated_path_.empty())
            return;

        {
            std::lock_guard<std::mutex> lock(playback_mutex_);
            playback_stop_requested_ = false;
        }
        // all done in another thread, which stop_interpolation() interrupts and joins.
        interpolation_started_ = true;
        timer_mode_used_ = true;
        playback_thread_ = std::thread([this]() { run_playback(); });
    }


    bool KeyframeInterpolator::wait_for_next_frame(int delay_ms) {
        std::unique_lock<std::mutex> lock(playback_mutex_);
        playback_cv_.wait_for(lock, std::chrono::milliseconds(delay_ms),
                              [this]() { return playback_stop_requested_; });
        return !playback_stop_requested_;
    }


    void KeyframeInterpolator::run_playback() {
        // interval in ms (0.9 to approximately compensate the overhead of the worker thread and
        // the viewer update)
        const int delay = std::max(1, static_cast<int>(1000.0f / static_cast<float>(frame_rate()) * 0.9f));
        const float time_step = interpolation_speed() * static_cast<float>(interpolation_period()) / 1000.0f;
        const float total = total_duration();
        const int count = static_cast<int>(interpolated_path_.size());
        for (int id = last_stopped_index_; id < count; ++id) {
            if (!wait_for_next_frame(0)) { // a stop was requested before this frame
                last_stopped_index_ = id;
                break;
            }
            const auto &f = interpolated_path_[id];
            frame()->set_position_and_orientation(f.position(), f.orientation());
            playback_elapsed_ = id + 1 == count
                                ? total : std::min(static_cast<float>(id) * time_step, total);
            if (!wait_for_next_frame(delay)) { // stopped while waiting for the next frame
                last_stopped_index_ = id;
                break;
            }
            if (id == count - 1) { // reaches the end frame
                last_stopped_index_ = 0;
                playback_elapsed_ = 0.0f;
            }
            frame_interpolated.send();
        }
        interpolation_stopped.send();
        interpolation_started_ = false;
    }


    void KeyframeInterpolator::start_manual_interpolation() {
        if (timer_mode_used_) throw std::logic_error("manual interpolation requires a fresh, timer-free interpolator");
        stop_interpolation();
        if (!frame_ || keyframes_.empty()) return;
        if (!pathIsValid_) interpolate();
        if (interpolated_path_.empty()) return;
        if (last_stopped_index_ < 0 || size_t(last_stopped_index_) >= interpolated_path_.size()) last_stopped_index_=0;
        manual_playback_=true;
        interpolation_started_=true;
    }

    bool KeyframeInterpolator::advance_interpolation() {
        if (!manual_playback_ || !interpolation_started_) return false;
        if (!frame_) {stop_interpolation();return false;}
        const int index = last_stopped_index_;
        const auto& sample=interpolated_path_.at(size_t(index));
        frame_->set_position_and_orientation(sample.position(),sample.orientation());
        const float time_step = interpolation_speed() * static_cast<float>(interpolation_period()) / 1000.0f;
        const float total = total_duration();
        playback_elapsed_ = index + 1 == static_cast<int>(interpolated_path_.size())
                            ? total : std::min(static_cast<float>(index) * time_step, total);
        const bool finished=++last_stopped_index_>=int(interpolated_path_.size());
        if (finished) {
            last_stopped_index_=0;
            playback_elapsed_=0.0f;
            interpolation_started_=false;
            manual_playback_=false;
        }
        frame_interpolated.send();
        if (finished) interpolation_stopped.send();
        return true;
    }

    void KeyframeInterpolator::seek_to_keyframe(std::size_t index) {
        const Frame pose = keyframe(index);
        stop_interpolation();
        if (!frame_) return;
        if (!pathIsValid_) interpolate();
        if (interpolated_path_.empty()) return;

        float elapsed = 0.0f;
        for (std::size_t i = 0; i < index; ++i) {
            elapsed += keyframes_[i].dwell_time();
            elapsed += keyframes_[i + 1].time() - keyframes_[i].time();
        }
        const float time_step = interpolation_speed() * static_cast<float>(interpolation_period()) / 1000.0f;
        const int next = static_cast<int>(std::ceil(elapsed / time_step - 1e-5f));
        last_stopped_index_ = std::max(0, std::min(next, static_cast<int>(interpolated_path_.size()) - 1));
        playback_elapsed_ = elapsed;
        frame_->set_position_and_orientation(pose.position(), pose.orientation());
    }

    void KeyframeInterpolator::stop_interpolation() {
        // Ask the playback loop to end, then wait for it: the caller may destroy this object,
        // its frame, or its path right after, and a queued callback must not outlive them.
        {
            std::lock_guard<std::mutex> lock(playback_mutex_);
            playback_stop_requested_ = true;
        }
        playback_cv_.notify_all();
        // A stop requested from the worker itself (e.g. from a frame_interpolated slot) cannot
        // join its own thread; it only asks the loop to end.
        if (playback_thread_.joinable() && playback_thread_.get_id() != std::this_thread::get_id())
            playback_thread_.join();
        interpolation_started_ = false;
        manual_playback_ = false;
    }


    bool KeyframeInterpolator::update_cameras_drawable(TrianglesDrawable &drawable, const Camera *camera,
                                                       float camera_width, const vec4 &color) const {
        if (keyframes_.empty() || !camera || !(camera_width > 0.0f) || !std::isfinite(camera_width))
            return false;
        std::vector<vec3> points;
        std::vector<unsigned int> indices;
        append_camera_glyphs(camera_width, camera->field_of_view(),
                             static_cast<float>(camera->screen_height()) / static_cast<float>(camera->screen_width()),
                             points, indices);
        drawable.update_vertex_buffer(points);
        drawable.update_element_buffer(indices);
        drawable.set_uniform_coloring(color);
        return true;
    }


    std::size_t KeyframeInterpolator::camera_glyph_triangles() {
        // The angle only moves the glyph vertices; the triangle count is the same.
        std::vector<vec3> points;
        std::vector<unsigned int> indices;
        shape::create_camera(points, indices, 1.0f, 0.8f, 1.0f);
        return indices.size() / 3;
    }


    void KeyframeInterpolator::append_camera_glyphs(float camera_width, float fov, float aspect,
                                                    std::vector<vec3> &points,
                                                    std::vector<unsigned int> &indices) const {
        if (keyframes_.empty())
            return;
        std::vector<vec3> glyph_points;
        std::vector<unsigned int> glyph_indices;
        shape::create_camera(glyph_points, glyph_indices, camera_width, fov, aspect);
        points.reserve(points.size() + glyph_points.size() * keyframes_.size());
        indices.reserve(indices.size() + glyph_indices.size() * keyframes_.size());
        for (const auto &frame : keyframes_) {
            const mat4 m = Frame(frame.position(), frame.orientation()).matrix();
            const auto offset = static_cast<unsigned int>(points.size());
            for (const auto &p : glyph_points)
                points.push_back(m * p);
            for (auto id : glyph_indices)
                indices.push_back(offset + id);
        }
    }


    namespace {
        // Consecutive sample pairs, ready for a LinesDrawable.
        std::vector<vec3> path_segments(const std::vector<Frame> &samples) {
            std::vector<vec3> points;
            if (samples.size() < 2)
                return points;
            points.reserve((samples.size() - 1) * 2);
            for (std::size_t i = 0; i + 1 < samples.size(); ++i) {
                points.push_back(samples[i].position());
                points.push_back(samples[i + 1].position());
            }
            return points;
        }
    } // namespace


    bool KeyframeInterpolator::update_path_drawable(LinesDrawable &drawable, float thickness, const vec4 &color) {
        const std::vector<vec3> points = path_segments(interpolate());
        if (points.empty())
            return false;
        drawable.update_vertex_buffer(points);
        drawable.set_uniform_coloring(color);
        drawable.set_line_width(thickness);
        return true;
    }


    bool KeyframeInterpolator::save_keyframes(std::ostream& output) const {
        if (output.fail())
            return false;

        output << std::setprecision(std::numeric_limits<float>::max_digits10);
        output << "num_keyframes: " << keyframes_.size() << std::endl;
        output << "periodic: " << (path_is_periodic_ ? 1 : 0) << std::endl;

        for (std::size_t id = 0; id < keyframes_.size(); ++id) {
            output << "\tframe: " << id << std::endl;
            const Keyframe& kf = keyframes_[id];
            output << "\t\ttime: " << kf.time() << std::endl;
            output << "\t\tposition: " << kf.position() << std::endl;
            output << "\t\torientation: " << kf.orientation() << std::endl;
            // The dwell is written only when there is one, so a file without dwells (and every
            // file written by an older version) reads back as before.
            if (kf.dwell_time() > 0.0f)
                output << "\t\tdwell: " << kf.dwell_time() << std::endl;
            // As with the dwell, a target is written only when the path has one, so files
            // without targets (and every file written by an older version) read back as before.
            if (kf.has_target())
                output << "\t\ttarget: " << kf.target() << std::endl;
        }

        return !keyframes_.empty() && !output.fail();
    }


    bool KeyframeInterpolator::load_keyframes(std::istream& input) {
        if (input.fail())
            return false;

        // Edited paths can contain coincident poses or nonmonotone times. Parse without
        // add_keyframe() so loading preserves those states instead of shifting orientations.
        std::vector<Keyframe> loaded;
        std::string line;
        std::getline(input, line);  // Count header; legacy spellings remain readable.
        bool periodic = false;
        bool has_time = false;
        float time = 0.0f;
        float dwell = 0.0f;         // dwell of the keyframe being read
        while (std::getline(input, line)) {
            if (line.find("frame:") != std::string::npos) {
                has_time = false;
                dwell = 0.0f;
                continue;
            }
            std::istringstream stream(line);
            std::string key;
            stream >> key;
            if (key == "periodic:") {
                int value;
                if (stream >> value)
                    periodic = value != 0;
            } else if (key == "time:") {
                if (stream >> time)
                    has_time = true;
            } else if (key == "position:") {
                vec3 pos;
                if (!(stream >> pos))
                    continue;
                if (!has_time)
                    time = loaded.empty() ? 0.0f : loaded.back().time() + 1.0f;
                loaded.emplace_back(Frame(pos, quat()), time);
            } else if (key == "orientation:") {
                quat orient;
                if (!(stream >> orient) || loaded.empty())
                    continue;
                loaded.back().set_orientation(orient);
            } else if (key == "dwell:") {
                if (stream >> dwell && !loaded.empty())
                    loaded.back().set_dwell_time(dwell);
            } else if (key == "target:") {
                vec3 target;
                if (stream >> target && !loaded.empty())
                    loaded.back().set_target(target);
            }
        }

        if (loaded.empty())
            return false;
        delete_path();
        keyframes_ = std::move(loaded);
        set_path_periodic(periodic);
        return true;
    }


// Cinematic speed profile within one travel segment.
//
// A segment starts at rest if it begins at an open path's first keyframe or at one that
// holds a dwell; it ends at rest if it ends at an open path's last keyframe or at one that
// holds a dwell. A periodic path crosses its duplicated closing pose without stopping.
// Between those stops it cruises at constant speed.
//
// The speed curve is a ramp up from rest, a cruise, and a ramp down to rest. A ramp's speed
// follows 3t^2 - 2t^3 across it, which is zero and flat at both of its ends, so the speed is
// continuous where a ramp meets the cruise: no velocity step and, just as important, no
// distance jump. (The earlier trapezoid spent the same length on its deceleration ramp as on
// its acceleration ramp, although the cruise left 2.7% more of the segment to cover, so the
// camera kicked forward once on every arrival into a dwell or the path's end.)
//
// A ramp averages half the cruise speed, and every run of travel cruises at the same speed so
// one pace carries the whole video. With this shape a segment's length adds up to
// cruise * (1 - stops * kRamp / 2), where stops is how many of its ends stop, so the cruise is
// 1 / (1 - kRamp/2) segment lengths per unit travel time; a segment that stops at both ends
// gives its two ramps kRamp of the travel time between them (kRamp/2 each).
//
// The returned fraction is the portion of the segment's length covered at time fraction w
// (clamped to [0,1]).
float KeyframeInterpolator::segment_fraction(float w, bool stop_start, bool stop_end,
                                             SpeedProfile profile) {
    constexpr float kRamp = 0.18f;   // travel time spent ramping, at one stopping end

    w = std::min(1.0f, std::max(0.0f, w));
    if (w <= 0.0f)
        return 0.0f;
    if (w >= 1.0f)
        return 1.0f;

    // The alternative profile, kept for A/B comparison: one easing polynomial over the whole
    // segment, as the reference camera-path implementation does. A segment that starts and
    // ends at rest is a single smoothstep, so it never reaches a constant speed; a segment
    // with one stopping end uses the cubic whose slope is 1 at the flowing end, so the world
    // speed is continuous where a run of travel changes from passing a keyframe to stopping.
    if (profile == WHOLE_SEGMENT_EASE) {
        if (stop_start && stop_end)
            return w * w * (3.0f - 2.0f * w);   // smoothstep: f'(0) = f'(1) = 0, peak 1.5 at 1/2
        if (stop_start)
            return w * w * (2.0f - w);         // f'(0) = 0, f'(1) = 1
        if (stop_end) {
            const float v = 1.0f - w;
            return 1.0f - v * v * (2.0f - v);  // f'(0) = 1, f'(1) = 0
        }
        return w;
    }
    const int stops = (stop_start ? 1 : 0) + (stop_end ? 1 : 0);
    if (stops == 0)
        return w;   // passes at constant speed

    const float cruise = 1.0f / (1.0f - 0.5f * kRamp);   // shared by every run of travel
    const float ramp = kRamp / static_cast<float>(stops);   // one ramp's share of the travel time
    const float ramp_len = 0.5f * cruise * ramp;   // the distance one ramp covers

    // The distance covered after fraction t of a ramp: the integral of 3t^2 - 2t^3, scaled.
    const auto ramp_distance = [&](float t) {
        return ramp_len * (t * t * t - 0.5f * t * t * t * t) / 0.5f;
    };

    if (stop_start && w < ramp)
        return ramp_distance(w / ramp);
    if (stop_end && w > 1.0f - ramp)
        return 1.0f - ramp_distance((1.0f - w) / ramp);
    const float covered = stop_start ? ramp_len : 0.0f;
    const float begin = stop_start ? ramp : 0.0f;
    return covered + (w - begin) * cruise;
}


    const std::vector<Frame>& KeyframeInterpolator::interpolate() {
        if (pathIsValid_ || keyframes_.empty()) // already fitted or no keyframe
            return interpolated_path_;

        if (frame_rate() <= 0 || frame_rate() > 1000 ||
            !std::isfinite(interpolation_speed()) || interpolation_speed() <= 0)
            throw std::invalid_argument("interpolation requires frame rate 1..1000 and positive finite speed");
        const float interval = interpolation_speed() * static_cast<float>(interpolation_period()) / 1000.0f;

        // The timeline being sampled: dwell at each keyframe plus travel time to the next.
        const double count = double(total_duration()) / interval + 1;
        if (!std::isfinite(count) || count > std::numeric_limits<int>::max())
            throw std::invalid_argument("interpolation path has too many samples");

        interpolated_path_.clear();
        compute_interpolated_path(interpolated_path_, std::max(2, static_cast<int>(count)), interval);
        pathIsValid_ = true;
        last_stopped_index_ = 0;
        playback_elapsed_ = 0.0f;
        return interpolated_path_;
    }


    void KeyframeInterpolator::compute_interpolated_path(std::vector<Frame>& samples, int num_frames,
                                                         float interval) {
        const std::size_t n = keyframes_.size();
        if (n == 1) {   // only one keyframe
            LOG(INFO) << "only 1 keyframe: interpolation not possible";
            samples.emplace_back(keyframes_[0].position(), keyframes_[0].orientation());
            return;
        }

        // The timeline being sampled: dwell at each keyframe plus travel time to the next.
        const float total = total_duration();

        // Two keyframes: one straight travel between them, no spline needed.
        // Accelerate from rest at keyframe 0, cruise, decelerate to rest at keyframe 1.
        if (n == 2) {
            LOG(INFO) << "only two keyframes: linear interpolation";
            const float dwell0 = keyframes_[0].dwell_time();
            const float travel = keyframes_[1].time() - keyframes_[0].time();
            const float seg0_end = dwell0;
            const float seg1_end = seg0_end + travel;
            for (int i = 0; i < num_frames; ++i) {
                const float t_k = (i + 1 == num_frames) ? total
                                                        : std::min(static_cast<float>(i) * interval, total);
                vec3 pos;
                quat orient;
                if (t_k <= seg0_end) {
                    pos = keyframes_[0].position();
                    orient = keyframes_[0].orientation();
                } else if (t_k <= seg1_end) {
                    const float w = std::min(1.0f, (t_k - seg0_end) / travel);
                    const float eased = segment_fraction(w, true, true, speed_profile_);
                    pos = (1.0f - eased) * keyframes_[0].position() + eased * keyframes_[1].position();
                    orient = quat::slerp(keyframes_[0].orientation(), keyframes_[1].orientation(), eased);
                } else {
                    pos = keyframes_[1].position();
                    orient = keyframes_[1].orientation();
                }
                samples.emplace_back(pos, orient.normalized());
            }
            return;
        }

        quat prevQ = keyframes_.front().orientation();
        for (auto& frame : keyframes_) {
            frame.flip_if_needed(prevQ);
            prevQ = frame.orientation();
        }

        const bool closed_position = distance2(keyframes_.front().position(), keyframes_.back().position()) == 0.0f;
        const bool closed_orientation = std::abs(std::abs(quat::dot(keyframes_.front().orientation(),
                                                                  keyframes_.back().orientation())) - 1.0f) < 1e-5f;
        const bool periodic = path_is_periodic_ && interpolation_method_ == INTERPOLATION && n >= 4 &&
                              closed_position && closed_orientation;
        LOG_IF(keyframes_.size() > 1, INFO) << "interpolating " << keyframes_.size() << " keyframes...";

        // Orientation: squad tangents at every keyframe (shared by both methods).
        std::vector<quat> tangents(n);
        if (periodic) {
            const std::size_t unique = n - 1;
            for (std::size_t i = 0; i < unique; ++i) {
                const std::size_t before = (i == 0) ? unique - 1 : i - 1;
                const std::size_t after = (i + 1) % unique;
                quat center = keyframes_[i].orientation();
                quat previous = keyframes_[before].orientation();
                quat next = keyframes_[after].orientation();
                // The sequential sign pass does not constrain the wrapped predecessor.
                if (quat::dot(previous, center) < 0.0f)
                    previous.negate();
                if (quat::dot(next, center) < 0.0f)
                    next.negate();
                tangents[i] = quat::squad_tangent(previous, center, next);
            }
            tangents.back() = tangents.front();
            if (quat::dot(tangents.back(), keyframes_.back().orientation()) < 0.0f)
                tangents.back().negate();
        } else {
            for (std::size_t i = 0; i < n; ++i) {
                if (i == 0)
                    tangents[i] = keyframes_[0].orientation();
                else if (i == n - 1)
                    tangents[i] = keyframes_[n - 1].orientation();
                else
                    tangents[i] = quat::squad_tangent(
                        keyframes_[i - 1].orientation(),
                        keyframes_[i].orientation(),
                        keyframes_[i + 1].orientation());
            }
        }

        // Position fitter (method-specific).
        typedef SplineCurveInterpolation<Vec, 3, float> PosInterpFitter;
        typedef SplineCurveFitting <Vec, 3, float> PosFitFitter;
        PosInterpFitter pos_interp_fitter;
        PeriodicSplineCurveInterpolation periodic_pos_interp_fitter;
        PosFitFitter pos_fit_fitter(3, PosFitFitter::eOPEN_UNIFORM);
        const std::vector<float> length_at = length_fraction();
        if (interpolation_method_ == INTERPOLATION) {
            std::vector<vec3> positions(n);
            for (std::size_t i = 0; i < n; ++i)
                positions[i] = keyframes_[i].position();
            if (periodic)
                periodic_pos_interp_fitter.set_data(length_at, positions);
            else {
                pos_interp_fitter.set_boundary(PosInterpFitter::second_deriv, 0, PosInterpFitter::second_deriv, 0);
                pos_interp_fitter.set_points(length_at, positions);
            }
        } else {
            std::vector<vec3> positions(n);
            for (std::size_t i = 0; i < n; ++i)
                positions[i] = keyframes_[i].position();
            pos_fit_fitter.set_ctrl_points(positions);
        }

        // The look-at curve, over the same parameter as the positions: the point every keyframe
        // looks at, interpolated smoothly, so a sample can be aimed at it instead of at whatever
        // a blend of whole orientations happens to point at. (The two-keyframe path returned
        // above, and a spline needs three samples whose parameters increase.)
        bool parameters_increase = n >= 3;
        for (std::size_t i = 1; parameters_increase && i < n; ++i)
            parameters_increase = length_at[i] > length_at[i - 1];
        const bool aims_at_targets = interpolation_method_ == INTERPOLATION && parameters_increase;

        PosInterpFitter target_interp_fitter;
        PeriodicSplineCurveInterpolation periodic_target_interp_fitter;
        if (aims_at_targets) {
            const std::vector<vec3> targets = resolved_targets();
            if (periodic)
                periodic_target_interp_fitter.set_data(length_at, targets);
            else {
                target_interp_fitter.set_boundary(PosInterpFitter::second_deriv, 0,
                                                  PosInterpFitter::second_deriv, 0);
                target_interp_fitter.set_points(length_at, targets);
            }
        }

        // Turn the blended orientation the shortest way onto the interpolated look-at point.
        // Blending whole orientations has no notion of that point, so the aim leaves the subject
        // (and comes back to it) at every keyframe; aiming it keeps the subject still. Turning the
        // shortest way, rather than rebuilding the orientation from the aim and an up vector,
        // keeps the roll the blend carries, and the turn is the identity at a keyframe, so the
        // orientation recorded there is reproduced. The position is passed in because the aim is
        // measured from it; only the orientation of the sample is changed.
        const auto aim_at_target = [&](const vec3 &position, quat &orientation, float u) {
            if (!aims_at_targets)
                return;
            const vec3 aim = (periodic ? periodic_target_interp_fitter.eval(u)
                                       : target_interp_fitter.eval_f(u)) - position;
            if (length(aim) > 1e-6f)
                orientation = quat(orientation.rotate(vec3(0.0f, 0.0f, -1.0f)), aim) * orientation;
        };

        // Walk the timeline: dwell at keyframe i, then travel to keyframe i+1.
        // Each travel segment has its own speed profile: the camera accelerates from
        // rest at the path's start or after a dwell, cruises at constant speed through
        // keyframes without a dwell, and decelerates to rest at the path's end or into
        // a dwell. Intermediate keyframes within a run are passed at the cruise speed.
        samples.reserve(num_frames);
        std::size_t seg = 0;
        float seg_start = 0.0f;   // global time at the start of segment seg
        for (int k = 0; k < num_frames; ++k) {
            // The last sample lands exactly on the path's end.
            const float t_k = (k + 1 == num_frames) ? total
                                                    : std::min(static_cast<float>(k) * interval, total);

            // Advance the segment cursor while t_k is past this segment's end.
            while (seg < n) {
                const float seg_dwell = keyframes_[seg].dwell_time();
                const float seg_travel = (seg + 1 < n) ? keyframes_[seg + 1].time() - keyframes_[seg].time()
                                                       : 0.0f;
                const float seg_end = seg_start + seg_dwell + seg_travel;
                if (t_k <= seg_end)
                    break;
                seg_start = seg_end;
                ++seg;
            }

            if (seg >= n) {
                // t_k == total: end on the last keyframe, in the same pose as the last pause.
                quat orientation = keyframes_[n - 1].orientation();
                aim_at_target(keyframes_[n - 1].position(), orientation, 1.0f);
                samples.emplace_back(keyframes_[n - 1].position(), orientation.normalized());
                continue;
            }

            const float dwell_dur = keyframes_[seg].dwell_time();
            const float dwell_end = seg_start + dwell_dur;

            if (t_k <= dwell_end) {
                // Pause at keyframe seg, in the pose the travel into it ends in.
                quat orientation = keyframes_[seg].orientation();
                aim_at_target(keyframes_[seg].position(), orientation, length_at[seg]);
                samples.emplace_back(keyframes_[seg].position(), orientation.normalized());
            } else if (seg + 1 < n) {
                // Travel from keyframe seg to keyframe seg+1.
                const float travel_dur = keyframes_[seg + 1].time() - keyframes_[seg].time();
                const float w = std::min(1.0f, (t_k - dwell_end) / travel_dur);

                // Open paths stop at their ends. A periodic path passes its duplicated
                // closing keyframe at cruise speed, unless that pose explicitly dwells.
                const bool stop_start = (!periodic && seg == 0) || (keyframes_[seg].dwell_time() > 0.0f);
                const bool stop_end = (!periodic && seg + 1 == n - 1) ||
                                      (keyframes_[seg + 1].dwell_time() > 0.0f);

                // Fraction of this segment's length covered, shaped by the cinematic
                // profile: accelerate from rest at the segment's start if it is a stop,
                // decelerate to rest at its end if it is a stop.
                const float eased = segment_fraction(w, stop_start, stop_end, speed_profile_);

                // Read the position at the eased fraction of the path's LENGTH (the
                // parameter the position spline is built on), never of its time: the
                // two differ when the keyframes are not evenly spaced.
                float u = length_at[seg] + eased * (length_at[seg + 1] - length_at[seg]);
                // Land exactly on the keyframe we reach, so float rounding never leaves us short.
                // (Snapping any earlier would move the sample while its orientation stayed a hair
                // behind it, and the aim below is built from this position: that turns the camera.)
                if (w >= 1.0f)
                    u = length_at[seg + 1];

                vec3 pos;
                if (interpolation_method_ == INTERPOLATION) {
                    pos = periodic ? periodic_pos_interp_fitter.eval(u) : pos_interp_fitter.eval_f(u);
                } else {
                    pos = pos_fit_fitter.eval_f(u * static_cast<float>(n - 1));
                }

                // The orientation follows the same eased fraction as the position.
                quat orient = quat::squad(
                    keyframes_[seg].orientation(),
                    tangents[seg],
                    tangents[seg + 1],
                    keyframes_[seg + 1].orientation(),
                    eased);
                aim_at_target(pos, orient, u);

                samples.emplace_back(pos, orient.normalized());
            } else {
                // Last keyframe: only dwell remains (handled by the dwell branch above).
                quat orientation = keyframes_[seg].orientation();
                aim_at_target(keyframes_[seg].position(), orientation, length_at[seg]);
                samples.emplace_back(keyframes_[seg].position(), orientation.normalized());
            }
        }

        LOG_IF(keyframes_.size() > 2, INFO)
                        << "keyframe interpolation done: "
                        << samples.size() << " frames, "
                        << string::time(total / interpolation_speed() * 1000)
                        << " (at speed " << interpolation_speed() << "x)";
    }


    std::vector<float> KeyframeInterpolator::length_fraction() const {
        // The fraction of the path's LENGTH at which each keyframe sits: 0 at the first, 1 at
        // the last. This is the position spline's own parameter space.
        const std::size_t n = keyframes_.size();
        std::vector<float> fraction(n, 0.0f);
        if (n < 2)
            return fraction;
        float covered = 0.0f;
        for (std::size_t i = 1; i < n; ++i) {
            covered += length(keyframes_[i].position() - keyframes_[i - 1].position());
            fraction[i] = covered;
        }
        if (covered > 0.0f)
            for (auto& v : fraction)
                v /= covered;
        return fraction;
    }


    std::vector<vec3> KeyframeInterpolator::resolved_targets() const {
        const std::size_t n = keyframes_.size();
        std::vector<vec3> targets(n, vec3());
        bool every_keyframe_has_one = true;
        for (std::size_t i = 0; i < n; ++i) {
            if (keyframes_[i].has_target())
                targets[i] = keyframes_[i].target();
            else
                every_keyframe_has_one = false;
        }
        if (every_keyframe_has_one)
            return targets;

        // The direction each keyframe camera looks in.
        std::vector<vec3> forward(n);
        for (std::size_t i = 0; i < n; ++i)
            forward[i] = normalize(keyframes_[i].orientation().rotate(vec3(0.0f, 0.0f, -1.0f)));

        // Where those view rays meet, by least squares:
        //     sum_i (I - f_i f_i^T) x = sum_i (I - f_i f_i^T) p_i .
        // Rays that are all parallel (a pan) are exactly where that matrix is singular, so the
        // scale of its determinant says whether there is a point to solve for at all.
        Mat3<double> a(0.0);
        Vec<3, double> b(0.0);
        for (std::size_t i = 0; i < n; ++i) {
            const vec3 &f = forward[i];
            const vec3 &p = keyframes_[i].position();
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    const double m = (r == c ? 1.0 : 0.0) - static_cast<double>(f[r]) * static_cast<double>(f[c]);
                    a(r, c) += m;
                    b[r] += m * static_cast<double>(p[c]);
                }
            }
        }
        const double scale = (a(0, 0) + a(1, 1) + a(2, 2)) / 3.0;
        const bool solvable = scale != 0.0 &&
                              std::abs(determinant(a)) > 1e-6 * std::abs(scale) * std::abs(scale) * std::abs(scale);

        // How far in front of the camera that point sits, when it is one point every keyframe
        // looks at: the subject an orbit turns around. A subject that moves (a pan over a runner)
        // leaves each keyframe its own look-at point, at the subject's distance; parallel rays
        // leave no point at all, and then the look-at points sit at the depth the camera moves at.
        float reach = 0.0f;
        if (solvable) {
            const Vec<3, double> point = inverse(a) * b;
            const vec3 focus(point[0], point[1], point[2]);
            std::vector<float> reaches(n);
            float worst = 0.0f;
            bool converged = true;
            for (std::size_t i = 0; i < n && converged; ++i) {
                const vec3 to_focus = focus - keyframes_[i].position();
                reaches[i] = length(to_focus);
                // A keyframe sitting on the point, or looking past it, says the rays only seem
                // to meet.
                const float cosine = (reaches[i] > 1e-6f) ? dot(to_focus / reaches[i], forward[i]) : -1.0f;
                converged = cosine > 0.0f;
                if (converged)
                    worst = std::max(worst, std::acos(std::min(1.0f, cosine)));
            }
            if (converged && worst <= 1.0f * kDegToRad) {
                for (std::size_t i = 0; i < n; ++i)
                    if (!keyframes_[i].has_target())
                        targets[i] = focus;
                return targets;
            }
            if (converged) {
                std::vector<float> sorted = reaches;
                std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
                reach = sorted[sorted.size() / 2];
            }
        }
        if (!(reach > 0.0f)) {
            float covered = 0.0f;
            for (std::size_t i = 1; i < n; ++i)
                covered += distance(keyframes_[i].position(), keyframes_[i - 1].position());
            reach = (n > 1 && covered > 0.0f) ? covered / static_cast<float>(n - 1) : 1.0f;
        }

        for (std::size_t i = 0; i < n; ++i)
            if (!keyframes_[i].has_target())
                targets[i] = keyframes_[i].position() + forward[i] * reach;
        return targets;
    }


    float KeyframeInterpolator::total_duration() const {
        // Travel time between consecutive keyframes plus the dwell time of every keyframe:
        // the timeline interpolate() samples.
        float travel = 0.0f, dwell = 0.0f;
        for (std::size_t i = 0; i < keyframes_.size(); ++i) {
            dwell += keyframes_[i].dwell_time();
            if (i + 1 < keyframes_.size())
                travel += keyframes_[i + 1].time() - keyframes_[i].time();
        }
        return travel + dwell;
    }





    // \cond

    //////////// Keyframe private class implementation /////////
    KeyframeInterpolator::Keyframe::Keyframe(const Frame &fr, float t)
            : time_(t) {
        p_ = fr.position();
        q_ = fr.orientation();
    }


    void KeyframeInterpolator::Keyframe::flip_if_needed(const quat &prev) {
        if (quat::dot(prev, q_) < 0.0f)
            q_.negate();
    }

    // \endcond
}

