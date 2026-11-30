// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLOUDEXPERT_SPATIAL_STORE_H
#define CLOUDEXPERT_SPATIAL_STORE_H

#include <memory>
#include <string>
#include <vector>

#include "cloud_document.h"
#include "point_store.h"

namespace cloudexpert {

std::shared_ptr<CloudDocument> build_document(std::vector<Point> points, const std::string& name,
                                              bool has_colors = true, bool has_intensities = true);
std::shared_ptr<CloudDocument> load_easy3d(const std::string& path);

} // namespace cloudexpert

#endif
