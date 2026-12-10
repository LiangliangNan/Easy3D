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


#ifndef EASY3D_MAPPLE_GENERATED_PATH_H
#define EASY3D_MAPPLE_GENERATED_PATH_H

#include "camera_path.h"

namespace mapple {
    /// \brief A stretch of the camera path that is generated from a source.
    /// \details The block stores only its input: the source (a drawn stroke, a flight track or an
    ///      orbit), the settings it was built with, the scene it was built for, and the range of
    ///      keyframes it covers (\ref first, \ref last). Nothing is stored per keyframe and nothing
    ///      records where a keyframe came from: a keyframe the user inserts, moves or deletes is an
    ///      ordinary keyframe of the path, and the block merely keeps its range over the ones it
    ///      covers (\ref keyframes_changed). A rebuild samples the source and replaces the whole
    ///      range with the poses it gives, evenly spaced at the spacing in the settings, so an edit
    ///      inside the range is replaced like any other pose there.
    struct GeneratedPath {
        CameraPath::Source source;
        CameraPath::Settings built_settings;
        easy3d::Box3 scene_box;
        float scene_radius = 0.0f;
        easy3d::vec3 view_up = easy3d::vec3(0.0f, 0.0f, 1.0f);
        bool has_build_context = false;
        int first = 0; ///< The index of the block's first keyframe.
        int last = -1; ///< The index of its last keyframe, below \ref first while it holds none.
        bool pending = true; ///< Whether the block has not been built yet.
        bool build_failed = false; ///< Whether its last build was refused (e.g. a zero height).

        /// \brief The number of keyframes the block covers.
        int span() const { return last >= first ? last - first + 1 : 0; }

        /// \brief Whether the block has to be sampled again for \p camera_path's current input.
        /// \details True while it was never built and when a setting its mode reads changed. A
        ///      change of eye or flight height alone is not a re-sampling: the whole path follows it
        ///      by moving by one vector (see CameraPath::height_change_offset()).
        bool stale(const CameraPath &camera_path) const {
            return pending || camera_path.settings_changed_for(source, built_settings);
        }

        /// \brief Keeps the range over the keyframes it covers when the keyframe list changes.
        /// \details This is index arithmetic on the range and nothing else. It records neither what
        ///      the keyframe is nor where it came from, so an inserted or deleted keyframe is an
        ///      ordinary one: an entry that appears or disappears inside the range makes it count
        ///      one more or one fewer, one that appears before it moves both ends along with the
        ///      list, and one that appears after it at the next index joins the range like any
        ///      other keyframe there. A keyframe the user moves never comes through here.
        /// \param index The index the keyframe list changed at.
        /// \param delta 1 for an entry added there, -1 for one removed there.
        void keyframes_changed(int index, int delta) {
            if (delta == 0)
                return;
            if (span() == 0) {
                // An empty block covers nothing yet: it moves with the list, or takes the keyframe
                // that appears where it stands.
                if (index < first) {
                    first += delta;
                    last += delta;
                } else if (index == first && delta > 0) {
                    last = first;
                }
                return;
            }
            // An entry added before the block, or right where it starts, leaves the block over the
            // same keyframes; one removed from its first keyframe was one of its own, so the block
            // loses only that pose and stays where it is.
            if (delta > 0 ? index <= first : index < first) {
                first += delta;
                last += delta;
                return;
            }
            if (index <= (delta > 0 ? last + 1 : last))
                last += delta;
        }
    };

    inline void prepare_new_path_settings(CameraPath &camera_path,
                                          CameraPath::Source::Kind kind) {
        const CameraPath::Settings defaults;
        if (kind == CameraPath::Source::Kind::Walk && camera_path.eye_height_in_world_units() <= 1e-4f)
            camera_path.set_eye_height_in_scene_heights(defaults.eye_height_in_scene_heights);
        else if (kind == CameraPath::Source::Kind::Flight && camera_path.flight_height_in_world_units() <= 1e-4f)
            camera_path.set_flight_height_in_scene_heights(defaults.flight_height_in_scene_heights);
    }

} // namespace mapple

#endif
