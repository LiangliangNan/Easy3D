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

#include <easy3d/fileio/ply_reader_writer.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>

#include <cstring>
#include <unordered_map>


// This PLY reader/writer is based on rply. Here is a simple benchmark comparing various libraries for ply file i/o
// https://github.com/mhalber/ply_io_benchmark
// TODO: switch to msh_ply, or tinyply?
#include <3rd_party/rply/rply.h>


namespace easy3d {


    namespace io {

        // \cond

#define VERTEX  "vertex"
#define FACE    "face"
#define EDGE    "edge"


        std::string Element::property_statistics() const {
            std::string str;
            if (!vec3_properties.empty()) {
                str += "\n    [type]: vec3_properties";
                for (const auto &prop : vec3_properties)
                    str += ("\n         - [property name]: " + prop.name);
            }
            if (!vec2_properties.empty()) {
                str += "\n    [type]: vec2_properties";
                for (const auto &prop : vec2_properties)
                    str += ("\n         - [property name]: " + prop.name);
            }
            if (!float_properties.empty()) {
                str += "\n    [type]: float_properties";
                for (const auto &prop : float_properties)
                    str += ("\n         - [property name]: " + prop.name);
            }
            if (!int_properties.empty()) {
                str += "\n    [type]: int_properties";
                for (const auto &prop : int_properties)
                    str += ("\n         - [property name]: " + prop.name);
            }
            if (!float_list_properties.empty()) {
                str += "\n    [type]: float_list_properties";
                for (const auto &prop : float_list_properties)
                    str += ("\n         - [property name]: " + prop.name);
            }
            if (!int_list_properties.empty()) {
                str += "\n    [type]: int_list_properties";
                for (const auto &prop : int_list_properties)
                    str += ("\n         - [property name]: " + prop.name);
            }
            return str;
        }


