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

#include "text_overlay.h"

#include <easy3d/renderer/text_layout.h>
#include <easy3d/util/logging.h>

#include <cstddef>
#include <iterator>
#include <stdexcept>

using namespace easy3d;


TextOverlay::TextOverlay() : engine_(new graphics::TextLayoutEngine) {}

TextOverlay::~TextOverlay() = default;


bool TextOverlay::add_font(const std::string &file) {
    try {
        engine_->add_font(file);
        return true;
    } catch (const std::exception &e) {
        LOG(ERROR) << "failed loading font: " << e.what();
        return false;
    }
}


std::size_t TextOverlay::num_fonts() const {
    return engine_->font_names().size();
}


void TextOverlay::append(const std::string &text, float x, float y, float font_size, std::size_t font_id,
                         const vec3 &color, unsigned width, unsigned height,
                         std::vector<graphics::DrawCommand> &commands) const {
    if (text.empty() || font_id >= num_fonts() || width == 0 || height == 0)
        return;

    graphics::TextOptions options;
    options.font = font_id;
    options.size = font_size;
    options.x = x;
    options.y = y;
    options.color = vec4(color, 1.0f);
    try {
        auto laid_out = engine_->layout(text, width, height, options).commands;
        commands.insert(commands.end(), std::make_move_iterator(laid_out.begin()),
                        std::make_move_iterator(laid_out.end()));
    } catch (const std::exception &e) {
        LOG_N_TIMES(3, ERROR) << "failed laying out text: " << e.what() << COUNTER;
    }
}
