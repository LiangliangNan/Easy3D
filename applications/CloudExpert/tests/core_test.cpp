// SPDX-License-Identifier: GPL-3.0-or-later

#include <tests/test.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include <easy3d/renderer/camera.h>

#include "cloud_document.h"
#include "lod.h"
#include "point_store.h"
#include "potree.h"
#include "spatial_store.h"

#ifdef CLOUDEXPERT_TEST_HAVE_BROTLI_ENCODER
#include <brotli/encode.h>
#endif

namespace cloudexpert {
namespace {

namespace test = easy3d::test;
constexpr std::uint32_t no_node = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t hierarchy_record_size = 22;

template <typename Function>
void require_throws(Function function) {
    bool thrown = false;
    try {
        function();
    } catch (const std::exception&) {
        thrown = true;
    }
    test::require(thrown, "operation should reject invalid input");
}

void make_directory(const std::string& path) {
#ifdef _WIN32
    if (_mkdir(path.c_str()) != 0 && errno != EEXIST)
#else
    if (mkdir(path.c_str(), 0777) != 0 && errno != EEXIST)
#endif
        throw std::runtime_error("cannot create test directory: " + path);
}

std::vector<unsigned char> read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    test::require(bool(input), "test file must exist");
    const auto size = input.tellg();
    input.seekg(0);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty())
        input.read(reinterpret_cast<char*>(bytes.data()), size);
    test::require(bool(input), "test file must be readable");
    return bytes;
}

void write_file(const std::string& path, const std::vector<unsigned char>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    test::require(bool(output), "test file must be writable");
}

void append_u16(std::vector<unsigned char>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<unsigned char>(value));
    bytes.push_back(static_cast<unsigned char>(value >> 8));
}

void append_u32(std::vector<unsigned char>& bytes, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes.push_back(static_cast<unsigned char>(value >> (8 * i)));
}

void append_u64(std::vector<unsigned char>& bytes, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        bytes.push_back(static_cast<unsigned char>(value >> (8 * i)));
}

void append_float(std::vector<unsigned char>& bytes, float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    append_u32(bytes, bits);
}

struct TestNode {
    std::uint32_t count = 0;
    std::array<std::uint32_t, 8> children = {{no_node, no_node, no_node, no_node,
                                             no_node, no_node, no_node, no_node}};
    easy3d::dvec3 center;
    double radius = 0;
    double spacing = 0;
};

class TestStore : public PointStore {
public:
    explicit TestStore(easy3d::dvec3 origin = easy3d::dvec3(1000000000.0, 2000000000.0, 3000000000.0))
        : origin_(origin) {
        const std::array<std::uint32_t, 9> counts = {{4, 1, 1, 0, 1, 0, 0, 1, 0}};
        nodes_.resize(counts.size());
        for (std::size_t node = 0; node < counts.size(); ++node) {
            nodes_[node].count = counts[node];
            if (node == 0) {
                for (unsigned child = 0; child < 8; ++child)
                    nodes_[node].children[child] = static_cast<std::uint32_t>(child + 1);
            }
        }
        for (std::size_t i = 0; i < 8; ++i) {
            Point point;
            point.position = origin_ + easy3d::dvec3(i * .1, i * .2, i * .05);
            point.color = easy3d::vec3(i / 8.0f, .5f, 1.0f - i / 8.0f);
            point.intensity = i * .125f;
            point.classification = static_cast<std::uint8_t>(i);
            points_.push_back(point);
        }
        std::uint64_t first = 0;
        for (auto& node : nodes_) {
            node.center = origin_;
            for (std::uint32_t i = 0; i < node.count; ++i)
                node.center += points_[first + i].position;
            if (node.count != 0)
                node.center /= node.count;
            node.radius = .2;
            node.spacing = node.children[0] != no_node ? .1 : .01;
            first += node.count;
        }
        minimum_ = maximum_ = points_.front().position;
        for (const auto& point : points_) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                minimum_[axis] = std::min(minimum_[axis], point.position[axis]);
                maximum_[axis] = std::max(maximum_[axis], point.position[axis]);
            }
        }
    }

    std::uint32_t node_count() const override { return static_cast<std::uint32_t>(nodes_.size()); }
    std::uint64_t point_count() const override { return points_.size(); }
    const easy3d::dvec3& bounds_min() const override { return minimum_; }
    const easy3d::dvec3& bounds_max() const override { return maximum_; }
    const easy3d::dvec3& origin() const override { return origin_; }
    bool has_colors() const override { return true; }
    bool has_intensities() const override { return true; }
    easy3d::vec2 intensity_range() const override { return easy3d::vec2(0, .875f); }
    std::uint64_t first_point(std::uint32_t node) const override {
        std::uint64_t first = 0;
        for (std::uint32_t i = 0; i < node; ++i)
            first += nodes_[i].count;
        return first;
    }
    std::uint32_t node_point_count(std::uint32_t node) const override { return nodes_.at(node).count; }
    std::uint32_t child(std::uint32_t node, unsigned octant) const override { return nodes_.at(node).children[octant]; }
    easy3d::dvec3 node_center(std::uint32_t node) const override { return nodes_.at(node).center; }
    double node_radius(std::uint32_t node) const override { return nodes_.at(node).radius; }
    double point_spacing(std::uint32_t node) const override { return nodes_.at(node).spacing; }
    PointPage read(std::uint32_t node) const override {
        const auto first = first_point(node);
        return {std::vector<Point>(points_.begin() + static_cast<std::ptrdiff_t>(first),
                                   points_.begin() + static_cast<std::ptrdiff_t>(first + nodes_.at(node).count))};
    }

