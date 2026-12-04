// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <easy3d/util/initializer.h>

#include "cloud_viewer.h"

namespace {

struct Options {
    unsigned frames = 0;
    std::uint32_t point_budget = 1000000;
    std::string input;
    std::string output;
    std::string snapshot;
    bool convert = false;
    bool select_all = false;
    bool clear_selection = false;
    bool box = false;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool classify = false;
    unsigned classification = 0;
    bool intensity = false;
    float intensity_value = 0;
    bool undo = false;
    bool redo = false;
    bool remove_selected = false;
    std::string export_selection;
};

unsigned parse_unsigned(const std::string& text, const std::string& option) {
    if (text.empty() || text.front() == '-')
        throw std::invalid_argument(option + " requires a non-negative integer");
    std::size_t consumed = 0;
    const auto value = std::stoul(text, &consumed);
    if (consumed != text.size() || value > std::numeric_limits<unsigned>::max())
        throw std::invalid_argument(option + " requires a non-negative integer");
    return static_cast<unsigned>(value);
}

int parse_int(const std::string& text, const std::string& option) {
    std::size_t consumed = 0;
    const auto value = std::stoi(text, &consumed);
    if (consumed != text.size())
        throw std::invalid_argument(option + " requires an integer");
    return value;
}

float parse_float(const std::string& text, const std::string& option) {
    std::size_t consumed = 0;
    const auto value = std::stof(text, &consumed);
    if (consumed != text.size())
        throw std::invalid_argument(option + " requires a number");
    return value;
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> std::string {
            if (++i == argc)
                throw std::invalid_argument(arg + " requires a value");
            return argv[i];
        };
        if (arg == "--help") {
            std::cout << "Usage: CloudExpert [options] [input]\n"
                                 "  input                 optional Potree metadata.json, .cex document, or Easy3D point cloud;\n"
                                 "                        omit it to start with an empty viewer and open files with Ctrl+O\n"
                                 "  --frames N            render N frames; zero runs until closed\n"
                                 "  --point-budget N      maximum points submitted per frame\n"
                                 "  --convert FILE        convert input to a portable .cex document and exit\n"
                                 "  --select-all          select every point\n"
                                 "  --clear-selection     clear selection\n"
                                 "  --box X0 Y0 X1 Y1     select projected points in a logical-pixel rectangle\n"
                                 "  --classify N          set classification (0-255) on selected points\n"
                                 "  --intensity N         set intensity on selected points\n"
                                 "  --undo | --redo       undo or redo the latest property command\n"
                                 "  --remove-selected     remove the selected points (undoable)\n"
                                 "  --export-selection F  write only the selected points to a .cex document\n"
                                 "  --save FILE           save the edited document and exit\n"
                                 "  --snapshot FILE       save a rendered frame\n"
                                 "Options that process a document (--convert, --save, --snapshot, --select-all,\n"
                                 "--clear-selection, --box, --classify, --intensity, --undo, --redo,\n"
                                 "--remove-selected, --export-selection) need an input.\n";
            std::exit(EXIT_SUCCESS);
        } else if (arg == "--frames") options.frames = parse_unsigned(value(), arg);
        else if (arg == "--point-budget") options.point_budget = parse_unsigned(value(), arg);
        else if (arg == "--convert" || arg == "--save" || arg == "--snapshot") {
            if (arg == "--convert") {
                options.output = value();
                options.convert = true;
            } else if (arg == "--save") {
                options.output = value();
                options.convert = false;
            } else options.snapshot = value();
        } else if (arg == "--select-all") options.select_all = true;
        else if (arg == "--clear-selection") options.clear_selection = true;
        else if (arg == "--box") {
            options.box = true;
            options.x0 = parse_int(value(), arg); options.y0 = parse_int(value(), arg);
            options.x1 = parse_int(value(), arg); options.y1 = parse_int(value(), arg);
        } else if (arg == "--classify") {
            options.classify = true;
            options.classification = parse_unsigned(value(), arg);
            if (options.classification > 255) throw std::invalid_argument("--classify requires 0-255");
        } else if (arg == "--intensity") {
            options.intensity = true;
            options.intensity_value = parse_float(value(), arg);
        } else if (arg == "--undo") options.undo = true;
        else if (arg == "--redo") options.redo = true;
        else if (arg == "--remove-selected") options.remove_selected = true;
        else if (arg == "--export-selection") options.export_selection = value();
        else if (arg.compare(0, 2, "--") == 0) throw std::invalid_argument("unknown option: " + arg);
        else if (!options.input.empty()) throw std::invalid_argument("only one input document is supported");
        else options.input = arg;
    }
    if (options.point_budget == 0)
        throw std::invalid_argument("--point-budget must be positive");
    return options;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const auto options = parse_options(argc, argv);
        const bool processes_document = options.convert || !options.output.empty() ||
                                        !options.snapshot.empty() || options.select_all ||
                                        options.clear_selection || options.box || options.classify ||
                                        options.intensity || options.undo || options.redo ||
                                        options.remove_selected || !options.export_selection.empty();
        if (processes_document && options.input.empty())
            throw std::invalid_argument("an input document is required for command-line processing");

