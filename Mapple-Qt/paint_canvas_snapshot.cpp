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



#define SHOW_PROGRESS

#include "paint_canvas.h"

#include <algorithm>

#include <QImage>
#include <QOpenGLFunctions>
#include <QMessageBox>
#include <QApplication>

#include "main_window.h"
#include "walk_through.h"

#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/renderer/keyframe_interpolator.h>
#include <easy3d/renderer/render_device.h>
#include <easy3d/util/logging.h>

#ifdef SHOW_PROGRESS
#include <easy3d/util/progress.h>
#endif


using namespace easy3d;

namespace {

    QImage to_qimage(const graphics::FrameImage &frame) {
        if (frame.width == 0 || frame.height == 0 ||
            frame.rgba.size() != std::size_t(frame.width) * std::size_t(frame.height) * 4)
            return {};
        QImage image(static_cast<int>(frame.width), static_cast<int>(frame.height), QImage::Format_RGBA8888);
        if (!image.isNull())
            std::copy(frame.rgba.begin(), frame.rgba.end(), image.bits());
        return image;
    }

    unsigned effective_samples(int requested, int maximum) {
        // Easy3D counts samples the way Vulkan does - 1 means no multisampling.
        for (int candidate = 64; candidate > 1; candidate >>= 1)
            if (requested >= candidate && candidate <= maximum)
                return static_cast<unsigned>(candidate);
        return 1;
    }

} // namespace


bool PaintCanvas::saveSnapshot(int w, int h, int samples, const QString &file_name, int back_ground, bool expand) {
    int max_samples = 0;
    makeCurrent();
    glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
    doneCurrent();
    const unsigned sample_count = effective_samples(samples, max_samples);
    if (sample_count != static_cast<unsigned>(samples)) {
        LOG(WARNING) << "requested sample count (" << samples << ") is not available (maximum is "
                     << max_samples << "), using " << sample_count;
    }

    const int sub_w = static_cast<int>(static_cast<float>(width()) * dpiScaling());
    const int sub_h = static_cast<int>(static_cast<float>(height()) * dpiScaling());
    if (sub_w <= 0 || sub_h <= 0 || w <= 0 || h <= 0)
        return false;

    const double aspectRatio = sub_w / static_cast<double>(sub_h);
    const double newAspectRatio = w / static_cast<double>(h);
    const double zNear = camera()->z_near();
    const double zFar = camera()->z_far();

    float xMin = 0.0f, yMin = 0.0f;
    if (camera()->type() == Camera::PERSPECTIVE)
        if ((expand && (newAspectRatio > aspectRatio)) || (!expand && (newAspectRatio < aspectRatio))) {
            yMin = static_cast<float>(zNear * std::tan(camera()->field_of_view() / 2.0));
            xMin = static_cast<float>(newAspectRatio * yMin);
        } else {
            xMin = static_cast<float>(zNear * std::tan(camera()->field_of_view() / 2.0) * aspectRatio);
            yMin = static_cast<float>(xMin / newAspectRatio);
        }
    else {
        camera()->get_ortho_width_height(xMin, yMin);
        if ((expand && (newAspectRatio > aspectRatio)) || (!expand && (newAspectRatio < aspectRatio)))
            xMin = static_cast<float>(newAspectRatio * yMin);
        else
            yMin = static_cast<float>(xMin / newAspectRatio);
    }

    QImage image(w, h, QImage::Format_RGBA8888);
    if (image.isNull()) {
        QMessageBox::warning(this, "Image saving error", "Failed to allocate the image", QMessageBox::Ok,
                             QMessageBox::NoButton);
        return false;
    }

    const double scaleX = sub_w / static_cast<double>(w);
    const double scaleY = sub_h / static_cast<double>(h);
    const double deltaX = 2.0 * xMin * scaleX;
    const double deltaY = 2.0 * yMin * scaleY;
    int nbX = w / sub_w;
    int nbY = h / sub_h;
    if (nbX * sub_w < w) ++nbX;
    if (nbY * sub_h < h) ++nbY;

    vec4 background = background_color_;
    if (back_ground == 1)
        background = vec4(1.0f);
    else if (back_ground == 2)
        background = vec4(1.0f, 1.0f, 1.0f, 0.0f);

    const mat4 proj_matrix = camera()->projection_matrix();
    easy3d::disconnect_all(&camera_->frame_modified);

    bool success = true;
#ifdef SHOW_PROGRESS
    ProgressLogger progress(static_cast<std::size_t>(nbX * nbY * 1.1), false, false);
#endif
    for (int i = 0; i < nbX && success; ++i) {
        for (int j = 0; j < nbY && success; ++j) {
#ifdef SHOW_PROGRESS
            if (progress.is_canceled()) {
                LOG(WARNING) << "snapshot cancelled";
                success = false;
                break;
            }
#endif
            if (camera()->type() == Camera::PERSPECTIVE) {
                camera()->set_projection_matrix(transform::frustum(
                        static_cast<float>(-xMin + i * deltaX),
                        static_cast<float>(-xMin + (i + 1) * deltaX),
                        static_cast<float>(yMin - (j + 1) * deltaY),
                        static_cast<float>(yMin - j * deltaY),
                        static_cast<float>(zNear), static_cast<float>(zFar)));
            } else {
                camera()->set_projection_matrix(transform::ortho(
                        static_cast<float>(-xMin + i * deltaX),
                        static_cast<float>(-xMin + (i + 1) * deltaX),
                        static_cast<float>(yMin - (j + 1) * deltaY),
                        static_cast<float>(yMin - j * deltaY),
                        static_cast<float>(zNear), static_cast<float>(zFar)));
            }

            const auto frame = renderFrame(*camera_, static_cast<unsigned>(sub_w),
                                           static_cast<unsigned>(sub_h), background, sample_count, true);
            const QImage sub_image = to_qimage(frame);
            if (sub_image.isNull()) {
                LOG(ERROR) << "failed to render a snapshot tile";
                success = false;
                break;
            }

            for (int ii = 0; ii < sub_w; ++ii) {
                const int fi = i * sub_w + ii;
                if (fi == image.width())
                    break;
                for (int jj = 0; jj < sub_h; ++jj) {
                    const int fj = j * sub_h + jj;
                    if (fj == image.height())
                        break;
                    image.setPixel(fi, fj, sub_image.pixel(ii, jj));
                }
            }

#ifdef SHOW_PROGRESS
            progress.next();
#endif
        }
    }

    camera()->set_projection_matrix(proj_matrix);
    easy3d::connect(&camera_->frame_modified, this, static_cast<void (PaintCanvas::*)(void)>(&PaintCanvas::update));
    return success && image.save(file_name);
}


