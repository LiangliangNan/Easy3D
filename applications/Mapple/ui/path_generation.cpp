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

#include "../mapple_viewer.h"
#include "../keyframe_timeline.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <easy3d/renderer/camera.h>
#include "../camera_path.h"
#include <easy3d/renderer/keyframe_interpolator.h>
#include <easy3d/util/logging.h>

using namespace easy3d;

namespace {
    void capture_build_context(mapple::GeneratedPath &path, const mapple::CameraPath &camera_path, const Camera &camera) {
        path.scene_box = camera_path.scene_box();
        path.scene_radius = camera.scene_radius();
        path.view_up = camera.up_vector();
        path.has_build_context = true;
    }

    // The aim a keyframe records, read back beside the pose replace_keyframes() keeps.
    mapple::KeyframeAim recorded_aim(const KeyframeInterpolator &kfi, std::size_t index) {
        return kfi.keyframe_has_target(index)
               ? mapple::KeyframeAim(kfi.keyframe_target(index), true) : mapple::KeyframeAim();
    }

    // ---- Building the keyframe list of one edit -----------------------------
    // A path edit never edits the interpolator in place: it builds the whole list from the path as
    // it was and writes it in one go (write_camera_path). PathEdit is that list.
    struct PathEdit {
        explicit PathEdit(std::size_t old_count) : old_to_new(old_count, -1) {
            frames.reserve(old_count);
            times.reserve(old_count);
            dwells.reserve(old_count);
            aims.reserve(old_count);
        }

        std::vector<Frame> frames;
        std::vector<float> times;
        std::vector<float> dwells;
        std::vector<mapple::KeyframeAim> aims;
        std::vector<int> old_to_new; ///< Old index to new index, -1 when the pose was dropped.

        // Adds a pose the edit generates. The interpolator needs strictly increasing times, so one
        // that does not advance is nudged past the pose before it.
        int add(const Frame &frame, float time, float dwell, const mapple::KeyframeAim &aim) {
            if (!frames.empty() && time <= times.back())
                time = std::nextafter(times.back(), std::numeric_limits<float>::infinity());
            const int index = static_cast<int>(frames.size());
            frames.push_back(frame);
            times.push_back(time);
            dwells.push_back(dwell);
            aims.push_back(aim);
            return index;
        }

        // Adds `pose` in the place of keyframe `index`, which maps to it. A pose that would repeat
        // the one before it is dropped - the interpolator drops it too - and its index maps to that
        // pose.
        void keep(std::size_t index, const Frame &pose, float time, float dwell,
                  const mapple::KeyframeAim &aim) {
            if (!frames.empty() &&
                distance2(frames.back().position(), pose.position()) < epsilon_sqr<float>()) {
                old_to_new[index] = static_cast<int>(frames.size()) - 1;
                return;
            }
            old_to_new[index] = add(pose, time, dwell, aim);
        }

        // Carries keyframe `index` of the path as it was over as it is, moved by `shift`: its pose,
        // its time, its pause and the aim it records.
        void carry(const KeyframeInterpolator &kfi, std::size_t index, float time,
                   const vec3 &shift = vec3(0.0f)) {
            Frame pose = kfi.keyframe(index);
            if (shift.length2() > 0.0f)
                pose.set_position(pose.position() + shift);
            keep(index, pose, time, kfi.keyframe_dwell(index), recorded_aim(kfi, index));
        }
    };

    // Carries every keyframe a block covers over as it is: this block is not sampled.
    void keep_block(PathEdit &edit, const KeyframeInterpolator &kfi,
                    const mapple::GeneratedPath &path, float time_shift) {
        for (int i = path.first; i <= path.last; ++i) {
            const auto index = static_cast<std::size_t>(i);
            edit.carry(kfi, index, kfi.keyframe_time(index) + time_shift);
        }
    }

