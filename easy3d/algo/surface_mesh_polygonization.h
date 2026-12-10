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


#ifndef EASY3D_ALGO_SURFACE_MESH_POLYGONIZATION_H
#define EASY3D_ALGO_SURFACE_MESH_POLYGONIZATION_H

#include <set>
#include <vector>

#include <easy3d/core/surface_mesh.h>


namespace easy3d {

    class SurfaceMeshBuilder;

    /**
     * \brief Merge connected coplanar faces into polygon faces.
     * \class SurfaceMeshPolygonization easy3d/algo/surface_mesh_polygonization.h
     * \details
     *      Faces are grouped into maximal edge-connected patches: two faces that share an edge belong to the same
     *      patch if the angle between their normals is smaller than the threshold passed to apply() (in degrees).
     *      Only neighboring faces are compared, so the normals inside a large patch can drift by more than the
     *      threshold. There is no global planarity test: with a large threshold, a face spans its whole boundary
     *      and only approximates the original geometry. Border edges and edges between different patches form the
     *      patch boundary.
     *
     *      The boundary contours of a patch become the faces of the result. This is the rule of PlaneMerger of
     *      PolyFit. A patch is handled in one of these ways:
     *      - Simple outer contours and no hole: each outer contour becomes one face, namely the contour itself.
     *        Such a face follows the contour, so it can be non-convex.
     *      - Holes: each hole is opened by two cuts between its contour and the outer contour, so the hole becomes
     *        an edge inside the patch plane and no vertex is created. A cut that would continue a boundary edge is
     *        rejected, because the two edges would meet in a straight corner; the limit is the same angle
     *        threshold that decides coplanarity.
     *      - A contour that touches itself, or a patch where no pair of cuts is found: the contours are first
     *        normalized by the CSG operators (easy3d/algo/tessellator.h) and then partitioned into convex polygons
     *        with PolygonPartition (Hertel-Mehlhorn). Vertices created where boundary segments cross are added to
     *        the mesh here. A part that repeats a vertex is split into simple cycles that share that vertex.
     *      - A patch whose boundary cannot be extracted or classified, or that fails above: its input faces are
     *        kept, because input faces are not necessarily convex.
     *
     *      In the third case the convex parts are coplanar neighbours that share edges. They are merged into one
     *      face before it is added, and the merge is repeated until no pair is left, so few parts remain. Two
     *      parts stay separate only where the union would touch itself or enclose no area.
     *
     *      Straight edges are removed. A vertex on the border of the model whose two border edges continue each
     *      other lies in the middle of a straight border edge, so it is left out of the patch contours. This is
     *      done only when each of its other edges is interior to the same patch: otherwise the vertex ends a fold,
     *      and leaving it out would cut the corner of the other patch. merge_colinear_edges() then removes the
     *      remaining straight vertices of valence 2.
     *
     *      Degenerate faces (see SurfaceMesh::is_degenerate()) enclose no area and are removed. Zero-area parts
     *      returned by the partition are skipped as well.
     *
     *      The mesh is rebuilt in place, so only the vertex positions survive (see apply()). Borders of the input
     *      stay borders; they are not stitched.
     */
    class SurfaceMeshPolygonization {
    public:

        /**
         * \brief Merges connected coplanar faces into polygon faces.
         * \details Every planar patch is replaced by the faces of its boundary contours (see the class
         *      documentation). The operation is repeated until the face count no longer decreases, and every pass
         *      ends by calling merge_colinear_edges() with the same \p angle_threshold.
         * \param mesh The input surface mesh, modified in place.
         * \param angle_threshold Two faces that share an edge are coplanar if the angle between their normals is
         *      smaller than \p angle_threshold (in degrees). A cut in a patch with holes must also turn away from
         *      the boundary edges it meets by at least \p angle_threshold.
         * \attention The mesh is rebuilt: only the vertex positions survive. Every other vertex, edge, face and
         *      model property (colors, normal vectors, labels, etc.) is discarded, and isolated vertices, e.g.,
         *      the interior vertices of a merged patch, are removed. Vertices can be duplicated to resolve
         *      non-manifold configurations, and vertices can be added where patch boundaries cross in the third
         *      case above. Normal vectors are not recomputed; call update_vertex_normals() and
         *      update_face_normals() if needed.
         * \attention A face is not always convex, because it follows its patch contour. The result has no face
         *      with a hole: a patch with holes is cut open, or split into convex polygons, or kept as its input
         *      faces.
         * \sa merge_colinear_edges()
         */
        void apply(SurfaceMesh *mesh, float angle_threshold = 1.0f);

        /**
         * \brief Removes valence-2 vertices whose incident edges are nearly collinear.
         * \details If the two halfedges incident to a valence-2 vertex (typically a boundary vertex) deviate from
         *      a straight line by less than \p angle_threshold, the vertex is removed and its two edges are
         *      joined. A vertex is kept if removing it would collapse an incident face to zero area or leave an
         *      incident face with fewer than three vertices. This function modifies the mesh in place and keeps
         *      all properties; deleted elements are collected at the end.
         * \param mesh The input surface mesh, modified in place.
         * \param angle_threshold Two halfedges sharing a vertex are considered collinear if their angle is smaller
         *      than \p angle_threshold (in degrees). The angle is measured between the halfedge leaving the vertex
         *      and the halfedge entering it, i.e., it is the turn angle, so a straight vertex has an angle of 0
         *      degrees.
         * \sa apply().
         */
        void merge_colinear_edges(SurfaceMesh *mesh, float angle_threshold = 1.0f);

    private:
        // One pass of apply(): enumerates the planar patches and replaces each of them by the faces of its boundary
        // contours, then calls merge_colinear_edges().
        void internal_apply(SurfaceMesh *mesh, float angle_threshold);

        typedef std::vector<SurfaceMesh::Halfedge> Loop;

        // collects the boundary halfedges of one patch into closed loops. Each halfedge is erased from the set as
        // soon as it is used.
        std::vector<Loop> extract_boundary_loop(const SurfaceMesh *mesh,
                                                SurfaceMesh::FaceProperty<int> patch_id,
                                                int patch, std::set<SurfaceMesh::Halfedge>& boundary_edges) const;

        // classifies the boundary loops of a planar patch by their orientation with respect to the patch normal:
        // loops enclosing patch material are "outers" (CCW), loops enclosing holes are "holes" (CW). Returns false
        // if a loop is degenerate, so the patch cannot be classified reliably.
        bool classify(const SurfaceMesh *mesh, const std::vector<Loop>& loops, const vec3& normal,
                      std::vector<Loop>& outers, std::vector<Loop>& holes) const;

        typedef std::vector<SurfaceMesh::Vertex> Contour;

        // the fallback for a patch whose contours cannot be used directly: the contours are normalized with the
        // CSG operators (tessellator.h), because PolygonPartition requires simple contours without
        // self-intersections or overlaps, and then partitioned into convex polygons. Returns polygons of builder
        // vertices; vertices created where boundary segments cross are added to the builder.
        std::vector<Contour> split_complex_contour(
                const std::vector<Contour> &outer_polys,   // outer boundaries, each in counter-clockwise order
                const std::vector<Contour> &hole_polys,    // holes, each in clockwise order
                const vec3 &normal,                        // the normal of the polygon
                const SurfaceMesh *mesh,
                SurfaceMeshBuilder &builder,
                const std::vector<SurfaceMesh::Vertex> &vertex_map) const;
    };

}

#endif  // EASY3D_ALGO_SURFACE_MESH_POLYGONIZATION_H
