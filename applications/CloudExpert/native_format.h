// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLOUDEXPERT_NATIVE_FORMAT_H
#define CLOUDEXPERT_NATIVE_FORMAT_H

#include <memory>
#include <string>

namespace cloudexpert {

class CloudDocument;
std::shared_ptr<CloudDocument> load_native(const std::string& path);
bool save_native(const CloudDocument& document, const std::string& path);

} // namespace cloudexpert

#endif