        bool PlyWriter::write(
                const std::string &file_name,
                const std::vector<Element> &elements,
                const std::string &comment /* = "" */,
                bool binary /* = false */) {
            e_ply_storage_mode mode = PLY_DEFAULT;
            if (binary) {
                if (is_big_endian())
                    mode = PLY_BIG_ENDIAN;
                else
                    mode = PLY_LITTLE_ENDIAN;
            } else
                mode = PLY_ASCII;

            p_ply ply = ply_create(file_name.c_str(), mode, nullptr, 0, nullptr);
            if (!ply) {
                LOG(ERROR) << "failed to create ply file: " << file_name;
                return false;
            }

            if (!ply_add_comment(ply, "Saved by Easy3D (liangliang.nan@gmail.com)")) {
                LOG(ERROR) << "failed to add comment";
                ply_close(ply);
                return false;
            }
            if (!comment.empty() && !ply_add_comment(ply, comment.c_str())) {
                LOG(ERROR) << "failed to add comment: " << comment;
                ply_close(ply);
                return false;
            }

            // Liangliang: For most scenarios, the num of vertices in a face is small (i.e., in [0, 255]), and PLY_UCHAR
            // is enough. In case you want to store faces that have more than 256 vertices, you should choose PLY_UINT.
            e_ply_type length_type = PLY_UCHAR;
            bool length_type_warned = false;
            // warn the user if the number of vertices in a face is greater than 255
            for (const auto& e : elements) {
                if (e.name == FACE) {
                    for (const auto& property : e.int_list_properties) {
                        if (property.name == "vertex_indices") {
                            for (const auto& p : property) {
                                if (p.size() > 255) {
                                    length_type = PLY_UINT;
                                    if (!length_type_warned) {
                                        LOG(WARNING) << "a face has " << p.size()
                                                     << " vertices, thus the length field of the list property 'vertex_indices'"
                                                        " is set to PLY_UINT (this might not be recognized by other software)";
                                        length_type_warned = true;
                                    }
                                }
                            }
                            break;
                        }
                    }
                    break;
                }
            }

            for (const auto& e : elements) {
                const std::string &element_name = e.name;
                const std::size_t num = e.num_instances;

                // add elements
                if (!ply_add_element(ply, element_name.data(), static_cast<long>(num))) {
                    LOG(ERROR) << "failed to add element: " << element_name;
                    ply_close(ply);
                    return false;
                }

                //-------------------------------------------
                // add properties

                // int list properties
                for (const auto& property : e.int_list_properties) {
                    const std::string &name = property.name;
                    if (!ply_add_property(ply, name.data(), PLY_LIST, length_type, PLY_INT)) {
                        LOG(ERROR) << "failed to add int_list property '" << name << "' for element '" << element_name
                                   << "'";
                        ply_close(ply);
                        return false;
                    }
                }

                // float list properties
                for (const auto& property : e.float_list_properties) {
                    const std::string &name = property.name;
                    if (!ply_add_property(ply, name.data(), PLY_LIST, length_type, PLY_FLOAT)) {
                        LOG(ERROR) << "failed to add float_list property '" << name << "' for element '" << element_name
                                   << "'";
                        ply_close(ply);
                        return false;
                    }
                }

                // vector properties: vec3
                for (const auto& property : e.vec3_properties) {
                    const std::string &name = property.name;

                    std::string names[3];
                    if (name == "color") {
                        // save colors in unsigned char format (use "r", "g", "b" in case of float values in [0, 1])
                        names[0] = "red";
                        names[1] = "green";
                        names[2] = "blue";
                        for (const auto& n : names) {
                            if (!ply_add_property(ply, n.data(), PLY_UCHAR, length_type, PLY_UINT8)) {
                                LOG(ERROR) << "failed to add float property '" << n << "' for element '"
                                           << element_name << "'";
                                ply_close(ply);
                                return false;
                            }
                        }
                    } else {
                        if (name == "point") {
                            names[0] = "x";
                            names[1] = "y";
                            names[2] = "z";
                        } else if (name == "normal") {
                            names[0] = "nx";
                            names[1] = "ny";
                            names[2] = "nz";
                        } else {
                            names[0] = name + "_x";
                            names[1] = name + "_y";
                            names[2] = name + "_z";
                        }

                        for (const auto& n : names) {
                            if (!ply_add_property(ply, n.data(), PLY_FLOAT, length_type, PLY_FLOAT)) {
                                LOG(ERROR) << "failed to add float property '" << n << "' for element '"
                                           << element_name << "'";
                                ply_close(ply);
                                return false;
                            }
                        }
                    }
                }

                // vector properties: vec2
                for (const auto& property : e.vec2_properties) {
                    const std::string &name = property.name;

                    std::string names[2];
                    if (name == "texcoord") {
                        names[0] = "texcoord_x";
                        names[1] = "texcoord_y";
                    } else {
                        names[0] = name + "_x";
                        names[1] = name + "_y";
                    }

                    for (const auto& n : names) {
                        if (!ply_add_property(ply, n.data(), PLY_FLOAT, length_type, PLY_FLOAT)) {
                            LOG(ERROR) << "failed to add float property '" << n << "' for element '"
                                       << element_name << "'";
                            ply_close(ply);
                            return false;
                        }
                    }
                }

                for (const auto& property : e.float_properties) {
                    const std::string &name = property.name;
                    if (!ply_add_property(ply, name.data(), PLY_FLOAT, length_type, PLY_FLOAT)) {
                        LOG(ERROR) << "failed to add float property '" << name << "' for element '" << element_name
                                   << "'";
                        ply_close(ply);
                        return false;
                    }
                }

                for (const auto& property : e.int_properties) {
                    const std::string &name = property.name;
                    if (!ply_add_property(ply, name.data(), PLY_INT, length_type, PLY_INT)) {
                        LOG(ERROR) << "failed to add int property '" << name << "' for element '" << element_name
                                   << "'";
                        ply_close(ply);
                        return false;
                    }
                }
            }

            // write output header
            if (!ply_write_header(ply)) {
                LOG(ERROR) << "failed to write the ply header: " << file_name;
                ply_close(ply); // the other error paths close the file as well
                return false;
            }

            // ply_write() returns 0 if the value cannot be represented by the property's type (the
            // property cursor then does not advance, so the data no longer matches the header) or if
            // writing fails. Such an error must fail the save instead of producing a corrupt file.
            bool write_ok = true;
            auto put = [&ply, &write_ok](double value) {
                if (!ply_write(ply, value))
                    write_ok = false;
            };

            for (const auto& e : elements) {
                const std::size_t num = e.num_instances;

                for (std::size_t j = 0; j < num; ++j) {
                    for (const auto& property : e.int_list_properties) {
                        const std::vector<int> &values = property[j];
                        put(static_cast<double>(values.size()));
                        for (const auto& value : values)
                            put(value);
                    }

                    for (const auto& property : e.float_list_properties) {
                        const std::vector<float> &values = property[j];
                        put(static_cast<double>(values.size()));
                        for (const auto& value : values)
                            put(static_cast<double>(value));
                    }

                    for (const auto& property : e.vec3_properties) {
                        const vec3 &v = property[j];
                        const std::string &name = property.name;
                        if (name == "color") {
                            // save colors in unsigned char format. Colors outside [0, 1] (HDR colors, or
                            // values already scaled to 0..255) must be clamped: a value a uchar cannot
                            // hold makes ply_write() fail, and it would truncate the rest of the file.
                            auto to_byte = [](float c) {
                                return static_cast<double>(static_cast<unsigned char>(c <= 0.0f ? 0.0f : (c >= 1.0f ? 255.0f : c * 255.0f)));
                            };
                            put(to_byte(v.x));
                            put(to_byte(v.y));
                            put(to_byte(v.z));
                        }
                        else {
                            put(static_cast<double>(v.x));
                            put(static_cast<double>(v.y));
                            put(static_cast<double>(v.z));
                        }
                    }

                    for (const auto& property : e.vec2_properties) {
                        const vec2 &v = property[j];
                        put(static_cast<double>(v.x));
                        put(static_cast<double>(v.y));
                    }

                    for (const auto& property : e.float_properties) {
                        put(static_cast<double>(property[j]));
                    }

                    for (const auto& property : e.int_properties) {
                        put(static_cast<double>(property[j]));
                    }
                }
            }

            if (!write_ok) {
                LOG(ERROR) << "failed to write the ply data: " << file_name;
                ply_close(ply);
                return false;
            }

            // close up, we are done
            if (!ply_close(ply)) {
                LOG(ERROR) << "failed to close the ply file: " << file_name;
                return false;
            }

            return true;
        }


