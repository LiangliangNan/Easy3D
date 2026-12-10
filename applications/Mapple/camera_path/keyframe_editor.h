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


#ifndef EASY3D_MAPPLE_KEYFRAME_EDITOR_H
#define EASY3D_MAPPLE_KEYFRAME_EDITOR_H

#include <functional>
#include <vector>

#include <easy3d/core/types.h>
#include "keyframe_gizmo.h"

namespace easy3d {
    class Camera;
    class Frame;
    class KeyframeInterpolator;
    namespace graphics { struct DrawCommand; }
}

namespace mapple {

    using easy3d::Camera;
    using easy3d::Frame;
    using easy3d::KeyframeInterpolator;
    using easy3d::quat;
    using easy3d::vec2;
    using easy3d::vec3;

/// \brief The aim recorded for one keyframe, if it has one.
/// \details A whole-path write goes through KeyframeInterpolator::replace_keyframes(), which
///      keeps poses, times and pauses only, so the aims travel beside the poses: one entry per
///      keyframe, \c set where that keyframe records a target. Only an aim the user defined -
///      a point clicked on an object's surface, or a stroke sketched across it - is a target.
struct KeyframeAim {
    vec3 point; ///< The point the keyframe must keep looking at.
    bool set;   ///< Whether the keyframe records \c point as its target.
    /// \brief An aim that records no point: the keyframe's aim stays derived from its pose.
    KeyframeAim() : point(0.0f), set(false) {}
    /// \brief The aim of \p p, recorded when \p recorded is \c true.
    /// \param p The point the keyframe must keep looking at.
    /// \param recorded Whether the keyframe records it as a target.
    KeyframeAim(const vec3 &p, bool recorded) : point(p), set(recorded) {}
};

/**
 * \class KeyframeEditor applications/Mapple/camera_path/keyframe_editor.h
 * \brief Interactive editing of the keyframe poses stored in a KeyframeInterpolator.
 * \details The editor owns the selection of a keyframe and the gestures that edit it:
 *
 *      - dragging the selected pose's camera glyph moves it in the screen plane
 *        through its position (or in the plane of its own up, with the upright flag),
 *        an axis arrow of the KeyframeGizmo moves it along that axis, and a ring
 *        turns its pose around that axis; Esc restores the pose captured at the press.
 *        A pose that records an aim target offers the roll ring only, because the
 *        interpolator turns the sampled pose back onto that target: a turn about either
 *        other axis would undo itself (see aim_locked()). Moving such a pose is still
 *        free - and the stored pose is turned onto its target as it moves, so the glyph,
 *        the path drawn in the scene and the saved file show the pose that plays,
 *      - aim_at() turns the selected pose so its view direction points at a target and
 *        records that point as the keyframe's target, so the aim survives moving the
 *        pose and guides the segments on both sides of it,
 *      - insert_after_selected() and delete_selected() edit the path itself (the
 *        interpolator only appends, so the editor rebuilds it, carrying the times, the
 *        dwell pauses and the recorded aims of the keyframes that stay), and
 *      - append_overlay() draws the selected pose's station square, its aim ray and
 *        the handle gizmo as depth-tested overlays.
 *
 *      The class borrows a camera and an interpolator. It performs no picking: the
 *      press() call takes a callback that returns the keyframe whose glyph is under
 *      the cursor, so a host supplies its own picking (screen-space handle hits are
 *      tested by the editor itself, before the callback, so the handles take
 *      precedence where they overlap the glyphs).
 *
 *      The class draws nothing into the scene: the overlays it appends are returned
 *      to the caller, which submits them with its other overlay commands. Notifications
 *      are the host's: begin_edit is called once when an edit actually starts, so the
 *      host can take its undo snapshot; the host redraws after forwarding input.
 *
 *      An edit is only possible while editing() is on, a keyframe is selected and the
 *      interpolator is not playing; the host decides when editing is on (e.g. only
 *      while the path is visible).
 */
class KeyframeEditor {
public:
    /// \brief The handle grabbed by a press: the KeyframeGizmo handles plus the free
    ///      grab of the camera glyph itself.
    using Handle = KeyframeGizmo::Handle;

