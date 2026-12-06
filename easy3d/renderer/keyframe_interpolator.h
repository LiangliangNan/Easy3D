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


#ifndef EASY3D_RENDERER_KEYFRAME_INTERPOLATOR_H
#define EASY3D_RENDERER_KEYFRAME_INTERPOLATOR_H

#include <easy3d/core/types.h>
#include "easy3d/util/signal.h"
#include <easy3d/util/timer.h>

#include <condition_variable>
#include <mutex>
#include <thread>
#include <easy3d/renderer/frame.h>

#include <iosfwd>
#include <vector>


namespace easy3d {

    class Frame;
    class Camera;
    class LinesDrawable;
    class TrianglesDrawable;

    /**
     * \brief A keyframe interpolator for animation generation.
     * \class KeyframeInterpolator easy3d/renderer/keyframe_interpolator.h
     *
     * \details A KeyframeInterpolator holds keyframes (that define a path) and a pointer to a frame (which will be
     *      interpolated) of your application. When the user calls start_interpolation(), the KeyframeInterpolator regularly
     *      updates the frame() position and orientation along the path.
     *
     *      A keyframe is defined by a Frame and a time, expressed in seconds. The time has to be monotonously
     *      increasing over keyframes. When interpolation_speed() equals 1.0 (default value), these times correspond
     *      to actual user's seconds during interpolation (provided that your main loop is fast enough).
     *      The interpolation is then real-time: the keyframes will be reached at their keyframe_time().
     *
     *      When the user calls start_interpolation(), a playback thread updates the frame()'s position and
     *      orientation every interpolation_period() milliseconds. This update increases the time by
     *      interpolation_period() * interpolation_speed() milliseconds. This mechanism ensures that the number of
     *      interpolation steps is constant and equal to the total path duration divided by the
     *      interpolation_period() * interpolation_speed(). This is especially useful for benchmarking or movie
     *      creation (constant number of snapshots).
     *
     *      During the interpolation, the KeyframeInterpolator emits a \c frame_interpolated Signal which will usually
     *      be connected to the viewer's update() method. The interpolation is stopped when its duration has been reached.
     *      Another Signal interpolation_stopped will be emitted when the interpolation reaches its end or when the
     *      stop_interpolation() method was triggered.
     *
     *      Note that a Camera has a keyframe_interpolator() method, that can be used to drive the Camera along a
     *      path, or to restore a saved position (a path made of a single keyframe).
     *
     * \note The default duration of any two consecutive keyframes is the same. So for a smoother animation, it is
     *      suggested to regularly sample the viewpoints (as equally as possible).
     *
     * \attention If a Constraint is attached to the frame() (see Frame::constraint()), it should be deactivated before
     *      calling start_interpolation(), otherwise the interpolated motion (computed as if there was no constraint) will
     *      probably be erroneous.
     *
     * Animation example:
     *      \code
     *          // the KeyframeInterpolator kfi is given the camera's frame that it will be driven over time.
     *          kfi = new KeyframeInterpolator( camera()->frame() );
     *          kfi->add_keyframe(...);
     *          kfi->add_keyframe(...);
     *          // ...and so on for all the keyframes.
     *          // starts animation
     *          kfi->start_interpolation();
     *      \endcode
     */
    class KeyframeInterpolator
    {
    public:
        /**
         * \brief Creates a KeyframeInterpolator, with \p frame as associated frame().
         * \details The frame() can be set or changed using set_frame(). The interpolation_speed() and
         *      interpolation_period() are set to their default values.
         * \param frame The frame to be associated with the KeyframeInterpolator.
         */
        explicit KeyframeInterpolator(Frame *frame = nullptr);

        /** Virtual destructor. Clears the keyframe path. */
        virtual ~KeyframeInterpolator();

        /*! \name Path creation and modification*/
        //@{
    public:
        /**
         * \brief Appends a new keyframe to the path.
         * \details Same as add_keyframe(const Frame&, float), except that the keyframe_time() is automatically set
         *      to the previous keyframe_time() plus one second (or 0.0 if there is no previous keyframe).
         * \param frame The frame to be added as a keyframe.
         * \return \c true if the keyframe has been successfully added.
         */
        bool add_keyframe(const Frame& frame);

        /**
         * \brief Appends a new keyframe to the path, with its associated \p time (in seconds).
         * \details The path will use the current \p frame state.
         * \param frame The frame to be added as a keyframe.
         * \param time The time associated with the keyframe.
         * \return \c true if the keyframe has been successfully added.
         * \attention The keyframe_time() has to be monotonically increasing over keyframes.
         */
        bool add_keyframe(const Frame& frame, float time);