        PlyReader::~PlyReader() {
            for (auto prop : list_properties_)
                delete prop;
            list_properties_.clear();
            for (auto prop : value_properties_)
                delete prop;
            value_properties_.clear();
        }


        bool PlyReader::read(const std::string &file_name, std::vector<Element> &elements) {
            // a failed earlier call must not leave properties behind: they belong to another file and
            // would be published as part of this one (this object can serve several calls)
            for (auto prop : list_properties_) delete prop;
            list_properties_.clear();
            for (auto prop : value_properties_) delete prop;
            value_properties_.clear();
            element_order_.clear();

            p_ply ply = ply_open(file_name.c_str(), nullptr, 0, nullptr);
            if (!ply) {
                LOG(ERROR) << "failed to open ply file: " << file_name;
                return false;
            }

            if (!ply_read_header(ply)) {
                LOG(ERROR) << "failed to read ply header";
                ply_close(ply);
                return false;
            }

            // setup callbacks
            auto callback_value_property = [](p_ply_argument argument) -> int {
                long instance_index = 0; // the index of the current element instance
                ply_get_argument_element(argument, nullptr, &instance_index);

                ValueProperty *prop_ptr = nullptr;
                ply_get_argument_user_data(argument, (void **) (&prop_ptr), nullptr);

                auto &prop = *prop_ptr;
                prop[instance_index] = ply_get_argument_value(argument);

                return 1; // returns 1 if should continue processing file, 0 if should abort.
            };

            auto callback_list_property = [](p_ply_argument argument) -> int {
                long instance_index = 0; // the index of the current element instance
                ply_get_argument_element(argument, nullptr, &instance_index);

                long length = 0, value_index = 0;
                ply_get_argument_property(argument, nullptr, &length, &value_index);
                if (value_index < 0 || value_index >= length) {
                    return 1; // returns 1 if should continue processing file, 0 if should abort.
                }

                ListProperty *prop_ptr = nullptr;
                ply_get_argument_user_data(argument, (void **) (&prop_ptr), nullptr);

                auto &prop = *prop_ptr;
                auto &entry = prop[instance_index];
                if (entry.empty())
                    entry.resize(length);
                entry[value_index] = ply_get_argument_value(argument);

                return 1; // returns 1 if should continue processing file, 0 if should abort.
            };

            const std::ifstream::pos_type file_size = file_system::file_size(file_name);

            p_ply_element element = nullptr;
            /* iterate over all elements in input file */
            while ((element = ply_get_next_element(ply, element))) {
                long num_instances = 0;
                const char *element_name = nullptr;
                ply_get_element_info(element, &element_name, &num_instances);
                if (num_instances <= 0)
                    continue;

                // the counts come from the header and are used to allocate: an instance occupies at
                // least one byte, so a count larger than the file cannot be valid
                if (file_size > 0 && static_cast<std::uintmax_t>(num_instances) > static_cast<std::uintmax_t>(file_size)) {
                    LOG(ERROR) << "element '" << element_name << "' declares " << num_instances
                               << " instances, which cannot fit in the file: " << file_name;
                    ply_close(ply);
                    for (auto p : list_properties_) delete p;
                    list_properties_.clear();
                    for (auto p : value_properties_) delete p;
                    value_properties_.clear();
                    return false;
                }

                // remember the element order of the header
                element_order_.emplace_back(element_name, static_cast<std::size_t>(num_instances));

//                if (strcmp(element_name, VERTEX) && strcmp(element_name, FACE) && strcmp(element_name, EDGE)) {
//                    LOG(ERROR) << "unknown element: " << element_name << " (ignored)";
//                    continue;
//                }

                p_ply_property property = nullptr;
                /* iterate over all properties of current element */
                while ((property = ply_get_next_property(element, property))) {
                    const char *property_name = nullptr;
                    e_ply_type type, length_type, value_type;
                    ply_get_property_info(property, &property_name, &type, &length_type, &value_type);

//                    if (strcmp(element_name, VERTEX) && strcmp(element_name, FACE) && strcmp(element_name, EDGE)) {
//                        LOG(ERROR) << "property '" << property_name << "' on unknown element '" << element_name
//                                   << "' (ignored)";
//                        continue;
//                    }

                    // It is possible to save all properties as PLY_LIST of value type double. This allows me to use
                    // the same callback function to handle all the properties. But the performance is low. So I handle
                    // list properties and value properties separately.
                    if (type == PLY_LIST) {
                        auto prop = new ListProperty(element_name, property_name);
                        prop->orig_value_type = value_type;
                        prop->resize(num_instances);
                        list_properties_.push_back(prop);
                        if (!ply_set_read_cb(ply, element_name, property_name, callback_list_property, prop, 0)) {
                            LOG(ERROR) << "failed to set callback for list property '" << property_name
                                       << "' for element '" << element_name << "'";
                            delete prop;
                            list_properties_.pop_back();
                            ply_close(ply);
                            for (auto p : list_properties_) delete p;
                            list_properties_.clear();
                            for (auto p : value_properties_) delete p;
                            value_properties_.clear();
                            return false;
                        }
                    } else {
                        auto prop = new ValueProperty(element_name, property_name);
                        prop->orig_value_type = type;
                        prop->resize(num_instances);
                        value_properties_.push_back(prop);
                        if (!ply_set_read_cb(ply, element_name, property_name, callback_value_property, prop, 0)) {
                            LOG(ERROR) << "failed to set callback for property '" << property_name << "' for element '"
                                       << element_name << "'";
                            delete prop;
                            value_properties_.pop_back();
                            ply_close(ply);
                            for (auto p : list_properties_) delete p;
                            list_properties_.clear();
                            for (auto p : value_properties_) delete p;
                            value_properties_.clear();
                            return false;
                        }
                    }

                }
            }

            if (!ply_read(ply)) {
                LOG(ERROR) << "error occurred while parsing ply file";
                ply_close(ply);
                return false;
            }

            ply_close(ply);

            // create the elements
            collect_elements(elements);

            // cleaning
            for (auto prop : list_properties_) delete prop;
            list_properties_.clear();
            for (auto prop : value_properties_) delete prop;
            value_properties_.clear();

            // 'elements' is built from a hash map, so elements[0] is an arbitrary element (often
            // 'face'): success depends on the vertex element, which every supported file has
            for (const auto &e : elements) {
                if (e.name == VERTEX)
                    return e.num_instances > 0;
            }
            return !elements.empty();
        }