        std::shared_ptr<cloudexpert::CloudDocument> document;
        if (!options.input.empty())
            document = cloudexpert::load_document(options.input);
        if (options.convert) {
            if (!document->save(options.output))
                throw std::runtime_error("cannot write " + options.output);
            std::cout << "Converted " << document->size() << " points to " << options.output << '\n';
            return EXIT_SUCCESS;
        }

        easy3d::initialize();
        const std::string save_path = !options.output.empty() ? options.output
                                   : options.input.empty()  ? std::string("cloud.cex")
                                                            : options.input + ".cex";
        cloudexpert::CloudViewer viewer(document, save_path, options.point_budget);
        if (options.select_all) viewer.select_all();
        if (options.clear_selection) viewer.clear_selection();
        if (options.box || !options.snapshot.empty()) {
            if (viewer.run_frames(1) != 0)
                throw std::runtime_error("initial frame failed");
        }
        if (options.box && !viewer.select_box(options.x0, options.y0, options.x1, options.y1))
            throw std::runtime_error("rectangle selection matched no points");
        if (options.classify)
            document->set_selected_classification(static_cast<std::uint8_t>(options.classify));
        if (options.intensity)
            document->set_selected_intensity(options.intensity_value);
        if (options.undo && !document->undo()) throw std::runtime_error("nothing to undo");
        if (options.redo && !document->redo()) throw std::runtime_error("nothing to redo");
        if (options.remove_selected) {
            if (!viewer.remove_selected())
                throw std::runtime_error("--remove-selected requires a selection");
            std::cout << "Removed the selection; " << document->size() << " points remain\n";
        }
        if (!options.export_selection.empty()) {
            if (!viewer.export_selection(options.export_selection))
                throw std::runtime_error("cannot export the selection to " + options.export_selection);
            std::cout << "Exported " << document->selected_count() << " points to "
                      << options.export_selection << '\n';
        }
        if (!options.snapshot.empty()) {
            if (viewer.run_frames(1) != 0 || !viewer.snapshot(options.snapshot, 1, 4, 0))
                throw std::runtime_error("snapshot failed: " + options.snapshot);
        }
        if (!options.output.empty())
            viewer.save_document(options.output);
        if (!options.snapshot.empty() || !options.output.empty())
            std::cout << "Visible " << viewer.visible_points() << " points; selected "
                      << document->selected_count() << '\n';
        if (options.frames > 0)
            return viewer.run_frames(options.frames);
        if (!options.snapshot.empty() || !options.output.empty())
            return EXIT_SUCCESS;
        return viewer.run(false);
    } catch (const std::exception& e) {
        std::cerr << "CloudExpert: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
