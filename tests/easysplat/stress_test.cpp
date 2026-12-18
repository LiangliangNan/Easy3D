// SPDX-License-Identifier: GPL-3.0-or-later
#include "splat_model.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

const std::string kStressDir = EASYSPLAT_STRESS_DIR;

void check(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}

// Remove a test file when the scope ends, including on an exception.
struct TempFile {
    explicit TempFile(const std::string &file) : path(file) {}
    ~TempFile() { std::remove(path.c_str()); }
    std::string path;
};

void write_binary_ply_sh3(const std::string &path, std::size_t count) {
    const int rest_count = 45;
    const int opacity_index = 3 + 3 + rest_count;
    const int float_count = opacity_index + 1 + 3 + 4;
    std::ofstream out(path, std::ios::binary);
    check(out.good(), "cannot create stress PLY");
    out << "ply\nformat binary_little_endian 1.0\n"
        << "element vertex " << count << "\n"
        << "property float x\nproperty float y\nproperty float z\n"
        << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n";
    for (int i = 0; i < rest_count; ++i)
        out << "property float f_rest_" << i << "\n";
    out << "property float opacity\n"
        << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
        << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
        << "end_header\n";
    check(out.good(), "cannot write stress PLY header");

    const std::size_t chunk_rows = 1024;
    std::vector<float> buffer(chunk_rows * float_count, 0.0f);
    std::size_t written = 0;
    while (written < count) {
        const std::size_t rows = std::min(chunk_rows, count - written);
        for (std::size_t r = 0; r < rows; ++r) {
            const std::size_t index = written + r;
            float *row = &buffer[r * float_count];
            row[0] = float(index % 1024) / 1024.0f - 0.5f;
            row[1] = float((index / 1024) % 1024) / 1024.0f - 0.5f;
            row[2] = 0.0f;
            // f_dc_0..2 stay zero.
            // f_rest_0..44 stay zero.
            row[opacity_index] = 0.5f;         // opacity
            row[opacity_index + 1] = -1.5f;    // scale_0
            row[opacity_index + 2] = -1.5f;    // scale_1
            row[opacity_index + 3] = -1.5f;    // scale_2
            row[opacity_index + 4] = 1.0f;     // rot_0 (w)
            // rot_1..3 stay zero.
        }
        out.write(reinterpret_cast<const char *>(buffer.data()),
                  std::streamsize(rows * float_count * sizeof(float)));
        check(out.good(), "cannot write stress PLY data");
        written += rows;
    }
}

int load_external_ply(const std::string &path) {
    SplatModel model;
    std::string error;
    if (!model.load_splat_ply(path, error)) {
        std::cerr << "FAIL: cannot load " << path << ": " << error << '\n';
        return 1;
    }
    std::cout << "loaded: " << path << "\n"
              << "  splats: " << model.splat_count() << "\n"
              << "  skipped: " << model.skipped_splat_count() << "\n"
              << "  sh_degree: " << model.sh_degree() << "\n"
              << "  memory_bytes: " << model.memory_usage_bytes() << "\n";
    if (model.splat_count() == 0) {
        std::cerr << "FAIL: external PLY has no splats\n";
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 3 && std::string(argv[1]) == "--ply")
        return load_external_ply(argv[2]);

    try {
        const std::size_t count = 1024 * 1024;
        const std::string path = kStressDir + "/stress_1m_sh3.ply";
        TempFile guard(path);
        write_binary_ply_sh3(path, count);

        const std::size_t estimate = SplatModel::estimated_memory_bytes(count, 3);
        SplatModel model;
        std::string error;
        check(model.load_splat_ply(path, error), "1M SH3 stress PLY failed to load: " + error);
        check(model.splat_count() == count, "1M SH3 stress PLY loaded the wrong splat count");
        check(model.skipped_splat_count() == 0, "1M SH3 stress PLY skipped splats");
        check(model.sh_degree() == 3, "1M SH3 stress PLY loaded the wrong SH degree");
        check(model.data().sh.size() == count * 48, "1M SH3 stress PLY stored the wrong SH count");
        check(model.memory_usage_bytes() == estimate,
              "1M SH3 stress PLY memory usage differs from the estimate");
        std::cout << "  stress 1M: splats=" << model.splat_count()
                  << " memory_bytes=" << model.memory_usage_bytes()
                  << " estimate_bytes=" << estimate << '\n';

        // A budget below the model size must fail and keep the loaded model.
        const std::size_t count_before = model.splat_count();
        SplatModel::LoadOptions small_budget(1024);
        error.clear();
        check(!model.load_splat_ply(path, error, small_budget) &&
              error.find("budget") != std::string::npos,
              "1M SH3 stress PLY ignored a small memory budget");
        check(model.splat_count() == count_before, "budget failure changed the stress model");

        // Repeated full-size loads and unloads must stay stable.
        for (int i = 0; i < 2; ++i) {
            SplatModel reloaded;
            error.clear();
            check(reloaded.load_splat_ply(path, error), "stress reload failed: " + error);
            check(reloaded.splat_count() == count, "stress reload count changed");
        }

        // Removing the file must fail clearly and leave the model intact.
        check(std::remove(path.c_str()) == 0, "cannot remove the stress PLY");
        error.clear();
        check(!model.load_splat_ply(path, error) && !error.empty(),
              "missing stress PLY did not fail clearly");
        check(model.splat_count() == count_before, "missing stress PLY changed the model");

        std::cout << "PASS: easysplat 1M stress load, budget, and repeated load\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: easysplat stress: " << e.what() << '\n';
        return 1;
    }
}