        std::size_t PlyReader::num_instances(const std::string &file_name, const std::string &name) {
            p_ply ply = ply_open(file_name.c_str(), nullptr, 0, nullptr);
            if (!ply) {
                LOG(ERROR) << "failed to open ply file: " << file_name;
                return 0;
            }

            if (!ply_read_header(ply)) {
                LOG(ERROR) << "failed to read ply header";
                ply_close(ply);
                return 0;
            }

            p_ply_element element = nullptr;
            /* iterate over all elements in input file */
            while ((element = ply_get_next_element(ply, element))) {
                long num_element = 0;
                const char *element_name = nullptr;
                ply_get_element_info(element, &element_name, &num_element);

                if (!strcmp(element_name, name.c_str())) {
                    if (num_element > 0) {
                        ply_close(ply);
                        return static_cast<std::size_t>(num_element);
                    }
                }
            }
            ply_close(ply);
            return 0;
        }


        namespace internal {

            template<typename VT_Input, typename VT_Output>
            inline void convert(const GenericProperty<VT_Input> &input, GenericProperty<VT_Output> &output) {
                output.resize(input.size());
                output.name = input.name;
                for (std::size_t i = 0; i < input.size(); ++i) {
                    output[i] = static_cast<VT_Output>(input[i]);
                }
            }