    // Samples `path` again from its source, writes the poses it generates into `edit` and points
    // the block at the range they cover. The keyframes the block held - the ones the user inserted
    // or moved included - are absorbed rather than carried over, which is what makes the block's
    // poses evenly spaced. `time_change` receives how much its span changed, so the keyframes after
    // it keep their travel intervals and pauses.
    // Returns false when the source builds nothing, i.e. when the settings refuse it.
    bool sample_block(PathEdit &edit, mapple::GeneratedPath &path,
                      const mapple::CameraPath &camera_path, const KeyframeInterpolator &kfi,
                      const mapple::CameraPath::Settings &settings, float time_shift,
                      float &time_change) {
        const int old_first = path.first;
        const int old_last = path.last;
        const int new_first = static_cast<int>(edit.frames.size());
        // A block that was never built covers no keyframe yet, so it has no pose time to read.
        const bool covers_keyframes = path.span() > 0;

        std::vector<vec3> source_targets;
        const std::vector<Frame> generated = camera_path.frames_of(path.source, source_targets);
        if (generated.empty())
            return false;

        // The aim a generated pose gets: the block's own (a clicked point or a traced stroke), or
        // else the nearest aim one of the block's keyframes recorded, so a picked point survives.
        std::vector<int> aimed_old;
        if (source_targets.empty()) {
            for (int i = old_first; i <= old_last; ++i) {
                if (kfi.keyframe_has_target(static_cast<std::size_t>(i)))
                    aimed_old.push_back(i);
            }
        }

        // The block's pauses carry over to the poses written in place of its keyframes.
        const bool carries_dwells = !path.pending;
        const auto dwell_count = static_cast<std::size_t>(old_last - old_first + 1);
        float base_time = covers_keyframes
                          ? kfi.keyframe_time(static_cast<std::size_t>(old_first)) + time_shift
                          : edit.frames.empty() ? 0.0f : edit.times.back() + 1.0f;
        if (!edit.frames.empty())
            base_time = std::max(base_time, edit.times.back() + 1.0f);

        // Which pose of the result each generated pose became, -1 for one that was dropped.
        std::vector<int> generated_output(generated.size(), -1);
        int first_output = -1;
        int emitted = 0;
        for (std::size_t i = 0; i < generated.size(); ++i) {
            Frame frame = generated[i];
            if (!edit.frames.empty() &&
                distance2(edit.frames.back().position(), frame.position()) < epsilon_sqr<float>()) {
                generated_output[i] = i > 0 ? generated_output[i - 1] : -1;
                continue;
            }
            const float dwell = carries_dwells && i < dwell_count
                                ? kfi.keyframe_dwell(static_cast<std::size_t>(old_first) + i) : 0.0f;
            const mapple::KeyframeAim aim =
                    source_targets.empty()
                    ? mapple::KeyframeEditor::inherited_aim(kfi, aimed_old, frame.position())
                    : mapple::KeyframeAim(source_targets[i], true);
            if (aim.set)
                frame = mapple::KeyframeEditor::aimed_at(frame, aim.point);
            generated_output[i] = edit.add(frame, base_time + static_cast<float>(emitted), dwell, aim);
            if (first_output < 0)
                first_output = generated_output[i];
            ++emitted;
        }

        // Every keyframe the block covered now points at the pose the block generates at the same
        // place of it, so the selection and the undo step keep pointing at the same part of the path.
        const int old_span = old_last - old_first;
        const int last_generated = static_cast<int>(generated.size()) - 1;
        for (int i = old_first; i <= old_last; ++i) {
            const float fraction = old_span > 0
                                   ? static_cast<float>(i - old_first) / static_cast<float>(old_span)
                                   : 0.0f;
            const int source = std::min(std::max(static_cast<int>(std::lround(
                    fraction * static_cast<float>(last_generated))), 0), last_generated);
            int output = generated_output[static_cast<std::size_t>(source)];
            if (output < 0)
                output = first_output;
            edit.old_to_new[static_cast<std::size_t>(i)] = output;
        }

        const float old_end = covers_keyframes
                              ? kfi.keyframe_time(static_cast<std::size_t>(old_last))
                              : base_time - 1.0f;
        const int block_size = static_cast<int>(edit.frames.size()) - new_first;
        const float new_end = block_size > 0 ? edit.times.back() : base_time - 1.0f;
        time_change = new_end - old_end;

        path.first = new_first;
        path.last = new_first + block_size - 1;
        path.pending = false;
        path.build_failed = false;
        path.built_settings = settings;
        return true;
    }

} // namespace

