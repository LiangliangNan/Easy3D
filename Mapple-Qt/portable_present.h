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

#ifndef MAPPLE_QT_PORTABLE_PRESENT_H
#define MAPPLE_QT_PORTABLE_PRESENT_H

#include <QOpenGLBuffer>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>

#include <easy3d/renderer/render_device.h>

#include <memory>

class QOpenGLWidget;

namespace mapple_qt {

    // Blits a device-rendered RGBA frame into the framebuffer owned by a QOpenGLWidget.
    // All GPU resources are Qt objects and belong to the widget's current context, so
    // no Easy3D presentation API or legacy fixed-function GL call is needed.
    class PortablePresenter {
    public:
        PortablePresenter() = default;
        ~PortablePresenter();

        PortablePresenter(const PortablePresenter &) = delete;
        PortablePresenter &operator=(const PortablePresenter &) = delete;

        bool present(QOpenGLWidget *widget, const easy3d::graphics::FrameImage &frame);
        /// Destroy Qt-owned GPU resources while the widget context is still current.
        void release();

    private:
        bool ensure_resources();

        std::unique_ptr<QOpenGLShaderProgram> program_;
        std::unique_ptr<QOpenGLTexture> texture_;
        std::unique_ptr<QOpenGLBuffer> vertex_buffer_;
        std::unique_ptr<QOpenGLVertexArrayObject> vertex_array_;
        int texture_width_ = 0;
        int texture_height_ = 0;
        bool initialized_ = false;
        bool failed_ = false;
    };

} // namespace mapple_qt

#endif // MAPPLE_QT_PORTABLE_PRESENT_H
