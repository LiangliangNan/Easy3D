// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLOUDEXPERT_POTREE_H
#define CLOUDEXPERT_POTREE_H

#include <memory>
#include <string>

#include "cloud_document.h"

namespace cloudexpert {

std::shared_ptr<CloudDocument> load_potree(const std::string& metadata_path);

} // namespace cloudexpert

#endif