const MappleViewer::GeneratedPath *MappleViewer::latest_generated_path() const {
    return generated_paths_.empty() ? nullptr : &generated_paths_.back();
}

MappleViewer::PathTool MappleViewer::path_parameters_tool() const {
    if (path_tool_ == PathTool::GroundWalk || path_tool_ == PathTool::Flight || path_tool_ == PathTool::Orbit)
        return path_tool_;
    return generated_path_tool();
}

MappleViewer::PathTool MappleViewer::generated_path_tool() const {
    const GeneratedPath *path = latest_generated_path();
    if (!path)
        return PathTool::Off;
    switch (path->source.kind) {
        case mapple::CameraPath::Source::Kind::Walk:
            return PathTool::GroundWalk;
        case mapple::CameraPath::Source::Kind::Flight:
            return PathTool::Flight;
        case mapple::CameraPath::Source::Kind::Orbit:
            return PathTool::Orbit;
        case mapple::CameraPath::Source::Kind::None:
            break;
    }
    return PathTool::Off;
}

const char *MappleViewer::generated_path_aims() const {
    const GeneratedPath *path = latest_generated_path();
    if (!path)
        return "";
    if (!path->source.aims.empty())
        return path->source.aims.size() == 1 ? "at the clicked point" : "along the traced aims";
    switch (path->source.kind) {
        case mapple::CameraPath::Source::Kind::Walk:
            return "along the route";
        case mapple::CameraPath::Source::Kind::Flight:
            return "at the ground ahead";
        case mapple::CameraPath::Source::Kind::Orbit:
            return "at the orbit axis";
        case mapple::CameraPath::Source::Kind::None:
            break;
    }
    return "";
}

void MappleViewer::clear_generated_paths() {
    generated_paths_.clear();
}

void MappleViewer::generated_path_keyframes_changed(int index, int delta) {
    // An inserted or deleted keyframe is an ordinary keyframe: the blocks only keep their ranges
    // over the keyframes they cover. Neither a source nor a block records that one appeared or
    // disappeared, so every later edit - rebuild, height, respacing - treats it like any other.
    for (GeneratedPath &path : generated_paths_)
        path.keyframes_changed(index, delta);
}

bool MappleViewer::write_camera_path(const std::vector<Frame> &frames,
                                     const std::vector<float> &times,
                                     const std::vector<float> &dwells,
                                     const std::vector<mapple::KeyframeAim> &aims, bool periodic) {
    if (!kfi_ || frames.size() != times.size() || (!dwells.empty() && dwells.size() != frames.size()))
        return false;
    if (!aims.empty() && aims.size() != frames.size())
        return false;

    if (!kfi_->replace_keyframes(frames, times, dwells))
        return false;
    // replace_keyframes() writes poses only. Recording the aims again keeps a generated pose
    // looking where it was built to look, after a rebuild or after an undo restore.
    for (std::size_t i = 0; i < aims.size(); ++i) {
        if (aims[i].set)
            kfi_->set_keyframe_target(i, aims[i].point);
    }
    kfi_->set_path_periodic(periodic);
    return true;
}

void MappleViewer::grow_scene_radius_over_path() {
    if (!kfi_)
        return;
    float radius = camera()->scene_radius();
    for (std::size_t i = 0; i < kfi_->number_of_keyframes(); ++i)
        radius = std::max(radius, distance(camera()->scene_center(), kfi_->keyframe_position(i)));
    camera()->set_scene_radius(radius);
}

bool MappleViewer::block_ranges_valid() const {
    const int count = static_cast<int>(kfi_->number_of_keyframes());
    int cursor = 0;
    for (const GeneratedPath &path : generated_paths_) {
        if (path.first < cursor || path.first > count || path.last >= count ||
            path.last < path.first - 1) {
            LOG(ERROR) << "generated path range is no longer valid";
            return false;
        }
        cursor = path.last + 1;
    }
    return true;
}

