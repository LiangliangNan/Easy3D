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


#ifndef EASY3D_RENDERER_BUFFER_H
#define EASY3D_RENDERER_BUFFER_H


#include <easy3d/renderer/state.h>

#include <string>

namespace easy3d {

    class Model;
    class Graph;
    class PointCloud;
    class SurfaceMesh;
    class PolyMesh;
    class Drawable;
    class PointsDrawable;
    class LinesDrawable;
    class TrianglesDrawable;

    /**
     * \brief Functions for updating render buffers.
     * \namespace easy3d::buffer
     * \details This namespace owns buffer preparation: it reads a model together with the drawable's coloring
     *      scheme (State::Method, State::Location, and the property name) and writes the render buffers, so client
     *      code only chooses what to draw and never assembles attributes itself.
     *
     *      Every prepared set is self-consistent whatever the scheme:
     *          - positions, normals, colors, and texture coordinates are either empty or one per vertex;
     *          - indices address valid vertices; without an element buffer the vertices are already in drawing
     *            order (f1_v1, f1_v2, f1_v3, f2_v1, ...);
     *          - attributes the scheme does not fill are cleared, so switching the scheme (e.g. a per-face
     *            property, then a per-vertex one, then a uniform color) cannot leave data behind from the
     *            previous one;
     *          - the highlight mask numbers the rendered primitives, so it outlives a new attribute layout;
     *            only a set that changes the number of primitives (a topology edit, or a drawable narrowed
     *            to a part) clears it.
     *
     *      The scheme also fixes the vertex layout of a triangle drawable: a per-face property gives one vertex
     *      per face corner and no element buffer, while per-vertex properties and a uniform color share the mesh
     *      vertices and use the element buffer.
     */
    namespace buffer {

        /// \name The generic API for render buffer update
        //@{
        // -------------------------------------------------------------------------------------------------------------

        /**
         * \brief Prepare the render buffers of a drawable from a model, following its coloring scheme.
         * \details Fills what the scheme needs, clears what it does not, and rebuilds the highlight mask (see the
         *      namespace documentation). Drawable::update() and Renderer::update() call it automatically.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(Model* model, Drawable* drawable);

        /**
         * \brief Rebuild the highlight mask of a drawable from its highlight property.
         * \details The drawable's set_highlight_property() names a boolean property; true elements are mixed toward
         *      setting::highlight_color without changing the drawable's coloring. Faces of a triangle drawable are
         *      expanded to the triangles given by SurfaceMesh::face_property<std::pair<int, int> >("f:triangle_range"),
         *      points are taken in draw order. Call this after changing the property: it is cheap compared to
         *      update(), which rebuilds the whole rendering buffer. update() calls it as well.
         * \param model     The model.
         * \param drawable  The drawable. An empty highlight property clears the mask.
         * \param strength  The tint strength in [0, 1]; the default matches the selection mix.
         * \see void update_highlight_mask(Drawable* drawable, int first, int last, float strength = 0.8f);
         */
        void update_highlight_mask(Model* model, Drawable* drawable, float strength = 0.8f);

        /**
         * \brief Tint one contiguous interval of rendered primitives (e.g. a hover aid or a preview).
         * \details Builds the drawable's highlight mask with \p strength on rendered primitives
         *      [first, last] and 0 elsewhere. Primitives are points, lines, or triangles in draw order, the
         *      same numbering the fragment shaders see. A negative \p first, last < first, or first past the
         *      rendered primitive count clears the mask, and last is clamped to the last primitive.
         * \param drawable  The drawable, whose geometry must already be uploaded.
         * \param first     Index of the first rendered primitive to tint.
         * \param last      Index of the last rendered primitive to tint (inclusive).
         * \param strength  The tint strength in [0, 1]; the default matches the selection mix.
         * \attention For non-triangular surface meshes, all polygonal faces are internally triangulated for a
         *      unified rendering API, so the interval must be given on the rendered triangles. Convert a face range
         *      to a triangle range through the per-face SurfaceMesh::face_property<std::pair<int, int> >(
         *      "f:triangle_range").
         * \note A buffer update keeps the mask while the drawable draws the same number of primitives, so a
         *      new coloring scheme keeps the tint. A set with a different number (a topology edit, or a drawable
         *      narrowed to a part) clears it, and the caller must apply the interval again after the update.
         * \see void update_highlight_mask(Model* model, Drawable* drawable, float strength = 0.8f);
         */
        void update_highlight_mask(Drawable* drawable, int first, int last, float strength = 0.8f);
        //@}

