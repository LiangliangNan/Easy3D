// SPDX-License-Identifier: GPL-3.0-or-later

#include "cloud_viewer.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/shape.h>
#include <easy3d/util/dialog.h>

#include "lod.h"

namespace cloudexpert {
namespace {

easy3d::vec2 framebuffer_point(const CloudViewer& viewer, int x, int y) {
    int fw = 0, fh = 0;
    viewer.framebuffer_size(fw, fh);
    return {float(x) * fw / viewer.camera()->screen_width(),
            float(y) * fh / viewer.camera()->screen_height()};
}

easy3d::vec3 display_color(const Point& point, const PointStore& store) {
    if (store.has_colors())
        return point.color;
    if (store.has_intensities()) {
        const auto range = store.intensity_range();
        const float span = range.y - range.x;
        const float value = span > 0 ? (point.intensity - range.x) / span : .5f;
        const float gray = std::max(0.0f, std::min(1.0f, value));
        return easy3d::vec3(gray);
    }
    return easy3d::vec3(.8f);
}

} // namespace

CloudViewer::CloudViewer(std::shared_ptr<CloudDocument> document, std::string save_path,
                         std::uint32_t point_budget)
    : Viewer("CloudExpert"), document_(std::move(document)), save_path_(std::move(save_path)),
      point_budget_(point_budget) {
    if (document_ && document_->empty())
        throw std::invalid_argument("CloudViewer requires a non-empty document");
    drawable_ = std::make_shared<easy3d::PointsDrawable>("CloudExpert working set");
    drawable_->set_point_size(2.0f);
    drawable_->set_impostor_type(easy3d::PointsDrawable::PLAIN);
    drawable_->set_lighting(false);
    drawable_->set_property_coloring(easy3d::State::VERTEX);
    add_drawable(drawable_);
    update_hint();
}

void CloudViewer::init() {
    Viewer::init();
    if (document_)
        fit_document();
}

void CloudViewer::fit_document() {
    camera()->set_scene_bounding_box(document_->bounds().min_point(), document_->bounds().max_point());
    const auto direction = easy3d::vec3(-.6f, -.8f, -.5f);
    camera()->set_view_direction(direction / direction.length());
    camera()->set_up_vector(easy3d::vec3(0, 0, 1), true);
    camera()->show_entire_scene();
}

void CloudViewer::refresh_working_set() {
    if (!document_)
        return;
    const auto projection = camera()->projection_matrix();
    const auto focal = .5f * framebuffer_height() * projection[5];
    const auto selection = select_lod(*document_, camera()->model_view_matrix(),
                                      camera()->model_view_projection_matrix(), focal,
                                      point_budget_, screen_error_);
    bool unchanged = selection.nodes.size() == visible_nodes_.size();
    for (std::size_t i = 0; unchanged && i < selection.nodes.size(); ++i)
        unchanged = visible_nodes_[i] == selection.nodes[i].index &&
                    visible_counts_[i] == selection.nodes[i].count;
    if (unchanged && rendered_revision_ == document_->revision())
        return;

    std::vector<easy3d::vec3> positions;
    std::vector<easy3d::vec3> colors;
    positions.reserve(static_cast<std::size_t>(selection.points));
    colors.reserve(static_cast<std::size_t>(selection.points));
    visible_ids_.clear();
    visible_ids_.reserve(static_cast<std::size_t>(selection.points));
    visible_nodes_.clear();
    visible_counts_.clear();
    for (const auto& selected : selection.nodes) {
        const auto first = document_->store().first_point(selected.index);
        const auto page = document_->page(selected.index);
        for (std::uint32_t i = 0; i < selected.count; ++i) {
            const auto& point = page.points[i];
            const easy3d::vec3 highlight(1.0f, .15f, .05f);
            const auto local = point.position - document_->origin();
            positions.emplace_back(float(local.x), float(local.y), float(local.z));
            colors.push_back(document_->selected(first + i) ? highlight : display_color(point, document_->store()));
            visible_ids_.push_back(first + i);
        }
        visible_nodes_.push_back(selected.index);
        visible_counts_.push_back(selected.count);
    }
    visible_points_ = selection.points;
    screen_error_ = selection.screen_error;
    rendered_revision_ = document_->revision();
    drawable_->update_vertex_buffer(positions, true);
    drawable_->update_color_buffer(colors, true);
    update_hint();
}

void CloudViewer::pre_draw() {
    Viewer::pre_draw();
    refresh_working_set();
    if (!lasso_active_ || lasso_.size() < 2) {
        set_overlays({});
        return;
    }
    std::vector<easy3d::vec2> segments;
    for (std::size_t i = 1; i < lasso_.size(); ++i) {
        segments.push_back(lasso_[i - 1]);
        segments.push_back(lasso_[i]);
    }
    if (lasso_.size() > 2) {
        segments.push_back(lasso_.back());
        segments.push_back(lasso_.front());
    }
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    set_overlays({easy3d::graphics::shape::draw_lines_2d(
        segments, easy3d::vec4(1, .2f, .1f, 1), fw, fh, 1.5f)}, true);
}

bool CloudViewer::select_polygon(const std::vector<easy3d::vec2>& polygon, bool deselect) {
    if (!document_ || polygon.size() < 3)
        return false;
    int fw = 0, fh = 0;
    framebuffer_size(fw, fh);
    // The polygon covers the whole document, so the selection no longer follows the LOD working
    // set and stays identical while zooming or panning.
    std::size_t unreadable = 0;
    const auto matched = document_->select_projected(polygon, camera()->model_view_projection_matrix(),
                                                    fw, fh, deselect, &unreadable);
    if (unreadable != 0)
        std::cerr << "CloudExpert: skipped " << unreadable << " unreadable nodes during selection\n";
    if (matched == 0)
        return false;
    refresh_working_set();
    return true;
}

bool CloudViewer::select_box(int x0, int y0, int x1, int y1) {
    const auto a = framebuffer_point(*this, x0, y0);
    const auto b = framebuffer_point(*this, x1, y1);
    return select_polygon({a, {a.x, b.y}, b, {b.x, a.y}}, false);
}

void CloudViewer::select_all() {
    if (document_)
        document_->select_all();
}

void CloudViewer::clear_selection() {
    if (document_)
        document_->clear_selection();
}

bool CloudViewer::save_document(const std::string& path) {
    if (!document_)
        throw std::runtime_error("no point cloud is open, so there is nothing to save");
    if (!document_->save(path))
        throw std::runtime_error("cannot save CloudExpert document: " + path);
    std::cout << "Saved " << document_->size() << " points to " << path << '\n';
    return true;
}

void CloudViewer::open_document(const std::string& path) {
    auto replacement = load_document(path);
    cancel_lasso();
    document_ = std::move(replacement);
    save_path_ = path.size() >= 4 && path.compare(path.size() - 4, 4, ".cex") == 0 ? path : path + ".cex";
    visible_ids_.clear();
    visible_nodes_.clear();
    visible_counts_.clear();
    visible_points_ = 0;
    rendered_revision_ = 0;
    screen_error_ = 0;
    fit_document();
    refresh_working_set();
}

void CloudViewer::reset_working_set() {
    visible_ids_.clear();
    visible_nodes_.clear();
    visible_counts_.clear();
    visible_points_ = 0;
    rendered_revision_ = 0;
    screen_error_ = 0;
    // The next frame rebuilds the working set from the new store.
    update_hint();
}

bool CloudViewer::remove_selected() {
    if (!document_ || !document_->remove_selected())
        return false;
    reset_working_set();
    return true;
}

bool CloudViewer::export_selection(const std::string& path) {
    return document_ && document_->save_selected(path);
}

bool CloudViewer::mouse_press_event(int x, int y, int button, int modifiers) {
    if ((modifiers & MODIF_SHIFT) && button == BUTTON_LEFT) {
        cancel_lasso();
        lasso_active_ = true;
        lasso_deselect_ = false;
        lasso_button_ = button;
        lasso_.push_back(framebuffer_point(*this, x, y));
        return true;
    }
    if ((modifiers & MODIF_SHIFT) && button == BUTTON_RIGHT) {
        cancel_lasso();
        lasso_active_ = true;
        lasso_deselect_ = true;
        lasso_button_ = button;
        lasso_.push_back(framebuffer_point(*this, x, y));
        return true;
    }
    return Viewer::mouse_press_event(x, y, button, modifiers);
}

bool CloudViewer::mouse_drag_event(int x, int y, int dx, int dy, int button, int modifiers) {
    if (!lasso_active_)
        return Viewer::mouse_drag_event(x, y, dx, dy, button, modifiers);
    const auto point = framebuffer_point(*this, x, y);
    if ((point - lasso_.back()).length2() >= 1.0f)
        lasso_.push_back(point);
    return true;
}

bool CloudViewer::mouse_release_event(int x, int y, int button, int modifiers) {
    if (!lasso_active_)
        return Viewer::mouse_release_event(x, y, button, modifiers);
    if (button != lasso_button_)
        return true;
    lasso_.push_back(framebuffer_point(*this, x, y));
    select_polygon(lasso_, lasso_deselect_);
    cancel_lasso();
    return true;
}

bool CloudViewer::key_press_event(int key, int modifiers) {
    if (key == KEY_ESCAPE && lasso_active_) {
        cancel_lasso();
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_O) {
        const auto path = easy3d::dialog::open(
            "Open a point cloud", "",
            {"Point Cloud Files (*.bin *.xyz *.ply *.las *.laz *.cex)", "*.bin *.xyz *.ply *.las *.laz *.cex",
             "Potree Metadata (metadata.json)", "metadata.json", "All Files (*.*)", "*"});
        if (!path.empty()) {
            try {
                open_document(path);
            } catch (const std::exception& e) {
                easy3d::dialog::notify("Cannot open point cloud", e.what(), easy3d::dialog::Type::error);
            }
        }
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_Z) {
        if (document_)
            document_->undo();
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_Y) {
        if (document_)
            document_->redo();
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_S) {
        if (document_) {
            // save_document() reports a failure by throwing: undo the gesture with a dialog
            // instead of letting the exception escape run() and close the viewer.
            try {
                save_document(save_path_);
            } catch (const std::exception& e) {
                easy3d::dialog::notify("Cannot save point cloud", e.what(), easy3d::dialog::Type::error);
            }
        }
        return true;
    }
    if (modifiers == MODIF_CTRL && key == KEY_E) {
        if (document_ && document_->selected_count() != 0) {
            const auto path = easy3d::dialog::save(
                "Export the selection", "selection.cex",
                {"CloudExpert Document (*.cex)", "*.cex", "All Files (*.*)", "*"});
            if (!path.empty()) {
                try {
                    export_selection(path);
                } catch (const std::exception& e) {
                    easy3d::dialog::notify("Cannot export the selection", e.what(), easy3d::dialog::Type::error);
                }
            }
        }
        return true;
    }
    if (modifiers != 0)
        return Viewer::key_press_event(key, modifiers);
    if (!document_)
        return Viewer::key_press_event(key, modifiers);
    if (key == KEY_DELETE) {
        try {
            remove_selected();
        } catch (const std::exception& e) {
            easy3d::dialog::notify("Cannot remove the selection", e.what(), easy3d::dialog::Type::error);
        }
        return true;
    }
    if (key == KEY_A) select_all();
    else if (key == KEY_N) clear_selection();
    else return Viewer::key_press_event(key, modifiers);
    return true;
}

bool CloudViewer::focus_event(bool focused) {
    if (!focused)
        cancel_lasso();
    return false;
}

void CloudViewer::post_resize(int, int) {
    cancel_lasso();
}

void CloudViewer::cancel_lasso() {
    lasso_active_ = false;
    lasso_.clear();
    set_overlays({});
}

void CloudViewer::update_hint() {
    if (!document_) {
        set_usage("default", "No point cloud | Ctrl+O: open | Shift+drag: lasso");
        return;
    }
    set_usage("default", "Points " + std::to_string(visible_points_) + "/" + std::to_string(document_->size()) +
               " | nodes " + std::to_string(visible_nodes_.size()) + " | selected " +
               std::to_string(document_->selected_count()) +
               " | Shift+drag: lasso | A/N: all/none | Del: remove | Ctrl+E: export"
               " | Ctrl+O: open | Ctrl+Z/Y: undo/redo | Ctrl+S: save");
}

} // namespace cloudexpert
