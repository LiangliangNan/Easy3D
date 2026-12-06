// SPDX-License-Identifier: GPL-3.0-or-later

#include "potree.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#ifdef CLOUDEXPERT_HAVE_BROTLI
#include <brotli/decode.h>
#endif

namespace cloudexpert {
namespace {

constexpr std::uint32_t no_node = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t hierarchy_record_size = 22;
constexpr std::uint64_t max_page_bytes = 512ull * 1024 * 1024;

using json = nlohmann::json;

template <typename T> T little_endian(const unsigned char* bytes);
template <> std::uint16_t little_endian<std::uint16_t>(const unsigned char* bytes) {
    return std::uint16_t(bytes[0]) | (std::uint16_t(bytes[1]) << 8);
}
template <> std::uint32_t little_endian<std::uint32_t>(const unsigned char* bytes) {
    std::uint32_t result = 0;
    for (std::size_t i = 0; i < 4; ++i)
        result |= std::uint32_t(bytes[i]) << (8 * i);
    return result;
}
template <> std::uint64_t little_endian<std::uint64_t>(const unsigned char* bytes) {
    std::uint64_t result = 0;
    for (std::size_t i = 0; i < 8; ++i)
        result |= std::uint64_t(bytes[i]) << (8 * i);
    return result;
}
template <> float little_endian<float>(const unsigned char* bytes) {
    const auto bits = little_endian<std::uint32_t>(bytes);
    float result;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

std::vector<unsigned char> read_range(const std::string& path, std::uint64_t offset, std::uint64_t size) {
    if (offset > std::numeric_limits<std::uint64_t>::max() - size ||
        size > std::numeric_limits<std::streamsize>::max() || offset > std::numeric_limits<std::streamoff>::max())
        throw std::runtime_error("Potree byte range is out of range");
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        throw std::runtime_error("cannot open Potree file: " + path);
    const auto file_size = static_cast<std::uint64_t>(in.tellg());
    if (offset > file_size || size > file_size - offset)
        throw std::runtime_error("truncated Potree file: " + path);
    in.seekg(static_cast<std::streamoff>(offset));
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    if (size > 0)
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!in)
        throw std::runtime_error("truncated Potree file: " + path);
    return bytes;
}

struct Attribute {
    std::string name;
    std::string type;
    unsigned elements = 0;
    unsigned element_size = 0;
    std::size_t offset = 0;
    std::size_t size = 0;
};

unsigned type_size(const std::string& type) {
    if (type == "int8" || type == "uint8") return 1;
    if (type == "int16" || type == "uint16") return 2;
    if (type == "int32" || type == "uint32" || type == "float") return 4;
    if (type == "int64" || type == "uint64" || type == "double") return 8;
    throw std::runtime_error("unsupported Potree attribute type: " + type);
}

std::vector<Attribute> read_attributes(const json& metadata) {
    std::vector<Attribute> attributes;
    std::size_t stride = 0;
    for (const auto& value : metadata.at("attributes")) {
        Attribute attribute;
        attribute.name = value.at("name").get<std::string>();
        attribute.type = value.at("type").get<std::string>();
        attribute.elements = value.at("numElements").get<unsigned>();
        attribute.element_size = type_size(attribute.type);
        const auto size = value.at("size").get<std::size_t>();
        // numElements comes from the file: multiply in 64 bits so a huge value cannot wrap
        // around into a size that happens to match.
        const auto expected_size = static_cast<std::uint64_t>(attribute.elements) * attribute.element_size;
        if (attribute.elements == 0 || static_cast<std::uint64_t>(size) != expected_size ||
            stride > std::numeric_limits<std::size_t>::max() - size)
            throw std::runtime_error("invalid Potree attribute size: " + attribute.name);
        attribute.offset = stride;
        attribute.size = size;
        stride += size;
        attributes.push_back(std::move(attribute));
    }
    if (attributes.empty())
        throw std::runtime_error("Potree metadata has no attributes");
    return attributes;
}

struct Hierarchy {
    std::uint8_t type = 0;
    std::uint8_t mask = 0;
    std::uint32_t count = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

std::vector<Hierarchy> decode_hierarchy(const std::vector<unsigned char>& bytes) {
    if (bytes.empty() || bytes.size() % hierarchy_record_size != 0)
        throw std::runtime_error("invalid Potree hierarchy chunk size");
    std::vector<Hierarchy> records;
    records.reserve(bytes.size() / hierarchy_record_size);
    for (std::size_t i = 0; i < bytes.size(); i += hierarchy_record_size) {
        const auto* record = bytes.data() + i;
        Hierarchy hierarchy;
        hierarchy.type = record[0];
        hierarchy.mask = record[1];
        hierarchy.count = little_endian<std::uint32_t>(record + 2);
        hierarchy.offset = little_endian<std::uint64_t>(record + 6);
        hierarchy.size = little_endian<std::uint64_t>(record + 14);
        if (hierarchy.type > 2)
            throw std::runtime_error("invalid Potree hierarchy node type");
        records.push_back(hierarchy);
    }
    return records;
}

struct Node {
    Hierarchy hierarchy;
    std::uint32_t children[8] = {no_node, no_node, no_node, no_node, no_node, no_node, no_node, no_node};
    easy3d::dvec3 minimum;
    easy3d::dvec3 maximum;
    unsigned depth = 0;
};

class HierarchyReader {
public:
    HierarchyReader(std::string path, std::size_t first_chunk_size, unsigned max_depth)
        : path_(std::move(path)), first_chunk_size_(first_chunk_size), max_depth_(max_depth) {}

