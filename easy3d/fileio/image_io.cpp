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

#include <easy3d/fileio/image_io.h>

#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>
#include <memory>
#include <limits>

#define STB_IMAGE_IMPLEMENTATION
#include <3rd_party/stb/stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <3rd_party/stb/stb_image_write.h>


namespace easy3d {

    bool ImageIO::load(
            const std::string& file_name,
            std::vector<unsigned char>& data,
            int& width,
            int& height,
            int& channels,
            int requested_channels,
            bool flip_vertically)
    {
        data.clear();

        if (requested_channels < 0 || requested_channels > 4) {
            LOG(ERROR) << "requested image channels must be between zero and four";
            return false;
        }
        // The project requires C++11: stb uses thread_local for this setting.
        // Concurrent image loads may choose different row orientations safely.
        stbi_set_flip_vertically_on_load_thread(flip_vertically);
        int decoded_width=0, decoded_height=0, source_channels=0;
        std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels(
                stbi_load(file_name.c_str(),&decoded_width,&decoded_height,&source_channels,requested_channels),stbi_image_free);
        if (!pixels) {
            LOG(ERROR) << "failed to load image file: " << file_name << ". " << stbi_failure_reason();
            return false;
        }
        const int output_channels = requested_channels ? requested_channels : source_channels;
        const size_t w=static_cast<size_t>(decoded_width), h=static_cast<size_t>(decoded_height);
        if (decoded_width <= 0 || decoded_height <= 0 || output_channels <= 0 ||
            w > std::numeric_limits<size_t>::max()/h/size_t(output_channels)) {
            LOG(ERROR) << "decoded image dimensions overflow addressable storage";
            return false;
        }
        const size_t count=w*h*size_t(output_channels);
        data.assign(pixels.get(),pixels.get()+count);
        width=decoded_width; height=decoded_height; channels=source_channels;
        return true;
    }


    bool ImageIO::save(
            const std::string& file_name,
            const std::vector<unsigned char>& data,
            int width,
            int height,
            int channels,
            bool flip_vertically) {
        if (data.empty()) {
            LOG(ERROR) << "image data is empty";
            return false;
        }

        // This function promises to reject unsupported dimensions/channel counts and insufficient data.
        // Without these checks stb reads past the end of the buffer (or computes a negative stride).
        if (width <= 0 || height <= 0 || channels < 1 || channels > 4) {
            LOG(ERROR) << "unsupported image dimensions (" << width << "x" << height
                       << ") or channel count (" << channels << ")";
            return false;
        }
        const std::size_t count = std::size_t(width) * std::size_t(height) * std::size_t(channels);
        if (data.size() < count) {
            LOG(ERROR) << "the image data (" << data.size() << " bytes) is insufficient for " << width << "x"
                       << height << " pixels with " << channels << " channels (" << count << " bytes)";
            return false;
        }

        // flag is non-zero to flip data vertically
        stbi_flip_vertically_on_write(flip_vertically);

        std::string final_name = file_name;
        const std::string &ext = file_system::extension(file_name, true);

        if (ext == "png" || ext.empty()) {
            if (ext.empty()) {
                LOG(ERROR) << "No extension specified. Default to png";
                final_name = final_name + ".png";
            }

            // PNG allows you to set deflate compression level by setting the global
            // variable 'stbi_write_png_compression_level' (it defaults to 8).
            stbi_write_png_compression_level = 8; //
            return ::stbi_write_png(final_name.c_str(), width, height, channels, data.data(), width * channels);
        } else if (ext == "jpg") {
            // quality is between 1 and 100. Higher quality looks better but results in a bigger image.
            return ::stbi_write_jpg(final_name.c_str(), width, height, channels, data.data(), 100);
        } else if (ext == "bmp")
            return ::stbi_write_bmp(final_name.c_str(), width, height, channels, data.data());
        else if (ext == "tga")
            return ::stbi_write_tga(final_name.c_str(), width, height, channels, data.data());
        else {
            LOG(ERROR) << "unsupported file format: " << ext;
            return false;
        }
    }



    namespace io {

