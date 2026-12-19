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


#ifndef EASY3D_CORE_RANDOM_H
#define EASY3D_CORE_RANDOM_H

#include <cmath>
#include <cstdlib>
#include <random>

#include <easy3d/core/types.h>


namespace easy3d {


    /**
     * \brief Generate a pseudo-random float in [0,1].
     * \details Uses the C library rand() generator and its global state.
     * \return Uniformly scaled value in the inclusive range [0,1].
     */
    inline float random_float() {
        return float(std::rand()) / float(RAND_MAX);
    }

    /**
     * \brief Generate a pseudo-random float in a specified interval.
     * \param min Lower endpoint.
     * \param max Upper endpoint.
     * \return Value in [min,max] when min <= max.
     */
    inline float random_float(float min, float max) {
        return min + random_float() * (max - min);
    }

    /**
     * \brief Convert a color from HSV to RGB.
     * \param hue Hue as a fraction of a full turn: 0 is red, 1/3 green, 2/3 blue.
     *      Values outside [0,1] wrap around the color wheel.
     * \param saturation Saturation in [0,1]: 0 gives gray, 1 the full color.
     * \param value Value in [0,1]: 0 is black, 1 the brightest the hue can be.
     * \return The RGB components in [0,1].
     */
    inline vec3 hsv_to_rgb(float hue, float saturation, float value) {
        float turn = std::fmod(hue, 1.0f);
        if (turn < 0.0f)
            turn += 1.0f;   // fmod keeps the sign of the dividend: wrap the negatives
        const float wheel = turn * 6.0f;
        const int wheel_index = static_cast<int>(wheel);
        const int sector = wheel_index % 6;
        const float fraction = wheel - static_cast<float>(wheel_index);
        const float chroma = value * saturation;
        const float x = chroma * (sector % 2 == 0 ? fraction : 1.0f - fraction);
        const float offset = value - chroma;

        float r, g, b;
        switch (sector) {
            case 0: r = chroma; g = x;      b = 0.0f;    break;
            case 1: r = x;      g = chroma; b = 0.0f;    break;
            case 2: r = 0.0f;   g = chroma; b = x;       break;
            case 3: r = 0.0f;   g = x;      b = chroma; break;
            case 4: r = x;      g = 0.0f;   b = chroma; break;
            default:r = chroma; g = 0.0f;   b = x;       break;
        }
        return vec3(r + offset, g + offset, b + offset);
    }

    /**
     * \brief Generate a pseudo-random vivid RGB color.
     * \details Samples hue uniformly around the HSV color wheel, with saturation
     *      in [0.75, 1] and value in [0.8, 1] unless \p allow_dark is true.
     *      Results are not reproducible from run to run; use color_from_index()
     *      for stable colors.
     * \param allow_dark If true, allow HSV value to range from 0 to 1.
     * \return RGB components in [0, 1].
     */
    inline vec3 random_color(bool allow_dark = false) {
        // Draw in a fixed order: the calls share global generator state.
        const float hue = random_float();
        const float saturation = random_float(0.75f, 1.0f);
        const float value = random_float(allow_dark ? 0.0f : 0.8f, 1.0f);
        return hsv_to_rgb(hue, saturation, value);
    }

    /**
     * \brief Generate a stable, vivid color by an index.
     * \details Steps hue by the golden angle around the color wheel, so nearby
     *      indices stay visually distinct and the same index keeps its color across
     *      redraws and runs. Saturation and value are fixed at 0.75 and 0.9.
     * \param index Sequence index.
     * \return RGB components in [0, 1].
     */
    inline vec3 color_from_index(std::size_t index) {
        // The product is a double: at float precision a large index would lose the
        // fraction of the turn that carries the distinction.
        const double turn = std::fmod(static_cast<double>(index) * 0.38196601125010515, 1.0);
        return hsv_to_rgb(static_cast<float>(turn), 0.75f, 0.9f);
    }

    /**
     * \brief Generate a table of \p num colors from color_from_index().
     * \param num Number of colors; zero gives an empty table.
     * \return A vector of \p num RGB colors, each channel in [0, 1].
     */
    inline std::vector<vec3> color_table(std::size_t num) {
        std::vector<vec3> colors(num);
        for (std::size_t idx = 0; idx < num; ++idx)
            colors[idx] = color_from_index(idx);
        return colors;
    }

}


#endif // EASY3D_CORE_RANDOM_H