    std::uint32_t read(const Hierarchy& source, const easy3d::dvec3& minimum,
                       const easy3d::dvec3& maximum, unsigned depth) {
        if (depth > max_depth_ || nodes_.size() >= no_node)
            throw std::runtime_error("Potree hierarchy exceeds configured limits");
        auto hierarchy = source;
        if (hierarchy.type == 2) {
            if (hierarchy.size == 0 || hierarchy.offset > std::numeric_limits<std::uint64_t>::max() - hierarchy.size)
                throw std::runtime_error("invalid Potree proxy range");
            auto records = decode_hierarchy(read_range(path_, hierarchy.offset, hierarchy.size));
            hierarchy = records.front();
            pending_.insert(pending_.begin(), records.begin() + 1, records.end());
        }
        Node node;
        node.hierarchy = hierarchy;
        node.minimum = minimum;
        node.maximum = maximum;
        node.depth = depth;
        const auto index = static_cast<std::uint32_t>(nodes_.size());
        nodes_.push_back(node);
        for (unsigned octant = 0; octant < 8; ++octant) {
            if (!(hierarchy.mask & (1u << octant)))
                continue;
            if (pending_.empty())
                throw std::runtime_error("Potree hierarchy child mask exceeds its chunk");
            const auto child_source = pending_.front();
            pending_.pop_front();
            easy3d::dvec3 child_min = minimum, child_max = maximum;
            const easy3d::dvec3 center = (minimum + maximum) * .5;
            for (unsigned axis = 0; axis < 3; ++axis) {
                const bool upper = (octant & (1u << (2 - axis))) != 0;
                child_min[axis] = upper ? center[axis] : minimum[axis];
                child_max[axis] = upper ? maximum[axis] : center[axis];
            }
            // read() grows nodes_; take the index before indexing it (assignment operand order is unspecified before C++17).
            const auto child_index = read(child_source, child_min, child_max, depth + 1);
            nodes_[index].children[octant] = child_index;
        }
        return index;
    }