        // NOTE: assumes that each pixel has 3 channels in RGB order
        bool save_ppm(
                const std::string& file_name,
                const std::vector<unsigned char>& bits,
                int width,
                int height)
        {
            FILE* fptr = fopen(file_name.c_str(), "wb");
            if (!fptr) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            char tmp[256];
            snprintf(tmp, sizeof(tmp), "P6 %i %i %i\n", width, height, 255);
            fwrite(tmp, strlen(tmp), 1, fptr);
            fwrite(bits.data(), 1, bits.size(), fptr);
            fclose(fptr);

            return true;
        }


        // NOTE: assumes that each pixel has 4 channels in BGRA order
        bool save_bmp(
                const std::string& file_name,
                const std::vector<unsigned char>& bits,
                int width,
                int height)
        {
            #pragma pack(push, 1)
            struct {
                unsigned short  bfType;
                unsigned int    bfSize;
                unsigned int    bfReserved;
                unsigned int    bfOffBits;
                unsigned int    biSize;
                signed   int    biWidth;
                signed   int    biHeight;
                unsigned short  biPlanes;
                unsigned short  biBitCount;
                unsigned int    biCompression;
                unsigned int    biSizeImage;
                signed   int    biXPelsPerMeter;
                signed   int    biYPelsPerMeter;
                unsigned int    biClrUsed;
                unsigned int    biClrImportant;
            } bmpinfo;
            #pragma pack(pop)

            bmpinfo.bfType = 19778;
            bmpinfo.bfSize = sizeof(bmpinfo) + width * height * 4 * sizeof(unsigned char);
            bmpinfo.bfReserved = 0;
            bmpinfo.bfOffBits = 54;

            bmpinfo.biSize = 40;
            bmpinfo.biWidth = width;
            bmpinfo.biHeight = height;
            bmpinfo.biPlanes = 1;
            bmpinfo.biBitCount = 32;
            bmpinfo.biCompression = 0;
            bmpinfo.biSizeImage = 0;
            bmpinfo.biXPelsPerMeter = 0;
            bmpinfo.biYPelsPerMeter = 0;
            bmpinfo.biClrUsed = 0;
            bmpinfo.biClrImportant = 0;

            const std::size_t num_bytes = std::size_t(width) * std::size_t(height) * 4;
            if (bits.size() < num_bytes) {
                LOG(ERROR) << "the image data is insufficient for " << width << "x" << height << " BGRA pixels";
                return false;
            }

            FILE* bmpfile = fopen(file_name.c_str(), "wb");
            if (!bmpfile) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }
            fwrite(&bmpinfo, sizeof(bmpinfo), 1, bmpfile);
            fwrite(bits.data(), sizeof(char), num_bytes, bmpfile);
            fclose(bmpfile);

            return true;
        }


        // NOTE: assumes that each pixel has 4 channels in BGRA order
        bool save_tga(
                const std::string& file_name,
                const std::vector<unsigned char>& bits,
                int width,
                int height)
        {
            FILE* fptr = fopen(file_name.c_str(), "wb");
            if (!fptr) {
                LOG(ERROR) << "could not open file: " << file_name;
                return false;
            }

            fputc(0, fptr); /* ID */
            fputc(0, fptr); /* Color map */
            fputc(2, fptr); /* Image type */
            fputc(0, fptr); fputc(0, fptr); /* First entry of color map (unused) */
            fputc(0, fptr); fputc(0, fptr); /* Length of color map (unused) */
            fputc(0, fptr); /* Color map entry size (unused) */
            fputc(0, fptr); fputc(0, fptr);  /* X offset */
            fputc(0, fptr); fputc(0, fptr);  /* Y offset */
            fputc(width % 256, fptr); /* Width */
            fputc(width / 256, fptr); /* continued */
            fputc(height % 256, fptr); /* Height */
            fputc(height / 256, fptr); /* continued */
            fputc(32, fptr);   /* Bits per pixel */
            fputc(0x20, fptr); /* Scan from top left */
            fwrite(bits.data(), bits.size(), 1, fptr);
            fclose(fptr);

            return true;
        }

    }


} // namespace easy3d