void MappleViewer::finish_path_edit(const std::vector<Frame> &frames,
                                    const std::vector<int> &old_to_new) {
    const int old_selected = keyframe_editor_->selected();
    keyframe_editor_->set_selected(old_selected >= 0 && old_selected < static_cast<int>(old_to_new.size())
                                   ? old_to_new[static_cast<std::size_t>(old_selected)] : -1);
    if (keyframe_timeline_)
        keyframe_timeline_->invalidate();
    if (!frames.empty() && !show_camera_path_)
        set_camera_path_visible(true);
    grow_scene_radius_over_path();
    if (show_camera_path_)
        update_camera_path_guides();
    camera_path_snapshot_.from_rebuild = true;
    update();
}

bool MappleViewer::translate_path_height(const mapple::CameraPath::Settings &settings) {
    // Only a change of the eye or flight height, measured from what a built block was last given.
    float offset = 0.0f;
    bool measured = false;
    for (const GeneratedPath &path : generated_paths_) {
        // A block that was never built has no poses to move: it has to be sampled at the new
        // height, so the whole path is rebuilt instead.
        if (path.pending)
            return false;
        if (path.build_failed)
            continue;
        measured = camera_path_->height_change_offset(path.built_settings, offset);
        break;
    }
    if (!measured || kfi_->number_of_keyframes() == 0)
        return false;

    // The path moves and nothing else does: every keyframe - generated, inserted or moved - shifts
    // by the same vector along the up direction, so none stays where it was and no shape changes.
    const vec3 shift = camera_path_->ground_up_direction() * offset;
    PathEdit edit(kfi_->number_of_keyframes());
    for (std::size_t i = 0; i < kfi_->number_of_keyframes(); ++i)
        edit.carry(*kfi_, i, kfi_->keyframe_time(i), shift);
    if (!write_camera_path(edit.frames, edit.times, edit.dwells, edit.aims,
                           kfi_->is_path_periodic())) {
        LOG(ERROR) << "the moved camera path could not be written";
        return false;
    }
    for (GeneratedPath &path : generated_paths_) {
        path.built_settings = settings;
        path.build_failed = false;
    }
    finish_path_edit(edit.frames, edit.old_to_new);
    return true;
}

