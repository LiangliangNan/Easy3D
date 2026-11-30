// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLOUDEXPERT_LOD_H
#define CLOUDEXPERT_LOD_H

#include <cstdint>
#include <memory>
#include <vector>

#include "cloud_document.h"
#include "point_store.h"

namespace cloudexpert {

struct LodSelection {
    struct Node {
        std::uint32_t index;
        std::uint32_t count;
    };
    std::vector<Node> nodes;
    std::uint64_t points = 0;
    float screen_error = 0;
};

LodSelection select_lod(const CloudDocument& document, const easy3d::mat4& model_view,
                        const easy3d::mat4& view_projection, float focal_pixels,
                        std::uint32_t point_budget, float previous_screen_error = 0);

} // namespace cloudexpert

#endif
