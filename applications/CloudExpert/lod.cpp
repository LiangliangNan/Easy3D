// SPDX-License-Identifier: GPL-3.0-or-later

#include "lod.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <queue>

namespace cloudexpert {
namespace {

constexpr std::uint32_t no_node = std::numeric_limits<std::uint32_t>::max();

struct Plane {
    easy3d::dvec3 normal;
    double offset;
};

std::array<Plane, 6> frustum_planes(const easy3d::mat4& matrix) {
    std::array<Plane, 6> result;
    for (unsigned i = 0; i < 3; ++i) {
        result[2 * i] = {easy3d::dvec3(matrix[3 + i] + matrix[i],
                                      matrix[7 + i] + matrix[4 + i],
                                      matrix[11 + i] + matrix[8 + i]),
                         double(matrix[15] + matrix[12 + i])};
        result[2 * i + 1] = {easy3d::dvec3(matrix[3 + i] - matrix[i],
                                          matrix[7 + i] - matrix[4 + i],
                                          matrix[11 + i] - matrix[8 + i]),
                             double(matrix[15] - matrix[12 + i])};
    }
    for (auto& plane : result) {
        const auto length = plane.normal.length();
        if (!(length > 0) || !std::isfinite(length))
            throw std::invalid_argument("invalid view-projection matrix");
        plane.normal /= length;
        plane.offset /= length;
    }
    return result;
}

struct Candidate {
    std::uint32_t node;
    double spacing;
};

struct LargerSpacing {
    bool operator()(const Candidate& a, const Candidate& b) const {
        return a.spacing == b.spacing ? a.node > b.node : a.spacing < b.spacing;
    }
};

bool visible(const CloudDocument& document, std::uint32_t node, const std::array<Plane, 6>& planes) {
    const auto center = document.store().node_center(node) - document.origin();
    const auto radius = document.store().node_radius(node);
    return std::all_of(planes.begin(), planes.end(), [&](const Plane& plane) {
        return dot(plane.normal, center) + plane.offset >= -radius;
    });
}

void collect_representatives(const CloudDocument& document, std::uint32_t node,
                             const std::array<Plane, 6>& planes,
                             std::vector<std::uint32_t>& representatives) {
    if (!visible(document, node, planes))
        return;
    const auto count = document.store().node_point_count(node);
    if (count != 0) {
        representatives.push_back(node);
        return;
    }
    for (unsigned octant = 0; octant < 8; ++octant) {
        const auto child = document.store().child(node, octant);
        if (child != no_node)
            collect_representatives(document, child, planes, representatives);
    }
}

double screen_error(const CloudDocument& document, std::uint32_t node,
                    const easy3d::mat4& view_projection, float focal_pixels) {
    const auto center = document.store().node_center(node) - document.origin();
    // Easy3D uses positive view-space depth. Use the nearest sphere depth so a
    // coarse representation cannot hide descendants beside or behind the eye.
    const auto center_depth = view_projection[2] * center.x + view_projection[6] * center.y +
                              view_projection[10] * center.z + view_projection[14];
    const auto view_z = center_depth - document.store().node_radius(node);
    if (!(view_z > 0))
        return std::numeric_limits<float>::max();
    return document.store().point_spacing(node) * focal_pixels / view_z;
}

void select_at_error(const CloudDocument& document, std::uint32_t node,
                     const easy3d::mat4& view_projection, float focal_pixels,
                     const std::array<Plane, 6>& planes, float threshold, LodSelection& result) {
    if (!visible(document, node, planes))
        return;
    const auto count = document.store().node_point_count(node);
    bool has_children = false;
    for (unsigned octant = 0; octant < 8; ++octant)
        has_children |= document.store().child(node, octant) != no_node;
    if (count != 0 &&
        (!has_children || screen_error(document, node, view_projection, focal_pixels) <= threshold)) {
        result.nodes.push_back({node, count});
        result.points += count;
        return;
    }
    for (unsigned octant = 0; octant < 8; ++octant) {
        const auto child = document.store().child(node, octant);
        if (child != no_node)
            select_at_error(document, child, view_projection, focal_pixels, planes, threshold, result);
    }
}

LodSelection select_at_error(const CloudDocument& document, const std::vector<std::uint32_t>& initial,
                             const easy3d::mat4& view_projection, float focal_pixels,
                             const std::array<Plane, 6>& planes, float threshold) {
    LodSelection result;
    for (const auto node : initial)
        select_at_error(document, node, view_projection, focal_pixels, planes, threshold, result);
    return result;
}

} // namespace

LodSelection select_lod(const CloudDocument& document, const easy3d::mat4& view_projection,
                        float focal_pixels, std::uint32_t point_budget, float previous_screen_error) {
    if (document.empty() || point_budget == 0 || !std::isfinite(focal_pixels) || focal_pixels <= 0)
        return {};
    const auto planes = frustum_planes(view_projection);
    std::vector<std::uint32_t> initial;
    collect_representatives(document, 0, planes, initial);
    if (initial.empty())
        return {};

    std::uint64_t initial_points = 0;
    float maximum_error = 0;
    for (const auto node : initial) {
        initial_points += document.store().node_point_count(node);
        const auto error = screen_error(document, node, view_projection, focal_pixels);
        if (std::isfinite(error))
            maximum_error = std::max(maximum_error, float(error));
    }

    if (initial_points <= point_budget) {
        float low = 0, high = maximum_error;
        for (unsigned iteration = 0; iteration < 24; ++iteration) {
            const float middle = low + (high - low) * .5f;
            if (select_at_error(document, initial, view_projection, focal_pixels, planes, middle).points <=
                point_budget)
                high = middle;
            else
                low = middle;
        }
        float threshold = high;
        if (previous_screen_error > 0 && previous_screen_error >= high / 2.0f &&
            previous_screen_error <= high * 2.0f &&
            select_at_error(document, initial, view_projection, focal_pixels, planes,
                            previous_screen_error).points <= point_budget)
            threshold = previous_screen_error;
        auto result = select_at_error(document, initial, view_projection, focal_pixels, planes, threshold);
        if (result.points <= point_budget) {
            result.screen_error = threshold;
            return result;
        }
    }

    LodSelection result;
    std::priority_queue<Candidate, std::vector<Candidate>, LargerSpacing> pending;
    for (const auto node : initial) {
        const auto spacing = screen_error(document, node, view_projection, focal_pixels);
        const auto priority = std::isfinite(spacing) ? spacing : document.store().point_spacing(node);
        pending.push({node, priority});
    }
    auto remaining = static_cast<std::uint64_t>(point_budget);
    while (remaining > 0 && !pending.empty()) {
        const auto candidate = pending.top();
        pending.pop();
        const auto count = document.store().node_point_count(candidate.node);
        const auto selected = static_cast<std::uint32_t>(std::min<std::uint64_t>(count, remaining));
        result.nodes.push_back({candidate.node, selected});
        result.points += selected;
        remaining -= selected;
    }
    std::sort(result.nodes.begin(), result.nodes.end(),
              [](const LodSelection::Node& a, const LodSelection::Node& b) { return a.index < b.index; });
    return result;
}

} // namespace cloudexpert