bool MappleViewer::respace_path(const mapple::CameraPath::Settings &settings) {
    const std::size_t old_count = kfi_->number_of_keyframes();
    // Only a change of the keyframe spacing, on a path every block has already been built for.
    for (const GeneratedPath &path : generated_paths_) {
        if (path.pending || !camera_path_->spacing_change_only(path.built_settings))
            return false;
    }
    if (old_count < 2)
        return false;

    // The curve the interpolator plays: the path as it moves, the bends a spline adds included,
    // not the strokes the blocks were built from. A path whose timing cannot be sampled is left to
    // the blocks.
    std::vector<Frame> curve;
    try {
        curve = kfi_->interpolate();
    } catch (const std::exception &error) {
        LOG(WARNING) << "the camera path could not be sampled for a spacing change: " << error.what();
        return false;
    }
    std::vector<Frame> poses = mapple::CameraPath::resample_curve(
            curve, camera_path_->keyframe_spacing_in_world_units());
    if (poses.size() < 2)
        return false;
    // The path's front and back keyframe are the first and the last of the interpolator's
    // keyframes, exactly as the first and last element of a vector are its ends: they are the two
    // a respacing leaves exactly where they are, whatever was inserted or deleted around them.
    poses.front() = kfi_->keyframe(0);
    poses.back() = kfi_->keyframe(old_count - 1);

    // A point the user picked stays with the pose nearest to it, so an aim is not lost.
    std::vector<int> aimed_old;
    for (std::size_t i = 0; i < old_count; ++i) {
        if (kfi_->keyframe_has_target(i))
            aimed_old.push_back(static_cast<int>(i));
    }

    // The path keeps its travel time and runs at one speed: the poses are equally far apart, so
    // equal intervals of time carry the camera the same distance. A pause belonged to the keyframe
    // that is gone, so the new poses have none.
    const float first_time = kfi_->first_time();
    const float span = kfi_->duration();
    const float intervals = static_cast<float>(poses.size() - 1);
    PathEdit edit(old_count);
    for (std::size_t i = 0; i < poses.size(); ++i) {
        Frame pose = poses[i];
        const mapple::KeyframeAim aim =
                mapple::KeyframeEditor::inherited_aim(*kfi_, aimed_old, pose.position());
        if (aim.set)
            pose = mapple::KeyframeEditor::aimed_at(pose, aim.point);
        edit.add(pose, first_time + span * static_cast<float>(i) / intervals, 0.0f, aim);
    }
    edit.times.front() = first_time;
    edit.times.back() = first_time + span;
    if (!write_camera_path(edit.frames, edit.times, edit.dwells, edit.aims,
                           kfi_->is_path_periodic())) {
        LOG(ERROR) << "the resampled camera path could not be written";
        return false;
    }

    // The blocks keep their place on the path, in proportion to how much of it they covered, so a
    // later height change still moves the path and a parameter change still rebuilds its stretch.
    const int old_last = static_cast<int>(old_count) - 1;
    const int new_last = static_cast<int>(edit.frames.size()) - 1;
    auto scale = [old_last, new_last](int index) {
        const double scaled = static_cast<double>(index) * new_last / old_last;
        return std::max(0, std::min(new_last, static_cast<int>(std::lround(scaled))));
    };
    for (GeneratedPath &path : generated_paths_) {
        const int first = scale(path.first);
        const int last = scale(path.last);
        path.first = std::min(first, last);
        path.last = std::max(first, last);
        path.pending = false;
        path.build_failed = false;
        path.built_settings = settings;
    }
    for (std::size_t i = 0; i < old_count; ++i)
        edit.old_to_new[i] = scale(static_cast<int>(i));
    finish_path_edit(edit.frames, edit.old_to_new);
    return true;
}

bool MappleViewer::rebuild_blocks(const mapple::CameraPath::Settings &settings) {
    const std::size_t old_count = kfi_->number_of_keyframes();
    PathEdit edit(old_count);
    std::vector<GeneratedPath> rebuilt = generated_paths_;
    // A block whose span changes shifts the times of every keyframe after it, so an untouched
    // keyframe keeps its travel interval and pause.
    float time_shift = 0.0f;
    int cursor = 0;

    for (GeneratedPath &path : rebuilt) {
        const int old_first = path.first;
        const int old_last = path.last;
        for (int i = cursor; i < old_first; ++i) {
            const auto index = static_cast<std::size_t>(i);
            edit.carry(*kfi_, index, kfi_->keyframe_time(index) + time_shift);
        }

        float time_change = 0.0f;
        if (sample_block(edit, path, *camera_path_, *kfi_, settings, time_shift, time_change)) {
            time_shift += time_change;
            capture_build_context(path, *camera_path_, *camera());
        } else if (path.pending) {
            // A block that was never built and cannot be built now is an error, not a refusal.
            LOG(ERROR) << "the generated camera path could not be built";
            return false;
        } else {
            // The settings were refused (a zero height, too few orbit poses): the block keeps the
            // keyframes it has and remembers the refusal, so moving an unrelated control does not
            // retry - and warn - on every frame.
            keep_block(edit, *kfi_, path, time_shift);
            path.first = static_cast<int>(edit.frames.size()) - (old_last - old_first + 1);
            path.last = static_cast<int>(edit.frames.size()) - 1;
            path.built_settings = settings;
            path.build_failed = true;
        }
        cursor = old_last + 1;
    }

    for (int i = cursor; i < static_cast<int>(old_count); ++i) {
        const auto index = static_cast<std::size_t>(i);
        edit.carry(*kfi_, index, kfi_->keyframe_time(index) + time_shift);
    }

    // One orbit that covers the whole path is a closed loop: its last pose repeats its first.
    const bool periodic = rebuilt.size() == 1 &&
                          rebuilt.front().source.kind == mapple::CameraPath::Source::Kind::Orbit &&
                          rebuilt.front().first == 0 &&
                          rebuilt.front().last == static_cast<int>(edit.frames.size()) - 1;
    if (!write_camera_path(edit.frames, edit.times, edit.dwells, edit.aims, periodic)) {
        LOG(ERROR) << "the regenerated camera path could not be written";
        return false;
    }
    generated_paths_ = std::move(rebuilt);
    finish_path_edit(edit.frames, edit.old_to_new);
    return true;
}

