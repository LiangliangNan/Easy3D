// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <vector>

#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/keyframe_interpolator.h>

#include "../../applications/Mapple/camera_path/generated_path.h"
#include "../test.h"

using namespace easy3d;
using mapple::CameraPath;
using easy3d::test::require;

int main() {
    return easy3d::test::run("generated path provenance", [] {
        {
            // A block is its keyframe range and nothing else: an inserted keyframe inside the
            // range makes it count one more, one inserted before its first pose leaves the block
            // over the same keyframes, and one inserted right after its last pose joins it.
            mapple::GeneratedPath path;
            path.source = CameraPath::Source::walk({{{0.0f, 0.0f, 0.0f},
                                                     {4.0f, 0.0f, 0.0f}}});
            path.first = 0;
            path.last = 4;
            path.pending = false;
            require(path.span() == 5, "a block of five keyframes does not span five");

            path.keyframes_changed(7, 1);
            require(path.first == 0 && path.last == 4 && path.span() == 5,
                    "inserting past a block changed its range");

            path.keyframes_changed(2, 1);
            require(path.first == 0 && path.last == 5 && path.span() == 6,
                    "a keyframe inserted inside a block did not join it");

            path.keyframes_changed(6, 1);
            require(path.first == 0 && path.last == 6 && path.span() == 7,
                    "a keyframe inserted after a block's last pose did not join it");

            path.keyframes_changed(0, 1);
            require(path.first == 1 && path.last == 7 && path.span() == 7,
                    "a keyframe inserted before a block's first pose did not move the block");
        }

        {
            // A deleted keyframe leaves the range and the keyframes after it keep their order: the
            // block still covers the same stretch of its source, so a rebuild samples it again.
            mapple::GeneratedPath path;
            path.first = 2;
            path.last = 6;
            path.pending = false;
            path.keyframes_changed(4, -1);
            require(path.first == 2 && path.last == 5 && path.span() == 4,
                    "deleting a keyframe inside a block did not shrink its range");

            path.keyframes_changed(2, -1);
            require(path.first == 2 && path.last == 4 && path.span() == 3,
                    "deleting a block's first keyframe did not shrink its range");

            path.keyframes_changed(0, -1);
            require(path.first == 1 && path.last == 3 && path.span() == 3,
                    "deleting a keyframe before a block did not move the block");

            path.keyframes_changed(4, -1);
            require(path.first == 1 && path.last == 3,
                    "deleting a keyframe past a block changed its range");
        }

        {
            // A block is sampled again while it was never built and when a setting its mode reads
            // changed. A change of eye height alone is not a
            // re-sampling: every pose follows it by moving by the same vector.
            Camera camera;
            camera.set_scene_radius(1.0f);
            CameraPath camera_path(&camera, nullptr);
            camera_path.set_scene_box(Box3(vec3(-2.0f, -2.0f, -2.0f), vec3(2.0f, 2.0f, 2.0f)));

            mapple::GeneratedPath path;
            path.source = CameraPath::Source::walk({{{0.0f, 0.0f, 0.0f},
                                                     {4.0f, 0.0f, 0.0f}}});
            require(path.stale(camera_path), "a block that was never built is not stale");

            path.pending = false;
            path.built_settings = camera_path.settings();
            require(!path.stale(camera_path), "a block built with the current settings is stale");

            const float eye = camera_path.eye_height_in_scene_heights();
            const float before = camera_path.eye_height_in_world_units();
            camera_path.set_eye_height_in_scene_heights(eye + 0.1f);
            float offset = 0.0f;
            require(camera_path.height_change_offset(path.built_settings, offset),
                    "a change of eye height alone was not reported as a height change");
            const float after = camera_path.eye_height_in_world_units();
            require(after - before > 0.0f && std::fabs(offset - (after - before)) < 1e-4f,
                    "a higher eye height did not move the path by the distance it adds");

            camera_path.set_keyframe_spacing_in_scene_heights(
                    camera_path.keyframe_spacing_in_scene_heights() * 2.0f);
            require(!camera_path.height_change_offset(path.built_settings, offset),
                    "a change of spacing was reported as a height change");
            require(path.stale(camera_path), "a block did not notice a change of spacing");
            // A spacing change is a global resampling of the path as it is, so it is not a block's
            // rebuild - but only while nothing else moved with it.
            camera_path.set_eye_height_in_scene_heights(eye);
            require(camera_path.spacing_change_only(path.built_settings),
                    "a change of spacing alone was not reported as a spacing change");
            camera_path.set_eye_height_in_scene_heights(eye + 0.3f);
            require(!camera_path.spacing_change_only(path.built_settings),
                    "a change of spacing and height was reported as a spacing change alone");
            require(!camera_path.height_change_offset(path.built_settings, offset),
                    "a change of height and spacing was reported as a height change");
        }

        {
            // A block that holds no keyframe at all still follows the list around it.
            mapple::GeneratedPath path;
            path.first = 5;
            path.last = 4;
            path.keyframes_changed(5, 1);
            require(path.first == 5 && path.last == 5 && path.span() == 1,
                    "an insertion at an empty block was not retained");
            path.keyframes_changed(5, -1);
            require(path.first == 5 && path.last == 4 && path.span() == 0,
                    "removing the only keyframe of a block did not empty it");
        }

        {
            // Undo restores the blocks, and the restored block still responds to its parameters.
            Camera camera;
            camera.set_scene_radius(1.0f);
            CameraPath builder(&camera, nullptr);
            builder.set_scene_box(Box3(vec3(-2.0f, -2.0f, -2.0f), vec3(2.0f, 2.0f, 2.0f)));

            mapple::GeneratedPath first;
            first.source = CameraPath::Source::walk({{{0.0f, 0.0f, 0.0f},
                                                      {4.0f, 0.0f, 0.0f}}});
            first.built_settings = builder.settings();
            first.first = 0;
            first.last = 2;
            first.pending = false;

            std::vector<mapple::GeneratedPath> generated_paths{first};
            const std::vector<mapple::GeneratedPath> snapshot = generated_paths;
            mapple::GeneratedPath second = first;
            second.first = 3;
            second.last = 5;
            generated_paths.push_back(second);
            generated_paths = snapshot;

            require(generated_paths.size() == 1 && generated_paths.front().first == 0 &&
                            generated_paths.front().last == 2 &&
                            generated_paths.front().source.kind == CameraPath::Source::Kind::Walk,
                    "restoring an undo snapshot lost the earlier generated path");
            builder.set_eye_height_in_scene_heights(builder.eye_height_in_scene_heights() + 0.1f);
            require(generated_paths.front().stale(builder),
                    "the restored generated path no longer responds to its parameters");
        }
    });
}