        /**
         * \brief Appends a new keyframe that looks at \p target, at the given \p time (in seconds).
         * \details Same as add_keyframe(const Frame&, float), but the point the camera looks at is
         *      recorded alongside the pose.
         *
         *      **What the target is for.** Between two keyframes the orientation is blended from
         *      the complete keyframe orientations, and such a blend has no notion of a subject:
         *      the aim leaves the subject in the middle of a segment and comes back onto it at the
         *      next keyframe, so an orbit's subject drifts sideways and back on every segment. The
         *      look-at points are interpolated over the same parameter as the positions instead,
         *      and each blended orientation is turned the shortest way onto them: the subject stays
         *      still, a pan keeps passing over it, and the roll each keyframe orientation carries
         *      is kept (the turn is about an axis perpendicular to the view direction, so it never
         *      twists the image). Positions, timing and the speed profiles are not changed.
         *
         *      **How to obtain one.** The target is a point in world space, and its *distance*
         *      matters as much as its direction, because the point itself is interpolated: it
         *      should sit where the subject is, not at an arbitrary depth down the same ray. With
         *      a Viewer at hand:
         *      - The point a user just clicked: Viewer::pick(x, y) returns a PickResult whose
         *        \c position is the world-space surface point under the pixel, and whose \c model
         *        tells which object it belongs to. Take it at the moment the keyframe is
         *        recorded, once, and store it with the keyframe.
         *      - A stable point of the subject when the surface is animated, thin or noisy (a
         *        point cloud that flickers, a billboard, a mesh whose surface moves): the
         *        model's bounding_box().center(), or camera()->pivot_point() when the user set
         *        one, or camera()->scene_center().
         *      - The point the animation is authored around, when the path comes from a script
         *        rather than from interaction: a joint position, a face centroid, the centre of
         *        the sphere the camera orbits.
         *      Do not take the depth at the screen centre as the target: the depth there is
         *      whatever happens to be nearest along that ray, it differs from keyframe to
         *      keyframe, and a leaf or a snowflake crossing the centre would move the target.
         *      If only a direction is available, give every keyframe one and the same distance
         *      (the subject's distance) rather than a per-keyframe depth.
         *
         *      **When it is worth setting.** Whenever the poses alone do not say what the path is
         *      meant to look at:
         *      - the orientations were not recorded by turning a camera around a subject
         *        (hand-authored frames, frames copied from elsewhere, a path whose orientations
         *        look the same way throughout but that is meant to travel over a subject);
         *      - the subject is not where all the view rays nearly meet: it moves during the shot,
         *        or the camera dollies past it while orbiting;
         *      - the subject should be an exact point even though the orientations look slightly
         *        beside it, e.g. to keep a model precisely centred, or to re-aim a loosely recorded
         *        path.
         *      A target set here replaces the derived one for that keyframe only: keyframes left
         *      without one still get theirs derived from their own position and view direction, so
         *      a path may mix both.
         *
         *      **When it can be ignored.** Plenty of paths need no target at all, because one is
         *      derived from the poses themselves (see keyframe_target()): the point the keyframe
         *      view rays nearly meet (within 1 degree) when there is one, which is the subject an
         *      orbit turns around; otherwise each keyframe's own view ray at the median distance
         *      to that point (a subject that moves), and for parallel view rays (a pan) at the
         *      path's keyframe spacing, where the aim is already on the ray and nothing changes.
         *      The derivation reads only the keyframes, never the scene, so nothing that crosses
         *      the screen can bias it. Two-keyframe paths slerp and need nothing either, a camera
         *      sitting on its own target is left to the blend, and interpolation_method() FITTING
         *      ignores targets entirely, since it fits the positions and keeps the blend.
         * \param frame The frame to be added as a keyframe.
         * \param target The point the keyframe looks at, in world space.
         * \param time The time associated with the keyframe.
         * \return \c true if the keyframe has been successfully added.
         * \attention The keyframe_time() has to be monotonically increasing over keyframes.
         * \sa set_keyframe_target(), keyframe_target(), interpolation_method()
         */
        bool add_keyframe(const Frame& frame, const vec3& target, float time);

        /**
         * \brief Removes the lastly added keyframe from the path.
         * \details This is the reverse operation of add_keyframe(const Frame&) and add_keyframe(const Frame&, float).
         */
        void delete_last_keyframe();

