#ifndef CLOUDEXPERT_CLOUD_DOCUMENT_H
#define CLOUDEXPERT_CLOUD_DOCUMENT_H

#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "point_store.h"

namespace cloudexpert {

struct EditValue {
    EditValue(float number = 0, std::uint8_t classification = 0)
        : number(number), classification(classification) {}
    float number = 0;
    std::uint8_t classification = 0;
};

class CloudDocument {
public:
    explicit CloudDocument(std::shared_ptr<PointStore> store, std::string name = "",
                           std::size_t page_budget = 4 * 1024 * 1024);

    PointStore& store() { return *store_; }
    const PointStore& store() const { return *store_; }
    // Shared handle, used to swap stores when points are removed or restored.
    std::shared_ptr<PointStore> store_handle() const { return store_; }
    const std::string& name() const { return name_; }
    std::uint64_t size() const { return store_->point_count(); }
    bool empty() const { return size() == 0; }
    const easy3d::Box3& bounds() const { return bounds_; }
    const easy3d::dvec3& origin() const { return store_->origin(); }
    std::uint64_t cached_points() const { return cached_points_; }
    std::uint64_t revision() const { return revision_; }

    PointPage page(std::uint32_t node);
    PointPage resolved_page(std::uint32_t node) const;
    Point point(std::uint64_t id) const;
    bool selected(std::uint64_t id) const;
    std::uint64_t selected_count() const;
    std::uint64_t first_selected() const;
    void set_selection(const std::unordered_set<std::uint64_t>& ids);
    void set_selected(std::uint64_t id, bool selected);
    void select_all();
    void clear_selection();
    // (De)selects every point whose center projects inside the polygon (top-left framebuffer
    // pixels). The test covers the whole document, not only the rendered LOD working set.
    std::uint64_t select_projected(const std::vector<easy3d::vec2>& polygon,
                                   const easy3d::mat4& model_view_projection, int width, int height,
                                   bool deselect, std::size_t* unreadable_nodes = nullptr);

    void set_classification(const std::unordered_set<std::uint64_t>& ids, std::uint8_t value);
    void set_intensity(const std::unordered_set<std::uint64_t>& ids, float value);
    void increment_classification(unsigned amount = 1);
    void increment_intensity(float amount);
    void set_selected_classification(std::uint8_t value);
    void set_selected_intensity(float value);
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    bool undo();
    bool redo();

    // Removes every selected point and rebuilds the spatial index; undoable.
    bool remove_selected();
    // Writes the selected points, with their current attributes, to a native .cex document.
    bool save_selected(const std::string& path) const;

    bool save(const std::string& path) const;
    static std::shared_ptr<CloudDocument> load(const std::string& path);

private:
    struct CacheEntry {
        std::uint32_t node;
        PointPage page;
    };
    struct Change {
        std::uint64_t id;
        EditValue before;
        EditValue after;
    };
    struct Operation {
        std::vector<Change> changes;
        // Set when the operation rebuilt the store to remove points.
        std::shared_ptr<PointStore> store_before, store_after;
        easy3d::Box3 bounds_before, bounds_after;
        std::unordered_map<std::uint64_t, EditValue> edits_before;
        std::unordered_set<std::uint64_t> selection_before;
        bool select_all_before = false;
        bool rebuilds() const { return store_after != nullptr; }
    };

    std::uint32_t node_for_point(std::uint64_t id) const;
    void adopt(const Operation& operation, bool forward);
    bool collect(bool keep_selected, std::vector<Point>& points) const;
    void touch(const std::list<CacheEntry>::iterator& entry) const;
    void apply(const Change& change, bool forward);
    void edit_points(const std::vector<std::uint64_t>* ids, std::uint8_t classification, float intensity,
                     bool change_classification, bool change_intensity, bool relative);
    void edit_selection(std::uint8_t classification, float intensity, bool change_classification, bool change_intensity, bool relative);

    std::shared_ptr<PointStore> store_;
    std::string name_;
    std::size_t page_budget_;
    mutable std::list<CacheEntry> cache_;
    mutable std::unordered_map<std::uint32_t, std::list<CacheEntry>::iterator> cache_index_;
    mutable std::uint64_t cached_points_ = 0;
    easy3d::Box3 bounds_;
    std::uint64_t revision_ = 0;
    bool select_everything_ = false;
    std::unordered_set<std::uint64_t> selection_;
    std::unordered_map<std::uint64_t, EditValue> edits_;
    std::vector<Operation> undo_;
    std::vector<Operation> redo_;
};

std::shared_ptr<CloudDocument> load_document(const std::string& path);

} // namespace cloudexpert

#endif