        /// \name Render buffer update for PointCloud
        //@{
        // PointCloud -------------------------------------------------------------------------------------------------

        /**
         * \brief Update render buffers for the default "vertices" drawable of a point cloud.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(PointCloud* model, PointsDrawable* drawable);

        /**
         * \brief Update render buffers for a vector field defined on a point cloud.
         * \param model     The model.
         * \param drawable  The drawable.
         * \param field The name of the vector field.
         * \param scale The length scale of the vectors is w.r.t. (0.01 * radius) of the model's bounding sphere.
         */
        void update(PointCloud *model, LinesDrawable *drawable, const std::string& field, float scale);
        //@}


        /// \name Render buffer update for SurfaceMesh
        //@{
        // SurfaceMesh ------------------------------------------------------------------------------------------------

        /**
         * \brief Update render buffers for the default "vertices" drawable of a surface mesh.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
         void update(SurfaceMesh* model, PointsDrawable* drawable);

        /**
         * \brief Update render buffers for the default "edges" drawable of a surface mesh.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(SurfaceMesh* model, LinesDrawable* drawable);

        /**
         * \brief Update render buffers for the default "faces" drawable of a surface mesh.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(SurfaceMesh* model, TrianglesDrawable* drawable);

        /**
         * \brief Update render buffers for a vector field defined on a surface mesh.
         * \param model     The model.
         * \param drawable  The drawable for visualizing the vector field.
         * \param field The name of the vector field.
         * \param location The location where the vector field is defined.
         * \param scale The scale of the vector length w.r.t. half of the average edge length of the surface mesh.
         */
        void update(SurfaceMesh *model, LinesDrawable *drawable, const std::string& field, State::Location location, float scale);
        //@}


        /// \name Render buffer update for Graph
        //@{
        // Graph ------------------------------------------------------------------------------------------------------

        /**
         * \brief Update render buffers for the default "vertices" drawable of a graph.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(Graph* model, PointsDrawable* drawable);


        /**
         * \brief Update render buffers for the default "edges" drawable of a graph.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(Graph* model, LinesDrawable* drawable);
        //@}



        /// \name Render buffer update for PolyMesh
        //@{
        // PolyMesh ------------------------------------------------------------------------------------------------

        /**
         * \brief Update render buffers for the default "vertices" drawable of a polyhedral mesh.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(PolyMesh* model, PointsDrawable* drawable);

        /**
         * \brief Update render buffers for the default "edges" drawable of a polyhedral mesh.
         * Coloring determined by the drawable's coloring scheme.
         * \param model     The model.
         * \param drawable  The drawable.
         */
        void update(PolyMesh* model, LinesDrawable* drawable);

        /**
         * \brief Update render buffers for the default "faces" drawables of a polyhedral mesh.
         * \note Interior and boundary faces are rendered using two drawables. Thus, this function has an extra
         *      parameter to specify for which drawable the render buffers are to be updated.
         * \param model     The model.
         * \param drawable  The drawable.
         * \param border  \c true for the boundary drawable and \c false for the interior drawable.
         */
        void update(PolyMesh* model, TrianglesDrawable* drawable, bool border);

        /**
         * \brief Update render buffers for a vector field defined on a polyhedral mesh.
         * \param model     The model.
         * \param drawable  The drawable for visualizing the vector field.
         * \param field The name of the vector field.
         * \param location The location where the vector field is defined.
         * \param scale The scale of the vector length w.r.t. half of the average edge length of the polyhedral mesh.
         * \note Only the vector fields on border faces, border vertices, and border edges are supported.
         */
        void update(PolyMesh *model, LinesDrawable *drawable, const std::string& field, State::Location location, float scale);
        //@}

    }   // namespaces buffer

}   // namespaces easy3d


#endif  // EASY3D_RENDERER_BUFFER_H