private:
    easy3d::dvec3 origin_;
    easy3d::dvec3 minimum_;
    easy3d::dvec3 maximum_;
    std::vector<TestNode> nodes_;
    std::vector<Point> points_;
};

void test_document() {
    auto document = std::make_shared<CloudDocument>(std::make_shared<TestStore>(), "test", 4);
    test::require(document->size() == 8, "stable dataset ID count");
    test::require(document->point(7).classification == 7, "trailing empty nodes must not hide point IDs");
    test::require(document->bounds().min_point() == easy3d::vec3(0, 0, 0), "local bounds minimum");
    test::require(document->cached_points() <= 4, "page cache must honor its point budget");
    document->page(0);
    document->page(1);
    test::require(document->cached_points() <= 4, "page cache must evict old pages");

    document->select_all();
    test::require(document->selected_count() == 8, "select all count");
    document->set_selected(3, false);
    document->set_selected(0, false);
    test::require(document->selected_count() == 6, "select-all exceptions");
    test::require(document->first_selected() == 1, "first selected ID");
    document->clear_selection();
    test::require(document->selected_count() == 0, "clear selection");

    document->set_selection({1, 5});
    document->set_classification({1, 5}, 77);
    test::require(document->selected_count() == 2 && document->selected(1) && document->selected(5),
                  "absolute edits must preserve selection");
    test::require(document->point(1).classification == 77 && document->point(5).classification == 77,
                  "classification edit values");
    test::require(document->undo(), "classification edit must undo");
    test::require(document->point(1).classification == 1 && document->point(5).classification == 5,
                  "classification undo values");
    test::require(document->redo(), "classification edit must redo");
    document->set_selection({1});
    document->increment_classification(2);
    test::require(document->point(1).classification == 79, "relative classification increment");
    document->undo();
    document->set_selection({1, 5});
    document->set_intensity({2, 6}, .75f);
    test::require(document->point(2).intensity == .75f && document->point(6).intensity == .75f,
                  "intensity edit values");
    document->undo();
    test::require(document->point(2).intensity == .25f, "intensity undo value");

    const auto revision = document->revision();
    require_throws([&] { document->set_selected(document->size(), true); });
    require_throws([&] { document->set_intensity({1, document->size()}, 1.0f); });
    test::require(document->revision() == revision && document->selected_count() == 2,
                  "invalid edits must not mutate the document");

    document->set_intensity({7}, std::numeric_limits<float>::max());
    document->select_all();
    const auto before_failure = document->point(0).intensity;
    const auto failed_revision = document->revision();
    require_throws([&] { document->increment_intensity(std::numeric_limits<float>::max()); });
    test::require(document->point(0).intensity == before_failure && document->revision() == failed_revision,
                  "failed transactions must not apply partial edits");
}