    std::vector<Node> finish(const easy3d::dvec3& minimum, const easy3d::dvec3& maximum) {
        auto records = decode_hierarchy(read_range(path_, 0, first_chunk_size_));
        const Hierarchy root = records.front();
        pending_.assign(records.begin() + 1, records.end());
        read(root, minimum, maximum, 0);
        if (!pending_.empty())
            throw std::runtime_error("Potree hierarchy has unreferenced records");
        return std::move(nodes_);
    }

private:
    std::string path_;
    std::size_t first_chunk_size_;
    unsigned max_depth_;
    std::deque<Hierarchy> pending_;
    std::vector<Node> nodes_;
};

double numeric(const json& value, unsigned index) {
    return value.at(index).get<double>();
}

easy3d::vec3 color_value(const Attribute& attribute, const unsigned char* bytes) {
    if (attribute.elements < 3 || attribute.name != "rgb" ||
        (attribute.type != "uint8" && attribute.type != "uint16"))
        throw std::runtime_error("unsupported Potree rgb schema");
    easy3d::vec3 result;
    for (unsigned i = 0; i < 3; ++i) {
        const auto* channel = bytes + i * attribute.element_size;
        const unsigned value = attribute.element_size == 1 ? *channel : little_endian<std::uint16_t>(channel);
        const unsigned display = value > 255 ? value / 256 : value;
        result[i] = display / 255.0f;
    }
    return result;
}

std::array<std::uint8_t, 3> morton_rgb(std::uint64_t value) {
    std::array<std::uint8_t, 3> result{};
    for (unsigned bit = 0; bit < 8; ++bit)
        for (unsigned channel = 0; channel < 3; ++channel)
            result[channel] |= std::uint8_t(((value >> (3 * bit + channel)) & 1u) << bit);
    return result;
}

std::int32_t morton_position(std::uint64_t low, std::uint64_t high, unsigned axis) {
    std::uint32_t result = 0;
    for (unsigned bit = 0; bit < 16; ++bit) {
        result |= std::uint32_t((low >> (3 * bit + axis)) & 1u) << bit;
        result |= std::uint32_t((high >> (3 * bit + axis)) & 1u) << (bit + 16);
    }
    return static_cast<std::int32_t>(result);
}

class PotreeStore : public PointStore {
public:
    PotreeStore(std::string path, std::vector<Attribute> attributes, std::vector<Node> nodes,
                easy3d::dvec3 scale, easy3d::dvec3 offset, easy3d::dvec3 minimum,
                easy3d::dvec3 maximum, double spacing, bool compressed,
                easy3d::vec2 intensity_range)
        : path_(std::move(path)), attributes_(std::move(attributes)), nodes_(std::move(nodes)),
          scale_(std::move(scale)), offset_(std::move(offset)), minimum_(std::move(minimum)),
          maximum_(std::move(maximum)), origin_(minimum_), spacing_(spacing), compressed_(compressed),
          intensity_range_(intensity_range) {
        stride_ = 0;
        encoded_stride_ = 0;
        for (const auto& attribute : attributes_) {
            stride_ += attribute.size;
            const bool position = attribute.name == "position" || attribute.name == "POSITION_CARTESIAN";
            const bool rgb = attribute.name == "rgb";
            if (rgb) has_colors_ = true;
            if (attribute.name == "intensity") has_intensities_ = true;
            std::size_t encoded_size = attribute.size;
            if (compressed_ && position)
                encoded_size = 16;
            else if (compressed_ && rgb) {
                if (attribute.elements != 3 ||
                    (attribute.type != "uint8" && attribute.type != "uint16"))
                    throw std::runtime_error("unsupported Potree rgb schema");
                encoded_size = 8;
            }
            encoded_stride_ += encoded_size;
        }
        for (const auto& node : nodes_) {
            if (node.hierarchy.count > 0) {
                first_.push_back(total_);
                total_ += node.hierarchy.count;
            } else first_.push_back(total_);
        }
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            if (nodes_[i].hierarchy.count > max_page_bytes / stride_)
                throw std::runtime_error("Potree node exceeds the page-size limit");
            if (compressed_ && nodes_[i].hierarchy.count > max_page_bytes / encoded_stride_)
                throw std::runtime_error("Potree node exceeds the decompression limit");
        }
    }

