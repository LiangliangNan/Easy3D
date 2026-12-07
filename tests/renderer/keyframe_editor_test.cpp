// SPDX-License-Identifier: GPL-3.0-or-later
// The editor's path edits are CPU work too: they move poses, times and pauses between
// keyframes, and need no context.
#include <algorithm>
#include <cmath>
#include <vector>

#include <easy3d/core/types.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/frame.h>
#include <easy3d/renderer/keyframe_interpolator.h>
#include "../../applications/Mapple/camera_path/keyframe_editor.h"
#include <easy3d/renderer/manipulated_camera_frame.h>

#include "../test.h"

using namespace easy3d;
using mapple::KeyframeEditor;
using easy3d::test::require;

namespace {

constexpr float kTolerance = 1e-4f;

bool close_to(float a, float b, float tolerance = kTolerance) { return std::abs(a - b) <= tolerance; }

// A path along +x, one keyframe per second, so an index says a keyframe's place and
// its time at once.
void make_path(KeyframeInterpolator &kfi, int count) {
    for (int i = 0; i < count; ++i) {
        Frame frame;
        frame.set_position_and_orientation(vec3(static_cast<float>(i), 0.0f, 0.0f), quat());
        require(kfi.add_keyframe(frame, static_cast<float>(i)), "a keyframe was rejected");
    }
}

// The dwell of every keyframe, as one list to compare against.
std::vector<float> dwells_of(const KeyframeInterpolator &kfi) {
    std::vector<float> values;
    for (std::size_t i = 0; i < kfi.number_of_keyframes(); ++i)
        values.push_back(kfi.keyframe_dwell(i));
    return values;
}

bool same_dwells(const KeyframeInterpolator &kfi, const std::vector<float> &expected) {
    const std::vector<float> values = dwells_of(kfi);
    if (values.size() != expected.size())
        return false;
    return std::equal(values.begin(), values.end(), expected.begin(),
                      [](float a, float b) { return close_to(a, b); });
}

} // namespace

