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

#include <algorithm>

#include <easy3d/kdtree/kdtree_search_ann.h>
#include <easy3d/core/point_cloud.h>

#include <3rd_party/kdtree/ANN/ANN.h>


using namespace ANN;

#define get_tree(x) (reinterpret_cast<ANNkd_tree*>(x))

// ANN uses a bad storage for the points. People usually copy the entire point cloud.
// Here I create an array to store the pointer of each point to save memory.
// You can define COPY_POINT_CLOUD to 1 to allow copy of the entire point cloud.
#define     COPY_POINT_CLOUD     0

namespace easy3d {

    KdTreeSearch_ANN::KdTreeSearch_ANN(const PointCloud *cloud) : KdTreeSearch(cloud) {
        k_for_radius_search_ = 32;
        LOG(INFO) << "KdTreeSearch_ANN: k = 32 for radius search";

        // Only live vertices are indexed: the point array also holds the slots of deleted
        // vertices, so its size cannot be used as the point count. The map translates a tree
        // position back to the vertex index the caller knows.
        const std::vector<vec3> &pts = cloud->points();
        index_map_.reserve(cloud->n_vertices());
        for (auto v : cloud->vertices())
            index_map_.push_back(static_cast<int>(v.idx()));
        points_num_ = static_cast<int>(index_map_.size());
        if (points_num_ == 0) {
            points_ = nullptr;
            tree_ = nullptr;
            return;
        }
#if COPY_POINT_CLOUD // make a copy of the point cloud when constructing the kd-tree
        points_ = annAllocPts(points_num_, 3);
        for (int i = 0; i < points_num_; ++i) {
            const vec3& p = pts[index_map_[i]];
            points_[i][0] = p[0];
            points_[i][1] = p[1];
            points_[i][2] = p[2];
        }
#else
        points_ = new float*[points_num_];
        for (int i = 0; i < points_num_; ++i)
            points_[i] = const_cast<float *>(pts[index_map_[i]].data());
#endif
        // create tree
        tree_ = new ANNkd_tree(const_cast<float **>(points_), points_num_, 3);
    }


    KdTreeSearch_ANN::KdTreeSearch_ANN(const std::vector<vec3>& points) : KdTreeSearch(points) {
        k_for_radius_search_ = 32;
        LOG(INFO) << "KdTreeSearch_ANN: k = 32 for radius search";

        // prepare data
        points_num_ = int(points.size());
        if (points_num_ == 0) {
            points_ = nullptr;
            tree_ = nullptr;
            return;
        }
#if COPY_POINT_CLOUD // make a copy of the point cloud when constructing the kd-tree
        points_ = annAllocPts(points_num_, 3);
        for (int i = 0; i < points_num_; ++i) {
            const vec3& p = points[i];
            points_[i][0] = p[0];
            points_[i][1] = p[1];
            points_[i][2] = p[2];
        }
#else
        points_ = new float* [points_num_];
        for (int i = 0; i < points_num_; ++i)
            points_[i] = const_cast<float*>(points[i].data());
#endif
        // create tree
        tree_ = new ANNkd_tree(const_cast<float**>(points_), points_num_, 3);
    }


    KdTreeSearch_ANN::~KdTreeSearch_ANN() {
#if COPY_POINT_CLOUD // make a copy of the point cloud when constructing the kd-tree
        annDeallocPts(points_);
#else
        delete[] points_;
#endif

        delete get_tree(tree_);
        // Note: annClose() is deliberately not called here. It is ANN's global shutdown call: it frees
        // the one shared KD_TRIVIAL leaf, which the empty subtrees of any other live tree still point
        // at, so it belongs to the application, once, after the last ANN-based object is destroyed
        // and before the process exits. Calling it from a destructor would break other users.
    }


    int KdTreeSearch_ANN::find_closest_point(const vec3& p) const {
        float squared_distance = 0.0f;
        return find_closest_point(p, squared_distance);
    }


    int KdTreeSearch_ANN::find_closest_point(const vec3& p, float& squared_distance) const {
        if (!tree_ || points_num_ == 0)
            return -1;

        ANNcoord ann_p[3];
        ann_p[0] = p[0];
        ann_p[1] = p[1];
        ann_p[2] = p[2];

        ANNidx closest_pt_idx;
        ANNdist closest_pt_dist;

        get_tree(tree_)->annkSearch(ann_p, 1, &closest_pt_idx, &closest_pt_dist);
        squared_distance = closest_pt_dist; // ANN uses squared distance internally

        return source_index(closest_pt_idx);
    }


    void KdTreeSearch_ANN::find_closest_k_points(
        const vec3& p, int k, std::vector<int>& neighbors
        )  const {
            std::vector<float> squared_distances;
            find_closest_k_points(p, k, neighbors, squared_distances);
    }


    void KdTreeSearch_ANN::find_closest_k_points(
        const vec3& p, int k, std::vector<int>& neighbors, std::vector<float>& squared_distances
        )  const {
            neighbors.clear();
            squared_distances.clear();
            // ANN aborts the process when asked for more neighbors than the tree holds.
            const int count = std::min(std::max(k, 0), points_num_);
            if (!tree_ || count == 0)
                return;

            ANNcoord ann_p[3];
            ann_p[0] = p[0];
            ann_p[1] = p[1];
            ann_p[2] = p[2];

            std::vector<ANNidx> closest_pts_idx(count);   // neighbor indices
            std::vector<ANNdist> closest_pts_dists(count); // neighbor distances
            get_tree(tree_)->annkSearch(ann_p, count, closest_pts_idx.data(), closest_pts_dists.data());

            neighbors.resize(count);
            squared_distances.resize(count);
            for (int i = 0; i < count; ++i) {
                neighbors[i] = source_index(closest_pts_idx[i]);
                squared_distances[i] = closest_pts_dists[i]; // ANN uses squared distance internally
            }
    }


    void KdTreeSearch_ANN::find_points_in_range(
        const vec3& p, float squared_radius, std::vector<int>& neighbors
        )  const {
            std::vector<float> squared_distances;
            find_points_in_range(p, squared_radius, neighbors, squared_distances);
    }


    void KdTreeSearch_ANN::find_points_in_range(
        const vec3& p, float squared_radius, std::vector<int>& neighbors, std::vector<float>& squared_distances
        )  const {
            neighbors.clear();
            squared_distances.clear();
            // ANN's fixed-radius search needs a capacity, which also bounds the output arrays.
            const int capacity = std::min(std::max(k_for_radius_search_, 0), points_num_);
            if (!tree_ || capacity == 0)
                return;

            ANNcoord ann_p[3];
            ann_p[0] = p[0];
            ann_p[1] = p[1];
            ann_p[2] = p[2];

            std::vector<ANNidx> closest_pts_idx(capacity);   // near neighbor indices
            std::vector<ANNdist> closest_pts_dists(capacity); // near neighbor distances
            const int n = get_tree(tree_)->annkFRSearch(ann_p, squared_radius, capacity,
                                                        closest_pts_idx.data(), closest_pts_dists.data());

            const int num = std::min(n, capacity);
            neighbors.resize(num);
            squared_distances.resize(num);
            for (int i = 0; i < num; ++i) {
                neighbors[i] = source_index(closest_pts_idx[i]);
                squared_distances[i] = closest_pts_dists[i]; // ANN uses squared distance internally
            }
    }


} // namespace easy3d