        /**
         * \brief Atomically replaces the path with \p frames, \p times and optional \p dwells.
         * \details Unlike repeated add_keyframe() calls, this preserves loaded-style paths
         *      with coincident poses or nonmonotone times. A size mismatch leaves the path
         *      unchanged and returns false. Periodic endpoint policy is preserved.
         * \note The replacement poses carry no look-at target: after this call every keyframe uses
         *      the target derived from its own position and view direction. Record the targets
         *      again with set_keyframe_target() if the path had them.
         * \param frames The replacement poses.
         * \param times One timestamp per pose, in seconds.
         * \param dwells Optional dwell seconds per pose; omitted entries default to zero.
         * \return \c true when the path was replaced.
         * \sa set_keyframe_target()
         */
        bool replace_keyframes(const std::vector<Frame>& frames,
                               const std::vector<float>& times,
                               const std::vector<float>& dwells);

        /**
         * \brief Sets the time corresponding to the \p index-th keyframe.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \param t The time to be set for the keyframe.
         * \note The time \c t has to be monotonically increasing over keyframes.
         * \sa keyframe_time()
         */
        void set_keyframe_time(std::size_t index, float t);

        /**
         * \brief Sets the position of the \p index-th keyframe.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \param pos The position to be set for the keyframe.
         * \sa keyframe_time()
         */
        void set_keyframe_position(std::size_t index, const vec3& pos);

        /**
         * \brief Sets the orientation of the \p index-th keyframe.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \note A look-at target recorded for this keyframe stays as it is, and the new orientation
         *      is turned onto it where the path is sampled: the stored orientation is the one set
         *      here, the sampled one is aimed at the subject (see set_keyframe_target()).
         * \param index The index of the keyframe.
         * \param q The orientation to be set for the keyframe.
         * \sa keyframe_time(), set_keyframe_target()
         */
        void set_keyframe_orientation(std::size_t index, const quat& q);

        /**
         * \brief Sets the point the \p index-th keyframe looks at.
         * \details Use it to aim a keyframe's recorded orientation at a subject it does not look at
         *      exactly, to move the subject an orbit turns around, or to fill in the one keyframe of
         *      a recorded path that misses its subject.
         *
         *      Where the point comes from is the same question as for
         *      add_keyframe(const Frame&, const vec3&, float), which also says when a target is
         *      worth setting and when the derived one is enough: a picked surface point
         *      (Viewer::pick() -> PickResult::position), a stable point of the subject such as
         *      model->bounding_box().center() or camera()->pivot_point(), or the point the
         *      animation is authored around. Its distance matters as much as its direction, since
         *      the target is interpolated rather than used as a ray.
         *
         *      Neither the stored position nor the stored orientation is changed:
         *      set_keyframe_position() and set_keyframe_orientation() are what edit them. The
         *      target is applied while the path is sampled: a keyframe whose orientation looks
         *      beside its target is turned onto it (by that difference, small if the camera was
         *      recorded with the subject in view), and a pause at that keyframe holds that turned
         *      orientation instead of the recorded one. The path is marked for resampling, so this
         *      may be called before or after interpolate()/start_interpolation(), but the new aim
         *      is only seen once the path is sampled again.
         *
         *      Setting a target cannot be undone: a keyframe that came without one keeps its
         *      derived target, and to go back to that, delete and re-add the keyframe.
         * \param index The index of the keyframe, in [0, number_of_keyframes()-1].
         * \param target The look-at point, in world space.
         * \sa keyframe_target(), add_keyframe(const Frame&, const vec3&, float)
         */
        void set_keyframe_target(std::size_t index, const vec3& target);

        /**
         * \brief Removes all keyframes from the path.
         * \details Upon return, the number_of_keyframes() will return 0.
         */
        void delete_path();
        //@}

        /*! \name Associated Frame */
        //@{
    public:
        /**
         * \brief Returns the associated Frame, which is interpolated by the KeyframeInterpolator.
         * \details The returned Frame was set using set_frame() or with the KeyframeInterpolator constructor.
         *      When is_interpolation_started(), this Frame's position and orientation will regularly be updated
         *      by a timer, so that they follow the KeyframeInterpolator path.
         * \return The associated Frame.
         * \sa set_frame()
         */
        Frame* frame() const { return frame_; }

