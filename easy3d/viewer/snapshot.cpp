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

#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/core/matrix.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/logging.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#ifdef EASY3D_HAS_VULKAN
namespace easy3d {
// OpenGL renders a file snapshot into a bound framebuffer and calls the virtual
// draw(), so whatever that function adds to a frame -- ambient occlusion,
// shadows, eye-dome lighting, a transparency method, or a tutorial's own
// annotations -- is in the image. The device has no framebuffer to bind, so
// snapshot_frame() runs the same draw() into an offscreen target of the
// requested size. This file keeps only the validation, frustum math, and save.
bool Viewer::snapshot(const std::string& filename, float scaling, int samples,
                      int back_ground, bool expand) const {
    if (!initialized_) {
        auto* host = const_cast<Viewer*>(this); host->init(); host->initialized_ = true;
    }
    if (window_) update_interaction_overlays();
    try {
        // Vulkan has no zero sample count: VK_SAMPLE_COUNT_1_BIT is its "no MSAA"
        // value, so 1 is the only spelling of multisampling being disabled here, and a
        // count that is not a power of two from 1 to 64 is the caller's error exactly
        // as it is on OpenGL. A well-formed count the device cannot do steps down.
        if (samples <= 0 || samples > 64 || (samples & (samples - 1))) // (samples & (samples - 1)) is a bitwise trick to check whether samples is a power of two
            throw std::invalid_argument("sample count must be a power of two from 1 to 64");
        if (!std::isfinite(scaling) || scaling <= 0 || double(framebuffer_width()) * scaling > std::numeric_limits<int>::max() ||
            double(framebuffer_height()) * scaling > std::numeric_limits<int>::max() || back_ground < 0 || back_ground > 2)
            throw std::invalid_argument("invalid snapshot scaling/background");
        const int w = int(std::ceil(framebuffer_width() * double(scaling))), h = int(std::ceil(framebuffer_height() * double(scaling)));
        if (w <= 0 || h <= 0) throw std::invalid_argument("scaled snapshot dimensions are zero");
        // Match the OpenGL snapshot: preserve one source frustum dimension,
        // expanding or cropping the other for the rounded output aspect ratio.
        const double aspect = double(framebuffer_width()) / framebuffer_height(), output_aspect = double(w) / h;
        const double near_plane = camera()->z_near(), far_plane = camera()->z_far();
        float x, y;
        if (camera()->type() == Camera::PERSPECTIVE) {
            y = float(near_plane * std::tan(camera()->field_of_view() * .5));
            x = float(aspect * y);
        } else camera()->get_ortho_width_height(x, y);
        if ((expand && output_aspect > aspect) || (!expand && output_aspect < aspect))
            x = float(output_aspect * y);
        else y = float(x / output_aspect);
        const mat4 projection = camera()->type() == Camera::PERSPECTIVE
            ? transform::frustum(-x, x, -y, y, float(near_plane), float(far_plane))
            : transform::ortho(-x, x, -y, y, float(near_plane), float(far_plane));
        const vec4 background = back_ground == 0 ? background_color() : back_ground == 1 ? vec4(1, 1, 1, 1) : vec4(0, 0, 0, 0);

        graphics::FrameImage frame;
        if (!const_cast<Viewer*>(this)->snapshot_frame(w, h, projection, background,
                                                       unsigned(supported_sample_count(samples)), frame))
            throw std::runtime_error("the snapshot frame could not be rendered");
        if (back_ground == 2) {
            // Alpha overlays and MSAA coverage against transparent black produce
            // premultiplied colors, including single-sample text. PNG stores straight alpha.
            for (size_t i = 0; i < frame.rgba.size(); i += 4) {
                const unsigned alpha = frame.rgba[i + 3];
                if (alpha && alpha < 255)
                    for (unsigned c = 0; c < 3; ++c)
                        frame.rgba[i + c] = static_cast<unsigned char>(std::min(255u,
                            (unsigned(frame.rgba[i + c]) * 255 + alpha / 2) / alpha));
            }
        }
        return ImageIO::save(filename, frame.rgba, w, h, 4, false);
    } catch (const std::exception& e) {
        LOG(ERROR) << "Vulkan snapshot failed: " << e.what(); return false;
    }
}
}
#else
#include <easy3d/renderer/framebuffer_object.h>
#include <easy3d/renderer/opengl.h>
#include <easy3d/viewer/backends/glfw_runtime.h>
#define GLFW_INCLUDE_NONE
#include <3rd_party/glfw/include/GLFW/glfw3.h>
namespace easy3d {