void test_native_format() {
void test_projected_selection() {
    auto document = std::make_shared<CloudDocument>(std::make_shared<TestStore>(easy3d::dvec3(0, 0, 0)),
                                                    "projected", 4);
    const easy3d::mat4 identity = easy3d::mat4::identity();
    const std::vector<easy3d::vec2> screen = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
    const std::vector<easy3d::vec2> region = {{52, 5}, {72, 5}, {72, 45}, {52, 45}};

    // 8 points; only the first 6 survive the frustum test, and none of them is in a working set.
    test::require(document->select_projected(screen, identity, 100, 100, false) == 6,
                  "projected selection must cover the whole document, not a working set");
    test::require(document->selected_count() == 6, "projected selection count");
    document->clear_selection();

    test::require(document->select_projected(region, identity, 100, 100, false) == 4,
                  "projected region hit count");
    test::require(document->selected(1) && document->selected(2) && document->selected(3) &&
                      document->selected(4) && !document->selected(0) && !document->selected(5),
                  "projected region IDs");
    test::require(document->select_projected(region, identity, 100, 100, true) == 4,
                  "projected region deselection");
    test::require(document->selected_count() == 0, "projected deselection clears the region");

    easy3d::mat4 translated = identity;
    translated(0, 3) = .1f;
    test::require(document->select_projected(region, translated, 100, 100, false) == 3,
                  "projected selection must follow the projection matrix");
    test::require(document->selected(1) && document->selected(2) && document->selected(3) &&
                      !document->selected(4), "translated region IDs");
    document->clear_selection();

    test::require(document->select_projected({{0, 0}, {10, 0}}, identity, 100, 100, false) == 0 &&
                      document->selected_count() == 0,
                  "degenerate polygons must not change the selection");
}

class ThrowingStore : public TestStore {
public:
    using TestStore::TestStore;
    PointPage read(std::uint32_t node) const override {
        if (node == 1)
            throw std::runtime_error("simulated page read failure");
        return TestStore::read(node);
    }
};

void test_selection_robustness() {
    const easy3d::mat4 identity = easy3d::mat4::identity();
    const std::vector<easy3d::vec2> screen = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};

    // A failing page read must skip that node and leave the rest selectable.
    auto document = std::make_shared<CloudDocument>(
        std::make_shared<ThrowingStore>(easy3d::dvec3(0, 0, 0)), "throwing", 4);
    std::size_t unreadable = 0;
    const auto matched = document->select_projected(screen, identity, 100, 100, false, &unreadable);
    test::require(unreadable == 1, "unreadable nodes must be counted, not fatal");
    test::require(matched == 5 && document->selected(0) && document->selected(1) &&
                      document->selected(2) && document->selected(3) && document->selected(5) &&
                      !document->selected(4),
                  "unreadable nodes must be skipped without losing the rest");

    // A node larger than the page budget must still be selectable.
    auto cramped = std::make_shared<CloudDocument>(std::make_shared<TestStore>(easy3d::dvec3(0, 0, 0)),
                                                   "cramped", 1);
    require_throws([&] { cramped->page(0); });
    std::size_t skipped = 0;
    test::require(cramped->select_projected(screen, identity, 100, 100, false, &skipped) == 6 &&
                      skipped == 0,
                  "selection must not depend on the page cache budget");
}

void test_removal_and_export() {
    auto document = std::make_shared<CloudDocument>(std::make_shared<TestStore>(), "removal", 4);
    document->set_selection({1, 5});
    document->set_classification({1}, 200);
    document->set_classification({2}, 150);

    test::require(document->remove_selected(), "remove selected points");
    test::require(document->size() == 6, "removal must drop exactly the selected points");
    test::require(document->selected_count() == 0, "removal must clear the selection");
    std::vector<std::uint8_t> remaining;
    for (std::uint64_t id = 0; id < document->size(); ++id)
        remaining.push_back(document->point(id).classification);
    test::require(std::find(remaining.begin(), remaining.end(), 1) == remaining.end() &&
                      std::find(remaining.begin(), remaining.end(), 5) == remaining.end() &&
                      std::find(remaining.begin(), remaining.end(), 200) == remaining.end(),
                  "removed points must be gone from the rebuilt store");
    test::require(std::find(remaining.begin(), remaining.end(), 150) != remaining.end(),
                  "edits on surviving points must survive the rebuild");

    test::require(document->undo(), "removal must be undoable");
    test::require(document->size() == 8 && document->selected_count() == 2 && document->selected(1) &&
                      document->selected(5),
                  "undo must restore the removed points and the selection");
    test::require(document->redo() && document->size() == 6, "removal must redo");
    test::require(document->undo(), "redo state must stay undoable");

    document->set_selection({1, 5});
    const std::string path = "cloudexpert-core-selection.cex";
    std::remove(path.c_str());
    test::require(document->save_selected(path), "selection export");
    auto exported = CloudDocument::load(path);
    test::require(exported->size() == 2, "the export must contain only the selection");
    std::vector<std::uint8_t> exported_classes;
    for (std::uint64_t id = 0; id < exported->size(); ++id)
        exported_classes.push_back(exported->point(id).classification);
    std::sort(exported_classes.begin(), exported_classes.end());
    test::require(exported_classes == std::vector<std::uint8_t>({5, 200}), "exported point IDs and edits");
    test::require(document->size() == 8, "exporting must not modify the source document");
    std::remove(path.c_str());
}

