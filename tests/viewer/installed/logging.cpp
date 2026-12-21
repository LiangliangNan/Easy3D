// SPDX-License-Identifier: GPL-3.0-or-later
// Installed consumer: only public Easy3D logging headers, no spdlog include path.
#include <easy3d/util/logging.h>

#include <stdexcept>
#include <string>

namespace {

class Capture : public easy3d::logging::Logger {
public:
    void send(easy3d::logging::Level level, const std::string& message) override {
        if (level == easy3d::logging::Level::Warning)
            received = message;
    }

    std::string received;
};

} // namespace

int main() {
    Capture capture;
    LOG(WARNING) << "installed logging consumer";
    if (capture.received != "installed logging consumer")
        throw std::runtime_error("installed logging consumer did not receive the message");
    return 0;
}