int main() {
    return easy3d::test::run("keyframe editor", [] {
        Camera camera;
        KeyframeInterpolator kfi(camera.frame());
        KeyframeEditor editor(&camera, &kfi);

        // --- delete keeps the pauses of the keyframes that stay -----------------
        // A delete rebuilds the path from the kept poses, and a dwell belongs to its
        // keyframe rather than to the edit that set it: dropping it silently shortens
        // the video and flattens the timeline.
        make_path(kfi, 5);
        kfi.set_keyframe_dwell(1, 2.0f);
        kfi.set_keyframe_dwell(3, 0.5f);
        editor.set_selected(0);
        require(editor.delete_selected() == 0, "the first keyframe was not deleted");
        require(kfi.number_of_keyframes() == 4, "the path kept the deleted keyframe");
        require(same_dwells(kfi, {2.0f, 0.0f, 0.5f, 0.0f}),
                "deleting a keyframe changed the dwell of the ones that stayed");
        // The pauses are part of the path's length, so the duration follows them:
        // three seconds of travel between the keyframes that stay, plus both dwells.
        require(close_to(kfi.total_duration(), 3.0f + 2.5f),
                "the rebuilt path lost the dwell time of its keyframes");

        // --- insert leaves the neighbors' pauses where they were ----------------
        // The inserted keyframe is new, so it holds nothing until it is given a dwell.
        editor.set_selected(1);
        require(editor.insert_after_selected() == 2, "no keyframe was inserted");
        require(kfi.number_of_keyframes() == 5, "the insert did not add a keyframe");
        require(same_dwells(kfi, {2.0f, 0.0f, 0.0f, 0.5f, 0.0f}),
                "inserting a keyframe moved the dwell of the ones around it");
        require(close_to(kfi.keyframe_dwell(2), 0.0f), "the inserted keyframe already dwells");

        // --- popping the last keyframe touches nothing else ----------------------
        // This one goes straight to the interpolator, so it is the pattern the two
        // rebuilds above have to match.
        kfi.set_keyframe_dwell(4, 1.0f);
        kfi.delete_last_keyframe();
        require(same_dwells(kfi, {2.0f, 0.0f, 0.0f, 0.5f}),
                "removing the last keyframe changed the dwell of the others");

        // Rebuilding for an insert rewrites the interpolator, so it must carry the
        // path's endpoint policy across delete_path() and re-add the retained poses.
        kfi.set_path_periodic(true);
        editor.set_selected(1);
        require(editor.insert_after_selected() == 2, "the periodic-path insert failed");
        require(kfi.is_path_periodic(), "the editor rebuild lost periodic interpolation");

        // Loaded-style paths may contain coincident poses and nonmonotone times. An
        // edit must preserve those states rather than partially deleting the path.
        Frame stationary;
        stationary.set_position(vec3(0, 0, 0));
        Frame moved;
        moved.set_position(vec3(2, 0, 0));
        require(kfi.replace_keyframes({stationary, stationary, moved}, {0, 1, 0}, {0.25f, 0.5f, 0}),
                "the editor fixture could not be installed");
        editor.set_selected(1);
        require(editor.delete_selected() == 1, "the editor rejected a coincident loaded-style path");
        require(kfi.number_of_keyframes() == 2 && kfi.keyframe_time(1) == 0 &&
                        close_to(kfi.keyframe_dwell(0), 0.25f) && kfi.is_path_periodic(),
                "editing a loaded-style path changed its accepted timing or closure policy");

        // --- aiming records the target, and a moved pose keeps looking at it ---------
        // Aiming a keyframe is not just a turn of its pose: the point is recorded, so the aim
        // survives moving the pose (and a whole-path rebuild), and only the roll stays
        // editable - the interpolator would undo either other turn anyway.
        kfi.delete_path();
        make_path(kfi, 3);
        editor.set_editing(true);
        editor.set_selected(1);
        require(!editor.aim_locked(), "an unaimed keyframe was reported as aim-locked");
        const vec3 aim(1.0f, 4.0f, 3.0f);
        require(editor.aim_at(aim), "the selected keyframe could not be aimed");
        require(kfi.keyframe_has_target(1) &&
                        distance(kfi.keyframe_target(1), aim) <= kTolerance && editor.aim_locked(),
                "aiming a keyframe did not record the point as its target");

        const vec3 moved_to(0.0f, 2.0f, 5.0f);
        kfi.set_keyframe_position(1, moved_to);
        kfi.set_frame_rate(100);
        const std::vector<Frame> &aimed_path = kfi.interpolate();
        bool sampled = false;
        bool aimed_from_the_new_position = true;
        for (const Frame &frame : aimed_path) {
            if (distance(frame.position(), moved_to) > 1e-2f)
                continue;
            sampled = true;
            const vec3 view = frame.orientation().rotate(vec3(0.0f, 0.0f, -1.0f));
            aimed_from_the_new_position = aimed_from_the_new_position &&
                    dot(normalize(aim - frame.position()), view) >= 0.99999f;
        }
        require(sampled && aimed_from_the_new_position,
                "a moved keyframe no longer looks at its recorded aim");

        // --- insert and delete keep the aims of the keyframes that stay --------------
        editor.set_selected(0);
        require(editor.insert_after_selected() == 1, "an aimed path could not take an insert");
        require(kfi.number_of_keyframes() == 4 && kfi.keyframe_has_target(2) &&
                        distance(kfi.keyframe_target(2), aim) <= kTolerance,
                "inserting a keyframe lost the aim of the pose that stayed");
        require(!kfi.keyframe_has_target(1),
                "a keyframe inserted beside one aimed pose claimed an aim it cannot know");
        editor.set_selected(3);
        require(editor.delete_selected() == 3 && kfi.keyframe_has_target(2) &&
                        distance(kfi.keyframe_target(2), aim) <= kTolerance,
                "deleting a keyframe lost the aim of the ones that stayed");

        // --- a pose with a recorded aim offers its roll ring only -------------------
        // The interpolator turns the sampled pose back onto its target, so a turn about any
        // other axis would not survive playback: the gizmo must neither draw nor grab it.
        {
            Camera view;
            view.set_screen_width_and_height(800, 600);
            view.set_position(vec3(8.0f, 6.0f, 12.0f));
            view.set_view_direction(normalize(vec3(-8.0f, -6.0f, -12.0f)));
            view.set_up_vector(vec3(0.0f, 1.0f, 0.0f));
            Frame pose;
            pose.set_position_and_orientation(vec3(0.0f), quat());
            const float glyph = 4.0f;
            const auto geometry = mapple::KeyframeGizmo::geometry(pose, glyph);
            // A point on the x ring, away from where two rings cross.
            const vec3 on_x_ring =
                    vec3(0.0f, 1.0f, 1.0f) * (geometry.ring_radius / std::sqrt(2.0f));
            vec2 cursor;
            require(mapple::KeyframeGizmo::project_to_screen(&view, on_x_ring, cursor),
                    "the turn-ring fixture has no screen position");
            require(mapple::KeyframeGizmo::handle_at(&view, pose, glyph, cursor.x, cursor.y) ==
                            mapple::KeyframeGizmo::Handle::turn_x,
                    "the x ring could not be grabbed, so its masking cannot be checked");
            const auto masked = mapple::KeyframeGizmo::handle_at(&view, pose, glyph, cursor.x,
                                                                  cursor.y, 2);
            require(masked != mapple::KeyframeGizmo::Handle::turn_x &&
                            masked != mapple::KeyframeGizmo::Handle::turn_y,
                    "an aimed pose still offered a turn that would break its aim");
        }

        // --- a regenerated pose inherits the aim picked on the old one -----------------
        // Changing a generated block's eye height, flight height or spacing rebuilds its poses;
        // a point the user picked on a few of them belongs to the keyframe, not to the pose that
        // held it, so the pose that takes the old one's place keeps looking there.
        {
            KeyframeInterpolator path(camera.frame());
            make_path(path, 4);
            const vec3 picked(-2.0f, 1.0f, 3.0f);
            path.set_keyframe_target(2, picked);
            const std::vector<int> old{0, 1, 2, 3};
            // The pose regenerated where the third keyframe was, a little higher, takes the aim.
            const vec3 raised = path.keyframe_position(2) + vec3(0.0f, 1.0f, 0.0f);
            const mapple::KeyframeAim inherited = KeyframeEditor::inherited_aim(path, old, raised);
            require(inherited.set && distance(inherited.point, picked) <= kTolerance,
                    "a regenerated pose did not inherit the aim picked on the old one");
            // A keyframe the user never aimed lends nothing, and an empty block inherits nothing.
            require(!KeyframeEditor::inherited_aim(path, {0, 1}, raised).set,
                    "a regenerated pose took an aim from a keyframe the user never aimed");
            require(!KeyframeEditor::inherited_aim(path, {}, raised).set,
                    "an empty block inherited an aim");
            // The inherited pose is turned onto the point it records, keeping its roll, so the
            // stored pose looks where it plays instead of along the mode's default.
            const Frame turned = KeyframeEditor::aimed_at(path.keyframe(0), picked);
            require(dot(turned.orientation().rotate(vec3(0.0f, 0.0f, -1.0f)),
                        normalize(picked - turned.position())) > 0.9999f,
                    "an inherited aim did not turn its pose onto the point");
            require(dot(turned.orientation().rotate(vec3(0.0f, 1.0f, 0.0f)),
                        path.keyframe(0).orientation().rotate(vec3(0.0f, 1.0f, 0.0f))) > 0.0f,
                    "turning a pose onto an inherited aim rolled it over");
        }
    });
}