    public:
        /**
         * \brief Sets the frame() associated with the KeyframeInterpolator.
         * \param frame The frame to be associated with the KeyframeInterpolator.
         */
        void set_frame(Frame* const frame) { frame_ = frame; }
        //@}

        /*! \name Access keyframe and path parameters */
        //@{
    public:
        /**
         * \brief Returns the number of keyframes used by the interpolation.
         * \details Use add_keyframe() to add new keyframes.
         * \return The number of keyframes.
         */
        std::size_t number_of_keyframes() const { return keyframes_.size(); }

        /**
         * \brief Returns the Frame associated with the keyframe at \p index.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \return The Frame associated with the keyframe.
         * \sa keyframe_time()
         */
        Frame keyframe(std::size_t index) const;

        /**
         * \brief Returns the time corresponding to the \p index-th keyframe.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \return The time corresponding to the keyframe.
         * \sa set_keyframe_time().
         */
        float keyframe_time(std::size_t index) const;

        /**
         * \brief Returns the position of the \p index-th keyframe.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \return The position of the keyframe.
         * \sa set_keyframe_position()
         */
        const vec3& keyframe_position(std::size_t index) const;

        /**
         * \brief Returns the orientation of the \p index-th keyframe.
         * \details The \p index has to be in the range [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \return The orientation of the keyframe.
         * \sa set_keyframe_orientation()
         */
        const quat& keyframe_orientation(std::size_t index) const;

        /**
         * \brief Returns the point the \p index-th keyframe looks at.
         * \details This is the target set with set_keyframe_target() or
         *      add_keyframe(const Frame&, const vec3&, float), or, for a keyframe that has no
         *      recorded target, the point along its view ray at the path's focus distance.
         * \param index The index of the keyframe.
         * \return The look-at point.
         * \sa set_keyframe_target()
         */
        vec3 keyframe_target(std::size_t index) const;

        /**
         * \brief Returns whether the \p index-th keyframe records an aim target.
         * \details A keyframe records its target with set_keyframe_target() or
         *      add_keyframe(const Frame&, const vec3&, float). Without one, the point
         *      keyframe_target() reports is derived from the poses. The difference matters
         *      to a host that edits poses: a recorded target turns the sampled pose back
         *      onto that point whatever the stored orientation, so only its roll can be
         *      edited, while a derived one follows the poses as they are edited.
         * \param index The index of the keyframe.
         * \return \c true when the keyframe records a target.
         * \sa set_keyframe_target(), keyframe_target()
         */
        bool keyframe_has_target(std::size_t index) const;

        /**
         * \brief Returns the duration of the KeyframeInterpolator path, expressed in seconds.
         * \details The duration simply corresponds to last_time() - first_time(). It returns 0.0 if the path has less
         *      than 2 keyframes.
         * \return The duration of the path.
         * \sa keyframe_time().
         */
        float duration() const;

        /**
         * \brief Returns the time corresponding to the first keyframe, expressed in seconds.
         * \details Returns 0.0 if the path is empty.
         * \return The time of the first keyframe.
         * \sa last_time(), duration(), and keyframe_time().
         */
        float first_time() const;

        /**
         * \brief Returns the time corresponding to the last keyframe, expressed in seconds.
         * \details Returns 0.0 if the path is empty.
         * \return The time of the last keyframe.
         * \sa first_time(), duration(), and keyframe_time().
         */
        float last_time() const;

        /**
         * \brief Returns the playback position in seconds, along the path's timeline (travel plus dwell).
         * \details The position of the sample the associated frame currently holds: 0 at the first
         *      sample, growing along the timeline and reaching the path's end. It is preserved
         *      while playback is paused and is 0 for an empty or newly edited path.
         * \return The playback position in seconds (0 for an empty path or no sample yet).
         * \sa total_duration(), keyframe_time().
         */
        float playback_elapsed() const;
        //@}

        /*! \name Interpolation parameters */
        //@{
    public:

        /** Interpolation method */
        enum Method {
            FITTING,        ///< Fit a curve to the keyframes
            INTERPOLATION   ///< Interpolate between keyframes
        };
        /**
         * \brief Returns the interpolation method.
         * \details Default value is \c INTERPOLATION (cubic spline interpolation).
         * \return The interpolation method.
         */
        Method interpolation_method() const { return interpolation_method_; }

