// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLOUDEXPERT_POINT_STORE_H
#define CLOUDEXPERT_POINT_STORE_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <easy3d/core/types.h>

namespace cloudexpert {

struct Point {
    easy3d::dvec3 position;
    easy3d::vec3 color;
    float intensity = 0;
    std::uint8_t classification = 0;
};

struct PointPage {
    std::vector<Point> points;
};

class PointStore {
public:
    virtual ~PointStore() = default;
    virtual std::uint32_t node_count() const = 0;
    virtual std::uint64_t point_count() const = 0;
    virtual const easy3d::dvec3& bounds_min() const = 0;
    virtual const easy3d::dvec3& bounds_max() const = 0;
    virtual const easy3d::dvec3& origin() const = 0;
    virtual bool has_colors() const = 0;
    virtual bool has_intensities() const = 0;
    virtual easy3d::vec2 intensity_range() const = 0;
    virtual std::uint64_t first_point(std::uint32_t node) const = 0;
    virtual std::uint32_t node_point_count(std::uint32_t node) const = 0;
    virtual std::uint32_t child(std::uint32_t node, unsigned octant) const = 0;
    virtual easy3d::dvec3 node_center(std::uint32_t node) const = 0;
    virtual double node_radius(std::uint32_t node) const = 0;
    virtual double point_spacing(std::uint32_t node) const = 0;
    virtual PointPage read(std::uint32_t node) const = 0;
};

} // namespace cloudexpert

#endif