void test_native_format() {
    auto document = std::make_shared<CloudDocument>(std::make_shared<TestStore>(), "native");
    document->set_classification({0, 3, 7}, 42);
    document->set_intensity({1, 6}, 9.5f);
    const std::string path = "cloudexpert-core-native.cex";
    std::remove(path.c_str());
    test::require(document->save(path), "native save");
    auto loaded = CloudDocument::load(path);
    test::require(loaded->size() == document->size(), "native point count");
    test::require(loaded->store().has_colors() && loaded->store().has_intensities(),
                  "native attribute presence round trip");
    test::require(loaded->store().intensity_range() == easy3d::vec2(0, .875f),
                  "native intensity range round trip");
    for (std::uint64_t id = 0; id < document->size(); ++id) {
        const auto expected = document->point(id);
        const auto actual = loaded->point(id);
        test::require(actual.position == expected.position && actual.color == expected.color &&
                      actual.intensity == expected.intensity && actual.classification == expected.classification,
                      "native point round trip");
    }
    test::require(loaded->save(path), "native self-overwrite");
    auto reloaded = CloudDocument::load(path);
    test::require(reloaded->point(7).classification == 42, "native self-overwrite contents");

    auto legacy = read_file(path);
    legacy.erase(legacy.begin() + 100, legacy.begin() + 108);
    legacy[6] = '1';
    legacy[20] = 1;
    legacy[21] = legacy[22] = legacy[23] = 0;
    write_file(path, legacy);
    auto old = CloudDocument::load(path);
    test::require(old->store().has_colors() && !old->store().has_intensities(),
                  "legacy native documents preserve color display defaults");
    test::require(old->save(path), "legacy native upgrade save");
    auto upgraded = CloudDocument::load(path);
    test::require(upgraded->store().has_colors() && !upgraded->store().has_intensities(),
                  "upgraded native attribute metadata");

    auto bytes = read_file(path);
    std::fill(bytes.begin() + 176, bytes.begin() + 184, 0xff);
    write_file(path, bytes);
    require_throws([&] { CloudDocument::load(path); });
    bytes = read_file(path);
    bytes.pop_back();
    write_file(path, bytes);
    require_throws([&] { CloudDocument::load(path); });
    std::remove(path.c_str());
}

void configure_lod_camera(easy3d::Camera& camera) {
    camera.set_scene_bounding_box(easy3d::vec3(-1), easy3d::vec3(1));
    camera.set_position(easy3d::vec3(0, 0, -1000));
    camera.set_view_direction(easy3d::vec3(0, 0, 1));
    camera.set_up_vector(easy3d::vec3(0, 1, 0), true);
}

void test_lod() {
    auto document = std::make_shared<CloudDocument>(std::make_shared<TestStore>(
        easy3d::dvec3(0, 0, 0)), "lod");
    easy3d::Camera camera;
    configure_lod_camera(camera);
    const auto first = select_lod(*document, camera.model_view_matrix(),
                                  camera.model_view_projection_matrix(), 1000.0f, 3);
    const auto second = select_lod(*document, camera.model_view_matrix(),
                                   camera.model_view_projection_matrix(), 1000.0f, 3);
    test::require(first.points > 0 && first.points <= 3, "LOD must fill a bounded budget");
    test::require(first.nodes.size() == second.nodes.size(), "LOD determinism");
    for (std::size_t i = 0; i < first.nodes.size(); ++i) {
        test::require(first.nodes[i].index == second.nodes[i].index &&
                      first.nodes[i].count == second.nodes[i].count, "LOD deterministic node order");
    }
    const auto refined = select_lod(*document, camera.model_view_matrix(),
                                    camera.model_view_projection_matrix(), 1000.0f, 100);
    test::require(refined.points == 4,
                  "LOD must refine to the visible leaf representations when they fit");
    const auto stable = select_lod(*document, camera.model_view_matrix(),
                                   camera.model_view_projection_matrix(), 1000.0f, 100,
                                   refined.screen_error * 1.5f);
    test::require(stable.screen_error == refined.screen_error * 1.5f &&
                  stable.nodes.size() == refined.nodes.size(),
                  "LOD hysteresis must reuse a stable screen-error threshold");
    for (std::size_t i = 0; i < stable.nodes.size(); ++i)
        test::require(stable.nodes[i].index == refined.nodes[i].index &&
                      stable.nodes[i].count == refined.nodes[i].count,
                      "LOD hysteresis must preserve selected representations");
    test::require(select_lod(*document, camera.model_view_matrix(),
                             camera.model_view_projection_matrix(), 1000.0f, 0).nodes.empty(),
                  "zero LOD budget");
    require_throws([&] { select_lod(*document, easy3d::mat4(0.0f), easy3d::mat4(0.0f), 1000.0f, 100); });
}

