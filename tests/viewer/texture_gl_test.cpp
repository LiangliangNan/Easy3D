// SPDX-License-Identifier: GPL-3.0-or-later
#include <easy3d/viewer/viewer.h>
#include <easy3d/renderer/texture.h>
#include <easy3d/renderer/texture_manager.h>
#include <easy3d/fileio/image_io.h>
#include <easy3d/util/initializer.h>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace easy3d;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
    try {
        initialize(false,false,false);
        Viewer viewer("OpenGL texture compatibility"); // provides a current context in OpenGL builds
        viewer.set_usage("");
        const std::vector<unsigned char> rgba = {255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,0,255};
        std::unique_ptr<Texture> texture(Texture::create(rgba,2,2,4,Texture::REPEAT,Texture::NEAREST));
        require(texture && texture->pixels() && texture->pixels()->bytes == rgba,"texture CPU pixels changed orientation/data");
        require(!Texture::create({},-1,2,4),"invalid texture dimensions were accepted");
        require(ImageIO::save("opengl-texture-source.png",rgba,2,2,4,true),"could not save GL texture fixture");
        auto* first=TextureManager::request("opengl-texture-source.png",Texture::CLAMP_TO_EDGE,Texture::NEAREST);
        auto* second=TextureManager::request("opengl-texture-source.png",Texture::REPEAT,Texture::LINEAR);
        require(first && second && first != second && first->pixels() && second->pixels(),"texture cache ignored sampler settings");
        TextureManager::release(first);
        TextureManager::release(second);
        TextureManager::terminate();
        std::cout << "PASS: texture CPU snapshots, samplers and cache lifecycle\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