#ifdef HAS_FFMPEG

#include <easy3d/video/video_encoder.h>

void PaintCanvas::recordAnimation(const QString &file_name, int fps, int bit_rate, bool bk_white) {
    auto kfi = walkThrough()->interpolator();
    if (!kfi || kfi->number_of_keyframes() == 0) {
        LOG(WARNING) << "nothing to record (camera path is empty). You may import a camera path from a file or"
                        " create it by adding keyframes";
        return;
    }

    const int original_width = width();
    const int original_height = height();
    int w = original_width;
    int h = original_height;
    if (original_width % 8)
        w = (original_width / 8 + 1) * 8;
    if (original_height % 8)
        h = (original_height / 8 + 1) * 8;
    if (w != original_width || h != original_height)
        camera_->set_screen_width_and_height(w, h);

    easy3d::disconnect_all(&camera_->frame_modified);

    bool success = true;
    VideoEncoder encoder(file_name.toStdString(), fps, bit_rate * 1024 * 1024);
    const auto &frames = kfi->interpolate();
    const int fw = static_cast<int>(static_cast<float>(w) * dpiScaling());
    const int fh = static_cast<int>(static_cast<float>(h) * dpiScaling());
    const vec4 background = bk_white ? vec4(1.0f) : background_color_;
    const unsigned sample_count = static_cast<unsigned>(samples() > 1 ? samples() : 1);

#ifdef SHOW_PROGRESS
    ProgressLogger progress(frames.size(), true, false);
#endif
    for (const auto &f : frames) {
#ifdef SHOW_PROGRESS
        if (progress.is_canceled()) {
            success = false;
            LOG(WARNING) << "animation recording cancelled";
            break;
        }
#endif
        camera_->set_position(f.position());
        camera_->set_orientation(f.orientation());

        const auto frame = renderFrame(*camera_, static_cast<unsigned>(fw), static_cast<unsigned>(fh),
                                       background, sample_count, true);
        const QImage image = to_qimage(frame);
        if (image.isNull() ||
            !encoder.encode(image.constBits(), image.width(), image.height(), VideoEncoder::PIX_FMT_RGBA_8888)) {
            success = false;
            break;
        }

#ifdef SHOW_PROGRESS
        progress.next();
#endif
    }

    easy3d::connect(&camera_->frame_modified, this, static_cast<void (PaintCanvas::*)(void)>(&PaintCanvas::update));

    if (w != original_width || h != original_height) {
        camera_->set_screen_width_and_height(original_width, original_height);
        update();
    }

    if (success)
        LOG(INFO) << "animation has been saved successfully";
    else
        LOG(ERROR) << "animation recording failed";
}

