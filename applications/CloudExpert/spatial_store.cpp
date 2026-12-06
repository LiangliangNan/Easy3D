// SPDX-License-Identifier: GPL-3.0-or-later

#include "spatial_store.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

#include <easy3d/core/point_cloud.h>
#include <easy3d/fileio/point_cloud_io.h>

namespace cloudexpert {
namespace {
constexpr std::uint32_t no_node = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t leaf_size = 8192;
constexpr std::size_t sample_size = 4096;

struct Node {
    std::uint64_t first = 0;
    std::uint32_t count = 0;
    std::uint32_t children[8] = {no_node, no_node, no_node, no_node, no_node, no_node, no_node, no_node};
    easy3d::dvec3 minimum;
    easy3d::dvec3 maximum;
    easy3d::dvec3 center;
    double radius = 0;
    double spacing = 0;
};

class MemoryStore : public PointStore {
public:
    MemoryStore(std::vector<Point> points, std::vector<Node> nodes, easy3d::dvec3 minimum,
                easy3d::dvec3 maximum, easy3d::dvec3 origin, bool has_colors,
                bool has_intensities, easy3d::vec2 intensity_range)
        : points_(std::move(points)), nodes_(std::move(nodes)), minimum_(std::move(minimum)),
          maximum_(std::move(maximum)), origin_(std::move(origin)), has_colors_(has_colors),
          has_intensities_(has_intensities), intensity_range_(intensity_range) {}

    std::uint32_t node_count() const override { return static_cast<std::uint32_t>(nodes_.size()); }
    std::uint64_t point_count() const override { return points_.size(); }
    const easy3d::dvec3& bounds_min() const override { return minimum_; }
    const easy3d::dvec3& bounds_max() const override { return maximum_; }
    const easy3d::dvec3& origin() const override { return origin_; }
    bool has_colors() const override { return has_colors_; }
    bool has_intensities() const override { return has_intensities_; }
    easy3d::vec2 intensity_range() const override { return intensity_range_; }
    std::uint64_t first_point(std::uint32_t node) const override { return nodes_.at(node).first; }
    std::uint32_t node_point_count(std::uint32_t node) const override { return nodes_.at(node).count; }
    std::uint32_t child(std::uint32_t node, unsigned octant) const override { return nodes_.at(node).children[octant]; }
    easy3d::dvec3 node_center(std::uint32_t node) const override { return nodes_.at(node).center; }
    double node_radius(std::uint32_t node) const override { return nodes_.at(node).radius; }
    double point_spacing(std::uint32_t node) const override { return nodes_.at(node).spacing; }
    PointPage read(std::uint32_t node) const override {
        const auto& metadata = nodes_.at(node);
        return {std::vector<Point>(points_.begin() + static_cast<std::ptrdiff_t>(metadata.first),
                                   points_.begin() + static_cast<std::ptrdiff_t>(metadata.first + metadata.count))};
    }

private:
    std::vector<Point> points_;
    std::vector<Node> nodes_;
    easy3d::dvec3 minimum_;
    easy3d::dvec3 maximum_;
    easy3d::dvec3 origin_;
    bool has_colors_ = true;
    bool has_intensities_ = true;
    easy3d::vec2 intensity_range_{0, 1};
};

void finish_node(Node& node, std::size_t population) {
    node.center = (node.minimum + node.maximum) * .5;
    node.radius = (node.maximum - node.minimum).length() * .5;
    node.spacing = (node.maximum - node.minimum).length() /
                   std::cbrt(static_cast<double>(std::max<std::size_t>(1, population))) * .5;
}

std::uint32_t sample_key(std::uint32_t value) {
    value += 0x9e3779b9u;
    value = (value ^ (value >> 16)) * 0x85ebca6bu;
    value = (value ^ (value >> 13)) * 0xc2b2ae35u;
    return value ^ (value >> 16);
}

std::uint32_t build_node(const std::vector<Point>& points, std::vector<std::uint32_t>& order,
                         std::vector<Node>& nodes, std::size_t begin, std::size_t end) {
    if (begin >= end)
        throw std::invalid_argument("a spatial node needs at least one point");
    if (end - begin > std::numeric_limits<std::uint32_t>::max())
        throw std::length_error("a spatial node exceeds 32-bit point count");
    Node node;
    node.first = begin;
    node.minimum = node.maximum = points[order[begin]].position;
    for (std::size_t i = begin + 1; i < end; ++i) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            node.minimum[axis] = std::min(node.minimum[axis], points[order[i]].position[axis]);
            node.maximum[axis] = std::max(node.maximum[axis], points[order[i]].position[axis]);
        }
    }
    const auto index = static_cast<std::uint32_t>(nodes.size());
    nodes.push_back(node);
    const auto count = end - begin;
    if (count <= leaf_size) {
        nodes.back().count = static_cast<std::uint32_t>(count);
        finish_node(nodes.back(), count);
        return index;
    }