void test_spatial_store() {
    std::vector<Point> points;
    points.reserve(10000);
    for (unsigned i = 0; i < 10000; ++i) {
        Point point;
        point.position = easy3d::dvec3(i % 100, (i / 100) % 100, i / 10000);
        point.color = easy3d::vec3(.5f);
        point.intensity = static_cast<float>(i);
        points.push_back(point);
    }
    auto document = build_document(std::move(points), "spatial");
    test::require(document->size() == 10000, "spatial point count");
    test::require(document->store().node_point_count(0) > 0 &&
                  document->store().node_point_count(0) <= 8192,
                  "spatial root must own a bounded representative page");
    std::uint64_t total = 0;
    for (std::uint32_t node = 0; node < document->store().node_count(); ++node) {
        const auto count = document->store().node_point_count(node);
        test::require(count <= 8192, "spatial nodes must remain page bounded");
        test::require(document->store().first_point(node) == total, "spatial ID ranges must be contiguous");
        total += count;
    }
    test::require(total == document->size(), "spatial nodes must own disjoint IDs");
    for (const auto id : {std::uint64_t(0), std::uint64_t(8191), std::uint64_t(8192), std::uint64_t(9999)})
        test::require(std::isfinite(document->point(id).intensity), "spatial point ID lookup");

    std::vector<std::uint32_t> parents(document->store().node_count(), no_node);
    for (std::uint32_t node = 0; node < document->store().node_count(); ++node) {
        for (unsigned octant = 0; octant < 8; ++octant) {
            const auto child = document->store().child(node, octant);
            if (child != no_node)
                parents[child] = node;
        }
    }
    easy3d::Camera camera;
    configure_lod_camera(camera);
    const auto selection = select_lod(*document, camera.model_view_matrix(),
                                      camera.model_view_projection_matrix(), 1000.0f, 10000);
    test::require(selection.points > 0 && selection.points <= 10000,
                  "spatial LOD must respect its point budget");
    std::vector<std::uint32_t> branches;
    for (unsigned octant = 0; octant < 8; ++octant) {
        const auto child = document->store().child(0, octant);
        if (child != no_node)
            branches.push_back(child);
    }
    std::vector<std::uint64_t> branch_points(branches.size(), 0);
    for (std::size_t i = 0; i < branches.size(); ++i) {
        for (const auto& selected : selection.nodes) {
            for (auto node = selected.index; node != no_node; node = parents[node]) {
                if (node == branches[i]) {
                    branch_points[i] += selected.count;
                    break;
                }
            }
        }
    }
    test::require(branch_points[0] >= 400 && branch_points[1] >= 400,
                  "global screen error must refine across spatial branches when they fit");

    const auto coverage = select_lod(*document, camera.model_view_matrix(),
                                     camera.model_view_projection_matrix(), 1000.0f, 5000);
    for (const auto branch : branches) {
        bool represented = false;
        for (const auto& selected : coverage.nodes) {
            if (selected.index == 0) {
                represented = true;
                break;
            }
            for (auto node = selected.index; node != no_node; node = parents[node]) {
                if (node == branch) {
                    represented = true;
                    break;
                }
            }
            if (represented)
                break;
        }
        test::require(represented, "budget-limited LOD must preserve coarse branch coverage");
    }

    camera.set_position(easy3d::vec3(0, 0, -.5));
    const auto near_selection = select_lod(*document, camera.model_view_matrix(),
                                           camera.model_view_projection_matrix(), 1000.0f, 10000);
    test::require(near_selection.points > 0 && near_selection.points <= 10000,
                  "near-camera LOD must retain visible refinements when the budget permits");
    const auto near_limited = select_lod(*document, camera.model_view_matrix(),
                                         camera.model_view_projection_matrix(), 1000.0f, 5000);
    test::require(near_limited.points > 0 && near_limited.points <= 5000 &&
                  std::isfinite(near_limited.screen_error) && near_limited.screen_error >= 0,
                  "near-camera LOD must keep a finite bounded working set within a limited budget");
    for (const auto& selected : near_selection.nodes) {
        bool has_children = false;
        for (unsigned octant = 0; octant < 8; ++octant)
            has_children |= document->store().child(selected.index, octant) != no_node;
        test::require(!has_children, "near-camera intersecting nodes must refine to leaves");
    }

    const std::string path = "cloudexpert-core-spatial.cex";
    std::remove(path.c_str());
    test::require(document->save(path), "spatial native save");
    auto loaded = CloudDocument::load(path);
    test::require(loaded->store().has_colors() && loaded->store().has_intensities() &&
                  loaded->store().intensity_range() == easy3d::vec2(0, 9999),
                  "spatial attribute metadata round trip");
    for (const auto id : {std::uint64_t(0), std::uint64_t(8191), std::uint64_t(8192), std::uint64_t(9999)})
        test::require(loaded->point(id).position == document->point(id).position,
                      "spatial native point round trip");
    std::remove(path.c_str());

    std::vector<Point> plain_points(2);
    plain_points[0].position = easy3d::dvec3(0, 0, 0);
    plain_points[1].position = easy3d::dvec3(1, 1, 1);
    auto uncolored = build_document(std::move(plain_points), "uncolored", false, false);
    test::require(!uncolored->store().has_colors() && !uncolored->store().has_intensities(),
                  "spatial attribute absence metadata");
    test::require(uncolored->save(path), "uncolored native save");
    auto uncolored_loaded = CloudDocument::load(path);
    test::require(!uncolored_loaded->store().has_colors() && !uncolored_loaded->store().has_intensities(),
                  "native attribute absence round trip");
    std::remove(path.c_str());
}

