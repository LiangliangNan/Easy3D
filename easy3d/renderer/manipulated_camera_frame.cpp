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

/** ----------------------------------------------------------
 *
 * the code is adapted from libQGLViewer with modifications.
 *		- libQGLViewer (Version 2.7.1, Nov 17th, 2017)
 * The original code is available at
 * http://libqglviewer.com/
 *
 * libQGLViewer is a C++ library based on Qt that eases the
 * creation of OpenGL 3D viewers.
 *
 *----------------------------------------------------------*/

#include <easy3d/renderer/manipulated_camera_frame.h>
#include <easy3d/renderer/camera.h>

#include <algorithm>


namespace easy3d {


	ManipulatedCameraFrame::ManipulatedCameraFrame()
        : zooms_on_pivot_point_(true)
	{
	}

	/*! Equal operator. Calls ManipulatedFrame::operator=() and then copy
	 * attributes. */
	ManipulatedCameraFrame &ManipulatedCameraFrame::operator=(const ManipulatedCameraFrame &mcf)
	{
		ManipulatedFrame::operator=(mcf);
		set_zooms_on_pivot_point(mcf.zooms_on_pivot_point_);
		return *this;
	}

	/*! Copy constructor. Performs a deep copy of all members using operator=(). */
	ManipulatedCameraFrame::ManipulatedCameraFrame(const ManipulatedCameraFrame &mcf)
		: ManipulatedFrame(mcf)
	{
		(*this) = mcf;
	}

	////////////////////////////////////////////////////////////////////////////////
	//                 M o u s e    h a n d l i n g                               //
	////////////////////////////////////////////////////////////////////////////////

	void ManipulatedCameraFrame::action_rotate(int x, int y, int dx, int dy, Camera *const camera, ScreenAxis axis)
	{
        if (dx == 0 && dy == 0)
            return;

        const vec3& trans = camera->projected_coordinates_of(pivot_point());
        DLOG_IF(has_nan(trans), ERROR)
                        << "projectedCoordinatesOf(pivot_point()): " << trans
                        << "\n\tpivotPoint():    " << pivot_point()
                        << "\n\tcamera position: " << camera->position()
                        << "\n\tcamera orientation: " << camera->orientation();
        if (has_nan(trans))
            return;

        const int w = camera->screen_width();
        const int h = camera->screen_height();

        static CameraConstraint cons(camera);
        switch (axis) {
            case NONE:
                set_constraint(nullptr);
                break;
            case ORTHOGONAL:
                cons.set_rotation_constraint(AxisPlaneConstraint::AXIS, vec3(0, 0, 1));
                set_constraint(&cons);
                break;
            case VERTICAL:
                cons.set_rotation_constraint(AxisPlaneConstraint::AXIS, vec3(0, 1, 0));
                set_constraint(&cons);
                break;
            case HORIZONTAL:
                cons.set_rotation_constraint(AxisPlaneConstraint::AXIS, vec3(1, 0, 0));
                set_constraint(&cons);
                break;
        }

        const int pre_x = x - dx;
        const int pre_y = y - dy;
        const quat &rot = deformed_ball_quaternion(x, y, pre_x, pre_y, trans.x, trans.y, w, h);
        // Rotates the ManipulatedCameraFrame around its pivot_point() instead of its origin.
        rotate_around_point(rot, pivot_point());

        modified.send();
	}


	void ManipulatedCameraFrame::action_translate(int x, int y, int dx, int dy, Camera *const camera, ScreenAxis axis)
	{
        //todo: not fully tested
        //todo: use the Constraint class
        if (dx == 0 && dy == 0)
            return;

        vec3 trans;
        if (axis == NONE)
            trans = vec3(-static_cast<float>(dx), static_cast<float>(dy), 0.0f);
        else if (axis == HORIZONTAL)
            trans = vec3(-static_cast<float>(dx), 0.0f, 0.0f);
        else if (axis == VERTICAL)
            trans = vec3(0.0f, static_cast<float>(dy), 0.0f);
        else
            return;

        // Scale to fit the screen mouse displacement
        switch (camera->type()) {
        case Camera::PERSPECTIVE:
            trans *= 2.0f * std::tan(camera->field_of_view() / 2.0f) *
                     std::fabs((camera->frame()->coordinates_of(pivot_point())).z) /
                     static_cast<float>(camera->screen_height());
            break;
        case Camera::ORTHOGRAPHIC: {
            float w, h;
            camera->get_ortho_width_height(w, h);
            trans[0] *= 2.0f * w / static_cast<float>(camera->screen_width());
            trans[1] *= 2.0f * h / static_cast<float>(camera->screen_height());
            break;
        }
        }

        translate(inverse_transform_of(translation_sensitivity() * trans));
        modified.send();
	}


	void ManipulatedCameraFrame::action_zoom(int wheel_dy, Camera *const camera)
	{
	    const float delta = wheel_delta(wheel_dy);
	    if (!std::isfinite(delta))
	        return;

	    const float radius = camera->scene_radius();
	    const float safe_radius = std::isfinite(radius) && radius > 0.0f ? radius : 1.0f;
	    const float min_distance = std::max(camera->z_near(), 1e-3f * safe_radius);
	    const float max_distance = 100.0f * safe_radius;

	    if (zooms_on_pivot_point_) {
	        // Clamp the camera-to-pivot distance. This keeps the zoom responsive at the limits
	        // and avoids numerical instability and overflow.
	        const vec3 direction = camera->pivot_point() - position();
	        const float distance_squared = dot(direction, direction);
	        if (!std::isfinite(distance_squared) || distance_squared <= 0.0f)
	            return;
	        const float distance = std::sqrt(distance_squared);
	        const float new_distance = distance * (1.0f - delta);
	        if (!std::isfinite(new_distance))
	            return;
	        const float clamped_distance = clamp(new_distance, min_distance, max_distance);
	        const float actual_delta = 1.0f - clamped_distance / distance;
	        translate(actual_delta * direction);
	    }
	    else {
	        // Clamp the new depth of the scene center along the camera's local Z axis.
	        const vec3& target = camera->frame()->coordinates_of(camera->scene_center());
	        const float depth = -target.z;
	        if (!std::isfinite(depth) || depth <= 0.0f)
	            return;
	        const float new_depth = depth * (1.0f - delta);
	        if (!std::isfinite(new_depth))
	            return;
	        const float clamped_depth = clamp(new_depth, min_distance, max_distance);
	        const float actual_delta = 1.0f - clamped_depth / depth;
	        // Translation in camera space, then in world space.
	        translate(inverse_transform_of(vec3(0.0f, 0.0f, target.z * actual_delta)));
	    }

        modified.send();

		if (previous_constraint_)
			set_constraint(previous_constraint_);
	}


	void ManipulatedCameraFrame::action_turn(float angle_radian, Camera *const) {
		// Rotate around the current camera Y axis.
        const quat rot(vec3(0.0, 1.0, 0.0), angle_radian);
		rotate(rot);
        modified.send();
	}

}