    node.count = static_cast<std::uint32_t>(std::min(sample_size, count / 8));
    std::nth_element(order.begin() + static_cast<std::ptrdiff_t>(begin),
                     order.begin() + static_cast<std::ptrdiff_t>(begin + node.count),
                     order.begin() + static_cast<std::ptrdiff_t>(end),
                     [](std::uint32_t a, std::uint32_t b) {
                         return sample_key(a) < sample_key(b);
                     });

    const auto remaining_begin = begin + node.count;
    const auto middle = remaining_begin + (end - remaining_begin) / 2;
    easy3d::dvec3 extent = node.maximum - node.minimum;
    unsigned axis = 0;
    if (extent.y > extent.x)
        axis = 1;
    if (extent.z > extent[axis])
        axis = 2;
    std::nth_element(order.begin() + static_cast<std::ptrdiff_t>(remaining_begin),
                     order.begin() + static_cast<std::ptrdiff_t>(middle),
                     order.begin() + static_cast<std::ptrdiff_t>(end),
                     [&points, axis](std::uint32_t a, std::uint32_t b) {
                         const auto& pa = points[a].position;
                         const auto& pb = points[b].position;
                         if (pa[axis] != pb[axis])
                             return pa[axis] < pb[axis];
                         if (pa[(axis + 1) % 3] != pb[(axis + 1) % 3])
                             return pa[(axis + 1) % 3] < pb[(axis + 1) % 3];
                         if (pa[(axis + 2) % 3] != pb[(axis + 2) % 3])
                             return pa[(axis + 2) % 3] < pb[(axis + 2) % 3];
                         return a < b;
                     });
    node.children[0] = build_node(points, order, nodes, remaining_begin, middle);
    node.children[1] = build_node(points, order, nodes, middle, end);
    nodes[index] = node;
    finish_node(nodes[index], node.count);
    return index;
}

} // namespace

std::shared_ptr<CloudDocument> build_document(std::vector<Point> points, const std::string& name,
                                              bool has_colors, bool has_intensities) {
    if (points.empty())
        throw std::invalid_argument("cannot build a document without points");
    if (points.size() > std::numeric_limits<std::uint32_t>::max())
        throw std::length_error("spatial index exceeds 32-bit range");
    easy3d::dvec3 minimum = points.front().position, maximum = minimum;
    easy3d::vec2 intensity_range(points.front().intensity, points.front().intensity);
    for (const auto& point : points) {
        if (!std::isfinite(point.intensity))
            throw std::invalid_argument("point intensity must be finite");
        intensity_range.x = std::min(intensity_range.x, point.intensity);
        intensity_range.y = std::max(intensity_range.y, point.intensity);
        for (unsigned axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(point.position[axis]))
                throw std::invalid_argument("point position must be finite");
            minimum[axis] = std::min(minimum[axis], point.position[axis]);
            maximum[axis] = std::max(maximum[axis], point.position[axis]);
        }
    }
    const easy3d::dvec3 local_minimum = minimum, local_maximum = maximum;
    std::vector<std::uint32_t> order(points.size());
    std::iota(order.begin(), order.end(), 0u);
    std::vector<Node> nodes;
    build_node(points, order, nodes, 0, points.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (order[i] == i)
            continue;
        Point point = points[i];
        auto j = i;
        while (order[j] != i) {
            const auto next = order[j];
            points[j] = points[next];
            order[j] = static_cast<std::uint32_t>(j);
            j = next;
        }
        points[j] = point;
        order[j] = static_cast<std::uint32_t>(j);
    }
    return std::make_shared<CloudDocument>(
        std::make_shared<MemoryStore>(std::move(points), std::move(nodes), minimum, maximum, local_minimum,
                                      has_colors, has_intensities, intensity_range), name);
}

std::shared_ptr<CloudDocument> load_easy3d(const std::string& path) {
    auto cloud = easy3d::PointCloudIO::load(path);
    if (!cloud)
        throw std::runtime_error("cannot load point cloud: " + path);
    const auto colors = cloud->get_vertex_property<easy3d::vec3>("v:color");
    const auto intensity = cloud->get_vertex_property<float>("v:intensity");
    const auto classification = cloud->get_vertex_property<std::uint8_t>("v:classification");
    const auto integer_classification = cloud->get_vertex_property<int>("v:classification");
    std::vector<Point> points;
    points.reserve(cloud->n_vertices());
    for (const auto vertex : cloud->vertices()) {
        Point point;
        const auto position = cloud->position(vertex);
        point.position = easy3d::dvec3(position.x, position.y, position.z);
        point.color = colors ? colors[vertex] : easy3d::vec3(.8f);
        point.intensity = intensity ? intensity[vertex] : 0;
        if (classification)
            point.classification = classification[vertex];
        else if (integer_classification) {
            const auto value = integer_classification[vertex];
            if (value < 0 || value > 255)
                throw std::invalid_argument("point classification must be in the 0-255 range");
            point.classification = static_cast<std::uint8_t>(value);
        }
        points.push_back(point);
    }
    cloud.reset();
    return build_document(std::move(points), path, bool(colors), bool(intensity));
}

} // namespace cloudexpert