    /// \brief What release() ended: the keyframe the drag acted on, and whether it
    ///      moved, turned, or did neither (a click that grabbed without moving).
    struct DragResult {
        int keyframe = -1; ///< The keyframe the ended drag acted on, or -1.
        bool moved = false; ///< The pose changed during the drag.
        bool turned = false; ///< The drag was a ring turn (false for arrows and glyph drags).
    };

    /// \brief Borrows \p camera and \p interpolator; neither is owned.
    /// \param camera The viewer's camera; it must remain valid for the editor's
    ///      lifetime. It views the poses and supplies the projection of the handles.
    /// \param interpolator The path that is edited; it must remain valid for the
    ///      editor's lifetime.
    KeyframeEditor(Camera *camera, KeyframeInterpolator *interpolator);
    ~KeyframeEditor() = default;

    /// \brief Called once when an edit starts, before the first change is applied: the
    ///      first movement of a drag, an insert, a delete or an aim. Hook the host's
    ///      undo snapshot here.
    std::function<void()> begin_edit;

    /// \brief Sets the world size of the camera glyphs the handles are sized to.
    /// \details The host knows the glyph size (it draws them); the handles hug them.
    ///      A non-positive width draws no handles.
    /// \param width The glyph's world size, i.e. the size the camera is drawn at.
    void set_glyph_width(float width);

    /// \brief The glyph width set by set_glyph_width().
    /// \return The glyph's world size.
    float glyph_width() const { return glyph_width_; }

    /// \brief Turns the handles on or off. Only the host knows whether the path is
    ///      visible and whether the user asked to edit it; both must hold.
    /// \param editing \c true turns the handles on; \c false turns them off and
    ///      abandons a drag in progress.
    void set_editing(bool editing);

    /// \brief Whether the handles are on; see set_editing().
    /// \return \c true when the handles are on.
    bool editing() const { return editing_; }

    /// \brief The keyframe that Prev/Next and the insert/delete operations act on, or
    ///      -1. Kept valid across path edits, so a selection of the last keyframe stays
    ///      on the last after a delete.
    /// \return The selected keyframe index, or -1 when nothing is selected.
    int selected() const;

    /// \brief Selects \p index, clamped to the existing keyframes; a negative \p index
    ///      clears the selection.
    /// \param index The keyframe to select; negative clears the selection.
    void set_selected(int index);

    /// \brief The selected keyframe whose handles are shown and edited, or -1 when
    ///      editing is off, nothing is selected or the interpolator is playing.
    /// \return The index of the editable keyframe, or -1 when there is none.
    int editable_keyframe() const;

    /// \brief The handle under the cursor, or none; see KeyframeGizmo::handle_at().
    /// \param x The cursor's x coordinate, in logical window pixels (top-left origin).
    /// \param y The cursor's y coordinate, in logical window pixels (top-left origin).
    /// \return The handle under the cursor, or Handle::none.
    Handle handle_at(int x, int y) const;

    /// \brief Highlights the handle under the cursor; the overlay draws it prominent.
    /// \details Negative coordinates mean the cursor is not over the scene and clear
    ///      the highlight. Returns true when the highlight changed (the host redraws).
    /// \param x The cursor's x coordinate, in logical window pixels (top-left origin).
    /// \param y The cursor's y coordinate, in logical window pixels (top-left origin).
    /// \return \c true when the highlight changed and the host should redraw.
    bool update_hover(int x, int y);

