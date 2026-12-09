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

#ifndef EASY3D_RENDERER_DRAWABLE_H
#define EASY3D_RENDERER_DRAWABLE_H

#include <string>
#include <vector>
#include <memory>
#include <stdexcept>
#include <functional>

#include <easy3d/core/types.h>
#include <easy3d/renderer/state.h>

namespace easy3d {

    class Model;
    class Camera;
    class Manipulator;

    /**
     * \brief Base class for objects drawn as points, line segments, or triangles.
     * \class Drawable easy3d/renderer/drawable.h
     * \details A Drawable is an abstraction for "something that can be drawn", e.g., a point cloud, the surface
     *          of a mesh, the wireframe of a surface mesh, the vertices of a graph, the border of a polyhedral mesh.
     *          A drawable manages its rendering status and controls the upload of the data to the GPU.
     *          A drawable can live independently or be associated with a Model. A drawable is considered standalone
     *          if its associated \c Model is \c null.
     *          The rendering states of a drawable can be accessed/modified through the functions provided in its
     *          parent class State.
     * \sa State, Renderer, PointsDrawable, LinesDrawable, TrianglesDrawable, and LinesDrawable2D.
     */

    class Drawable : public State {
    public:
        /**
         * \brief Backend-neutral geometry and optional source-face provenance.
         * \details Every drawable owns this CPU snapshot. Buffer updates advance
         *      revision and invalidate source-face provenance tied to old geometry.
         *      A realized snapshot is self-consistent: each attribute is empty or one per vertex, indices
         *      address valid vertices, and only the attributes the coloring scheme fills are present.
         */
        struct BufferData {
            /// Uploaded vertex positions in drawable order.
            std::vector<vec3> vertices;
            /// Per-vertex normals.
            std::vector<vec3> normals;
            /// Per-vertex colors.
            std::vector<vec3> colors;
            /// Per-vertex texture coordinates.
            std::vector<vec2> texcoords;
            /// Optional indices into the vertex arrays.
            std::vector<unsigned int> indices;
            /// Original SurfaceMesh face index for each rendered triangle; -1 means unknown.
            std::vector<int> source_faces;
            /// Incremented whenever geometry or source-face provenance changes.
            std::size_t revision = 0;
        };

        /// \brief The type of the drawable.
        enum Type {
            DT_POINTS = 0x0000,     //!< Points drawable (GL_POINTS).
            DT_LINES = 0x0001,      //!< Lines drawable (GL_LINES).
            DT_TRIANGLES = 0x0004   //!< Triangles drawable (GL_TRIANGLES).
        };

    public:
        /**
         * \brief Constructor that initializes the drawable with a name and an optional model.
         * \param name The name of the drawable.
         * \param model The model to which the drawable is attached (can be nullptr).
         */
        explicit Drawable(const std::string &name = "unknown", Model *model = nullptr);

        /**
         * \brief Destructor.
         */
        ~Drawable() override;

        /**
         * \brief Returns the type of the drawable.
         * \return The type of the drawable.
         */
        virtual Type type() const = 0;

        /**
         * \brief Returns the name of the drawable.
         * \return The name of the drawable.
         */
        const std::string &name() const { return name_; }
        /**
         * \brief Sets the name of the drawable.
         * \param n The new name of the drawable.
         */
        void set_name(const std::string& n) { name_ = n; }

        /**
         * \brief Returns the model to which the drawable is attached.
         * \return The model to which the drawable is attached (can be nullptr).
         */
        Model *model() { return model_; }
        /**
         * \brief Returns the model to which the drawable is attached (const version).
         * \return The model to which the drawable is attached (can be nullptr).
         */
        const Model *model() const { return model_; }
        /**
         * \brief Sets the model to which the drawable is attached.
         * \param m The model to which the drawable is attached.
         */
        void set_model(Model *m);

        /**
         * \brief Returns the bounding box of the drawable.
         * \return The bounding box of the drawable.
         */
        const Box3 &bounding_box() const;

        /**
         * \brief Returns the state of the drawable.
         * \return The state of the drawable.
         */
        State& state() { return *this; }
        /**
         * \brief Returns the state of the drawable (const version).
         * \return The state of the drawable.
         */
        const State& state() const { return *this; }
        /**
         * \brief Sets the state of the drawable.
         * \param s The new state of the drawable.
         */
        void set_state(const State& s) { state() = s; }

        /// \name Buffer access and management
        /// @{

        /**
         * \brief Access the authoritative CPU-side buffer snapshot.
         * \return Current buffer data, refreshing it first when an update is pending.
         * \details A refresh realizes the drawable, so it replaces the whole snapshot.
         */
        const BufferData& cpu_buffers();

        /**
         * \brief Access a backend-neutral snapshot of the drawable buffers.
         * \return Current geometry, indices, provenance, and revision.
         * \details Pending model or callback updates are realized before returning. The lazy
         *      realization is logically const: it only refreshes derived caches. Drawables are always
         *      created as non-const objects, so this is safe, but it is not thread-safe.
         */
        const BufferData& buffer_data() const;