#else // if FFMPEG doesn't exist, then save animation as image sequences

void PaintCanvas::recordAnimation(const QString &file_name, int, int, bool bk_white) {
    auto kfi = walkThrough()->interpolator();
    if (!kfi || kfi->number_of_keyframes() == 0) {
        LOG(WARNING) << "recording aborted (camera path is empty). You may import a camera path from a file or"
                        " create it by adding keyframes";
        return;
    }

    const int original_width = width();
    const int original_height = height();
    int w = original_width;
    int h = original_height;
    if (original_width % 8)
        w = (original_width / 8 + 1) * 8;
    if (original_height % 8)
        h = (original_height / 8 + 1) * 8;
    if (w != original_width || h != original_height)
        camera_->set_screen_width_and_height(w, h);

    easy3d::disconnect_all(&camera_->frame_modified);

    const int fw = static_cast<int>(static_cast<float>(w) * dpiScaling());
    const int fh = static_cast<int>(static_cast<float>(h) * dpiScaling());
    const auto &frames = kfi->interpolate();
    const vec4 background = bk_white ? vec4(1.0f) : background_color_;
    const unsigned sample_count = static_cast<unsigned>(samples() > 1 ? samples() : 1);

    bool success = true;
    const QString ext_less_name = file_name.left(file_name.lastIndexOf('.'));
#ifdef SHOW_PROGRESS
    ProgressLogger progress(frames.size(), true, false);
#endif
    for (std::size_t frame_index = 0; frame_index < frames.size(); ++frame_index) {
#ifdef SHOW_PROGRESS
        if (progress.is_canceled()) {
            success = false;
            LOG(WARNING) << "animation recording cancelled";
            break;
        }
#endif
        const auto &f = frames[frame_index];
        camera_->set_position(f.position());
        camera_->set_orientation(f.orientation());

        const auto frame = renderFrame(*camera_, static_cast<unsigned>(fw), static_cast<unsigned>(fh),
                                       background, sample_count, true);
        const QImage image = to_qimage(frame);
        if (image.isNull()) {
            QMessageBox::critical(this, "Error", "Failed to render an animation frame!");
            success = false;
            break;
        }

        const QString full_name = ext_less_name + QString("-%1.png").arg(frame_index, 4, 10, QChar('0'));
        if (!image.save(full_name)) {
            QMessageBox::critical(this, "Error", QString("failed to save the %1-th frame").arg(frame_index));
            success = false;
            break;
        }

#ifdef SHOW_PROGRESS
        progress.next();
#endif
    }

    easy3d::connect(&camera_->frame_modified, this, static_cast<void (PaintCanvas::*)(void)>(&PaintCanvas::update));

    if (w != original_width || h != original_height) {
        camera_->set_screen_width_and_height(original_width, original_height);
        update();
    }

    if (success)
        LOG(INFO) << "animation (in " << frames.size() << " images) have been saved successfully";
    else
        LOG(ERROR) << "animation recording failed";
}

#endif