    std::uint32_t node_count() const override { return static_cast<std::uint32_t>(nodes_.size()); }
    std::uint64_t point_count() const override { return total_; }
    const easy3d::dvec3& bounds_min() const override { return minimum_; }
    const easy3d::dvec3& bounds_max() const override { return maximum_; }
    const easy3d::dvec3& origin() const override { return origin_; }
    bool has_colors() const override { return has_colors_; }
    bool has_intensities() const override { return has_intensities_; }
    easy3d::vec2 intensity_range() const override { return intensity_range_; }
    std::uint64_t first_point(std::uint32_t node) const override { return first_.at(node); }
    std::uint32_t node_point_count(std::uint32_t node) const override { return nodes_.at(node).hierarchy.count; }
    std::uint32_t child(std::uint32_t node, unsigned octant) const override {
        const auto child = nodes_.at(node).children[octant];
        return child;
    }
    easy3d::dvec3 node_center(std::uint32_t node) const override {
        return (nodes_.at(node).minimum + nodes_.at(node).maximum) * .5;
    }
    double node_radius(std::uint32_t node) const override {
        return (nodes_.at(node).maximum - nodes_.at(node).minimum).length() * .5;
    }
    double point_spacing(std::uint32_t node) const override {
        return spacing_ / std::pow(2.0, nodes_.at(node).depth);
    }

