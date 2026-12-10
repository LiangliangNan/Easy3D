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


#ifndef EASY3D_RENDERER_OPENGL_TEXTURE_H
#define EASY3D_RENDERER_OPENGL_TEXTURE_H


#include <string>
#include <vector>
#include <memory>

#include <easy3d/core/types.h>


namespace easy3d {

    /**
     * \brief Immutable CPU image data with sampler settings.
     * \class Texture easy3d/renderer/texture.h
     * \details Currently only TEXTURE_2D sampling is described. GPU realization
     * belongs to the rendering backend.
     */
    class Texture {
    public:
        /// The wrap mode of the texture.
        enum WrapMode {
            CLAMP_TO_EDGE,  ///< Clamp the texture coordinate to the range [0, 1]
            REPEAT          ///< Repeat the texture coordinate
        };
        /// The filter mode of the texture.
        enum FilterMode {
            NEAREST,  ///< Nearest neighbor interpolation
            LINEAR    ///< Linear interpolation
        };

        /**
         * \brief Create a texture from an image file.
         * \param image_file Path to the image file.
         * \param wrap Texture-coordinate wrap mode.
         * \param filter Texture filtering mode.
         * \return The created texture with shared ownership, or nullptr if the image cannot be loaded
         *         or the image format is unsupported.
         */
        static std::shared_ptr<Texture> create(const std::string &image_file, WrapMode wrap = CLAMP_TO_EDGE, FilterMode filter = LINEAR);

        /**
         * \brief Create a texture from interleaved image data.
         * \param rgb_data Pixel bytes in row-major order, with row zero at the
         *        bottom. Component counts from one through four are supported.
         * \param width Image width in pixels.
         * \param height Image height in pixels.
         * \param comp Number of components per pixel.
         * \param wrap Texture-coordinate wrap mode.
         * \param filter Texture filtering mode.
         * \return The created texture with shared ownership, or nullptr for invalid dimensions,
         *         unsupported component counts, or an incorrectly sized buffer.
         */
        static std::shared_ptr<Texture> create(const std::vector<unsigned char> &rgb_data, int width, int height, int comp,
                               WrapMode wrap = CLAMP_TO_EDGE, FilterMode filter = LINEAR);

        /**
         * \brief CPU-side immutable pixel snapshot.
         * \details Input row zero is the bottom row. Creation and destruction
         * do not require an OpenGL context; the backend realizes the image when
         * it is first used for rendering.
         */
        struct PixelData {
            int width; ///< Image width in pixels.
            int height; ///< Image height in pixels.
            int channels; ///< Number of components per pixel.
            /// Interleaved pixel bytes in row-major order.
            std::vector<unsigned char> bytes;
        };

        /// Return the immutable CPU-side pixel snapshot.
        /// \return Shared pointer to the pixel data.
        const std::shared_ptr<const PixelData>& pixels() const { return pixels_; }

        /**
         * \brief Destructor.
         */
        ~Texture();

        /**
         * \brief Get the name of the texture.
         * \return The name of the texture.
         */
        const std::string &name() const { return name_; }
        /**
         * \brief Get the width of the texture.
         * \return The width of the texture.
         */
        int width() const { return sizes_[0]; }
        /**
         * \brief Get the height of the texture.
         * \return The height of the texture.
         */
        int height() const { return sizes_[1]; }
        /**
         * \brief Get the number of channels of the texture.
         * \return The number of channels of the texture.
         */
        int channels() const { return sizes_[2]; }
        /**
         * \brief Get the wrap mode of the texture.
         * \return The wrap mode of the texture.
         */
        WrapMode wrap_mode() const { return wrap_mode_; }
        /**
         * \brief Get the filter mode of the texture.
         * \return The filter mode of the texture.
         */
        FilterMode filter_mode() const { return filter_mode_; }

    private:
        std::shared_ptr<const PixelData> pixels_;
        int sizes_[3];

        std::string name_;
        WrapMode wrap_mode_;
        FilterMode filter_mode_;

    private:
        /**
         * \brief Private constructor to enforce the use of the create() function.
         */
        Texture();

        //copying disabled
        Texture(const Texture &);

        Texture &operator=(const Texture &);

        friend class TextureManager;
    };


    /**
     * \brief Discretize a gradually varying-color (from left to right) image into a set of uniform colored vertical
     *      stripes.
     * \param data The input data to be discretized.
     * \param width The width of the image (i.e., number of pixels in a row).
     * \param height The height of the image (i.e., number of pixels in a column).
     * \param channels The number of color components per pixel.
     * \param num_stripes The number of stripes. The image will remain unmodified if num_stripes >= image width.
     */
    void discretize_image(
            std::vector<unsigned char> &data,
            int width,
            int height,
            int channels,
            int num_stripes
    );

} // namespace easy3d


#endif  // EASY3D_RENDERER_OPENGL_TEXTURE_H