        /** Speed profile within one travel segment. */
        enum SpeedProfile {
            RAMP_CRUISE_RAMP,   ///< Accelerate, cruise at constant speed, decelerate (default)
            WHOLE_SEGMENT_EASE  ///< One easing polynomial over the whole segment, no cruise
        };
        /**
         * \brief Returns the speed profile used within a travel segment.
         * \details Default value is \c RAMP_CRUISE_RAMP. \c WHOLE_SEGMENT_EASE is a
         *      prototype for A/B comparison that matches the reference camera-path
         *      implementation: a segment that starts and ends at rest is eased over its
         *      whole length, so it never reaches a constant speed.
         * \return The speed profile.
         */
        SpeedProfile speed_profile() const { return speed_profile_; }

        /**
         * \brief Sets the speed profile used within a travel segment.
         * \details Changing the profile stops playback and invalidates the interpolated
         *      path, which is rebuilt on the next interpolate().
         * \param profile The profile to use.
         */
        void set_speed_profile(SpeedProfile profile);

        /**
         * \brief Returns the current interpolation speed.
         * \details Default value is 1.0, which means keyframe_time() will be matched during the interpolation
         *      (provided that your main loop is fast enough).
         * \return The interpolation speed.
         */
        float interpolation_speed() const { return interpolation_speed_; }

        /**
         * \brief Returns the current interpolation period, expressed in milliseconds.
         * \details The update of the frame() state will be done by a timer at this period when
         *      is_interpolation_started(). This period (multiplied by interpolation_speed()) will be added to the
         *      next frame's time.
         *      The interpolation_period() multiplied by frame_rate() is always equal to 1.0.
         * \return The interpolation period in milliseconds.
         */
        int interpolation_period() const { return static_cast<int>(1000.0 / fps_); }

        /**
         * \brief Returns the desired frame rate. Default value is 30.
         * \details The frame_rate() multiplied by interpolation_period() is always equal to 1.0.
         * \return The frame rate.
         */
        int frame_rate() const { return fps_; }

    public:
        /**
         * \brief Sets the interpolation_method().
         * \param m The interpolation method.
         */
        void set_interpolation_method(Method m);

        /**
         * \brief Sets the interpolation_speed().
         * \param speed Positive finite interpolation speed. Changing it stops playback.
         */
        void set_interpolation_speed(float speed);

        /**
         * \brief Sets the desired frame rate.
         * \param fps Frame rate in 1..1000. Changing it stops playback.
         */
        void set_frame_rate(int fps);

        /**
         * \brief Sets whether the path is interpolated as a closed periodic loop.
         * \details Periodic interpolation has an effect only for cubic interpolation with at least
         *      three distinct keyframes whose first and last poses are identical. It wraps position
         *      spline boundary conditions and orientation tangents across the duplicated closing
         *      keyframe. Without a dwell there, playback passes the closing pose at cruise speed
         *      instead of stopping at both copies. Otherwise interpolation remains open.
         * \param periodic Whether to use periodic endpoint handling. Changing it stops playback.
         */
        void set_path_periodic(bool periodic);
        /// \return Whether periodic endpoint handling was requested.
        bool is_path_periodic() const { return path_is_periodic_; }
        //@}

        /*! \name Interpolation */
        //@{
    public:
        /**
         * \brief Returns whether the interpolation is being performed.
         * \details Use start_interpolation(), stop_interpolation() or toggle_interpolation() to modify this state.
         * \return \c true if the interpolation is started, \c false otherwise.
         */
        bool is_interpolation_started() const { return interpolation_started_; }

    public:
        /**
         * \brief Starts the interpolation process.
         * \details A timer is started with an interpolation_period() period that updates the frame()'s position and
         *      orientation. is_interpolation_started() will return \c true until stop_interpolation() or
         *      toggle_interpolation() is called.
         * \note The keyframes must be defined (see add_keyframe()) \e before you start_interpolation(), or else
         *      the interpolation will naturally immediately stop.
         */
        void start_interpolation();

        /**
         * \brief Start interpolation without creating a timer or worker thread.
         * \details The host must call advance_interpolation() at
         * interpolation_period() intervals. Stop and restart preserve the next
         * sample; completion resets to the first. Use a fresh interpolator for
         * manual mode: switching an instance that used timer playback is rejected.
         */
        void start_manual_interpolation();
        /**
         * \brief Advance manual playback by one interpolation sample.
         * \return True when a sample was applied; false when manual playback is inactive.
         */
        bool advance_interpolation();