struct PotreeFixture {
    std::string metadata;
    std::vector<Point> points;
};

void append_record(std::vector<unsigned char>& bytes, std::uint8_t type, std::uint8_t mask,
                   std::uint32_t count, std::uint64_t offset, std::uint64_t size) {
    bytes.push_back(type);
    bytes.push_back(mask);
    append_u32(bytes, count);
    append_u64(bytes, offset);
    append_u64(bytes, size);
}

std::uint64_t morton_word(const std::array<std::int32_t, 3>& position, unsigned word) {
    std::uint64_t result = 0;
    for (unsigned bit = 0; bit < 16; ++bit) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            const auto coordinate = static_cast<std::uint32_t>(position[axis]);
            if (((coordinate >> (16 * word + bit)) & 1u) != 0)
                result |= std::uint64_t(1) << (3 * bit + axis);
        }
    }
    return result;
}

std::uint64_t morton_color(const std::array<std::uint8_t, 3>& color) {
    std::uint64_t result = 0;
    for (unsigned bit = 0; bit < 8; ++bit)
        for (unsigned channel = 0; channel < 3; ++channel)
            result |= std::uint64_t((color[channel] >> bit) & 1u) << (3 * bit + channel);
    return result;
}

PotreeFixture write_potree_fixture(const std::string& directory, bool compressed, bool proxy) {
    make_directory(directory);
    const std::array<double, 3> scale = {{.25, .5, 2.0}};
    const std::array<double, 3> offset = {{1000000000.0, 2000000000.0, 3000000000.0}};
    PotreeFixture fixture;
    fixture.metadata = directory + "/metadata.json";
    easy3d::dvec3 minimum, maximum;
    std::vector<std::vector<unsigned char>> payloads;
    for (unsigned i = 0; i < 9; ++i) {
        const std::array<std::int32_t, 3> quantized = {{
            -2000000000 + static_cast<std::int32_t>(i) * 1234567,
             2000000000 - static_cast<std::int32_t>(i) * 7654321,
            -100000000 + static_cast<std::int32_t>(i) * 9999991}};
        const std::array<std::uint8_t, 3> color = {{
            static_cast<std::uint8_t>(i * 17), static_cast<std::uint8_t>(255 - i * 19),
            static_cast<std::uint8_t>(i * 29)}};
        Point point;
        for (unsigned axis = 0; axis < 3; ++axis) {
            point.position[axis] = quantized[axis] * scale[axis] + offset[axis];
            point.color[axis] = color[axis] / 255.0f;
            if (i == 0) minimum[axis] = maximum[axis] = point.position[axis];
            else {
                minimum[axis] = std::min(minimum[axis], point.position[axis]);
                maximum[axis] = std::max(maximum[axis], point.position[axis]);
            }
        }
        point.intensity = i * .125f - .5f;
        point.classification = static_cast<std::uint8_t>(i);
        fixture.points.push_back(point);

        std::vector<unsigned char> payload;
        if (compressed) {
            append_u64(payload, morton_word(quantized, 0));
            append_u64(payload, morton_word(quantized, 1));
            append_u64(payload, morton_color(color));
        } else {
            for (const auto value : quantized)
                append_u32(payload, static_cast<std::uint32_t>(value));
            for (const auto value : color)
                payload.push_back(value);
        }
        append_float(payload, point.intensity);
        payload.push_back(point.classification);
#ifdef CLOUDEXPERT_TEST_HAVE_BROTLI_ENCODER
        if (compressed) {
            std::vector<unsigned char> encoded(BrotliEncoderMaxCompressedSize(payload.size()));
            std::size_t encoded_size = encoded.size();
            test::require(BrotliEncoderCompress(5, BROTLI_DEFAULT_WINDOW, BROTLI_MODE_GENERIC,
                                                payload.size(), payload.data(), &encoded_size, encoded.data()) == 1,
                          "Brotli fixture compression");
            encoded.resize(encoded_size);
            payload.swap(encoded);
        }
#endif
        payloads.push_back(std::move(payload));
    }

    std::vector<unsigned char> records;
    std::uint64_t payload_offset = 0;
    for (unsigned i = 0; i < payloads.size(); ++i) {
        append_record(records, i == 0 ? 0 : 1, i == 0 ? 255 : 0, 1, payload_offset, payloads[i].size());
        payload_offset += payloads[i].size();
    }
    std::vector<unsigned char> hierarchy;
    if (proxy)
        append_record(hierarchy, 2, 0, 0, hierarchy_record_size, records.size());
    hierarchy.insert(hierarchy.end(), records.begin(), records.end());
    write_file(directory + "/hierarchy.bin", hierarchy);
    std::vector<unsigned char> octree;
    for (const auto& payload : payloads)
        octree.insert(octree.end(), payload.begin(), payload.end());
    write_file(directory + "/octree.bin", octree);

    std::ostringstream metadata;
    metadata << std::setprecision(17)
             << "{\"version\":\"2.0\",\"encoding\":\"" << (compressed ? "BROTLI" : "DEFAULT")
             << "\",\"scale\":[0.25,0.5,2.0],\"offset\":[1000000000,2000000000,3000000000]"
             << ",\"boundingBox\":{\"min\":[" << minimum.x << ',' << minimum.y << ',' << minimum.z
             << "],\"max\":[" << maximum.x << ',' << maximum.y << ',' << maximum.z << "]}"
             << ",\"spacing\":1,\"points\":9,\"intensityRange\":[-0.5,0.5]"
             << ",\"hierarchy\":{\"firstChunkSize\":"
             << (proxy ? hierarchy_record_size : records.size()) << ",\"depth\":1}"
             << ",\"attributes\":[{\"name\":\"position\",\"type\":\"int32\",\"numElements\":3,\"size\":12}"
             << ",{\"name\":\"rgb\",\"type\":\"uint8\",\"numElements\":3,\"size\":3}"
             << ",{\"name\":\"intensity\",\"type\":\"float\",\"numElements\":1,\"size\":4}"
             << ",{\"name\":\"classification\",\"type\":\"uint8\",\"numElements\":1,\"size\":1}]}";
    const auto text = metadata.str();
    write_file(fixture.metadata, std::vector<unsigned char>(text.begin(), text.end()));
    return fixture;
}