    void configure_opengl_snapshot(const Viewer *viewer, int width, int height,
                                   unsigned samples, const vec4 &background);
    void finish_opengl_snapshot(const Viewer *viewer);

#if 0 // Very basic snapshot: image size is the same as the viewer size

	bool Viewer::snapshot(const std::string& file_name, bool bk_white) const {
		int w, h;
		framebuffer_size(w, h);

		FramebufferObject fbo(w, h, samples_);
		fbo.add_color_buffer();
		fbo.add_depth_buffer();

		fbo.bind();

		if (bk_white)
			glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
		else
			glClearColor(background_color_[0], background_color_[1], background_color_[2], background_color_[3]);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

		draw();

		fbo.release();

#if 1   // color render buffer
		return fbo.snapshot_color(0, file_name);
#else
		// depth buffer
		return fbo.snapshot_depth(file_name);
#endif
	}

#else // Advanced snapshot: image size, samples, and background can be customized.

	bool Viewer::snapshot(const std::string& file_name, float scaling, int samples, int back_ground, bool expand) const {
		// The same contract as the Vulkan branch and OffScreen::render(): 1 is the
		// request for no multisampling, 0 is an alias only in the constructors, and
		// the count is never silently stepped down. Without this check a zero or a
		// count Vulkan rejects would still render here, because the framebuffer
		// accepts any number of samples the device allows. The device maximum is
		// checked below, where it can be queried.
		if (samples <= 0 || samples > 64 || (samples & (samples - 1))) { // (samples & (samples - 1)) is a bitwise trick to check whether samples is a power of two
			LOG(WARNING) << "sample count must be a power of two from 1 to 64 (1 means no multisampling)";
			return false;
		}
        int w, h;
        framebuffer_size(w, h);
        if (!std::isfinite(scaling) || scaling <= 0 ||
            double(w) * scaling > std::numeric_limits<int>::max() ||
            double(h) * scaling > std::numeric_limits<int>::max() || back_ground < 0 || back_ground > 2) {
            LOG(WARNING) << "invalid snapshot scaling/background";
            return false;
        }
        w = static_cast<int>(std::ceil(double(w) * scaling));
        h = static_cast<int>(std::ceil(double(h) * scaling));
        if (w <= 0 || h <= 0) {
            LOG(WARNING) << "scaled snapshot dimensions are zero";
            return false;
        }
        detail::OpenGLContextScope context_guard(window_);
        if (!initialized_) {
            auto* host = const_cast<Viewer*>(this); host->init(); host->initialized_ = true;
        }
		// A count above GL_MAX_SAMPLES renders at the largest supported count instead of
		// failing the snapshot, as it does on Vulkan. Malformed counts were rejected
		// above, where a context is not needed.
		samples = supported_sample_count(samples);

		int sub_w = static_cast<int>(static_cast<float>(width()) * dpi_scaling());
		int sub_h = static_cast<int>(static_cast<float>(height()) * dpi_scaling());

		double aspectRatio = sub_w / static_cast<double>(sub_h);
		double newAspectRatio = w / static_cast<double>(h);
		double zNear = camera_->z_near();
		double zFar = camera_->z_far();

		float xMin = 0.0f, yMin = 0.0f;
		if (camera_->type() == Camera::PERSPECTIVE)
			if ((expand && (newAspectRatio > aspectRatio)) || (!expand && (newAspectRatio < aspectRatio))) {
				yMin = static_cast<float>(zNear * std::tan(camera_->field_of_view() / 2.0));
				xMin = static_cast<float>(newAspectRatio * yMin);
			}
			else {
				xMin = static_cast<float>(zNear * std::tan(camera_->field_of_view() / 2.0) * aspectRatio);
				yMin = static_cast<float>(xMin / newAspectRatio);
			}
		else {
			camera_->get_ortho_width_height(xMin, yMin);
			if ((expand && (newAspectRatio > aspectRatio)) || (!expand && (newAspectRatio < aspectRatio)))
				xMin = static_cast<float>(newAspectRatio * yMin);
			else
				yMin = static_cast<float>(xMin / newAspectRatio);
		}

		// Render the whole image in a single offscreen pass when it fits the GL
		// limits, so screen-space effects (ambient occlusion, eye-dome lighting,
		// shadows) stay continuous across the image instead of seaming at tile
		// borders. Window-sized tiling remains the fallback for images that
		// exceed the GL limits. The frustum above already used the window aspect
		// ratio, so reassigning the tile size here does not change the framing.
		int max_texture = 0, max_renderbuffer = 0;
		glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
		glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max_renderbuffer);
		const int max_size = std::min(max_texture, max_renderbuffer);
		if (w <= max_size && h <= max_size) {
			sub_w = w;
			sub_h = h;
		}

