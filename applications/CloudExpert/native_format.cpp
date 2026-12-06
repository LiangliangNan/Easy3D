// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_format.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include "cloud_document.h"
#include "point_store.h"

namespace cloudexpert {
namespace {

const char magic[8] = "CEX0002";
const char legacy_magic[8] = "CEX0001";
constexpr std::size_t legacy_header_size = 100;
constexpr std::size_t header_size = 108;
constexpr std::size_t node_size = 84;
constexpr std::size_t point_size = 56;
constexpr std::uint32_t no_node = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t legacy_schema_version = 1;
constexpr std::uint32_t schema_version = 2;

template <typename T, bool = std::is_integral<T>::value> struct Bits;
template <typename T> struct Bits<T, true> { using type = typename std::make_unsigned<T>::type; };
template <typename T> struct Bits<T, false> {
    using type = typename std::conditional<sizeof(T) == 4, std::uint32_t, std::uint64_t>::type;
};

template <typename T> T decode(const unsigned char* bytes) {
    using U = typename Bits<T>::type;
    U bits = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        bits |= U(bytes[i]) << (8 * i);
    T result;
    if (std::is_integral<T>::value) result = static_cast<T>(bits);
    else std::memcpy(&result, &bits, sizeof(T));
    return result;
}

template <typename T> void encode(std::ostream& out, T value) {
    using U = typename Bits<T>::type;
    U bits;
    if (std::is_integral<T>::value) bits = static_cast<U>(value);
    else std::memcpy(&bits, &value, sizeof(T));
    char buffer[sizeof(T)];
    for (std::size_t i = 0; i < sizeof(T); ++i)
        buffer[i] = static_cast<char>((bits >> (8 * i)) & 0xffu);
    out.write(buffer, sizeof(T));
}

template <typename T> T read_value(std::istream& in) {
    unsigned char bytes[sizeof(T)];
    in.read(reinterpret_cast<char*>(bytes), sizeof(T));
    if (!in)
        throw std::runtime_error("truncated CloudExpert document");
    return decode<T>(bytes);
}

bool finite(const easy3d::dvec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

std::uint64_t checked_range(std::uint64_t offset, std::uint64_t count, std::uint64_t size,
                            std::uint64_t total) {
    if (count > total || offset > total - count || count > std::numeric_limits<std::uint64_t>::max() - offset)
        throw std::runtime_error("invalid CloudExpert point range");
    if (count > (std::numeric_limits<std::uint64_t>::max() - offset) / size)
        throw std::runtime_error("CloudExpert document size overflow");
    return offset + count * size;
}

struct Node {
    std::uint64_t first = 0;
    std::uint32_t count = 0;
    std::uint32_t children[8] = {no_node, no_node, no_node, no_node, no_node, no_node, no_node, no_node};
    easy3d::dvec3 center;
    double radius = 0;
    double spacing = 0;
};

class NativeStore : public PointStore {
public:
    NativeStore(std::string path, std::vector<Node> nodes, std::uint64_t points,
                easy3d::dvec3 minimum, easy3d::dvec3 maximum, easy3d::dvec3 origin,
                std::size_t file_header_size, bool has_colors, bool has_intensities,
                easy3d::vec2 intensity_range)
        : path_(std::move(path)), nodes_(std::move(nodes)), points_(points), minimum_(std::move(minimum)),
          maximum_(std::move(maximum)), origin_(std::move(origin)), header_size_(file_header_size),
          has_colors_(has_colors), has_intensities_(has_intensities), intensity_range_(intensity_range) {}

    std::uint32_t node_count() const override { return static_cast<std::uint32_t>(nodes_.size()); }
    std::uint64_t point_count() const override { return points_; }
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

    PointPage read(std::uint32_t index) const override {
        const auto& metadata = nodes_.at(index);
        PointPage result;
        result.points.resize(metadata.count);
        if (metadata.count == 0)
            return result;
        std::ifstream in(path_, std::ios::binary);
        if (!in)
            throw std::runtime_error("cannot open CloudExpert document: " + path_);
        in.seekg(static_cast<std::streamoff>(header_size_ + node_size * nodes_.size()) +
                 static_cast<std::streamoff>(checked_range(0, metadata.first, point_size, points_)));
        for (auto& point : result.points) {
            for (unsigned axis = 0; axis < 3; ++axis)
                point.position[axis] = read_value<double>(in);
            for (unsigned axis = 0; axis < 3; ++axis)
                point.color[axis] = read_value<float>(in);
            point.intensity = read_value<float>(in);
            point.classification = read_value<std::uint8_t>(in);
            in.seekg(15, std::ios::cur);
            if (!in || !finite(point.position) || !std::isfinite(point.intensity) ||
                !std::isfinite(point.color.x) || !std::isfinite(point.color.y) || !std::isfinite(point.color.z))
                throw std::runtime_error("invalid point in CloudExpert document");
        }
        return result;
    }

private:
    std::string path_;
    std::vector<Node> nodes_;
    std::uint64_t points_;
    easy3d::dvec3 minimum_;
    easy3d::dvec3 maximum_;
    easy3d::dvec3 origin_;
    std::size_t header_size_ = header_size;
    bool has_colors_ = true;
    bool has_intensities_ = false;
    easy3d::vec2 intensity_range_{0, 0};
};

} // namespace

std::shared_ptr<CloudDocument> load_native(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        throw std::runtime_error("cannot open CloudExpert document: " + path);
    const auto size = in.tellg();
    if (size < static_cast<std::streamoff>(legacy_header_size))
        throw std::runtime_error("truncated CloudExpert header");
    in.seekg(0);
    char signature[sizeof(magic)];
    in.read(signature, sizeof(signature));
    const bool legacy = std::memcmp(signature, legacy_magic, sizeof(signature)) == 0;
    if (!in || (!legacy && std::memcmp(signature, magic, sizeof(signature)) != 0))
        throw std::runtime_error("not a CloudExpert document");
    const auto file_header_size = legacy ? legacy_header_size : header_size;
    const auto node_count = read_value<std::uint32_t>(in);
    const auto point_count = read_value<std::uint64_t>(in);
    const auto version = read_value<std::uint32_t>(in);
    const auto flags = read_value<std::uint32_t>(in);
    if (version != (legacy ? legacy_schema_version : schema_version) || node_count == 0 || point_count == 0)
        throw std::runtime_error("unsupported or empty CloudExpert document");
    if (!legacy && (flags & ~3u) != 0)
        throw std::runtime_error("unsupported CloudExpert attribute flags");
    const auto node_bytes = checked_range(file_header_size, node_count, node_size, size);
    if (checked_range(node_bytes, point_count, point_size, size) != static_cast<std::uint64_t>(size))
        throw std::runtime_error("CloudExpert document has an invalid size");

    easy3d::dvec3 minimum, maximum, origin;
    for (unsigned axis = 0; axis < 3; ++axis) minimum[axis] = read_value<double>(in);
    for (unsigned axis = 0; axis < 3; ++axis) maximum[axis] = read_value<double>(in);
    for (unsigned axis = 0; axis < 3; ++axis) origin[axis] = read_value<double>(in);
    if (!finite(minimum) || !finite(maximum) || !finite(origin))
        throw std::runtime_error("invalid CloudExpert bounds");
    easy3d::vec2 intensity_range(0, 0);
    if (!legacy) {
        intensity_range.x = read_value<float>(in);
        intensity_range.y = read_value<float>(in);
        if (!std::isfinite(intensity_range.x) || !std::isfinite(intensity_range.y) ||
            intensity_range.y < intensity_range.x)
            throw std::runtime_error("invalid CloudExpert intensity range");
    }

    std::vector<Node> nodes(node_count);
    std::vector<bool> referenced(node_count, false);
    std::uint64_t total = 0;
    for (std::uint32_t index = 0; index < node_count; ++index) {
        auto& node = nodes[index];
        node.first = read_value<std::uint64_t>(in);
        node.count = read_value<std::uint32_t>(in);
        for (auto& child : node.children) child = read_value<std::uint32_t>(in);
        for (unsigned axis = 0; axis < 3; ++axis) node.center[axis] = read_value<double>(in);
        node.radius = read_value<double>(in);
        node.spacing = read_value<double>(in);
        if (node.first != total || node.count > point_count - total)
            throw std::runtime_error("invalid CloudExpert node ranges");
        total += node.count;
        if (!finite(node.center) || !std::isfinite(node.radius) || !std::isfinite(node.spacing) ||
            node.radius < 0 || node.spacing < 0)
            throw std::runtime_error("invalid CloudExpert node metadata");
        for (const auto child : node.children) {
            if (child == no_node)
                continue;
            if (child <= index || child >= node_count || referenced[child])
                throw std::runtime_error("invalid CloudExpert child reference");
            referenced[child] = true;
        }
    }
    for (std::uint32_t index = 1; index < node_count; ++index) {
        if (!referenced[index])
            throw std::runtime_error("CloudExpert hierarchy has unreferenced nodes");
    }
    if (total != point_count)
        throw std::runtime_error("CloudExpert point count does not match its nodes");
    return std::make_shared<CloudDocument>(
        std::make_shared<NativeStore>(path, std::move(nodes), total, minimum, maximum, origin,
                                      file_header_size, legacy || (flags & 1u) != 0,
                                      !legacy && (flags & 2u) != 0, intensity_range), path);
}

bool save_native(const CloudDocument& document, const std::string& path) {
    if (path.empty())
        return false;
    // A local engine: a save can overlap another one (the UI thread and a worker), and a
    // shared static generator would race and hand out the same temporary file name.
    std::mt19937 random(std::random_device{}());
    const auto temporary = path + ".tmp-" + std::to_string(random());
    try {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out.write(magic, sizeof(magic));
        encode<std::uint32_t>(out, document.store().node_count());
        encode<std::uint64_t>(out, document.size());
        encode<std::uint32_t>(out, schema_version);
        const auto& store = document.store();
        encode<std::uint32_t>(out, (store.has_colors() ? 1u : 0u) | (store.has_intensities() ? 2u : 0u));
        for (unsigned axis = 0; axis < 3; ++axis) encode<double>(out, store.bounds_min()[axis]);
        for (unsigned axis = 0; axis < 3; ++axis) encode<double>(out, store.bounds_max()[axis]);
        for (unsigned axis = 0; axis < 3; ++axis) encode<double>(out, store.origin()[axis]);
        const auto intensity_range = store.intensity_range();
        encode<float>(out, intensity_range.x);
        encode<float>(out, intensity_range.y);
        for (std::uint32_t node = 0; node < store.node_count(); ++node) {
            encode<std::uint64_t>(out, store.first_point(node));
            encode<std::uint32_t>(out, store.node_point_count(node));
            for (unsigned octant = 0; octant < 8; ++octant) encode<std::uint32_t>(out, store.child(node, octant));
            const auto center = store.node_center(node);
            for (unsigned axis = 0; axis < 3; ++axis) encode<double>(out, center[axis]);
            encode<double>(out, store.node_radius(node));
            encode<double>(out, store.point_spacing(node));
        }
        for (std::uint32_t node = 0; node < store.node_count(); ++node) {
            for (const auto& point : document.resolved_page(node).points) {
                for (unsigned axis = 0; axis < 3; ++axis) encode<double>(out, point.position[axis]);
                for (unsigned axis = 0; axis < 3; ++axis) encode<float>(out, point.color[axis]);
                encode<float>(out, point.intensity);
                encode<std::uint8_t>(out, point.classification);
                out.write("\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 15);
            }
        }
        out.flush();
        if (!out) {
            out.close(); // close first: the file cannot be removed while it is still open
            std::remove(temporary.c_str());
            return false;
        }
        out.close();
        if (!out) {
            std::remove(temporary.c_str());
            return false;
        }
#ifdef _WIN32
        std::remove(path.c_str());
#endif
        if (std::rename(temporary.c_str(), path.c_str()) != 0) {
            std::remove(temporary.c_str());
            return false;
        }
        return true;
    } catch (...) {
        std::remove(temporary.c_str());
        throw;
    }
}

} // namespace cloudexpert