    PointPage read(std::uint32_t index) const override {
        const auto& node = nodes_.at(index);
        const auto count = node.hierarchy.count;
        if (count == 0)
            return {};
        if (node.hierarchy.offset > std::numeric_limits<std::uint64_t>::max() - node.hierarchy.size)
            throw std::runtime_error("invalid Potree node range");
        auto bytes = read_range(path_, node.hierarchy.offset, node.hierarchy.size);
        std::vector<unsigned char> decoded;
        if (compressed_) {
#ifdef CLOUDEXPERT_HAVE_BROTLI
            const auto expected = std::uint64_t(count) * encoded_stride_;
            if (expected > (std::uint64_t(1) << 32))
                throw std::runtime_error("invalid Potree node point count");
            decoded.resize(static_cast<std::size_t>(expected));
            std::size_t output_size = decoded.size();
            if (BrotliDecoderDecompress(bytes.size(), bytes.data(), &output_size, decoded.data()) != BROTLI_DECODER_RESULT_SUCCESS ||
                output_size != expected)
                throw std::runtime_error("invalid Brotli Potree node payload");
#else
            throw std::runtime_error("this CloudExpert build has no Brotli decoder");
#endif
        } else {
            if (node.hierarchy.size != std::uint64_t(count) * stride_)
                throw std::runtime_error("Potree raw node size does not match its point count");
            decoded = std::move(bytes);
        }
        return decode_points(node, decoded);
    }

private:
    PointPage decode_points(const Node& node, const std::vector<unsigned char>& bytes) const {
        const auto count = node.hierarchy.count;
        PointPage page;
        page.points.reserve(count);
        const Attribute* position = nullptr;
        const Attribute* rgb = nullptr;
        for (const auto& attribute : attributes_) {
            if (attribute.name == "position" || attribute.name == "POSITION_CARTESIAN") position = &attribute;
            else if (attribute.name == "rgb") rgb = &attribute;
        }
        if (!position || position->type != "int32" || position->elements != 3)
            throw std::runtime_error("Potree positions must be int32[3]");
        std::vector<std::size_t> columns;
        std::size_t column_offset = 0, position_column = 0, rgb_column = 0;
        if (compressed_) {
            columns.reserve(attributes_.size());
            for (const auto& attribute : attributes_) {
                columns.push_back(column_offset);
                if (&attribute == position) {
                    position_column = column_offset;
                    column_offset += std::uint64_t(count) * 16;
                } else if (&attribute == rgb) {
                    rgb_column = column_offset;
                    column_offset += std::uint64_t(count) * 8;
                } else
                    column_offset += std::uint64_t(count) * attribute.size;
            }
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            Point point;
            point.color = easy3d::vec3(.8f);
            std::int32_t quantized[3];
            for (unsigned axis = 0; axis < 3; ++axis) {
                if (compressed_) {
                    const auto* encoded = bytes.data() + position_column + std::uint64_t(i) * 16;
                    // Potree's decoder (DecoderWorker_brotli.js) reads the word at +0 as the
                    // upper 16 bits of each coordinate and the word at +8 as the lower 16;
                    // morton_position(low, high, axis) takes them in the opposite order.
                    quantized[axis] = morton_position(little_endian<std::uint64_t>(encoded + 8),
                                                      little_endian<std::uint64_t>(encoded), axis);
                } else {
                    const auto* encoded = bytes.data() + std::uint64_t(i) * stride_ + position->offset + axis * 4;
                    quantized[axis] = static_cast<std::int32_t>(little_endian<std::uint32_t>(encoded));
                }
                point.position[axis] = double(quantized[axis]) * scale_[axis] + offset_[axis];
            }
            for (std::size_t attribute_index = 0; attribute_index < attributes_.size(); ++attribute_index) {
                const auto& attribute = attributes_[attribute_index];
                const unsigned char* encoded = compressed_
                    ? bytes.data() + columns[attribute_index] + std::uint64_t(i) * attribute.size
                    : bytes.data() + std::uint64_t(i) * stride_ + attribute.offset;
                if (&attribute == rgb) {
                    if (compressed_) {
                        const auto value = little_endian<std::uint64_t>(bytes.data() + rgb_column + std::uint64_t(i) * 8);
                        // Potree stores color as two 24-bit morton groups: the low byte of each
                        // channel in the first, the high byte in the second, i.e. a 16-bit
                        // channel. Values above 255 are divided by 256 for display (its own
                        // rule), so 8-bit data stored as v * 257 comes back unchanged.
                        const auto low_group = morton_rgb(value & 0x00FFFFFFull);
                        const auto high_group = morton_rgb((value >> 24) & 0x00FFFFFFull);
                        for (unsigned channel = 0; channel < 3; ++channel) {
                            const unsigned expanded = unsigned(low_group[channel]) | (unsigned(high_group[channel]) << 8);
                            point.color[channel] = float(expanded > 255u ? expanded / 256u : expanded) / 255.0f;
                        }
                    } else point.color = color_value(attribute, encoded);
                } else if (attribute.name == "intensity") {
                    if (attribute.type == "uint8") point.intensity = *encoded;
                    else if (attribute.type == "uint16") point.intensity = little_endian<std::uint16_t>(encoded);
                    else if (attribute.type == "float") point.intensity = little_endian<float>(encoded);
                    else throw std::runtime_error("unsupported Potree intensity type");
                } else if (attribute.name == "classification") {
                    if (attribute.type != "uint8" || attribute.elements != 1)
                        throw std::runtime_error("unsupported Potree classification type");
                    point.classification = *encoded;
                }
            }
            page.points.push_back(point);
        }
        return page;
    }