bool MappleViewer::rebuild_generated_paths(bool force, bool record_undo) {
    if (!camera_path_ || !kfi_ || generated_paths_.empty())
        return true;

    bool stale = force;
    for (const GeneratedPath &path : generated_paths_)
        stale = stale || path.stale(*camera_path_);
    if (!stale)
        return true;
    if (!block_ranges_valid())
        return false;

    // A parameter drag produces one rebuild per changed frame. Keep the first one's undo point
    // until an unrelated edit calls snapshot_camera_path() and clears this flag.
    if (record_undo && (!camera_path_snapshot_.valid || !camera_path_snapshot_.from_rebuild))
        snapshot_camera_path();

    camera_path_->set_scene(models());
    const mapple::CameraPath::Settings settings = camera_path_->settings();

    // A single frame can move more than one control, so each edit says whether the change was
    // theirs alone: a height change moves every keyframe by one vector, a spacing change resamples
    // the curve the camera plays, and anything else is sampled from the blocks' sources.
    if (translate_path_height(settings))
        return true;
    if (respace_path(settings))
        return true;
    return rebuild_blocks(settings);
}
int MappleViewer::append_generated_path(mapple::CameraPath::Source source) {
    const auto before = kfi_->number_of_keyframes();
    GeneratedPath path;
    path.source = std::move(source);
    path.built_settings = camera_path_->settings();
    capture_build_context(path, *camera_path_, *camera());
    path.first = static_cast<int>(before);
    path.last = static_cast<int>(before) - 1;
    generated_paths_.push_back(std::move(path));
    if (!rebuild_generated_paths(true, false) || kfi_->number_of_keyframes() <= before) {
        generated_paths_.pop_back();
        return -1;
    }
    path_tool_ = PathTool::Off;
    keyframe_editor_->set_selected(static_cast<int>(kfi_->number_of_keyframes()) - 1);
    update();
    return static_cast<int>(kfi_->number_of_keyframes() - before);
}

void MappleViewer::commit_ground_route() {
    if (!camera_path_)
        return;
    if (route_segment_.size() >= 2)
        route_segments_.push_back(route_segment_);
    route_segment_.clear();

    mapple::CameraPath::Source source = mapple::CameraPath::Source::walk(std::move(route_segments_));
    route_segments_.clear();
    if (camera_path_->eye_height_in_world_units() <= 1e-4f) {
        LOG(WARNING) << "set a positive Eye height to generate walking keyframes";
        return;
    }
    if (camera_path_->frames_of(source).empty()) {
        LOG(WARNING) << "the stroke is too short to generate walking keyframes";
        return;
    }

    const int added = append_generated_path(std::move(source));
    if (added < 0) {
        LOG(WARNING) << "the stroke is too short to generate walking keyframes";
        return;
    }
    LOG(INFO) << added << " walking keyframes added to the camera path (aiming along the route)";
}

void MappleViewer::commit_flight_track() {
    if (!camera_path_)
        return;
    if (route_segment_.size() >= 2)
        route_segments_.push_back(route_segment_);
    route_segment_.clear();

    // A flight bridges the gaps where the drag left the surface, unlike a walk, whose
    // segments stay separate routes.
    std::vector<vec3> points;
    for (const auto &segment : route_segments_)
        points.insert(points.end(), segment.begin(), segment.end());
    route_segments_.clear();

    mapple::CameraPath::Source source = mapple::CameraPath::Source::flight(std::move(points));
    if (camera_path_->flight_height_in_world_units() <= 1e-4f) {
        LOG(WARNING) << "set a positive Flight height to trace a flight track";
        return;
    }
    if (camera_path_->frames_of(source).size() < 2) {
        LOG(WARNING) << "the stroke is too short to trace a flight track";
        return;
    }

    const int added = append_generated_path(std::move(source));
    if (added < 0) {
        LOG(WARNING) << "the flight track could not be turned into keyframes";
        return;
    }
    LOG(INFO) << added << " flight keyframes added to the camera path (aiming at the ground ahead)";
}