        /**
         * \brief Associate rendered triangles with source SurfaceMesh faces.
         * \param faces One source face index per rendered triangle, or an empty
         *        vector to clear the mapping. Use -1 for unknown provenance.
         * \throws std::logic_error unless this is a triangle drawable.
         * \throws std::invalid_argument if the count or an index is invalid.
         * \details Set this after uploading triangle geometry; geometry uploads
         *      invalidate the mapping.
         */
        void set_source_faces(const std::vector<int>& faces);

        /**
         * \brief Sets a per-primitive highlight strength in draw order.
         * \details Primitives are points, lines, or triangles in the order they are drawn, i.e., the element
         *      buffer order when one is used. A strength of 0 leaves the primitive untouched, a positive value
         *      mixes its final color toward setting::highlight_color.
         *      The mask is normally produced by buffer::update_highlight_mask(), either from the highlight property
         *      or as one contiguous interval (e.g. a hover aid or a preview); call this function directly only when
         *      you build the strengths yourself.
         * \param strengths One strength in [0, 1] per rendered primitive, or an empty vector to clear the highlight.
         * \throws std::invalid_argument if the count does not match the rendered primitives or a value is not in [0, 1].
         * \note A geometry upload clears the mask, but a rebuild (Drawable::update()) puts it back when the
         *      drawable keeps its number of primitives, so a new coloring scheme does not drop a selection.
         *      A set with a different number of primitives clears it.
         */
        void update_highlight_mask(const std::vector<float> &strengths);

        /**
         * \brief Returns the per-primitive highlight mask currently in use.
         * \return One strength in [0, 1] per rendered primitive in draw order, or an empty vector when nothing is
         *      highlighted. Save this vector to restore the mask after temporarily clearing it (e.g. while rendering
         *      a pick pass).
         */
        const std::vector<float> &highlight_mask() const { return highlight_strengths_; }

        /**
         * \brief Creates/Updates the vertex buffer.
         * \param vertices The new vertex data.
         * \param dynamic Whether the buffer is dynamic.
         * \details These setters fill the snapshot exactly as given and describe one upload. A model-backed
         *      drawable is prepared by buffer::update() from the model's properties instead, so use them for
         *      standalone drawables or inside an update function / update_buffers_internal() override.
         * \see buffer::update()
         */
        void update_vertex_buffer(const std::vector<vec3> &vertices, bool dynamic = false);
        /**
         * \brief Creates/Updates the color buffer.
         * \param colors The new color data.
         * \param dynamic Whether the buffer is dynamic.
         */
        void update_color_buffer(const std::vector<vec3> &colors, bool dynamic = false);
        /**
         * \brief Updates the normal buffer.
         * \param normals The new normal data.
         * \param dynamic Whether the buffer is dynamic.
         */
        void update_normal_buffer(const std::vector<vec3> &normals, bool dynamic = false);
        /**
         * \brief Updates the texture coordinate buffer.
         * \param texcoords The new texture coordinate data.
         * \param dynamic Whether the buffer is dynamic.
         */
        void update_texcoord_buffer(const std::vector<vec2> &texcoords, bool dynamic = false);
        /**
         * \brief Updates the element buffer.
         * \details Primitives like lines and triangles can be drawn with or without the element buffer.
         *  - With an element buffer: this can reduce the GPU memory consumption.
         *  - Without an element buffer: easier data transfer, but uses more GPU memory. In this case, vertices need to
         *    be in a correct order, like f1_v1, f1_v2, f1_v3, f2_v1, f2_v2, f2_v3... This requires the shared vertices
         *    to be duplicated in the vertex buffer.
         * \param elements The new element data.
         */
        void update_element_buffer(const std::vector<unsigned int> &elements);
        /**
         * \brief Updates the element buffer.
         * \details This is an overload of the above update_element_buffer() method.
         * \param elements The new element data.
         * \note Each entry must have 2 (for LinesDrawable) or 3 elements (for TrianglesDrawable).
         */
        void update_element_buffer(const std::vector< std::vector<unsigned int> > &elements);

        /**
         * \brief Disables the use of the element buffer.
         * \details This method should be used if existing vertex data is sufficient for rendering (may require
         *         duplicating vertex data). It clears the portable indices and resets the primitive counts and
         *         highlight mask; backends no longer cache native element buffers in the drawable.
         */
        void disable_element_buffer();

        /**
         * \brief Returns the number of vertices.
         * \return The number of vertices.
         */
        std::size_t num_vertices() const { return num_vertices_; }
        /**
         * \brief Return the number of indices in the element buffer.
         * \return Index count; zero when no element buffer is used.
         */
        std::size_t num_indices() const { return num_indices_; }

        ///@}

        /// \name Rendering
        ///@{