    /// \brief Starts a drag on an editable keyframe: a gizmo handle first, then the
    ///      camera glyph under the cursor.
    /// \details \p keyframe_at returns the index of the keyframe whose glyph is at
    ///      (x, y), or -1; it is only called when no handle was hit. \p upright_plane
    ///      makes a glyph drag follow the plane of the pose's own up instead of the
    ///      screen plane. Returns true when the press belongs to the editor.
    /// \param x The cursor's x coordinate, in logical window pixels (top-left origin).
    /// \param y The cursor's y coordinate, in logical window pixels (top-left origin).
    /// \param upright_plane \c true makes a glyph drag follow the pose's own up plane
    ///      instead of the screen plane.
    /// \param keyframe_at Returns the index of the keyframe whose glyph is at the
    ///      given (x, y), or -1; called only when no handle was hit.
    /// \return \c true when the press grabbed a handle or a glyph and the drag started.
    bool press(int x, int y, bool upright_plane, const std::function<int(int, int)> &keyframe_at);

    /// \brief Applies an active drag to the cursor position (x, y).
    /// \param x The cursor's x coordinate, in logical window pixels (top-left origin).
    /// \param y The cursor's y coordinate, in logical window pixels (top-left origin).
    void drag(int x, int y);

    /// \brief Ends the drag and reports what it did.
    /// \return The keyframe the drag acted on and whether it moved or turned.
    DragResult release();

    /// \brief Aborts the drag, restoring the pose captured at the press.
    void cancel();

    /// \brief Whether a drag started by press() is in progress.
    /// \return \c true while a drag is in progress.
    bool dragging() const { return dragged_keyframe_ >= 0; }

    /// \brief Turns the selected pose so its view direction points at \p target, keeping
    ///      the pose's own up (its roll), and records \p target as its aim.
    /// \details The point is stored as the keyframe's target
    ///      (KeyframeInterpolator::set_keyframe_target()), so the aim is not just this
    ///      pose's orientation: the interpolator keeps the pose aimed there after the pose
    ///      is moved, and aims the segments before and after it at the point as well. The
    ///      handles then offer only the roll ring (see aim_locked()).
    /// \param target The world point to aim at.
    /// \return \c true when the pose was turned; \c false when nothing is editable or
    ///      \p target coincides with the pose's position.
    /// \sa aim_locked(), KeyframeInterpolator::keyframe_has_target()
    bool aim_at(const vec3 &target);

    /// \brief Whether the editable keyframe records an aim target, so only its roll can be
    ///      edited.
    /// \details A recorded target wins over the stored orientation at sampling time, so a
    ///      turn about any axis but the view direction would not survive playback; the
    ///      handles of such a pose are the arrows, the glyph drag and the roll ring only.
    ///      A pose without one is turned freely, and the aim the interpolator derives for it
    ///      follows.
    /// \return \c true when the editable keyframe has a recorded target.
    /// \sa aim_at(), KeyframeInterpolator::keyframe_has_target()
    bool aim_locked() const;

    /// \brief The pose in \p frame turned to look at \p point, keeping its roll.
    /// \details The least turn about the axis perpendicular to both directions, the same turn
    ///      the interpolator gives a sampled pose at its recorded target. A point coinciding with
    ///      the pose's position leaves \p frame unchanged.
    /// \param frame The pose to turn.
    /// \param point The world point to look at.
    /// \return The turned pose.
    static Frame aimed_at(const Frame &frame, const vec3 &point);

    /// \brief The aim a regenerated pose inherits from the keyframes it replaces.
    /// \details An edit that replaces poses - a new eye or flight height, spacing or route shape -
    ///      samples the path again, so an aim the user picked on a few of those keyframes
    ///      would otherwise be lost with the pose that held it. Such an aim is the keyframe's,
    ///      not the block's, so a regenerated pose adopts the recorded target of the nearest of
    ///      \p old that has one. The match is per pose, so two neighbouring poses can adopt the
    ///      same point: that keeps an aim in place along the route when the spacing changes,
    ///      whereas a one-to-one match would move it onto a single pose. A block the user aimed
    ///      as a whole (a click or a stroke) keeps that aim instead: its poses report their own,
    ///      and a host asks here only when they report none. The match is by position, which is
    ///      the only correspondence a regenerated pose has with the old ones; where the path
    ///      runs close to itself, the nearest old pose can therefore be one from the other
    ///      stretch.
    /// \param kfi The path being rebuilt; read, not changed.
    /// \param old The block's old keyframe indices, in path order.
    /// \param position The position of the regenerated pose.
    /// \return The inherited aim; unset when none of \p old records a target.
    static KeyframeAim inherited_aim(const KeyframeInterpolator &kfi,
                                     const std::vector<int> &old, const vec3 &position);