		typedef Vec<4, unsigned char> Pixel; // in RGBA order
		Matrix<Pixel> image(h, w); // Note: rows first
		if (!image.data()) {
			LOG(ERROR) << "failed to allocate the image with size " << w << " x " << h;
			return false;
		}

		// Build the offscreen target before anything renders into it, and say so when
		// the driver refuses it: binding, drawing and reading an incomplete framebuffer
		// each keep reporting success, so continuing here hands out untouched memory as
		// the image (and reaches the resolve path of issue #215).
		std::unique_ptr<FramebufferObject> fbo(new FramebufferObject(sub_w, sub_h, samples));
		const bool color_ok = fbo->add_color_buffer();
		const bool depth_ok = fbo->add_depth_buffer(GL_DEPTH_COMPONENT32F);
		if (!color_ok || !depth_ok) {
			LOG(ERROR) << "failed to create the " << sub_w << " x " << sub_h << " snapshot framebuffer";
			return false;
		}

		double scaleX = sub_w / static_cast<double>(w);
		double scaleY = sub_h / static_cast<double>(h);
		double deltaX = 2.0 * xMin * scaleX;
		double deltaY = 2.0 * yMin * scaleY;
		int nbX = w / sub_w;
		int nbY = h / sub_h;
		// Extra subimage on the right/bottom border(s) if needed
		if (nbX * sub_w < w) ++nbX;
		if (nbY * sub_h < h) ++nbY;

		// remember the current projection matrix
		const mat4 proj_matrix = camera_->projection_matrix();
		struct ProjectionState {
			Camera *camera;
			Viewer *viewer;
			mat4 projection;
			ProjectionState(Camera *c, Viewer *v, const mat4 &p) : camera(c), viewer(v), projection(p) {
				easy3d::disconnect_all(&camera->frame_modified);
			}
			~ProjectionState() {
				camera->set_projection_matrix(projection);
				easy3d::connect(&camera->frame_modified, viewer, &Viewer::update);
			}
		} projection_state{camera_.get(), const_cast<Viewer *>(this), proj_matrix};