    std::string path_;
    std::vector<Attribute> attributes_;
    std::vector<Node> nodes_;
    easy3d::dvec3 scale_;
    easy3d::dvec3 offset_;
    easy3d::dvec3 minimum_;
    easy3d::dvec3 maximum_;
    easy3d::dvec3 origin_;
    double spacing_ = 0;
    bool compressed_ = false;
    bool has_colors_ = false;
    bool has_intensities_ = false;
    easy3d::vec2 intensity_range_{0, 1};
    std::size_t stride_ = 0;
    std::size_t encoded_stride_ = 0;
    std::vector<std::uint64_t> first_;
    std::uint64_t total_ = 0;
};

} // namespace

std::shared_ptr<CloudDocument> load_potree(const std::string& metadata_path) {
    std::ifstream input(metadata_path);
    if (!input)
        throw std::runtime_error("cannot open Potree metadata: " + metadata_path);
    json metadata;
    input >> metadata;
    if (metadata.at("version").get<std::string>() != "2.0")
        throw std::runtime_error("only Potree 2.0 metadata is supported");
    if (metadata.value("encoding", "DEFAULT") != "DEFAULT" &&
        metadata.value("encoding", "DEFAULT") != "UNCOMPRESSED" &&
        metadata.value("encoding", "DEFAULT") != "BROTLI")
        throw std::runtime_error("unsupported Potree encoding");
    const bool compressed = metadata.value("encoding", "DEFAULT") == "BROTLI";
    const auto attributes = read_attributes(metadata);
    easy3d::vec2 intensity_range(0, 1);
    for (const auto& attribute : attributes) {
        if (attribute.name != "intensity")
            continue;
        if (attribute.type == "uint8") intensity_range = easy3d::vec2(0, 255);
        else if (attribute.type == "uint16") intensity_range = easy3d::vec2(0, 65535);
        else if (attribute.type != "float")
            throw std::runtime_error("unsupported Potree intensity type");
    }
    if (metadata.contains("intensityRange")) {
        const auto& range = metadata.at("intensityRange");
        intensity_range.x = numeric(range, 0);
        intensity_range.y = numeric(range, 1);
        if (!std::isfinite(intensity_range.x) || !std::isfinite(intensity_range.y) ||
            intensity_range.y < intensity_range.x)
            throw std::runtime_error("invalid Potree intensity range");
    }
    const auto directory = metadata_path.substr(0, metadata_path.find_last_of("/\\") + 1);
    easy3d::dvec3 scale, offset, minimum, maximum;
    for (unsigned axis = 0; axis < 3; ++axis) {
        scale[axis] = numeric(metadata.at("scale"), axis);
        offset[axis] = numeric(metadata.at("offset"), axis);
        minimum[axis] = numeric(metadata.at("boundingBox").at("min"), axis);
        maximum[axis] = numeric(metadata.at("boundingBox").at("max"), axis);
        if (!std::isfinite(scale[axis]) || scale[axis] == 0 || !std::isfinite(offset[axis]) ||
            !std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis]) || maximum[axis] < minimum[axis])
            throw std::runtime_error("invalid Potree coordinates or scale");
    }
    const auto hierarchy = metadata.at("hierarchy");
    const auto first_chunk_size = hierarchy.at("firstChunkSize").get<std::size_t>();
    const auto depth = hierarchy.at("depth").get<unsigned>();
    const auto spacing = metadata.at("spacing").get<double>();
    if (first_chunk_size == 0 || first_chunk_size > max_page_bytes || depth > 32 ||
        !std::isfinite(spacing) || spacing <= 0)
        throw std::runtime_error("invalid Potree hierarchy metadata");
    HierarchyReader reader(directory + "hierarchy.bin", first_chunk_size, depth);
    auto nodes = reader.finish(minimum, maximum);
    for (auto& node : nodes) {
        bool has_children = false;
        for (const auto child : node.children)
            has_children = has_children || child != no_node;
        if (has_children && node.hierarchy.count != 0 && node.hierarchy.size == 0)
            node.hierarchy.count = 0;
    }
    auto store = std::make_shared<PotreeStore>(directory + "octree.bin", attributes, std::move(nodes),
                                              scale, offset, minimum, maximum, spacing, compressed,
                                              intensity_range);
    return std::make_shared<CloudDocument>(std::move(store), directory);
}

} // namespace cloudexpert
