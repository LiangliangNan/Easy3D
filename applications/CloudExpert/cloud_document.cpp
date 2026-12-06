// SPDX-License-Identifier: GPL-3.0-or-later

#include "cloud_document.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <easy3d/util/file_system.h>

#include "native_format.h"
#include "potree.h"
#include "spatial_store.h"

namespace cloudexpert {
namespace {
constexpr std::uint32_t no_node = std::numeric_limits<std::uint32_t>::max();

// Same top-left framebuffer convention as graphics::PointSelectionRequest::polygon.
bool inside_polygon(const easy3d::vec2& point, const std::vector<easy3d::vec2>& polygon) {
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const easy3d::vec2& a = polygon[j];
        const easy3d::vec2& b = polygon[i];
        if (std::abs((b.x - a.x) * (point.y - a.y) - (b.y - a.y) * (point.x - a.x)) < 1e-4f &&
            point.x >= std::min(a.x, b.x) - 1e-4f && point.x <= std::max(a.x, b.x) + 1e-4f &&
            point.y >= std::min(a.y, b.y) - 1e-4f && point.y <= std::max(a.y, b.y) + 1e-4f)
            return true;
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

bool is_convex(const std::vector<easy3d::vec2>& polygon) {
    bool left = false, right = false;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const easy3d::vec2& a = polygon[i];
        const easy3d::vec2& b = polygon[(i + 1) % polygon.size()];
        const easy3d::vec2& c = polygon[(i + 2) % polygon.size()];
        const float cross = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
        left |= cross > 0;
        right |= cross < 0;
    }
    return !(left && right);
}

// Projects a document-local position into top-left framebuffer pixels. Returns false for points
// behind the eye (or non-finite ones); 'visible' also requires the point to be inside the frustum.
// Coordinates are clamped to the viewport so that node bounds stay conservative.
bool project_position(const easy3d::mat4& mvp, const easy3d::dvec3& local, int width, int height,
                      easy3d::vec2& screen, bool& visible) {
    const easy3d::vec4 clip = mvp * easy3d::vec4(float(local.x), float(local.y), float(local.z), 1.0f);
    if (!(clip.w > 0) || !std::isfinite(clip.w))
        return false;
    float x = clip.x / clip.w;
    float y = clip.y / clip.w;
    const float z = clip.z / clip.w;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
        return false;
    visible = std::abs(x) <= 1.0f && std::abs(y) <= 1.0f && std::abs(z) <= 1.0f;
    x = std::max(-1.0f, std::min(1.0f, x));
    y = std::max(-1.0f, std::min(1.0f, y));
    screen = easy3d::vec2((x + 1.0f) * 0.5f * float(width), (1.0f - y) * 0.5f * float(height));
    return true;
}
}

CloudDocument::CloudDocument(std::shared_ptr<PointStore> store, std::string name, std::size_t page_budget)
    : store_(std::move(store)), name_(std::move(name)), page_budget_(page_budget) {
    if (!store_ || store_->node_count() == 0 || store_->point_count() == 0)
        throw std::invalid_argument("point store is empty");
    if (page_budget_ == 0)
        throw std::invalid_argument("page budget must be positive");
    const auto& origin = store_->origin();
    for (unsigned axis = 0; axis < 3; ++axis) {
        const auto low = store_->bounds_min()[axis] - origin[axis];
        const auto high = store_->bounds_max()[axis] - origin[axis];
        if (!std::isfinite(low) || !std::isfinite(high) || high < low ||
            low < double(std::numeric_limits<float>::lowest()) || high > double(std::numeric_limits<float>::max()))
            throw std::invalid_argument("point bounds exceed the viewer coordinate range");
        bounds_.min_point()[axis] = static_cast<float>(low);
        bounds_.max_point()[axis] = static_cast<float>(high);
    }
}

void CloudDocument::touch(const std::list<CacheEntry>::iterator& entry) const {
    cache_.splice(cache_.begin(), cache_, entry);
    cache_index_[entry->node] = entry;
}

PointPage CloudDocument::resolved_page(std::uint32_t node) const {
    if (node >= store_->node_count())
        throw std::out_of_range("invalid point-store node");
    const auto found = cache_index_.find(node);
    if (found != cache_index_.end()) {
        touch(found->second);
        return found->second->page;
    }

    auto result = store_->read(node);
    const auto first = store_->first_point(node);
    for (std::size_t i = 0; i < result.points.size(); ++i) {
        const auto edit = edits_.find(first + i);
        if (edit != edits_.end()) {
            result.points[i].classification = edit->second.classification;
            result.points[i].intensity = edit->second.number;
        }
    }
    const auto count = result.points.size();
    if (count > page_budget_)
        throw std::runtime_error("point-store node exceeds the page budget");
    while (cached_points_ + count > page_budget_ && !cache_.empty()) {
        cached_points_ -= cache_.back().page.points.size();
        cache_index_.erase(cache_.back().node);
        cache_.pop_back();
    }
    cache_.push_front({node, std::move(result)});
    cache_index_[node] = cache_.begin();
    cached_points_ += count;
    return cache_.front().page;
}

PointPage CloudDocument::page(std::uint32_t node) {
    return resolved_page(node);
}

std::uint32_t CloudDocument::node_for_point(std::uint64_t id) const {
    if (id >= size())
        throw std::out_of_range("invalid point ID");
    std::uint32_t low = 0, high = store_->node_count();
    while (low < high) {
        const auto middle = low + (high - low) / 2;
        if (store_->first_point(middle) <= id)
            low = middle + 1;
        else
            high = middle;
    }
    if (low == 0)
        throw std::runtime_error("point store has no ID mapping");
    auto node = low - 1;
    while (node > 0 &&
           (store_->node_point_count(node) == 0 ||
            id - store_->first_point(node) >= store_->node_point_count(node)))
        --node;
    if (id - store_->first_point(node) >= store_->node_point_count(node))
        throw std::runtime_error("point store has an incomplete ID range");
    return node;
}

Point CloudDocument::point(std::uint64_t id) const {
    const auto node = node_for_point(id);
    return resolved_page(node).points.at(static_cast<std::size_t>(id - store_->first_point(node)));
}

bool CloudDocument::selected(std::uint64_t id) const {
    if (id >= size())
        throw std::out_of_range("invalid point ID");
    return select_everything_ ? selection_.count(id) == 0 : selection_.count(id) != 0;
}

std::uint64_t CloudDocument::selected_count() const {
    return select_everything_ ? size() - selection_.size() : selection_.size();
}

std::uint64_t CloudDocument::first_selected() const {
    if (selected_count() == 0)
        throw std::runtime_error("selection is empty");
    if (select_everything_) {
        std::uint64_t id = 0;
        while (!selected(id)) ++id;
        return id;
    }
    // selection_ is unordered: the caller asks for the *first* selected point, so the ids have
    // to be searched rather than taking whichever one the set happens to start with.
    return *std::min_element(selection_.begin(), selection_.end());
}

void CloudDocument::set_selection(const std::unordered_set<std::uint64_t>& ids) {
    for (const auto id : ids) {
        if (id >= size())
            throw std::out_of_range("invalid point ID");
    }
    clear_selection();
    for (const auto id : ids)
        set_selected(id, true);
}

void CloudDocument::set_selected(std::uint64_t id, bool value) {
    if (id >= size())
        throw std::out_of_range("invalid point ID");
    const auto before = selected_count();
    const bool included = select_everything_ ? !selection_.count(id) : selection_.count(id);
    if (included != value) {
        if (select_everything_) {
            if (value) selection_.erase(id);
            else selection_.insert(id);
        } else {
            if (value) selection_.insert(id);
            else selection_.erase(id);
        }
    }
    if (selected_count() != before)
        ++revision_;
}

void CloudDocument::select_all() {
    if (!select_everything_ || !selection_.empty()) {
        select_everything_ = true;
        selection_.clear();
        ++revision_;
    }
}

void CloudDocument::clear_selection() {
    if (select_everything_ || !selection_.empty()) {
        const bool changed = selected_count() != 0;
        selection_.clear();
        select_everything_ = false;
        if (changed)
            ++revision_;
    }
}

std::uint64_t CloudDocument::select_projected(const std::vector<easy3d::vec2>& polygon,
                                              const easy3d::mat4& model_view_projection,
                                              int width, int height, bool deselect,
                                              std::size_t* unreadable_nodes) {
    if (polygon.size() < 3 || width <= 0 || height <= 0)
        return 0;

    easy3d::vec2 low = polygon.front(), high = polygon.front();
    for (const auto& point : polygon) {
        low.x = std::min(low.x, point.x);
        low.y = std::min(low.y, point.y);
        high.x = std::max(high.x, point.x);
        high.y = std::max(high.y, point.y);
    }
    const bool convex = is_convex(polygon);
    const auto& origin = store_->origin();
    std::uint64_t matched = 0;

    for (std::uint32_t node = 0; node < store_->node_count(); ++node) {
        const std::uint32_t count = store_->node_point_count(node);
        if (count == 0)
            continue;
        const std::uint64_t first = store_->first_point(node);

        // Decide on the node's projected bounding cube first: a node fully covered by a convex
        // polygon is selected without reading a page, and a node outside the polygon is skipped.
        const easy3d::dvec3 center = store_->node_center(node);
        const double radius = store_->node_radius(node);
        bool front = true, covered = convex, bounded = true;
        float min_x = std::numeric_limits<float>::max(), max_x = std::numeric_limits<float>::lowest();
        float min_y = std::numeric_limits<float>::max(), max_y = std::numeric_limits<float>::lowest();
        for (unsigned corner = 0; corner < 8; ++corner) {
            const easy3d::dvec3 position(center.x + ((corner & 1) ? radius : -radius),
                                         center.y + ((corner & 2) ? radius : -radius),
                                         center.z + ((corner & 4) ? radius : -radius));
            easy3d::vec2 screen;
            bool visible = false;
            if (!project_position(model_view_projection, position - origin, width, height, screen, visible)) {
                front = false;
                covered = false;
                bounded = false;
                continue;
            }
            if (!visible || !inside_polygon(screen, polygon))
                covered = false;
            min_x = std::min(min_x, screen.x);
            max_x = std::max(max_x, screen.x);
            min_y = std::min(min_y, screen.y);
            max_y = std::max(max_y, screen.y);
        }
        if (bounded && (max_x < low.x || min_x > high.x || max_y < low.y || min_y > high.y))
            continue;

        const auto include = [&](std::uint64_t id) {
            if (selected(id) != !deselect)
                set_selected(id, !deselect);
            ++matched;
        };
        if (front && covered) {
            for (std::uint64_t id = first; id < first + count; ++id)
                include(id);
            continue;
        }

        PointPage page;
        try {
            page = store_->read(node);
        } catch (const std::exception&) {
            // An unreadable or oversized node must not abort the whole selection.
            if (unreadable_nodes)
                ++*unreadable_nodes;
            continue;
        }
        const auto limit = std::min<std::size_t>(page.points.size(), count);
        for (std::size_t i = 0; i < limit; ++i) {
            easy3d::vec2 screen;
            bool visible = false;
            if (!project_position(model_view_projection, page.points[i].position - origin, width, height,
                                  screen, visible))
                continue;
            if (visible && inside_polygon(screen, polygon))
                include(first + i);
        }
    }
    return matched;
}

void CloudDocument::set_classification(const std::unordered_set<std::uint64_t>& ids, std::uint8_t value) {
    std::vector<std::uint64_t> sorted(ids.begin(), ids.end());
    std::sort(sorted.begin(), sorted.end());
    for (const auto id : sorted) {
        if (id >= size())
            throw std::out_of_range("invalid point ID");
    }
    edit_points(&sorted, value, 0, true, false);
}

void CloudDocument::set_intensity(const std::unordered_set<std::uint64_t>& ids, float value) {
    if (!std::isfinite(value))
        throw std::invalid_argument("intensity must be finite");
    std::vector<std::uint64_t> sorted(ids.begin(), ids.end());
    std::sort(sorted.begin(), sorted.end());
    for (const auto id : sorted) {
        if (id >= size())
            throw std::out_of_range("invalid point ID");
    }
    edit_points(&sorted, 0, value, false, true);
}

void CloudDocument::set_selected_classification(std::uint8_t value) {
    edit_selection(value, 0, true, false);
}

void CloudDocument::set_selected_intensity(float value) {
    if (!std::isfinite(value))
        throw std::invalid_argument("intensity must be finite");
    edit_selection(0, value, false, true);
}

void CloudDocument::edit_selection(std::uint8_t classification, float intensity,
                                   bool change_classification, bool change_intensity) {
    edit_points(nullptr, classification, intensity, change_classification, change_intensity);
}

void CloudDocument::edit_points(const std::vector<std::uint64_t>* ids, std::uint8_t classification, float intensity,
                                bool change_classification, bool change_intensity) {
    if (ids ? ids->empty() : selected_count() == 0)
        return;
    // selection_ is an unordered set: the node scan advances a cursor over sorted ids, as for
    // the explicit list, so the selection has to be sorted first. Walking the set itself made
    // the scan skip every node whose selected ids came earlier in hash order.
    std::vector<std::uint64_t> sorted_selection;
    if (!ids) {
        sorted_selection.assign(selection_.begin(), selection_.end());
        std::sort(sorted_selection.begin(), sorted_selection.end());
    }
    std::vector<Change> command;
    for (std::uint32_t node = 0; node < store_->node_count(); ++node) {
        const auto first = store_->first_point(node);
        const auto count = store_->node_point_count(node);
        if (count == 0)
            continue;
        std::vector<std::uint64_t>::const_iterator id_it;
        bool needed;
        if (ids) {
            id_it = std::lower_bound(ids->begin(), ids->end(), first);
            needed = id_it != ids->end() && *id_it < first + count;
        } else {
            const auto selected_it = std::lower_bound(sorted_selection.begin(), sorted_selection.end(), first);
            needed = select_everything_ ||
                     (selected_it != sorted_selection.end() && *selected_it < first + count);
        }
        if (!needed)
            continue;
        const auto page = store_->read(node);
        // a store may return fewer points than the node declares: never read past its page
        const auto available = std::min<std::uint32_t>(count, std::uint32_t(page.points.size()));
        for (std::uint32_t i = 0; i < available; ++i) {
            const auto id = first + i;
            bool take;
            if (ids) {
                while (id_it != ids->end() && *id_it < id)
                    ++id_it;
                take = id_it != ids->end() && *id_it == id;
            } else
                take = selected(id);
            if (!take)
                continue;
            const auto found = edits_.find(id);
            const EditValue before = found == edits_.end()
                ? EditValue{page.points[i].intensity, page.points[i].classification} : found->second;
            auto after = before;
            if (change_classification)
                after.classification = classification;
            if (change_intensity)
                after.number = intensity;
            if (!std::isfinite(after.number))
                throw std::invalid_argument("edited intensity must be finite");
            if (before.number == after.number && before.classification == after.classification)
                continue;
            command.push_back({id, before, after});
        }
    }
    if (command.empty())
        return;
    edits_.reserve(edits_.size() + command.size());
    for (const auto& change : command)
        edits_[change.id] = change.after;
    cached_points_ = 0;
    cache_index_.clear();
    cache_.clear();
    ++revision_;
    Operation operation;
    operation.changes = std::move(command);
    undo_.push_back(std::move(operation));
    redo_.clear();
}

void CloudDocument::apply(const Change& change, bool forward) {
    edits_[change.id] = forward ? change.after : change.before;
}

bool CloudDocument::undo() {
    if (undo_.empty())
        return false;
    auto command = std::move(undo_.back());
    undo_.pop_back();
    if (command.rebuilds())
        adopt(command, false);
    else {
        cached_points_ = 0;
        cache_index_.clear();
        cache_.clear();
        for (auto it = command.changes.rbegin(); it != command.changes.rend(); ++it)
            apply(*it, false);
    }
    ++revision_;
    redo_.push_back(std::move(command));
    return true;
}

bool CloudDocument::redo() {
    if (redo_.empty())
        return false;
    auto command = std::move(redo_.back());
    redo_.pop_back();
    if (command.rebuilds())
        adopt(command, true);
    else {
        cached_points_ = 0;
        cache_index_.clear();
        cache_.clear();
        for (const auto& change : command.changes)
            apply(change, true);
    }
    ++revision_;
    undo_.push_back(std::move(command));
    return true;
}

void CloudDocument::adopt(const Operation& operation, bool forward) {
    if (forward) {
        store_ = operation.store_after;
        bounds_ = operation.bounds_after;
        edits_.clear();
        selection_.clear();
        select_everything_ = false;
    } else {
        store_ = operation.store_before;
        bounds_ = operation.bounds_before;
        edits_ = operation.edits_before;
        selection_ = operation.selection_before;
        select_everything_ = operation.select_all_before;
    }
    cached_points_ = 0;
    cache_index_.clear();
    cache_.clear();
}

bool CloudDocument::collect(bool keep_selected, std::vector<Point>& points) const {
    points.clear();
    const auto total = size();
    const auto selected_total = selected_count();
    points.reserve(static_cast<std::size_t>(keep_selected ? selected_total : total - selected_total));
    for (std::uint32_t node = 0; node < store_->node_count(); ++node) {
        const auto count = store_->node_point_count(node);
        if (count == 0)
            continue;
        PointPage page;
        try {
            page = store_->read(node);
        } catch (const std::exception&) {
            points.clear();
            return false;
        }
        const auto first = store_->first_point(node);
        const auto limit = std::min<std::size_t>(page.points.size(), count);
        for (std::size_t i = 0; i < limit; ++i) {
            const auto id = first + i;
            if (selected(id) != keep_selected)
                continue;
            Point point = page.points[i];
            const auto edit = edits_.find(id);
            if (edit != edits_.end()) {
                point.intensity = edit->second.number;
                point.classification = edit->second.classification;
            }
            points.push_back(point);
        }
    }
    return true;
}

bool CloudDocument::remove_selected() {
    const auto removed = selected_count();
    if (removed == 0)
        return false;
    if (removed == size())
        throw std::runtime_error("cannot remove every point in the document");
    std::vector<Point> survivors;
    if (!collect(false, survivors) || survivors.empty())
        return false;
    auto rebuilt = build_document(std::move(survivors), name_, store_->has_colors(), store_->has_intensities());

    Operation operation;
    operation.store_before = store_;
    operation.store_after = rebuilt->store_handle();
    operation.bounds_before = bounds_;
    operation.bounds_after = rebuilt->bounds();
    operation.edits_before = std::move(edits_);
    operation.selection_before = std::move(selection_);
    operation.select_all_before = select_everything_;
    adopt(operation, true);
    undo_.push_back(std::move(operation));
    redo_.clear();
    ++revision_;
    return true;
}

bool CloudDocument::save_selected(const std::string& path) const {
    if (path.empty() || selected_count() == 0)
        return false;
    std::vector<Point> subset;
    if (!collect(true, subset) || subset.empty())
        return false;
    auto document = build_document(std::move(subset), name_, store_->has_colors(), store_->has_intensities());
    return save_native(*document, path);
}

std::shared_ptr<CloudDocument> CloudDocument::load(const std::string& path) {
    if (path.size() >= 4 && path.compare(path.size() - 4, 4, ".cex") == 0)
        return load_native(path);
    throw std::invalid_argument("unsupported CloudExpert document: " + path);
}

std::shared_ptr<CloudDocument> load_document(const std::string& path) {
    if (easy3d::file_system::is_directory(path))
        return load_potree(path + "/metadata.json");
    if (path.size() >= 4 && path.compare(path.size() - 4, 4, ".cex") == 0)
        return CloudDocument::load(path);
    if (path.size() >= 14 && path.compare(path.size() - 14, 14, "/metadata.json") == 0)
        return load_potree(path);
    return load_easy3d(path);
}

bool CloudDocument::save(const std::string& path) const {
    return save_native(*this, path);
}

} // namespace cloudexpert