		GLint viewport[4];
		GLfloat clear_color[4];
		glGetIntegerv(GL_VIEWPORT, viewport);
		glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_color);
		struct ViewportState {
			GLint *viewport;
			GLfloat *clear_color;
			~ViewportState() {
				glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
				glClearColor(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
			}
		} viewport_state{viewport, clear_color};

        const vec4 snapshot_background = back_ground == 1 ? vec4(1, 1, 1, 1)
                                     : back_ground == 2 ? vec4(0, 0, 0, 0)
                                                        : vec4(background_color_);
        auto* host = const_cast<Viewer*>(this);
        struct SnapshotState {
            const Viewer* viewer;
            ~SnapshotState() { finish_opengl_snapshot(viewer); }
        } snapshot_state{host};
        configure_opengl_snapshot(host, w, h, unsigned(samples), snapshot_background);

		for (int i = 0; i < nbX; i++) {
			for (int j = 0; j < nbY; j++) {
				if (camera_->type() == Camera::PERSPECTIVE) {
					// change the projection matrix of the camera.
					const mat4& proj = transform::frustum(
						static_cast<float>(-xMin + i * deltaX),
						static_cast<float>(-xMin + (i + 1) * deltaX),
						static_cast<float>(yMin - (j + 1) * deltaY),
						static_cast<float>(yMin - j * deltaY),
						static_cast<float>(zNear),
						static_cast<float>(zFar)
					);
					camera_->set_projection_matrix(proj);
				}
				else {
					// change the projection matrix of the camera.
					const mat4& proj = transform::ortho(
						static_cast<float>(-xMin + i * deltaX),
						static_cast<float>(-xMin + (i + 1) * deltaX),
						static_cast<float>(yMin - (j + 1) * deltaY),
						static_cast<float>(yMin - j * deltaY),
						static_cast<float>(zNear),
						static_cast<float>(zFar)
					);
					camera_->set_projection_matrix(proj);
				}

				//---------------------------------------------------------------------------

				fbo->bind();
				glViewport(0, 0, sub_w, sub_h);

				// 0: current color; 1: white; 2: transparent.
				if (back_ground == 1)       // white
					glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
				else if (back_ground == 2)  // transparent
					glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
				else                        // current color
					glClearColor(background_color_[0], background_color_[1], background_color_[2], background_color_[3]);
				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

                struct TileReset { ivec4& value;ivec4 old;~TileReset(){value=old;} } reset{overlay_tile_,overlay_tile_};
                overlay_tile_=ivec4(i*sub_w,j*sub_h,w,h);
                reset_overlay_presentation();
				draw();
                // A legacy AO/EDL wrapper owns this tile until draw() returns. Draw
                // its deferred overlays on the final tile target; without such a
                // wrapper, keep the historical native overlay tail.
                if (!draw_deferred_overlays(false))
                    draw_overlays(true);

				fbo->release();

				//---------------------------------------------------------------------------

				Matrix<Pixel> subImage(sub_h, sub_w); // Note: rows first
				fbo->read_color(0, reinterpret_cast<unsigned char*>(subImage.data()), GL_RGBA);

				// Copy subImage in image
				for (int ii = 0; ii < sub_w; ii++) {
					int fi = i * sub_w + ii;
					if (fi == image.cols())
						break;
					for (int jj = 0; jj < sub_h; jj++) {
						int fj = j * sub_h + jj;
						if (fj == image.rows())
							break;
						image.set(fj, fi, subImage.get(jj, ii));
					}
				}
			}
		}

		Pixel* pixels = image.data();
		std::vector<unsigned char> data(reinterpret_cast<unsigned char*>(pixels), reinterpret_cast<unsigned char*>(pixels) + image.rows()* image.cols() * sizeof(Pixel));

        // Alpha compositing over transparent black stores premultiplied RGB.
        // ImageIO expects straight-alpha pixels, as in MultiViewer snapshots.
        if(back_ground==2) for(size_t i=0;i<data.size();i+=4) if(data[i+3] && data[i+3]<255)
            for(unsigned c=0;c<3;++c)
                data[i+c]=static_cast<unsigned char>(std::min(255u,(unsigned(data[i+c])*255+data[i+3]/2)/data[i+3]));
		return ImageIO::save(file_name, data, image.cols(), image.rows(), 4);
	}

}


#endif

#endif
