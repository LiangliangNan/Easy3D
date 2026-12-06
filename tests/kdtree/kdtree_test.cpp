// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/kdtree/kdtree_search_ann.h>
#include <easy3d/kdtree/kdtree_search_eth.h>
#include <easy3d/kdtree/kdtree_search_flann.h>
#include <easy3d/kdtree/kdtree_search_nanoflann.h>
#include <algorithm>
#include <cmath>
#include <vector>

using namespace easy3d;

namespace {

    // Four points at (0,0,0), (1,0,0), (3,0,0) and (0,4,0), in that order.
    void square(PointCloud &cloud) {
        cloud.add_vertex(vec3(0, 0, 0));
        cloud.add_vertex(vec3(1, 0, 0));
        cloud.add_vertex(vec3(3, 0, 0));
        cloud.add_vertex(vec3(0, 4, 0));
    }

    template<class Tree>
    void known_neighbors() {
        PointCloud cloud;
        square(cloud);
        Tree tree(&cloud);

        float squared = -1;
        test::require(tree.find_closest_point(vec3(.1f, 0, 0), squared) == 0, "nearest point differs");
        test::require(std::abs(squared - .01f) < 1e-5f, "nearest squared distance differs");

        std::vector<int> ids;
        tree.find_closest_k_points(vec3(.1f, 0, 0), 2, ids);
        std::sort(ids.begin(), ids.end());
        test::require(ids == std::vector<int>({0, 1}), "k-nearest set differs");

        std::vector<float> squared_distances;
        tree.find_points_in_range(vec3(0), 1.1f, ids, squared_distances);
        test::require(squared_distances.size() == ids.size(), "radius distances differ in size");
        std::sort(ids.begin(), ids.end());
        test::require(ids == std::vector<int>({0, 1}), "radius query set differs");

        // The vector constructor indexes the points in the order they are given.
        const std::vector<vec3> points = {vec3(0, 0, 0), vec3(1, 0, 0), vec3(3, 0, 0), vec3(0, 4, 0)};
        Tree from_points(points);
        test::require(from_points.find_closest_point(vec3(.1f, 0, 0), squared) == 0,
                      "the vector constructor changed index 0");
        test::require(from_points.find_closest_point(vec3(2.9f, 0, 0), squared) == 2,
                      "the vector constructor changed index 2");
    }

    // A point cloud keeps the slots of deleted vertices in its point array, so the number of live
    // vertices is not the size of that array. Indexing by that count used to drop live vertices at
    // the end and to return deleted slots.
    template<class Tree>
    void deleted_vertices() {
        PointCloud cloud;
        // windef.h defines `near` and `far` as empty macros, so those two names cannot be used
        // as identifiers in a test that MSVC compiles.
        const auto dead = cloud.add_vertex(vec3(0, 0, 0));
        const auto nearest_live = cloud.add_vertex(vec3(10, 0, 0));
        const auto farthest_live = cloud.add_vertex(vec3(30, 0, 0));
        const auto last = cloud.add_vertex(vec3(50, 0, 0));
        cloud.delete_vertex(dead);
        test::require(cloud.n_vertices() == 3 && cloud.has_garbage(), "the fixture must hold one deleted vertex");

        Tree tree(&cloud);

        float squared = -1;
        test::require(tree.find_closest_point(vec3(0), squared) == int(nearest_live.idx()),
                      "a deleted vertex was returned as the nearest neighbor");
        test::require(std::abs(squared - 100.0f) < 1e-3f, "distance to the nearest live vertex differs");
        test::require(tree.find_closest_point(vec3(50, 0, 0)) == int(last.idx()),
                      "the last live vertex was not indexed");

        std::vector<int> ids;
        std::vector<float> squared_distances;
        tree.find_closest_k_points(vec3(0), 10, ids, squared_distances);
        test::require(ids.size() == 3, "only the live vertices can be neighbors");
        test::require(std::find(ids.begin(), ids.end(), int(dead.idx())) == ids.end(),
                      "a deleted vertex was returned among the neighbors");
        test::require(std::find(ids.begin(), ids.end(), int(last.idx())) != ids.end(),
                      "the last live vertex was missing from the neighbors");
        test::require(squared_distances.size() == ids.size(), "neighbor distances differ in size");

        tree.find_points_in_range(vec3(0), 3000.0f, ids, squared_distances);
        test::require(ids.size() == 3, "the radius query did not return the live vertices");
        test::require(std::find(ids.begin(), ids.end(), int(dead.idx())) == ids.end(),
                      "the radius query returned a deleted vertex");
        test::require(std::find(ids.begin(), ids.end(), int(farthest_live.idx())) != ids.end(),
                      "the radius query lost a live vertex");
        test::require(squared_distances.size() == ids.size(), "radius distances differ in size");
    }

