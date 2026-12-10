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

#include <easy3d/renderer/drawable_points.h>
#include <easy3d/util/setting.h>
#include <cmath>
#include <stdexcept>

namespace easy3d {
    PointsDrawable::PointsDrawable(const std::string &name /*= ""*/, Model* model)
            : Drawable(name, model), point_size_(2.0f), impostor_type_(PLAIN)
    {
        lighting_two_sides_ = setting::points_drawable_two_side_lighting;
        distinct_back_color_ = setting::points_drawable_distinct_backside_color;
        back_color_ = setting::points_drawable_backside_color;
        set_uniform_coloring(vec4(0.0f, 1.0f, 0.0f, 1.0f));
    }

    void PointsDrawable::set_point_size(float diameter) {
        if (!std::isfinite(diameter) || diameter <= 0)
            throw std::invalid_argument("point size must be positive and finite");
        point_size_ = diameter;
    }
}
