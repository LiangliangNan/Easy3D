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
        result[2 * i] = {easy3d::dvec3(matrix(3, 0) + matrix(i, 0),
                                      matrix(3, 1) + matrix(i, 1),
                                      matrix(3, 2) + matrix(i, 2)),
                         double(matrix(3, 3) + matrix(i, 3))};
        result[2 * i + 1] = {easy3d::dvec3(matrix(3, 0) - matrix(i, 0),
                                          matrix(3, 1) - matrix(i, 1),
                                          matrix(3, 2) - matrix(i, 2)),
                             double(matrix(3, 3) - matrix(i, 3))};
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

float screen_error(const CloudDocument& document, std::uint32_t node,
                   const easy3d::mat4& model_view, float focal_pixels) {
    const auto center = document.store().node_center(node) - document.origin();
    const auto radius = document.store().node_radius(node);
    const auto view_z = -(model_view(2, 0) * center.x + model_view(2, 1) * center.y +
                          model_view(2, 2) * center.z + model_view(2, 3));
    const auto depth = view_z - radius;
    // A sphere crossing the eye has no meaningful coarse depth; refine it.
    if (depth <= std::max(radius * .001, 1e-6))
        return std::numeric_limits<float>::infinity();
    return document.store().point_spacing(node) * focal_pixels / depth;
}

void select_at_error(const CloudDocument& document, std::uint32_t node,
                     const easy3d::mat4& model_view,
                     float focal_pixels, const std::array<Plane, 6>& planes, float threshold,
                     LodSelection& result) {
    if (!visible(document, node, planes))
        return;
    const auto count = document.store().node_point_count(node);
    bool has_children = false;
    for (unsigned octant = 0; octant < 8; ++octant)
        has_children |= document.store().child(node, octant) != no_node;
    if (count != 0 &&
        (!has_children || screen_error(document, node, model_view, focal_pixels) <= threshold)) {
        result.nodes.push_back({node, count});
        result.points += count;
        return;
    }
    for (unsigned octant = 0; octant < 8; ++octant) {
        const auto child = document.store().child(node, octant);
        if (child != no_node)
            select_at_error(document, child, model_view, focal_pixels, planes, threshold, result);
    }
}

void collect_errors(const CloudDocument& document, std::uint32_t node,
                    const easy3d::mat4& model_view, float focal_pixels,
                    const std::array<Plane, 6>& planes, std::vector<float>& errors,
                    float& minimum) {
    if (!visible(document, node, planes))
        return;
    const auto error = screen_error(document, node, model_view, focal_pixels);
    if (document.store().node_point_count(node) != 0 && std::isfinite(error))
        minimum = std::min(minimum, error);
    bool has_children = false;
    for (unsigned octant = 0; octant < 8; ++octant)
        has_children |= document.store().child(node, octant) != no_node;
    if (document.store().node_point_count(node) != 0 && std::isfinite(error) && has_children)
        errors.push_back(error);
    for (unsigned octant = 0; octant < 8; ++octant) {
        const auto child = document.store().child(node, octant);
        if (child != no_node)
            collect_errors(document, child, model_view, focal_pixels, planes, errors, minimum);
    }
}

LodSelection select_at_error(const CloudDocument& document, const std::vector<std::uint32_t>& initial,
                             const easy3d::mat4& model_view,
                             float focal_pixels, const std::array<Plane, 6>& planes, float threshold) {
    LodSelection result;
    for (const auto node : initial)
        select_at_error(document, node, model_view, focal_pixels, planes, threshold, result);
    return result;
}

LodSelection limit_to_budget(const CloudDocument& document, const std::vector<std::uint32_t>& nodes,
                            const easy3d::mat4& model_view, float focal_pixels,
                            std::uint32_t point_budget) {
    LodSelection result;
    std::priority_queue<Candidate, std::vector<Candidate>, LargerSpacing> pending;
    for (const auto node : nodes)
        pending.push({node, screen_error(document, node, model_view, focal_pixels)});
    auto remaining = static_cast<std::uint64_t>(point_budget);
    while (remaining > 0 && !pending.empty()) {
        const auto candidate = pending.top();
        pending.pop();
        const auto count = document.store().node_point_count(candidate.node);
        const auto selected =
            static_cast<std::uint32_t>(std::min<std::uint64_t>(count, remaining));
        result.nodes.push_back({candidate.node, selected});
        result.points += selected;
        remaining -= selected;
    }
    std::sort(result.nodes.begin(), result.nodes.end(),
              [](const LodSelection::Node& a, const LodSelection::Node& b) { return a.index < b.index; });
    return result;
}

} // namespace

LodSelection select_lod(const CloudDocument& document, const easy3d::mat4& model_view,
                        const easy3d::mat4& view_projection, float focal_pixels,
                        std::uint32_t point_budget, float previous_screen_error) {
    if (document.empty() || point_budget == 0 || !std::isfinite(focal_pixels) || focal_pixels <= 0)
        return {};
    const auto planes = frustum_planes(view_projection);
    std::vector<std::uint32_t> initial;
    collect_representatives(document, 0, planes, initial);
    if (initial.empty())
        return {};

    std::uint64_t initial_points = 0;
    for (const auto node : initial)
        initial_points += document.store().node_point_count(node);

    if (initial_points <= point_budget) {
        std::vector<float> errors;
        float minimum = std::numeric_limits<float>::infinity();
        collect_errors(document, 0, model_view, focal_pixels, planes, errors, minimum);
        std::sort(errors.begin(), errors.end());
        errors.erase(std::unique(errors.begin(), errors.end()), errors.end());
        if (std::isfinite(minimum) && (errors.empty() || minimum < errors.front()))
            errors.insert(errors.begin(), minimum);
        std::size_t low = 0;
        std::size_t high = errors.size();
        while (low < high) {
            const auto middle = low + (high - low) / 2;
            if (select_at_error(document, initial, model_view, focal_pixels, planes,
                                errors[middle]).points <= point_budget)
                high = middle;
            else
                low = middle + 1;
        }
        if (low == errors.size()) {
            auto refined = select_at_error(document, initial, model_view, focal_pixels, planes, 0);
            if (refined.points <= point_budget) {
                refined.screen_error = std::isfinite(minimum) ? minimum : 0;
                return refined;
            }
            return limit_to_budget(document, initial, model_view, focal_pixels, point_budget);
        }
        float threshold = errors[low];
        if (std::isfinite(previous_screen_error) && previous_screen_error > 0 &&
            previous_screen_error >= threshold / 2.0f && previous_screen_error <= threshold * 2.0f &&
            select_at_error(document, initial, model_view, focal_pixels,
                            planes, previous_screen_error).points <= point_budget)
            threshold = previous_screen_error;
        auto result = select_at_error(document, initial, model_view, focal_pixels,
                                      planes, threshold);
        result.screen_error = threshold;
        return result;
    }

    return limit_to_budget(document, initial, model_view, focal_pixels, point_budget);
}

} // namespace cloudexpert