        /**
         * \brief Stops playback and positions the frame and playhead at the given keyframe.
         * \details The index must be in [0, number_of_keyframes() - 1]. The elapsed time
         *      includes all preceding travel and dwell; manual playback resumes at the first
         *      interpolation sample at or after that position.
         * \param index The keyframe to seek to.
         */
        void seek_to_keyframe(std::size_t index);

        /**
         * \brief Stops an interpolation started with start_interpolation().
         * \details Interrupts the playback thread and waits for it to finish, so the frame() and the keyframes may
         *      be modified (or the interpolator destroyed) as soon as this method returns.
         * \sa start_interpolation(), is_interpolation_started(), and toggle_interpolation().
         */
        void stop_interpolation();

        /**
         * \brief Calls start_interpolation() or stop_interpolation(), depending on is_interpolation_started().
         */
        void toggle_interpolation() {
            if (is_interpolation_started())
                stop_interpolation();
            else
                start_interpolation();
        }

    public:
        /**
         * \brief Computes and returns all the interpolated frames.
         * \return A vector of interpolated frames.
         */
        const std::vector<Frame>& interpolate();

        /**
         * \brief Returns the duration of the path, in seconds.
         * \details This is the timeline interpolate() samples: the travel time between
         *      consecutive keyframes plus the dwell time of every keyframe. At an
         *      interpolation speed of 1.0 it is also the duration of the playback and of a
         *      recorded video, which is what a UI shows next to "Record Video".
         * \return The duration in seconds (0 for an empty path).
         * \sa keyframe_dwell(), duration()
         */
        float total_duration() const;

    private:
        // Where each keyframe sits along the path, as a fraction of the path's total: 0 at the
        // first keyframe, 1 at the last.
        //
        // length_fraction() is the fraction of the path's LENGTH at which a keyframe sits: it
        // is the position spline's own parameter, and the pose must be read with it.
        std::vector<float> length_fraction() const;

        // The point every keyframe looks at: the recorded target where there is one, and
        // otherwise the point along the keyframe's view ray at the path's focus distance.
        std::vector<vec3> resolved_targets() const;

        // Cinematic speed profile within one travel segment: fraction of the segment's length
        // covered at time fraction w (in [0,1]). stop_start/stop_end say whether the camera is
        // at rest at the segment's ends. Every run of travel cruises at the same speed and the
        // ramp joins it with the same speed, so neither the speed nor the distance jumps.
        // `profile` selects the ramp-cruise-ramp shape or the whole-segment easing prototype.
        static float segment_fraction(float w, bool stop_start, bool stop_end, SpeedProfile profile);

    public:
        //@}

        /*! \name Path drawing */
        //@{
    public:

        /**
         * \brief Fills \p drawable with the interpolated camera path, for drawing it as
         *      scene geometry.
         * \details The polyline takes part in the normal scene pass, so scene surfaces
         *      occlude it and it is drawn like any other drawable on both backends. Add the
         *      drawable to the viewer's scene (e.g. with Viewer::add_drawable()) and refresh
         *      it when the keyframes change. The line is a plain wide line (no cylinder
         *      impostor), so \p thickness is its on-screen width in pixels.
         * \param drawable The drawable to fill; its buffers, color and line style are replaced.
         * \param thickness The thickness of the path, in pixels.
         * \param color The color of the path.
         * \return \c false, leaving \p drawable untouched, if the path has fewer than two
         *      interpolated samples (fewer than two keyframes, or interpolation failed).
         */
        bool update_path_drawable(LinesDrawable& drawable, float thickness = 2.0f,
                                  const vec4& color = vec4(0.15f, 0.45f, 1.0f, 1.0f));

        /**
         * \brief Fills \p drawable with the keyframe cameras as solid glyphs, for drawing
         *      them as scene geometry.
         * \details A drawable filled here takes part in the normal depth pass: the back side of each glyph is
         *      hidden behind its front side, and scene surfaces occlude the glyphs (and
         *      the glyphs occlude them) on both backends. Add the drawable to the viewer's
         *      scene (e.g. with Viewer::add_drawable()) and refresh it when the keyframes,
         *      the camera's projection, or \p camera_width changes. Each glyph is a solid
         *      view frustum with its apex at the keyframe position, opening along that
         *      keyframe's view direction, with an up arrow on its front face; \p camera_width
         *      sets the front face's width, the screen aspect its height and the field of
         *      view its depth. Because the glyphs are ordinary triangles, they can also be
         *      picked: glyph \c i owns the triangles
         *      [i * camera_glyph_triangles(), (i + 1) * camera_glyph_triangles()).
         * \param drawable The drawable to fill; its buffers and color are replaced.
         * \param camera The current camera; its field of view and screen aspect size the glyphs.
         * \param camera_width Controls the size of the glyphs, in world units. A good value
         *      can be 5% of the scene radius, or 10% of the character height (in walking mode).
         * \param color The color of the glyphs.
         * \return \c false, leaving \p drawable untouched, if the path has no keyframe, if
         *      \p camera is null, or if \p camera_width is not a positive finite number.
         */
        bool update_cameras_drawable(TrianglesDrawable& drawable, const Camera* camera, float camera_width,
                                     const vec4& color = vec4(0.2f, 0.7f, 0.3f, 1.0f)) const;