    /// \brief Inserts a keyframe after the selected one; returns its index, or -1.
    /// \details The pose is interpolated halfway to the next keyframe, with the same
    ///      timing; past the last keyframe the last segment is extended so the new
    ///      glyph does not land on top of an existing one. The new keyframe becomes
    ///      the selection.
    /// \return The index of the inserted keyframe, or -1 when there is no path or the
    ///      path could not be rebuilt.
    int insert_after_selected();

    /// \brief Deletes the selected keyframe; returns its index, or -1.
    /// \details The keyframe after it becomes the selection (the new last keyframe
    ///      when the deleted one was last, or no selection when the path is now empty).
    /// \return The index the deleted keyframe had, or -1 when nothing was deleted.
    int delete_selected();

    /// \brief Appends the selected pose's annotations and handles to \p commands.
    /// \details The station square marks the keyframe the insert/delete operations
    ///      act on and the aim ray shows its view direction; both are drawn for one
    ///      scene radius and depth tested, like the handles. Nothing is appended
    ///      without an editable keyframe.
    /// \param commands The command list the overlays are appended to.
    /// \param fb_width The framebuffer width in pixels.
    /// \param fb_height The framebuffer height in pixels.
    /// \param dpi The DPI scaling, so the strokes keep their apparent size.
    void append_overlay(std::vector<easy3d::graphics::DrawCommand> &commands,
                        unsigned fb_width, unsigned fb_height, float dpi) const;

private:
    bool editable() const;
    /// \brief Replaces the path by \p frames at \p times, each with its dwell from
    ///     \p dwells (a list one shorter than the poses simply leaves the last pause at
    ///     0, which is what an inserted keyframe gets) and, where \p aims records one, its
    ///     aim. \p aims is either empty or one entry per pose; the interpolator drops
    ///     recorded targets on a whole-path replacement, so they are written back here.
    bool rebuild(const std::vector<Frame> &frames, const std::vector<float> &times,
                 const std::vector<float> &dwells, const std::vector<KeyframeAim> &aims);
    /// \brief Turns the \p index-th pose onto its recorded target, keeping its roll, so a
    ///     moved pose is stored - and drawn - as it plays. Does nothing for a pose without
    ///     a target.
    void keep_aim(std::size_t index) const;
    void reset_drag();

private:
    Camera *camera_;
    KeyframeInterpolator *kfi_;
    float glyph_width_ = 0.0f;
    bool editing_ = false;
    int selected_ = -1;

    // The drag in progress: the grabbed keyframe and handle, the pose captured at the
    // press, and the state that maps the cursor onto the handle. The drag plane (a
    // point and a normal) is fixed at the press so the pose follows the cursor; an
    // axis drag keeps a line parameter, a ring drag an accumulated angle.
    int dragged_keyframe_ = -1;
    Handle handle_ = Handle::none;
    Handle hovered_handle_ = Handle::none;
    vec3 drag_plane_point_;
    vec3 drag_plane_normal_;
    vec3 drag_start_position_;
    quat drag_start_orientation_;
    vec3 drag_axis_;            // the grabbed arrow's or ring's axis
    // Glyph grab: world offset from the press's plane point to the station, so the
    // station keeps its position under the cursor instead of jumping to it.
    vec3 drag_grab_offset_;
    float drag_start_scalar_ = 0.0f; // arrow grab: line parameter at the press
    float drag_angle_ = 0.0f;        // ring grab: accumulated angle
    float drag_last_angle_ = 0.0f;   // ring grab: previous cursor angle
    bool drag_moved_ = false;
};

} // namespace mapple

#endif // EASY3D_MAPPLE_KEYFRAME_EDITOR_H