void test_potree() {
    const auto raw_fixture = write_potree_fixture("cloudexpert-core-potree-raw", false, false);
    auto raw = load_potree(raw_fixture.metadata);
    test::require(raw->size() == 9 && raw->store().node_count() == 9, "Potree hierarchy size");
    test::require(raw->store().has_colors() && raw->store().has_intensities() &&
                  raw->store().intensity_range() == easy3d::vec2(-.5f, .5f),
                  "Potree attribute metadata");
    for (unsigned octant = 0; octant < 8; ++octant)
        test::require(raw->store().child(0, octant) == octant + 1, "all eight Potree children must be exposed");
    for (unsigned id = 0; id < 9; ++id) {
        const auto actual = raw->point(id);
        const auto& expected = raw_fixture.points[id];
        test::require(actual.position == expected.position && actual.color == expected.color &&
                      actual.intensity == expected.intensity && actual.classification == expected.classification,
                      "raw Potree point decoding");
    }

    const auto directory = raw_fixture.metadata.substr(0, raw_fixture.metadata.find_last_of("/\\") + 1);
    auto empty_inner_hierarchy = read_file(directory + "hierarchy.bin");
    std::fill(empty_inner_hierarchy.begin() + 14, empty_inner_hierarchy.begin() + 22, 0);
    write_file(directory + "hierarchy.bin", empty_inner_hierarchy);
    auto empty_inner = load_potree(raw_fixture.metadata);
    test::require(empty_inner->size() == 8 && empty_inner->store().node_point_count(0) == 0,
                  "zero-byte Potree inner nodes must be traversed as empty");
    for (unsigned id = 0; id < 8; ++id)
        test::require(empty_inner->point(id).position == raw_fixture.points[id + 1].position,
                      "zero-byte Potree inner node child IDs");
    const easy3d::mat4 lod_projection(1e-10f, 0, 0, 0,
                                      0, 1e-10f, 0, 0,
                                      0, 0, 1e-10f, 0,
                                      0, 0, 0, 1);
    test::require(select_lod(*empty_inner, lod_projection, lod_projection, 1000.0f, 100).points == 8,
                  "LOD must traverse zero-byte Potree inner nodes");

#ifdef CLOUDEXPERT_TEST_HAVE_BROTLI_ENCODER
    const auto compressed_fixture = write_potree_fixture("cloudexpert-core-potree-brotli", true, false);
    auto compressed = load_potree(compressed_fixture.metadata);
    for (unsigned id = 0; id < 9; ++id) {
        const auto actual = compressed->point(id);
        const auto& expected = raw_fixture.points[id];
        test::require(actual.position == expected.position && actual.color == expected.color &&
                      actual.intensity == expected.intensity && actual.classification == expected.classification,
                      "canonical Brotli SoA and Morton decoding");
    }
    test::require(raw->save("cloudexpert-core-potree-raw.cex"), "raw Potree native save");
    test::require(compressed->save("cloudexpert-core-potree-brotli.cex"), "Brotli Potree native save");
    test::require(read_file("cloudexpert-core-potree-raw.cex") ==
                  read_file("cloudexpert-core-potree-brotli.cex"), "raw/Brotli native parity");
#endif

    const auto proxy_fixture = write_potree_fixture("cloudexpert-core-potree-proxy", false, true);
    auto proxy = load_potree(proxy_fixture.metadata);
    for (unsigned id = 0; id < 9; ++id)
        test::require(proxy->point(id).position == raw_fixture.points[id].position, "proxy hierarchy replacement");

    auto octree = read_file(directory + "octree.bin");
    octree.pop_back();
    write_file(directory + "octree.bin", octree);
    auto truncated = load_potree(raw_fixture.metadata);
    require_throws([&] { truncated->page(8); });

    auto metadata = read_file(raw_fixture.metadata);
    const std::string version = "\"2.0\"";
    const auto found = std::search(metadata.begin(), metadata.end(), version.begin(), version.end());
    test::require(found != metadata.end(), "Potree fixture version");
    const auto version_offset = static_cast<std::size_t>(found - metadata.begin());
    const std::string old_version = "\"1.0\"";
    metadata.erase(metadata.begin() + static_cast<std::ptrdiff_t>(version_offset),
                   metadata.begin() + static_cast<std::ptrdiff_t>(version_offset + version.size()));
    metadata.insert(metadata.begin() + static_cast<std::ptrdiff_t>(version_offset), old_version.begin(), old_version.end());
    write_file(raw_fixture.metadata, metadata);
    require_throws([&] { load_potree(raw_fixture.metadata); });
}

} // namespace
} // namespace cloudexpert

int main() {
    return easy3d::test::run("CloudExpert core regression", [] {
        cloudexpert::test_document();
        cloudexpert::test_projected_selection();
        cloudexpert::test_selection_robustness();
        cloudexpert::test_removal_and_export();
        cloudexpert::test_native_format();
        cloudexpert::test_lod();
        cloudexpert::test_spatial_store();
        cloudexpert::test_potree();
    });
}