void MappleViewer::apply_orbit_gesture(const vec2 &anchor) {
    if (!camera_path_)
        return;
    camera_path_->set_scene(models());
    if (!camera_path_->scene_box().is_valid()) {
        LOG(WARNING) << "the orbit needs a visible model";
        return;
    }

    const PickResult hit = pick(static_cast<int>(anchor.x), static_cast<int>(anchor.y));
    if (!hit) {
        LOG(WARNING) << "the orbit has to start on a visible model surface";
        return;
    }
    mapple::CameraPath::Source source = mapple::CameraPath::Source::orbit(hit.position, camera()->scene_center());
    if (camera_path_->frames_of(source).empty()) {
        LOG(WARNING) << "the orbit settings could not generate any keyframes";
        return;
    }

    // Register the replacement before writing it. The splice owns the whole old range, so
    // the snapshot taken when the tool was armed still contains the path Ctrl+Z restores.
    std::vector<GeneratedPath> previous = std::move(generated_paths_);
    GeneratedPath path;
    path.source = std::move(source);
    path.built_settings = camera_path_->settings();
    capture_build_context(path, *camera_path_, *camera());
    path.first = 0;
    path.last = static_cast<int>(kfi_->number_of_keyframes()) - 1;
    generated_paths_.push_back(std::move(path));
    if (!rebuild_generated_paths(true, false)) {
        generated_paths_ = std::move(previous);
        return;
    }

    path_tool_ = PathTool::Off;
    keyframe_editor_->set_selected(static_cast<int>(kfi_->number_of_keyframes()) - 1);
    LOG(INFO) << "camera path replaced by an orbit (Ctrl+Z restores it)";
    update();
}

void MappleViewer::commit_aim_stroke() {
    if (!camera_path_)
        return;

    // Keep the last segment even when it holds only the click's single sample: one point aims every
    // pose of the path there, more points give each pose its own point of the stroke.
    std::vector<vec3> points;
    for (const auto &segment : route_segments_)
        points.insert(points.end(), segment.begin(), segment.end());
    points.insert(points.end(), route_segment_.begin(), route_segment_.end());
    route_segment_.clear();
    route_segments_.clear();
    if (points.empty()) {
        LOG(WARNING) << "the aim has to end on a visible model surface";
        return;
    }

    GeneratedPath *path = generated_paths_.empty() ? nullptr : &generated_paths_.back();
    if (!path || path->span() == 0) {
        LOG(WARNING) << "the path to re-aim is gone (it was edited or replaced)";
        path_tool_ = PathTool::Off;
        update();
        return;
    }

    // Aiming changes where the poses look, not where they are: the keyframes the block covers are
    // aimed as they stand - the ones a hand insertion added included - so nothing is sampled and no
    // keyframe is dropped. Each pose takes the point of the stroke at its own fraction of the path
    // length, so an inserted keyframe takes a point beside its neighbour's and the keyframes already
    // there keep the points they had. The stroke is still recorded on the block, so a later
    // parameter change aims the poses it generates at the same points.
    camera_path_->set_scene(models());
    std::vector<Frame> covered;
    covered.reserve(static_cast<std::size_t>(path->span()));
    for (int i = path->first; i <= path->last; ++i)
        covered.push_back(kfi_->keyframe(static_cast<std::size_t>(i)));
    // The length is measured on the curve the camera plays, not on the straight lines between the
    // keyframes, so aiming and a spacing change agree about where a keyframe stands. A path whose
    // timing cannot be sampled falls back to the keyframes' own segments.
    std::vector<Frame> curve;
    try {
        curve = kfi_->interpolate();
    } catch (const std::exception &error) {
        LOG(WARNING) << "the camera path could not be sampled for the aim: " << error.what();
    }
    std::vector<vec3> targets;
    const std::vector<Frame> aimed =
            camera_path_->aim_frames(path->source, covered, points, curve, targets);
    if (targets.size() != covered.size()) {
        LOG(WARNING) << "the aim stroke gives no point for every keyframe to look at";
        return;
    }

    PathEdit edit(kfi_->number_of_keyframes());
    for (int i = 0; i < path->first; ++i)
        edit.carry(*kfi_, static_cast<std::size_t>(i), kfi_->keyframe_time(static_cast<std::size_t>(i)));
    for (std::size_t i = 0; i < covered.size(); ++i) {
        const auto index = static_cast<std::size_t>(path->first) + i;
        edit.keep(index, aimed[i], kfi_->keyframe_time(index), kfi_->keyframe_dwell(index),
                  mapple::KeyframeAim(targets[i], true));
    }
    for (auto i = static_cast<std::size_t>(path->last) + 1; i < kfi_->number_of_keyframes(); ++i)
        edit.carry(*kfi_, i, kfi_->keyframe_time(i));
    if (!write_camera_path(edit.frames, edit.times, edit.dwells, edit.aims,
                           kfi_->is_path_periodic())) {
        LOG(ERROR) << "the re-aimed camera path could not be written";
        return;
    }
    path->source.aims = std::move(points);
    finish_path_edit(edit.frames, edit.old_to_new);
    path_tool_ = PathTool::Off;
    LOG(INFO) << path->span() << " keyframe" << (path->span() == 1 ? "" : "s")
              << " re-aimed (Ctrl+Z restores their poses)";
    update();
}