            template<typename VT_Input, typename VT_Output>
            inline void convert(const GenericProperty<std::vector<VT_Input> > &input,
                                GenericProperty<std::vector<VT_Output> > &output) {
                output.resize(input.size());
                output.name = input.name;
                for (std::size_t i = 0; i < input.size(); ++i) {
                    const auto &v_in = input[i];
                    auto &v_out = output[i];
                    v_out.resize(v_in.size());
                    for (std::size_t j = 0; j < v_in.size(); ++j)
                        v_out[j] = static_cast<VT_Output>(v_in[j]);
                }
            }


            template<typename PropertyT>
            inline bool
            extract_named_property(std::vector<PropertyT> &properties, PropertyT &wanted, const std::string &name) {
                for (auto it = properties.begin(); it != properties.end(); ++it) {
                    const PropertyT &property = *it;
                    if (property.name == name) {
                        wanted = property;
                        properties.erase(it);
                        return true;
                    }
                }
                return false;
            }

            template<typename PropertyT>
            inline bool extract_vector_property(std::vector<PropertyT> &properties,
                                                const std::string &x_name, const std::string &y_name,
                                                const std::string &z_name,
                                                Vec3Property &prop) {
                PropertyT x_coords, y_coords, z_coords;
                if (internal::extract_named_property(properties, x_coords, x_name) &&
                    internal::extract_named_property(properties, y_coords, y_name) &&
                    internal::extract_named_property(properties, z_coords, z_name)) {
                    std::size_t num = x_coords.size();
                    prop.resize(num);
                    for (std::size_t j = 0; j < num; ++j)
                        prop[j] = vec3(
                                static_cast<float>(x_coords[j]),
                                static_cast<float>(y_coords[j]),
                                static_cast<float>(z_coords[j])
                        );
                    return true;
                } else
                    return false;
            }

            template<typename PropertyT>
            inline bool extract_vector_property(std::vector<PropertyT> &properties,
                                                const std::string &x_name, const std::string &y_name,
                                                Vec2Property &prop) {
                PropertyT x_coords, y_coords;
                if (internal::extract_named_property(properties, x_coords, x_name) &&
                    internal::extract_named_property(properties, y_coords, y_name) ) {
                    std::size_t num = x_coords.size();
                    prop.resize(num);
                    for (std::size_t j = 0; j < num; ++j)
                        prop[j] = vec2(
                                static_cast<float>(x_coords[j]),
                                static_cast<float>(y_coords[j])
                        );
                    return true;
                } else
                    return false;
            }

        } // namespace internal


