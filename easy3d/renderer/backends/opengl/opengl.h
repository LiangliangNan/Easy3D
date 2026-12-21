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


#ifndef EASY3D_RENDERER_OPENGL_H
#define EASY3D_RENDERER_OPENGL_H


/**
 * Make it easier to include the OpenGL header file.
 *
 * Always include this file, i.e.,
 *      #include <easy3d/renderer/backends/opengl/opengl.h>
 * instead of one of the following:
 *      #include <OpenGL/gl.h>
 *      #include <GL/gl.h>
 *      #include <GL/glew.h>
 */

#include <3rd_party/glew/include/GL/glew.h>

#if defined(_WIN32) || defined(MSVC)
#define WIN32_LEAN_AND_MEAN 1
#define NOMINMAX            1
// GLFW defines APIENTRY when it is included first; Windows.h defines it again.
#ifdef GLFW_APIENTRY_DEFINED
#undef APIENTRY
#undef GLFW_APIENTRY_DEFINED
#endif
#include <Windows.h>
// WinGDI uses this name as a macro; Easy3D has graphics::DeviceCapabilities.
#undef DeviceCapabilities
#endif


#endif // EASY3D_RENDERER_OPENGL_H
