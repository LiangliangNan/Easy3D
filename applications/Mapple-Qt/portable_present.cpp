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

#include "portable_present.h"

#include <QOpenGLContext>
#include <QOpenGLWidget>
#include <QOpenGLFunctions>

#include <easy3d/util/logging.h>

#include <array>

namespace mapple_qt {

    PortablePresenter::~PortablePresenter() = default;

    void PortablePresenter::release() {
        vertex_array_.reset();
        vertex_buffer_.reset();
        program_.reset();
        texture_.reset();
        texture_width_ = 0;
        texture_height_ = 0;
        initialized_ = false;
        failed_ = false;
    }

    bool PortablePresenter::ensure_resources() {
        if (initialized_)
            return !failed_;
        initialized_ = true;

        program_.reset(new QOpenGLShaderProgram);
        program_->bindAttributeLocation("position", 0);
        const bool vertex_ok = program_->addShaderFromSourceCode(
                QOpenGLShader::Vertex,
                R"(#version 330 core
layout(location = 0) in vec2 position;
out vec2 texcoord;
void main() {
    vec2 uv = position * 0.5 + 0.5;
    texcoord = vec2(uv.x, 1.0 - uv.y); // device images are stored top row first
    gl_Position = vec4(position, 0.0, 1.0);
})");
        const bool fragment_ok = program_->addShaderFromSourceCode(
                QOpenGLShader::Fragment,
                R"(#version 330 core
in vec2 texcoord;
uniform sampler2D image;
out vec4 fragment;
void main() { fragment = texture(image, texcoord); })");
        if (!vertex_ok || !fragment_ok || !program_->link()) {
            LOG(ERROR) << "failed creating the portable presentation shader: "
                       << program_->log().toStdString();
            failed_ = true;
            program_.reset();
            return false;
        }

        static const std::array<float, 6> triangle{{-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f}};
        vertex_buffer_.reset(new QOpenGLBuffer(QOpenGLBuffer::VertexBuffer));
        if (!vertex_buffer_->create() || !vertex_buffer_->bind()) {
            LOG(ERROR) << "failed creating the portable presentation vertex buffer";
            failed_ = true;
            return false;
        }
        vertex_buffer_->allocate(triangle.data(), static_cast<int>(triangle.size() * sizeof(float)));
        vertex_buffer_->release();

        vertex_array_.reset(new QOpenGLVertexArrayObject);
        if (!vertex_array_->create()) {
            LOG(ERROR) << "failed creating the portable presentation vertex array";
            failed_ = true;
            return false;
        }
        vertex_array_->bind();
        vertex_buffer_->bind();
        program_->bind();
        program_->enableAttributeArray(0);
        program_->setAttributeBuffer(0, GL_FLOAT, 0, 2, 0);
        program_->release();
        vertex_buffer_->release();
        vertex_array_->release();
        return true;
    }

    bool PortablePresenter::present(QOpenGLWidget *widget, const easy3d::graphics::FrameImage &frame) {
        if (!widget || frame.width == 0 || frame.height == 0 ||
            frame.rgba.size() != std::size_t(frame.width) * std::size_t(frame.height) * 4)
            return false;
        if (!ensure_resources())
            return false;

        QOpenGLFunctions *gl = widget->context()->functions();
        if (!gl)
            return false;

        GLint viewport[4] = {0, 0, 0, 0};
        gl->glGetIntegerv(GL_VIEWPORT, viewport);
        const GLboolean depth_test = gl->glIsEnabled(GL_DEPTH_TEST);
        const GLboolean blend = gl->glIsEnabled(GL_BLEND);
        const GLboolean cull_face = gl->glIsEnabled(GL_CULL_FACE);
        const GLboolean scissor_test = gl->glIsEnabled(GL_SCISSOR_TEST);
        GLboolean depth_mask = GL_TRUE;
        gl->glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_mask);
        GLint blend_src_rgb = GL_ONE, blend_dst_rgb = GL_ZERO;
        GLint blend_src_alpha = GL_ONE, blend_dst_alpha = GL_ZERO;
        gl->glGetIntegerv(GL_BLEND_SRC_RGB, &blend_src_rgb);
        gl->glGetIntegerv(GL_BLEND_DST_RGB, &blend_dst_rgb);
        gl->glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_src_alpha);
        gl->glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_dst_alpha);
        GLint active_texture = GL_TEXTURE0;
        gl->glGetIntegerv(GL_ACTIVE_TEXTURE, &active_texture);
        gl->glActiveTexture(GL_TEXTURE0);
        GLint bound_texture = 0;
        gl->glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound_texture);
        GLint unpack_alignment = 4;
        gl->glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack_alignment);

        const int width = static_cast<int>(frame.width);
        const int height = static_cast<int>(frame.height);
        if (!texture_ || texture_width_ != width || texture_height_ != height) {
            texture_.reset(new QOpenGLTexture(QOpenGLTexture::Target2D));
            texture_->setSize(width, height);
            texture_->setFormat(QOpenGLTexture::RGBA8_UNorm);
            texture_->allocateStorage(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8);
            texture_->setMinificationFilter(QOpenGLTexture::Nearest);
            texture_->setMagnificationFilter(QOpenGLTexture::Nearest);
            texture_->setWrapMode(QOpenGLTexture::ClampToEdge);
            texture_width_ = width;
            texture_height_ = height;
        }

        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        texture_->bind();
        texture_->setData(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8, frame.rgba.data());

        gl->glBindFramebuffer(GL_FRAMEBUFFER, widget->defaultFramebufferObject());
        gl->glViewport(0, 0, width, height);
        gl->glDisable(GL_DEPTH_TEST);
        gl->glDisable(GL_BLEND);
        gl->glDisable(GL_CULL_FACE);
        gl->glDisable(GL_SCISSOR_TEST);
        gl->glDepthMask(GL_FALSE);

        program_->bind();
        program_->setUniformValue("image", 0);
        vertex_array_->bind();
        gl->glDrawArrays(GL_TRIANGLES, 0, 3);
        vertex_array_->release();
        program_->release();

        gl->glDepthMask(depth_mask);
        gl->glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound_texture));
        gl->glActiveTexture(static_cast<GLenum>(active_texture));
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment);
        gl->glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        if (blend) gl->glEnable(GL_BLEND);
        gl->glBlendFuncSeparate(blend_src_rgb, blend_dst_rgb, blend_src_alpha, blend_dst_alpha);
        if (cull_face) gl->glEnable(GL_CULL_FACE);
        if (scissor_test) gl->glEnable(GL_SCISSOR_TEST);
        if (depth_test) gl->glEnable(GL_DEPTH_TEST);
        return true;
    }

} // namespace mapple_qt
