/** \cond LICENSE
 * Copyright (C) 2015 Liangliang Nan <liangliang.nan@gmail.com>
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

#include <easy3d/renderer/drawable.h>

#include <algorithm>
#include <cassert>
#include <limits>
#include <stdexcept>

#include <easy3d/core/model.h>
#include <easy3d/renderer/buffer.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/setting.h>
#include <easy3d/util/stop_watch.h>


namespace easy3d {

    namespace {
        void require_revision(const Drawable::BufferData &data) {
            if (data.revision == std::numeric_limits<std::size_t>::max())
                throw std::overflow_error("drawable buffer revision overflow");
        }

        void advance_revision(Drawable::BufferData &data) {
            require_revision(data);
            ++data.revision;
        }
    }

    float Drawable::impostor_radius(const Camera& camera, float diameter) {
        // Liangliang: this doesn't work when zooming puts the pivot in or behind the eye plane
        // return diameter * camera.world_pixel_ratio(camera.pivot_point()) * 0.5f;
        // Fixed on 2026-11-16:
        // Zooming can put the pivot in or behind the eye plane, where the world-per-pixel
        // ratio degenerates to zero. Nothing nearer than the near plane is visible, so that
        // depth is the floor: the radius must stay finite and positive on both backends.
        const float ratio = std::max(camera.world_pixel_ratio(camera.pivot_point()),
                                     camera.world_pixel_ratio(camera.position() +
                                                              camera.view_direction() * camera.z_near()));
        return diameter * ratio * 0.5f;
    }

    void Drawable::set_source_faces(const std::vector<int>& faces) {
        if (type() != DT_TRIANGLES)
            throw std::logic_error("face provenance requires triangle buffers");
        if (!realizing_)
            cpu_buffers();
        const auto count = (cpu_buffers_->indices.empty() ? cpu_buffers_->vertices.size()
                                                          : cpu_buffers_->indices.size()) / 3;
        if (!faces.empty() && faces.size() != count)
            throw std::invalid_argument("face provenance count does not match triangles");
        for (auto id : faces)
            if (id < -1)
                throw std::invalid_argument("invalid source face index");
        require_revision(*cpu_buffers_);
        cpu_buffers_->source_faces = faces;
        advance_revision(*cpu_buffers_);
    }

    const Drawable::BufferData& Drawable::cpu_buffers() {
        if (needs_realization_)
            realize_buffers();
        return *cpu_buffers_;
    }

    const Drawable::BufferData& Drawable::buffer_data() const {
        // Lazy realization of derived caches; see the note in the header.
        return const_cast<Drawable *>(this)->cpu_buffers();
    }

    void Drawable::realize_buffers() {
        if (realizing_)
            throw std::logic_error("recursive drawable realization");

        const bool has_source = model_ || update_func_;

        BufferData previous = *cpu_buffers_;
        const auto previous_vertices = num_vertices_;
        const auto previous_indices = num_indices_;
        const Box3 previous_bbox = bbox_;
        const std::vector<float> previous_highlights = highlight_strengths_;
        if (previous.revision == std::numeric_limits<std::size_t>::max())
            throw std::overflow_error("drawable buffer revision overflow");
        if (has_source) {
            *cpu_buffers_ = BufferData();
            cpu_buffers_->revision = previous.revision;
            num_vertices_ = num_indices_ = 0;
            bbox_.clear();
            reset_highlight_mask();
        }

        realizing_ = true;
        struct RealizationGuard {
            Drawable& drawable;
            ~RealizationGuard() { drawable.realizing_ = false; }
        } guard{*this};
        try {
            update_buffers_internal();
            needs_realization_ = false;
        } catch (...) {
            *cpu_buffers_ = std::move(previous);
            num_vertices_ = previous_vertices;
            num_indices_ = previous_indices;
            bbox_ = previous_bbox;
            highlight_strengths_ = std::move(previous_highlights);
            needs_realization_ = true;
            throw;
        }

        // The mask numbers the rendered primitives, not the vertices, so a new attribute layout (a
        // new coloring scheme) keeps the tint on the same points, lines or triangles. Only a rebuild
        // that changes the number of primitives (a topology edit, or a drawable narrowed to a part)
        // drops it, together with the geometry it described.
        const std::size_t stride = type() == DT_TRIANGLES ? 3 : type() == DT_LINES ? 2 : 1;
        const std::size_t primitives = (num_indices_ ? num_indices_ : num_vertices_) / stride;
        if (highlight_strengths_.empty() && !previous_highlights.empty() &&
            previous_highlights.size() == primitives) {
            require_revision(*cpu_buffers_);
            highlight_strengths_ = previous_highlights;
            advance_revision(*cpu_buffers_);
        }
    }

    Drawable::Drawable(const std::string &name, Model *model)
            : name_(name), model_(model), num_vertices_(0), num_indices_(0),
              needs_realization_(true), realizing_(false),
              update_func_(nullptr), manipulator_(nullptr) {
        cpu_buffers_.reset(new BufferData);
        material_ = Material(setting::material_ambient, setting::material_specular, setting::material_shininess);
    }


    Drawable::~Drawable() {
        clear();
    }


    void Drawable::set_model(Model *m) {
        if (model_ == m)
            return;
        model_ = m;
        needs_realization_ = true;
        if (!m)
            clear();
    }


    const Box3 &Drawable::bounding_box() const {
        if (model_)
            return model_->bounding_box();
        else
            return bbox_;
    }


    void Drawable::update() {
        if (model_ || update_func_)
            bbox_.clear();
        needs_realization_ = true;
    }


    void Drawable::clear() {
        if (cpu_buffers_) {
            const auto revision = cpu_buffers_->revision;
            *cpu_buffers_ = BufferData();
            cpu_buffers_->revision = revision;
            if (revision != std::numeric_limits<std::size_t>::max())
                advance_revision(*cpu_buffers_);
        }
        reset_highlight_mask();
        num_vertices_ = 0;
        num_indices_ = 0;
        needs_realization_ = true;
        bbox_.clear();
    }


    void Drawable::reset_highlight_mask() {
        highlight_strengths_.clear();
    }


    void Drawable::update_highlight_mask(const std::vector<float> &strengths) {
        if (!realizing_)
            cpu_buffers();
        const std::size_t stride = type() == DT_TRIANGLES ? 3 : type() == DT_LINES ? 2 : 1;
        const std::size_t base = num_indices_ ? num_indices_ : num_vertices_;
        const std::size_t primitives = base / stride;
        if (!strengths.empty()) {
            if (strengths.size() != primitives)
                throw std::invalid_argument("highlight mask must have one strength per rendered primitive");
            for (const float s : strengths)
                if (!(s >= 0.0f && s <= 1.0f))
                    throw std::invalid_argument("highlight strengths must lie in [0, 1]");
        }
        if (strengths == highlight_strengths_)
            return;
        require_revision(*cpu_buffers_);
        highlight_strengths_ = strengths;
        advance_revision(*cpu_buffers_);
    }


    void Drawable::disable_element_buffer() {
        require_revision(*cpu_buffers_);
        cpu_buffers_->indices.clear();
        cpu_buffers_->source_faces.clear();
        advance_revision(*cpu_buffers_);
        num_indices_ = 0;
        reset_highlight_mask();
    }


    void Drawable::update_buffers_internal() {
        if (!model_ && !update_func_)
            return;
        if (model_ && model_->points().empty()) {
            reset_highlight_mask();
            LOG_N_TIMES(3, WARNING) << "model has no valid geometry. " << COUNTER;
            return;
        }

        StopWatch w;
        if (update_func_)
            update_func_(model_, this);
        else
            buffer::update(model_, this);
        LOG_IF(w.elapsed_seconds() > 0.5, INFO) << "updating rendering buffers for drawable '" << name()
                                                << "' took " << w.time_string();
    }


    void Drawable::update_vertex_buffer(const std::vector<vec3> &vertices, bool /*dynamic*/) {
        require_revision(*cpu_buffers_);
        cpu_buffers_->vertices = vertices;
        cpu_buffers_->source_faces.clear();
        advance_revision(*cpu_buffers_);
        num_vertices_ = vertices.size();
        bbox_.clear();
        if (model_)
            bbox_ = model_->bounding_box();
        else
            for (const auto &p : vertices)
                bbox_.grow(p);
        needs_realization_ = false;
        reset_highlight_mask();
    }

    void Drawable::update_color_buffer(const std::vector<vec3> &colors, bool /*dynamic*/) {
        require_revision(*cpu_buffers_);
        cpu_buffers_->colors = colors;
        advance_revision(*cpu_buffers_);
    }

    void Drawable::update_normal_buffer(const std::vector<vec3> &normals, bool /*dynamic*/) {
        require_revision(*cpu_buffers_);
        cpu_buffers_->normals = normals;
        advance_revision(*cpu_buffers_);
    }

    void Drawable::update_texcoord_buffer(const std::vector<vec2> &texcoords, bool /*dynamic*/) {
        require_revision(*cpu_buffers_);
        cpu_buffers_->texcoords = texcoords;
        advance_revision(*cpu_buffers_);
    }

    void Drawable::update_element_buffer(const std::vector<unsigned int> &indices) {
        require_revision(*cpu_buffers_);
        cpu_buffers_->indices = indices;
        cpu_buffers_->source_faces.clear();
        num_indices_ = indices.size();
        advance_revision(*cpu_buffers_);
        reset_highlight_mask();
    }

    void Drawable::update_element_buffer(const std::vector< std::vector<unsigned int> > &indices) {
        assert(cpu_buffers_);

        if (type() == DT_POINTS) {
            LOG(WARNING) << "element buffer is not needed for PointsDrawable";
            return;
        }

        std::vector<unsigned int> elements;
        for (const auto& array : indices)
            elements.insert(elements.end(), array.begin(), array.end());

        update_element_buffer(elements);
    }




    Manipulator* Drawable::manipulator() {
        if (manipulator_)
            return manipulator_.get();
        else if (model_)
            return model_->manipulator();
        else
            return nullptr;
    }


    const Manipulator* Drawable::manipulator() const {
        if (manipulator_)
            return manipulator_.get();
        else if (model_)
            return model_->manipulator();
        else
            return nullptr;
    }


    mat4 Drawable::manipulated_matrix() const {
        if (manipulator_)
            return manipulator_->matrix();
        else if (model_ && model_->manipulator())
            return model_->manipulator()->matrix();
        else
            return mat4::identity();
    }

}
