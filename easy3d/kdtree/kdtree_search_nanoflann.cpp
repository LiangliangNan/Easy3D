/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

#include <easy3d/kdtree/kdtree_search_nanoflann.h>
#include <easy3d/core/point_cloud.h>

#include <algorithm>

#include <3rd_party/kdtree/nanoflann/nanoflann.hpp>


using namespace nanoflann;

namespace easy3d {

    struct PointSet {
        explicit PointSet(const std::vector<vec3>* points) : pts(points) {}
        const std::vector<vec3>*  pts;

        // Must return the number of data points
        inline size_t kdtree_get_point_count() const { return pts->size(); }

        // Returns the dim'th component of the idx'th point in the class:
        // Since this is inlined and the "dim" argument is typically an immediate value, the
        //  "if/else's" are actually solved at compile time.
        inline float kdtree_get_pt(const size_t idx, const size_t dim) const {
            return pts->at(idx)[dim];
        }

        // Optional bounding-box computation: return false to default to a standard bbox computation loop.
        // Return true if the BBOX was already computed by the class and returned in "bb" so it can be avoided to redo it again.
        // Look at bb.size() to find out the expected dimensionality (e.g. 2 or 3 for point clouds)
        template <class BBOX>
        bool kdtree_get_bbox(BBOX& /* bb */) const { return false; }
    };


    struct KdTree : public KDTreeSingleIndexAdaptor< L2_Simple_Adaptor<float, PointSet>, PointSet, 3, int> {
        explicit KdTree(PointSet* pset) : KDTreeSingleIndexAdaptor< L2_Simple_Adaptor<float, PointSet>, PointSet, 3, int >(3, *pset, KDTreeSingleIndexAdaptorParams(10)){
            pset_ = pset;
        }
        ~KdTree() { delete pset_; }

        PointSet* pset_;
    };

    #define get_tree(x) (reinterpret_cast<const KdTree *>(x))



    KdTreeSearch_NanoFLANN::KdTreeSearch_NanoFLANN(const PointCloud *cloud) : KdTreeSearch(cloud) {
        // Only live vertices are indexed: the point array also holds the slots of deleted vertices,
        // so its size cannot be used as the point count. NanoFLANN reads its dataset by index, so
        // the live positions are copied out when the cloud has deleted vertices.
        const std::vector<vec3>& points = cloud->points();
        index_map_.reserve(cloud->n_vertices());
        for (auto v : cloud->vertices())
            index_map_.push_back(static_cast<int>(v.idx()));
        points_num_ = index_map_.size();
        if (cloud->has_garbage()) {
            points_copy_.reserve(points_num_);
            for (auto index : index_map_)
                points_copy_.push_back(points[index]);
            points_ = &points_copy_;
        }
        else {
            points_ = const_cast< std::vector<vec3>* >(&points);
            index_map_.clear(); // the slots of a compact cloud are already the source indices
        }
        if (points_num_ == 0) {
            tree_ = nullptr;
            return;
        }

        // create tree
        auto pset = new PointSet(points_);
        auto tree = new KdTree(pset);
        tree->buildIndex();
        tree_ = tree;
    }


    KdTreeSearch_NanoFLANN::KdTreeSearch_NanoFLANN(const std::vector<vec3>& points) : KdTreeSearch(points) {
        // prepare data
        points_ = const_cast<std::vector<vec3>*>(&points);
        points_num_ = points.size();
        if (points_num_ == 0) {
            tree_ = nullptr;
            return;
        }

        // create tree
        auto pset = new PointSet(points_);
        auto tree = new KdTree(pset);
        tree->buildIndex();
        tree_ = tree;
    }


    KdTreeSearch_NanoFLANN::~KdTreeSearch_NanoFLANN() {
        delete get_tree(tree_);
    }


    int KdTreeSearch_NanoFLANN::find_closest_point(const vec3& p, float& squared_distance) const {
        if (!tree_ || points_num_ == 0)
            return -1;

        std::size_t index = 0;

        nanoflann::KNNResultSet<float> result_set(1);
        result_set.init(&index, &squared_distance);

        get_tree(tree_)->findNeighbors(result_set, p.data(), nanoflann::SearchParameters(10));
        if (result_set.size() == 0)
            return -1;
        return static_cast<int>(source_index(index));
    }


    int KdTreeSearch_NanoFLANN::find_closest_point(const vec3& p) const {
        float dist = 0;
        return find_closest_point(p, dist);
    }


    void KdTreeSearch_NanoFLANN::find_closest_k_points(
        const vec3& p, int k, std::vector<int>& neighbors, std::vector<float>& squared_distances
    )  const
    {
        neighbors.clear();
        squared_distances.clear();
        // nanoflann reports how many neighbors it actually found; the tail of a larger request is
        // never written, so it must not be reported as result.
        const std::size_t count = std::min<std::size_t>(std::max(k, 0), points_num_);
        if (!tree_ || count == 0)
            return;

        std::vector<int> indices(count);
        std::vector<float>	sqr_distances(count);

        nanoflann::KNNResultSet<float, int> result_set(count);
        result_set.init(&indices[0], &sqr_distances[0]);
        get_tree(tree_)->findNeighbors(result_set, p.data(), nanoflann::SearchParameters(10));

        const std::size_t found = result_set.size();
        neighbors.resize(found);
        squared_distances.resize(found);
        for (std::size_t i = 0; i < found; ++i) {
            neighbors[i] = static_cast<int>(source_index(std::size_t(indices[i])));
            squared_distances[i] = sqr_distances[i];
        }
    }


    void KdTreeSearch_NanoFLANN::find_closest_k_points(
        const vec3& p, int k, std::vector<int>& neighbors
    )  const
    {
        std::vector<float> squared_distances;
        return find_closest_k_points(p, k, neighbors, squared_distances);
    }


    void KdTreeSearch_NanoFLANN::find_points_in_range(
        const vec3& p, float squared_radius, std::vector<int>& neighbors, std::vector<float>& squared_distances
    )  const {
        neighbors.clear();
        squared_distances.clear();
        if (!tree_ || points_num_ == 0)
            return;

        std::vector<nanoflann::ResultItem<int, float>> matches;
        nanoflann::SearchParameters params;
        params.sorted = false;
        const std::size_t num = get_tree(tree_)->radiusSearch(p.data(), squared_radius, matches, params);

        neighbors.resize(num);
        squared_distances.resize(num);
        for (std::size_t i = 0; i < num; ++i) {
            neighbors[i] = static_cast<int>(source_index(std::size_t(matches[i].first)));
            squared_distances[i] = matches[i].second;
        }
    }


    void KdTreeSearch_NanoFLANN::find_points_in_range(
        const vec3& p, float squared_radius, std::vector<int>& neighbors
    )  const
    {
        std::vector<float> sqr_distances;
        return find_points_in_range(p, squared_radius, neighbors, sqr_distances);
    }


} // namespace easy3d
