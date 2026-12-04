// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLOUDEXPERT_CLOUD_VIEWER_H
#define CLOUDEXPERT_CLOUD_VIEWER_H

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include <easy3d/renderer/drawable_points.h>
#include <easy3d/viewer/viewer.h>

#include "cloud_document.h"

namespace cloudexpert {

class CloudViewer : public easy3d::Viewer {
public:
    // 'document' may be null: the viewer then starts empty and models are opened with Ctrl+O.
    explicit CloudViewer(std::shared_ptr<CloudDocument> document, std::string save_path = "cloud.cex",
                         std::uint32_t point_budget = 1000000);
    bool has_document() const { return document_ != nullptr; }
    CloudDocument& document() { return *document_; }

    void select_all();
    void clear_selection();
    bool select_box(int x0, int y0, int x1, int y1);
    bool save_document(const std::string& path);
    void open_document(const std::string& path);
    bool remove_selected();
    bool export_selection(const std::string& path);
    std::uint64_t visible_points() const { return visible_points_; }
    std::size_t visible_nodes() const { return visible_ids_.empty() ? 0 : visible_nodes_.size(); }

protected:
    void init() override;
    void pre_draw() override;
    bool mouse_press_event(int x, int y, int button, int modifiers) override;
    bool mouse_drag_event(int x, int y, int dx, int dy, int button, int modifiers) override;
    bool mouse_release_event(int x, int y, int button, int modifiers) override;
    bool key_press_event(int key, int modifiers) override;
    bool focus_event(bool focused) override;
    void post_resize(int width, int height) override;

private:
    void cancel_lasso();
    void reset_working_set();
    void fit_document();
    void refresh_working_set();
    bool select_polygon(const std::vector<easy3d::vec2>& polygon, bool deselect);
    void update_hint();

    std::shared_ptr<CloudDocument> document_;
    std::string save_path_;
    std::uint32_t point_budget_;
    std::shared_ptr<easy3d::PointsDrawable> drawable_;
    std::vector<std::uint64_t> visible_ids_;
    std::vector<std::uint32_t> visible_nodes_;
    std::vector<std::uint32_t> visible_counts_;
    std::vector<easy3d::vec2> lasso_;
    std::uint64_t visible_points_ = 0;
    std::uint64_t rendered_revision_ = 0;
    float screen_error_ = 0;
    bool lasso_active_ = false;
    bool lasso_deselect_ = false;
    int lasso_button_ = 0;
};

} // namespace cloudexpert

#endif