    // ANN aborts the process when asked for more neighbors than it holds; every backend must return
    // the neighbors that exist instead.
    template<class Tree>
    void more_neighbors_than_points() {
        PointCloud cloud;
        square(cloud);
        Tree tree(&cloud);

        std::vector<int> ids;
        std::vector<float> squared_distances;
        tree.find_closest_k_points(vec3(0), 10, ids, squared_distances);
        test::require(ids.size() == 4, "requesting more neighbors than points must return all of them");
        test::require(squared_distances.size() == 4, "neighbor distances differ in size");
        std::vector<int> sorted = ids;
        std::sort(sorted.begin(), sorted.end());
        test::require(sorted == std::vector<int>({0, 1, 2, 3}), "the returned indices are not the indexed points");

        tree.find_closest_k_points(vec3(0), 0, ids, squared_distances);
        test::require(ids.empty() && squared_distances.empty(), "zero neighbors must return nothing");
    }

    template<class Tree>
    void empty_input() {
        const PointCloud empty_cloud;
        Tree from_cloud(&empty_cloud);
        test::require(from_cloud.find_closest_point(vec3(0)) == -1, "an empty cloud reported a nearest point");

        std::vector<int> ids(1, 7);
        std::vector<float> squared_distances(1, 7.0f);
        from_cloud.find_closest_k_points(vec3(0), 4, ids, squared_distances);
        test::require(ids.empty() && squared_distances.empty(), "an empty cloud reported neighbors");
        from_cloud.find_points_in_range(vec3(0), 1.0f, ids, squared_distances);
        test::require(ids.empty() && squared_distances.empty(), "an empty cloud reported points in range");

        const std::vector<vec3> no_points;
        Tree from_points(no_points);
        test::require(from_points.find_closest_point(vec3(0)) == -1, "an empty point vector reported a nearest point");
    }

    // ANN needs a capacity for its fixed-radius search; it must stay within the indexed points and
    // reject a nonsensical capacity instead of allocating for it.
    void ann_radius_capacity() {
        PointCloud cloud;
        square(cloud);
        KdTreeSearch_ANN tree(&cloud);

        std::vector<int> ids;
        std::vector<float> squared_distances;
        tree.set_k_for_radius_search(1);
        tree.find_points_in_range(vec3(0), 100.0f, ids, squared_distances);
        test::require(ids.size() == 1, "the radius capacity was not applied");
        test::require(squared_distances.size() == 1, "the radius capacity lost the distance");

        tree.set_k_for_radius_search(-1);
        tree.find_points_in_range(vec3(0), 100.0f, ids, squared_distances);
        test::require(ids.empty() && squared_distances.empty(), "a negative capacity must return nothing");
    }

} // namespace

int main() {
    return test::run("kd-tree backends against known, deleted and empty points", [] {
        known_neighbors<KdTreeSearch_ANN>();
        known_neighbors<KdTreeSearch_ETH>();
        known_neighbors<KdTreeSearch_FLANN>();
        known_neighbors<KdTreeSearch_NanoFLANN>();

        deleted_vertices<KdTreeSearch_ANN>();
        deleted_vertices<KdTreeSearch_ETH>();
        deleted_vertices<KdTreeSearch_FLANN>();
        deleted_vertices<KdTreeSearch_NanoFLANN>();

        more_neighbors_than_points<KdTreeSearch_ANN>();
        more_neighbors_than_points<KdTreeSearch_ETH>();
        more_neighbors_than_points<KdTreeSearch_FLANN>();
        more_neighbors_than_points<KdTreeSearch_NanoFLANN>();

        empty_input<KdTreeSearch_ANN>();
        empty_input<KdTreeSearch_ETH>();
        empty_input<KdTreeSearch_FLANN>();
        empty_input<KdTreeSearch_NanoFLANN>();

        ann_radius_capacity();
    });
}