        void PlyReader::collect_elements(std::vector<Element> &elements) const {
            elements.clear();

            // create all the elements in the order they had in the header (read() records it; an
            // unordered map would make the element order arbitrary)
            for (const auto& element : element_order_)
                elements.emplace_back(Element(element.first, element.second));

            // elements the recorded order does not know (e.g., when this is called without read()) are
            // appended in the order the properties were read
            auto has_element = [&elements](const std::string &name) {
                for (const auto &e : elements) {
                    if (e.name == name)
                        return true;
                }
                return false;
            };
            for (auto prop : list_properties_) {
                if (!has_element(prop->element_name))
                    elements.emplace_back(Element(prop->element_name, prop->size()));
            }
            for (auto prop : value_properties_) {
                if (!has_element(prop->element_name))
                    elements.emplace_back(Element(prop->element_name, prop->size()));
            }

            // a mapping from element name to its pointer
            std::unordered_map<std::string, Element*> name_to_element;
            for (auto& element : elements)
                name_to_element[element.name] = &element;

            for (auto prop : list_properties_) {
                Element *element = name_to_element[prop->element_name];

                auto type = e_ply_type(prop->orig_value_type);
                if (type == PLY_FLOAT || type == PLY_DOUBLE || type == PLY_FLOAT32 || type == PLY_FLOAT64) {
                    FloatListProperty values;
                    internal::convert(*prop, values);
                    element->float_list_properties.push_back(values);
                } else { // must be one of the following integer types:
                    //       PLY_INT8, PLY_UINT8, PLY_INT16, PLY_UINT16, PLY_INT32, PLY_UINT32,
                    //       PLY_CHAR, PLY_UCHAR, PLY_SHORT, PLY_USHORT, PLY_INT, PLY_UINT
                    IntListProperty values;
                    internal::convert(*prop, values);
                    element->int_list_properties.push_back(values);
                }
            }

            for (auto prop : value_properties_) {
                Element *element = name_to_element[prop->element_name];

                auto type = e_ply_type(prop->orig_value_type);
                if (type == PLY_FLOAT || type == PLY_DOUBLE || type == PLY_FLOAT32 || type == PLY_FLOAT64) {
                    FloatProperty values;
                    internal::convert(*prop, values);
                    element->float_properties.push_back(values);
                } else { // must be one of the following integer types:
                    //       PLY_INT8, PLY_UINT8, PLY_INT16, PLY_UINT16, PLY_INT32, PLY_UINT32,
                    //       PLY_CHAR, PLY_UCHAR, PLY_SHORT, PLY_USHORT, PLY_INT, PLY_UINT
                    IntProperty values;
                    internal::convert(*prop, values);
                    element->int_properties.push_back(values);
                }
            }

            // extract some standard vec3 properties, e.g., points, normals, colors, texture coords
            for (auto &element : elements) {
                Vec3Property prop_point("point");
                if (internal::extract_vector_property(element.float_properties, "x", "y", "z", prop_point) ||
                    internal::extract_vector_property(element.float_properties, "X", "Y", "Z", prop_point)) {
                    element.vec3_properties.push_back(prop_point);
                }

                Vec2Property prop_texcoord("texcoord");
                if (internal::extract_vector_property(element.float_properties, "texcoord_x", "texcoord_y", prop_texcoord)) {
                    element.vec2_properties.push_back(prop_texcoord);
                }

                Vec3Property prop_normal("normal");
                if (internal::extract_vector_property(element.float_properties, "nx", "ny", "nz", prop_normal) ||
                    internal::extract_vector_property(element.float_properties, "normal_x", "normal_y", "normal_z", prop_normal)) {
                    element.vec3_properties.push_back(prop_normal);
                    // check if the normals are normalized
                    if (!prop_normal.empty()) {
                        const float len = length(prop_normal[0]);
                        LOG_IF(std::abs(1.0 - len) > epsilon<float>(), WARNING)
                                        << "normals (defined on element '" << element.name
                                        << "') not normalized (length of the first normal vector is " << len << ")";
                    }
                }

                Vec3Property prop_color("color");
                if (internal::extract_vector_property(element.float_properties, "r", "g", "b", prop_color))
                    element.vec3_properties.push_back(prop_color);
                else if (internal::extract_vector_property(element.int_properties, "red", "green", "blue", prop_color) ||
                         internal::extract_vector_property(element.int_properties, "diffuse_red", "diffuse_green",
                                                          "diffuse_blue", prop_color)) {
                    for (std::size_t i = 0; i < prop_color.size(); ++i)
                        prop_color[i] /= 255.0f;
                    element.vec3_properties.push_back(prop_color);
                }

                // "alpha" property is stored separately (if exists)
                FloatProperty prop_alpha("alpha");
                if (internal::extract_named_property(element.float_properties, prop_alpha, "a"))
                    element.float_properties.push_back(prop_alpha);

                else { // might be in Int format
                    IntProperty temp("alpha");
                    if (internal::extract_named_property(element.int_properties, temp, "alpha")) {
                        prop_alpha.resize(temp.size());
                        for (std::size_t i = 0; i < prop_alpha.size(); ++i)
                            prop_alpha[i] = static_cast<float>(temp[i]) / 255.0f;
                        element.float_properties.push_back(prop_alpha);
                    }
                }
            }
        }
        // \endcond

        bool is_big_endian() {
            const int i = 1;
            const char *p = reinterpret_cast<const char *>(&i);
            if (p[0] == 1) // Lowest address contains the least significant byte
                return false; // LITTLE_ENDIAN
            else
                return true; // BIG_ENDIAN
        }

    } // namespace io

} // namespace easy3d