        /**
         * \brief The number of triangles one camera glyph occupies in update_cameras_drawable().
         * \details The glyph mesh has a fixed topology, so the count is the same for every
         *      keyframe and does not depend on camera_width, the camera's field of view, the
         *      screen aspect or the number of keyframes; those only move the glyph vertices.
         *      In a drawable filled by update_cameras_drawable(), glyph \c i owns the
         *      triangles [i * camera_glyph_triangles(), (i + 1) * camera_glyph_triangles()),
         *      so a picked triangle \c t belongs to keyframe \c t / camera_glyph_triangles().
         * \return The glyph's triangle count (7 with the current mesh). Call this instead of
         *      hard-coding the number.
         * \note The mapping assumes the drawable's element buffer holds nothing but these
         *      glyphs, i.e. it was filled by update_cameras_drawable() alone. Refill the
         *      drawable whenever the keyframes, the camera's projection or the glyph width
         *      change; a stale drawable maps picked triangles to the old keyframes.
         * \sa update_cameras_drawable()
         */
        static std::size_t camera_glyph_triangles();

        //@}

        /*! \name Dwell time */
        //@{
    public:
        /**
         * \brief Sets the dwell time of the \p index-th keyframe.
         * \details The camera pauses for \p seconds at this keyframe before proceeding
         *      to the next one. The \p index has to be in the range
         *      [0, number_of_keyframes()-1].
         * \param index The index of the keyframe.
         * \param seconds Seconds to pause at the keyframe (0 = no pause).
         * \sa keyframe_dwell()
         */
        void set_keyframe_dwell(std::size_t index, float seconds);

        /**
         * \brief Returns the dwell time of the \p index-th keyframe, in seconds.
         * \param index The index of the keyframe.
         * \return The dwell time in seconds.
         * \sa set_keyframe_dwell()
         */
        float keyframe_dwell(std::size_t index) const;
        //@}

        /*! \name Stream io */
        //@{
    public:
        /**
         * \brief Writes the camera path's keyframes to a stream.
         * \details Each keyframe writes its position, orientation and time, its dwell when it has
         *      one, and its look-at target when one was recorded (a \c target: line). A keyframe
         *      without a recorded target writes no target line, so paths that never recorded one
         *      save exactly as before.
         * \param output The stream that receives the keyframes.
         * \return \c true if the keyframes were successfully written.
         * \sa keyframe_target()
         */
        bool save_keyframes(std::ostream& output) const;
        /**
         * \brief Reads the camera path's keyframes from a stream.
         * \details The optional \c target: line of a keyframe is read back when present; a file
         *      written without targets (which includes every file written by an earlier version)
         *      reads back as a path whose targets are derived from the keyframes themselves.
         * \param input The stream that supplies the keyframes.
         * \return \c true if the keyframes were successfully read.
         * \sa keyframe_target()
         */
        bool load_keyframes(std::istream& input);
        //@}

    protected:
        // Fills \p samples with \p num_frames poses sampled every \p interval seconds from the
        // path's start, the last one landing exactly on its end. The default is the library's
        // own scheme: ramp-cruise-ramp timing, natural cubic positions, squad orientations.
        // A subclass can replace the scheme while keeping the timeline, the playback and the
        // editors (see KeyframeInterpolator_NEW). \p samples is empty on entry.
        virtual void compute_interpolated_path(std::vector<Frame> &samples, int num_frames, float interval);

    private:
        // Copy constructor and operator= are declared private and undefined
        // Prevents everyone from trying to use them
        KeyframeInterpolator(const KeyframeInterpolator& kfi);
        KeyframeInterpolator& operator=(const KeyframeInterpolator& kfi);