void MappleViewer::snapshot_camera_path() {
    camera_path_snapshot_.frames.clear();
    camera_path_snapshot_.times.clear();
    camera_path_snapshot_.dwells.clear();
    camera_path_snapshot_.aims.clear();
    camera_path_snapshot_.periodic = kfi_ && kfi_->is_path_periodic();
    camera_path_snapshot_.generated_paths.clear();
    for (std::size_t i = 0; kfi_ && i < kfi_->number_of_keyframes(); ++i) {
        camera_path_snapshot_.frames.push_back(kfi_->keyframe(i));
        camera_path_snapshot_.times.push_back(kfi_->keyframe_time(i));
        camera_path_snapshot_.dwells.push_back(kfi_->keyframe_dwell(i));
        const bool aimed = kfi_->keyframe_has_target(i);
        camera_path_snapshot_.aims.push_back(
                mapple::KeyframeAim(aimed ? kfi_->keyframe_target(i) : vec3(0.0f), aimed));
    }
    camera_path_snapshot_.generated_paths = generated_paths_;
    camera_path_snapshot_.keyframe_index = keyframe_editor_->selected();
    camera_path_snapshot_.valid = true;
    camera_path_snapshot_.from_rebuild = false;
}

bool MappleViewer::undo_camera_path() {
    if (!camera_path_snapshot_.valid || !kfi_)
        return false;
    if (!write_camera_path(camera_path_snapshot_.frames, camera_path_snapshot_.times,
                           camera_path_snapshot_.dwells, camera_path_snapshot_.aims,
                           camera_path_snapshot_.periodic)) {
        LOG(ERROR) << "the camera path snapshot could not be restored";
        return false;
    }

    if (keyframe_timeline_)
        keyframe_timeline_->invalidate();
    const int count = static_cast<int>(kfi_->number_of_keyframes());
    keyframe_editor_->set_selected(camera_path_snapshot_.keyframe_index);
    camera_path_snapshot_.valid = false;
    camera_path_snapshot_.from_rebuild = false;
    generated_paths_ = camera_path_snapshot_.generated_paths;

    if (count > 0 && !show_camera_path_)
        set_camera_path_visible(true);
    else if (count == 0 && show_camera_path_) {
        release_camera_path_guides();
        restore_scene_bounds();
    } else
        grow_scene_radius_over_path();
    LOG(INFO) << "camera path restored: " << count << " keyframes";
    update();
    return true;
}