        /**
         * \brief Requests an update of the rendering buffers.
         * \details The geometry is realized lazily on the next portable-buffer access or draw, rebuilding the
         *      whole snapshot from the model and the coloring scheme (or the update function). This works for
         *      both standard drawables (no update function required) and drawables with an update function.
         *      Standard drawables include:
         *            - SurfaceMesh: "faces", "edges", "vertices", "borders", and "locks";
         *            - PointCloud: "vertices";
         *            - Graph: "edges", and "vertices",
         *            - PolyMesh: "faces:border" and "faces:interior".
         * \sa set_update_func(), Renderer::update()
         */
        void update();

        /**
         * \brief Sets the update function for the drawable.
         * \details The update function defines how a drawable updates its rendering buffers. It is required by only
         *      non-standard drawables for a special visualization purpose.
         *      Rendering buffers of standard drawables attached to a model can be automatically updated and do not
         *      require this function.
         *      For a subclassed drawable, you can also reimplement update_buffers_internal() for the same purpose.
         *      Such an override owns its generated attributes and must explicitly replace or clear them.
         *      The callback must not change the drawable's model, update function, or ownership.
         * \param func The update function.
         * \sa update(), Renderer::update().
         */
        void set_update_func(const std::function<void(Model*, Drawable*)>& func) { update_func_ = func; }

        ///@}

        /// \name Impostor sizing
        ///@{

        /**
         * \brief Computes the world-space radius of an impostor primitive.
         * \param camera Camera whose logical screen dimensions define world_pixel_ratio().
         * \param diameter Full impostor diameter in logical pixels (point_size()/line_width()).
         * \return World-space radius, diameter * world_pixel_ratio(pivot_point()) * 0.5, that
         *      projects to \p diameter logical pixels on both backends. Impostor radii are
         *      world-space quantities; the framebuffer viewport handles physical sizing.
         * \details Both backends derive their impostor size from this single formula:
         *      OpenGL uploads it as the \c sphere_radius/\c radius shader uniform, while
         *      Vulkan stores it in the draw command's point/line radius.
         * \sa PointsDrawable, LinesDrawable.
         */
        static float impostor_radius(const Camera& camera, float diameter);
        ///@}

        /// \name Manipulation
        ///@{
        /**
         * \brief Returns the manipulator attached to this drawable.
         * \details If the drawable is part of a model, it returns the model's manipulator.
         *          Returns nullptr if the drawable cannot be manipulated.
         * \return The manipulator attached to this drawable.
         */
        Manipulator* manipulator();
        /**
         * \brief Returns the manipulator attached to this drawable (const version).
         * \details If the drawable is part of a model, it returns the model's manipulator.
         *          Returns nullptr if the drawable cannot be manipulated.
         * \return The manipulator attached to this drawable.
         */
        const Manipulator* manipulator() const;

        /**
         * \brief Attaches a manipulator to this drawable.
         * \details This is used to manipulate a drawable that is not part of a model.
         * \param manip The manipulator to attach.
         */
        void set_manipulator(std::shared_ptr<Manipulator> manip) { manipulator_ = manip; }

        /**
         * \brief Returns the manipulation matrix.
         * \return The manipulation matrix.
         */
        mat4 manipulated_matrix() const;
        ///@}

    private:
        /**
         * \brief Rebuilds the whole snapshot through buffer::update() (or update_buffers_internal()), keeping the
         *      previous one and the pending state for a retry if preparation throws.
         */
        void realize_buffers();

    protected:
        // Rebuilds the whole snapshot from the model or the update function and recomputes the bounding box and
        // element counts. An override must leave a complete, self-consistent set behind (see buffer.h).
        virtual void update_buffers_internal();

        // Clears the portable snapshot and resets vertex/index counts and the bounding box.
        void clear();

        // Drops the per-primitive highlight mask. The geometry setters call it, because a mask is
        // only valid for the primitives of one upload; a rebuild puts the saved mask back when it
        // leaves the same number of primitives (see realize_buffers()).
        void reset_highlight_mask();

    protected:
        std::string name_;  //!< The name of the drawable.
        Model *model_;      //!< The model to which the drawable is attached.
        mutable Box3 bbox_;         //!< The bounding box of the drawable.

        mutable std::size_t num_vertices_;  //!< The number of vertices.
        mutable std::size_t num_indices_;   //!< The number of indices.

        mutable bool needs_realization_;    //!< Whether the snapshot must be rebuilt before the next access.

    private:
        mutable bool realizing_;            //!< Whether realization is in progress (rejects re-entry).

    protected:
        std::function<void(Model*, Drawable*)> update_func_;    //!< The update function.

        mutable std::vector<float> highlight_strengths_;  //!< Per-primitive strengths; empty = no mask.

        // drawables not attached to a model can also be manipulated
        std::shared_ptr<Manipulator> manipulator_;   //!< The manipulator for the drawable.
        std::unique_ptr<BufferData> cpu_buffers_;
    };

}


#endif  // EASY3D_RENDERER_DRAWABLE_H