        // Internal private Keyframe representation
        class Keyframe
        {
        public:
            Keyframe(const Frame& fr, float t);
            const vec3& position() const { return p_; }
            const quat& orientation() const { return q_; }
            float time() const { return time_; }
            void set_time(float t) { time_ = t; }
            void set_position(const vec3& p) { p_ = p; }
            void set_orientation(const quat& q) { q_ = q; }
            /**
             * \brief Returns the dwell time at this keyframe, in seconds.
             * \details The camera pauses for dwell_time() seconds at this keyframe
             *      before proceeding to the next one. Default is 0 (no pause).
             * \return The dwell time in seconds.
             * \sa set_dwell_time()
             */
            float dwell_time() const { return dwell_time_; }
            /**
             * \brief Sets the dwell time at this keyframe, in seconds.
             * \param seconds Seconds to pause at this keyframe before moving on.
             * \sa dwell_time()
             */
            void set_dwell_time(float seconds) { dwell_time_ = seconds; }
            /**
             * \brief Returns whether a look-at point was recorded with this keyframe.
             * \details \c false for a keyframe added from a pose alone: the point it looks at is
             *      then derived from that pose's position and view direction when the path is
             *      sampled (see KeyframeInterpolator::keyframe_target()).
             * \return \c true if target() is a recorded point.
             * \sa target(), set_target()
             */
            bool has_target() const { return has_target_; }
            /**
             * \brief Returns the point recorded as the one this keyframe looks at.
             * \details Only meaningful when has_target(); otherwise the zero vector, and the
             *      point used is the one derived from this keyframe's position and view direction.
             * \return The recorded look-at point, in world space.
             * \sa has_target(), set_target()
             */
            const vec3& target() const { return target_; }
            /**
             * \brief Records the point this keyframe looks at.
             * \details After this call has_target() is \c true, and the point replaces the one
             *      derived from this keyframe's position and view direction.
             * \param t The look-at point, in world space.
             * \sa has_target(), target()
             */
            void set_target(const vec3& t) { target_ = t; has_target_ = true; }
            void flip_if_needed(const quat& prev); // flip its orientation if needed
        private:
            vec3 p_;
            quat q_;
            float time_;
            float dwell_time_ = 0.0f; //!< Seconds to pause at this keyframe (0 = no pause).
            vec3 target_ = vec3(0);   //!< The point the camera looks at, when one was recorded.
            bool has_target_ = false; //!< Whether target_ was recorded (otherwise it is derived).
        };

        // Appends the keyframe cameras as glyph triangles to the given buffers: the glyph
        // mesh is created once (shape::create_camera) and instanced per keyframe with that
        // keyframe's Frame matrix. Every glyph contributes the same triangle range, and
        // glyph i occupies the contiguous indices [i * camera_glyph_triangles(), ...), which
        // is what maps a picked triangle back to its keyframe.
        void append_camera_glyphs(float camera_width, float fov, float aspect,
                                  std::vector<vec3>& points, std::vector<unsigned int>& indices) const;

    private:
        // Associated frame
        Frame* frame_;

        // Keyframes
        std::vector<Keyframe> keyframes_;
        std::vector<Frame> interpolated_path_;

        // Rhythm. Playback runs on a thread owned by this object: stop_interpolation()
        // interrupts it and joins it, so no callback can outlive the interpolator, its frame
        // or its path.
        std::thread playback_thread_;
        std::mutex playback_mutex_;
        std::condition_variable playback_cv_;
        bool playback_stop_requested_ = false; //!< Guarded by playback_mutex_.
        // The interpolation loop, run on playback_thread_.
        void run_playback();
        // Sleeps for the frame period; returns false if playback was asked to stop meanwhile.
        bool wait_for_next_frame(int delay_ms);
        int fps_;
        Method interpolation_method_;
        SpeedProfile speed_profile_;
        float interpolation_speed_;
        bool interpolation_started_;
        bool manual_playback_ = false;
        bool timer_mode_used_ = false;
        int last_stopped_index_;
        float playback_elapsed_ = 0.0f;

        // is path valid? Adding new keyframes or editing a keyframe invalidates the path
        bool pathIsValid_;
        bool path_is_periodic_ = false;

    public:
        Signal<> frame_interpolated;    ///< Emitted when a frame is interpolated.
        Signal<> interpolation_stopped; ///< Emitted when the interpolation is stopped.
    };

}


#endif // EASY3D_RENDERER_KEYFRAME_INTERPOLATOR_H
