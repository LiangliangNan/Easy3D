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

#include <easy3d/algo/point_cloud_poisson_reconstruction.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include <easy3d/core/surface_mesh.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/stop_watch.h>

#include <3rd_party/poisson/PreProcessor.h>
#include <3rd_party/poisson/Reconstructors.h>
#include <3rd_party/poisson/MAT.h>

namespace PoissonRecon {

    template<typename Real>
    struct RGBColor {
        Real r, g, b;

        RGBColor(Real r_ = 0, Real g_ = 0, Real b_ = 0) : r(r_), g(g_), b(b_) {}

        RGBColor &operator+=(const RGBColor &c) {
            r += c.r, g += c.g, b += c.b;
            return *this;
        }

        RGBColor &operator-=(const RGBColor &c) {
            r -= c.r, g -= c.g, b -= c.b;
            return *this;
        }

        RGBColor &operator*=(Real s) {
            r *= s, g *= s, b *= s;
            return *this;
        }

        RGBColor &operator/=(Real s) {
            return operator*=(Real(1) / s);
        }

        RGBColor operator+(const RGBColor &c) const { return RGBColor(r + c.r, g + c.g, b + c.b); }

        RGBColor operator-(const RGBColor &c) const { return RGBColor(r - c.r, g - c.g, b - c.b); }

        RGBColor operator*(Real s) const { return RGBColor(r * s, g * s, b * s); }

        RGBColor operator/(Real s) const { return operator*(Real(1) / s); }
    };

    template<typename Real>
    struct Atomic<RGBColor<Real>> {
        static void Add(volatile RGBColor<Real> &a, const RGBColor<Real> &b) {
            Atomic<Real>::Add(a.r, b.r);
            Atomic<Real>::Add(a.g, b.g);
            Atomic<Real>::Add(a.b, b.b);
        }
    };
}


namespace easy3d {

    namespace {

        using Real = float;
        constexpr unsigned int Dim = 3;
        static constexpr unsigned int FEMSig = PoissonRecon::FEMDegreeAndBType<
                PoissonRecon::Reconstructor::Poisson::DefaultFEMDegree,
                PoissonRecon::Reconstructor::Poisson::DefaultFEMBoundary>::Signature;
        using FEMSigs = PoissonRecon::IsotropicUIntPack<Dim, FEMSig>;
        using Color = PoissonRecon::RGBColor<Real>;

        struct ReconVertex {
            vec3 point;
            float density;
            vec3 color;
        };

        // Reads points and normals directly from a point cloud.
        struct CloudSampleStream : public PoissonRecon::Reconstructor::InputOrientedSampleStream<Real, Dim> {
            CloudSampleStream(const std::vector<vec3> &points, const std::vector<vec3> &normals)
                    : _points(points), _normals(normals), _index(0) {}

            void reset() override { _index = 0; }

            bool read(PoissonRecon::Point<Real, Dim> &p, PoissonRecon::Point<Real, Dim> &n) override {
                if (_index >= _points.size())
                    return false;
                const vec3 &pp = _points[_index];
                const vec3 &nn = _normals[_index];
                p = PoissonRecon::Point<Real, Dim>(pp.x, pp.y, pp.z);
                n = PoissonRecon::Point<Real, Dim>(nn.x, nn.y, nn.z);
                ++_index;
                return true;
            }

        protected:
            const std::vector<vec3> &_points;
            const std::vector<vec3> &_normals;
            size_t _index;
        };

        // Reads points, normals and colors directly from a point cloud.
        struct CloudSampleWithColorStream : public PoissonRecon::Reconstructor::InputOrientedSampleStream<Real, Dim, Color> {
            CloudSampleWithColorStream(const std::vector<vec3> &points, const std::vector<vec3> &normals,
                                       const std::vector<vec3> &colors)
                    : _points(points), _normals(normals), _colors(colors), _index(0) {}

            void reset() override { _index = 0; }

            bool read(PoissonRecon::Point<Real, Dim> &p, PoissonRecon::Point<Real, Dim> &n,
                      Color &c) override {
                if (_index >= _points.size())
                    return false;
                const vec3 &pp = _points[_index];
                const vec3 &nn = _normals[_index];
                const vec3 &cc = _colors[_index];
                p = PoissonRecon::Point<Real, Dim>(pp.x, pp.y, pp.z);
                n = PoissonRecon::Point<Real, Dim>(nn.x, nn.y, nn.z);
                c = Color(cc.x, cc.y, cc.z);
                ++_index;
                return true;
            }

        protected:
            const std::vector<vec3> &_points;
            const std::vector<vec3> &_normals;
            const std::vector<vec3> &_colors;
            size_t _index;
        };

        // Collects the extracted vertices.
        struct ReconVertexStream : public PoissonRecon::Reconstructor::OutputLevelSetVertexStream<Real, Dim> {
            explicit ReconVertexStream(std::vector<ReconVertex> &vertices) : _vertices(vertices) {}

            size_t size() const override { return _vertices.size(); }

            size_t write(const PoissonRecon::Reconstructor::Position<Real, Dim> &p,
                         const PoissonRecon::Reconstructor::Gradient<Real, Dim> &,
                         const PoissonRecon::Reconstructor::Weight<Real> &w) override {
                ReconVertex v;
                v.point = vec3(p[0], p[1], p[2]);
                v.density = w;
                v.color = vec3(0.0f);
                _vertices.push_back(v);
                return _vertices.size() - 1;
            }

        protected:
            std::vector<ReconVertex> &_vertices;
        };

        // Collects the extracted vertices with colors.
        struct ReconVertexWithColorStream
                : public PoissonRecon::Reconstructor::OutputLevelSetVertexStream<Real, Dim, Color> {
            explicit ReconVertexWithColorStream(std::vector<ReconVertex> &vertices) : _vertices(vertices) {}

            size_t size() const override { return _vertices.size(); }

            size_t write(const PoissonRecon::Reconstructor::Position<Real, Dim> &p,
                         const PoissonRecon::Reconstructor::Gradient<Real, Dim> &,
                         const PoissonRecon::Reconstructor::Weight<Real> &w,
                         const Color &c) override {
                ReconVertex v;
                v.point = vec3(p[0], p[1], p[2]);
                v.density = w;
                v.color = vec3(c.r, c.g, c.b);
                _vertices.push_back(v);
                return _vertices.size() - 1;
            }

        protected:
            std::vector<ReconVertex> &_vertices;
        };

        // Collects the extracted faces.
        struct ReconFaceStream : public PoissonRecon::Reconstructor::OutputFaceStream<2> {
            std::vector<std::vector<PoissonRecon::node_index_type>> polygons;

            size_t size() const override { return polygons.size(); }

            size_t write(const PoissonRecon::Reconstructor::Face<2> &f) override {
                polygons.push_back(f);
                return polygons.size() - 1;
            }
        };

        template<bool HasColor>
        void reconstruct(const PointCloud *cloud,
                         const PoissonRecon::Reconstructor::Poisson::SolutionParameters<Real> &sParams,
                         const PoissonRecon::Reconstructor::LevelSetExtractionParameters &meParams,
                         std::vector<ReconVertex> &vertices,
                         std::vector<std::vector<PoissonRecon::node_index_type>> &polygons) {
            using Solver = PoissonRecon::Reconstructor::Poisson::Solver<Real, Dim, FEMSigs, Color>;
            using NoColorSolver = PoissonRecon::Reconstructor::Poisson::Solver<Real, Dim, FEMSigs>;
            using Implicit = PoissonRecon::Reconstructor::Implicit<Real, Dim, FEMSigs, Color>;
            using NoColorImplicit = PoissonRecon::Reconstructor::Implicit<Real, Dim, FEMSigs>;

            const std::vector<vec3> &points = cloud->points();
            auto normals = cloud->get_vertex_property<vec3>("v:normal");
            const std::vector<vec3> &normal_values = normals.vector();

            ReconFaceStream faceStream;
            if constexpr (HasColor) {
                auto colors = cloud->get_vertex_property<vec3>("v:color");
                const std::vector<vec3> &color_values = colors.vector();
                CloudSampleWithColorStream sampleStream(points, normal_values, color_values);
                std::unique_ptr<Implicit> implicit(Solver::Solve(sampleStream, sParams, Color()));
                ReconVertexWithColorStream vertexStream(vertices);
                implicit->extractLevelSet(vertexStream, faceStream, meParams);
            }
            else {
                CloudSampleStream sampleStream(points, normal_values);
                std::unique_ptr<NoColorImplicit> implicit(NoColorSolver::Solve(sampleStream, sParams));
                ReconVertexStream vertexStream(vertices);
                implicit->extractLevelSet(vertexStream, faceStream, meParams);
            }
            polygons = std::move(faceStream.polygons);
        }

        // ---------------------------------------------------------------------------------------------
        // Surface trimming (adapted from the SurfaceTrimmer tool of PoissonRecon).
        // ---------------------------------------------------------------------------------------------

        struct TrimVertex {
            PoissonRecon::Point<Real, Dim> point;
            Real value;
            vec3 color;
        };

        uint64_t trim_edge_key(int v1, int v2) {
            const uint32_t a = static_cast<uint32_t>(std::min(v1, v2));
            const uint32_t b = static_cast<uint32_t>(std::max(v1, v2));
            return (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
        }

        TrimVertex trim_interpolate(const TrimVertex &v1, const TrimVertex &v2, Real value) {
            const Real dx = (v1.value - value) / (v1.value - v2.value);
            TrimVertex v;
            v.point = v1.point * (Real(1) - dx) + v2.point * dx;
            v.value = value;
            v.color = v1.color * (Real(1) - dx) + v2.color * dx;
            return v;
        }

        void trim_split_polygon(const std::vector<int> &polygon,
                                std::vector<TrimVertex> &vertices,
                                std::vector<std::vector<int>> *ltPolygons,
                                std::vector<std::vector<int>> *gtPolygons,
                                std::vector<bool> *ltFlags,
                                std::vector<bool> *gtFlags,
                                std::unordered_map<uint64_t, int> &vertexTable,
                                Real trimValue) {
            const int sz = static_cast<int>(polygon.size());
            std::vector<bool> gt(sz);
            int gtCount = 0;
            for (int j = 0; j < sz; ++j) {
                gt[j] = vertices[polygon[j]].value > trimValue;
                if (gt[j])
                    ++gtCount;
            }
            if (gtCount == sz) {
                if (gtPolygons)
                    gtPolygons->push_back(polygon);
                if (gtFlags)
                    gtFlags->push_back(false);
            }
            else if (gtCount == 0) {
                if (ltPolygons)
                    ltPolygons->push_back(polygon);
                if (ltFlags)
                    ltFlags->push_back(false);
            }
            else {
                int start;
                for (start = 0; start < sz; ++start)
                    if (gt[start] && !gt[(start + sz - 1) % sz])
                        break;

                bool gtFlag = true;
                std::vector<int> poly;

                {
                    const int j1 = (start + sz - 1) % sz;
                    const int j2 = start;
                    const int v1 = polygon[j1], v2 = polygon[j2];
                    int vIdx;
                    auto iter = vertexTable.find(trim_edge_key(v1, v2));
                    if (iter == vertexTable.end()) {
                        vIdx = static_cast<int>(vertices.size());
                        vertexTable[trim_edge_key(v1, v2)] = vIdx;
                        vertices.push_back(trim_interpolate(vertices[v1], vertices[v2], trimValue));
                    }
                    else
                        vIdx = iter->second;
                    poly.push_back(vIdx);
                }

                for (int _j = 0; _j <= sz; ++_j) {
                    const int j1 = (_j + start + sz - 1) % sz;
                    const int j2 = (_j + start) % sz;
                    const int v1 = polygon[j1], v2 = polygon[j2];
                    if (gt[j2] == gtFlag)
                        poly.push_back(v2);
                    else {
                        int vIdx;
                        auto iter = vertexTable.find(trim_edge_key(v1, v2));
                        if (iter == vertexTable.end()) {
                            vIdx = static_cast<int>(vertices.size());
                            vertexTable[trim_edge_key(v1, v2)] = vIdx;
                            vertices.push_back(trim_interpolate(vertices[v1], vertices[v2], trimValue));
                        }
                        else
                            vIdx = iter->second;
                        poly.push_back(vIdx);
                        if (gtFlag) {
                            if (gtPolygons)
                                gtPolygons->push_back(poly);
                            if (ltFlags)
                                ltFlags->push_back(true);
                        }
                        else {
                            if (ltPolygons)
                                ltPolygons->push_back(poly);
                            if (gtFlags)
                                gtFlags->push_back(true);
                        }
                        poly.clear();
                        poly.push_back(vIdx);
                        poly.push_back(v2);
                        gtFlag = !gtFlag;
                    }
                }
            }
        }

        double trim_triangle_area(const PoissonRecon::Point<Real, Dim> &v1,
                                  const PoissonRecon::Point<Real, Dim> &v2,
                                  const PoissonRecon::Point<Real, Dim> &v3) {
            return static_cast<double>(PoissonRecon::Area(v1, v2, v3));
        }

        double trim_polygon_area(const std::vector<TrimVertex> &vertices, const std::vector<int> &polygon) {
            if (polygon.size() < 3)
                return 0.0;
            if (polygon.size() == 3)
                return trim_triangle_area(vertices[polygon[0]].point, vertices[polygon[1]].point,
                                          vertices[polygon[2]].point);
            PoissonRecon::Point<Real, Dim> center;
            for (int idx : polygon)
                center += vertices[idx].point;
            center /= static_cast<Real>(polygon.size());
            double area = 0.0;
            for (size_t i = 0; i < polygon.size(); ++i)
                area += trim_triangle_area(center, vertices[polygon[i]].point,
                                           vertices[polygon[(i + 1) % polygon.size()]].point);
            return area;
        }

        void trim_triangulate(const std::vector<TrimVertex> &vertices,
                              const std::vector<std::vector<int>> &polygons,
                              std::vector<std::vector<int>> &triangles) {
            triangles.clear();
            for (const auto &polygon : polygons) {
                if (polygon.size() > 3) {
                    std::vector<PoissonRecon::Point<Real, Dim>> points(polygon.size());
                    for (size_t j = 0; j < polygon.size(); ++j)
                        points[j] = vertices[polygon[j]].point;
                    const auto tris = PoissonRecon::MinimalAreaTriangulation<int, Real, Dim>(
                            (ConstPointer(PoissonRecon::Point<Real, Dim>))(points.data()), points.size());
                    for (const auto &tri : tris) {
                        std::vector<int> triangle(3);
                        for (int k = 0; k < 3; ++k)
                            triangle[k] = polygon[tri.idx[k]];
                        triangles.push_back(triangle);
                    }
                }
                else if (polygon.size() == 3)
                    triangles.push_back(polygon);
            }
        }

        void trim_connected_components(const std::vector<std::vector<int>> &polygons,
                                       std::vector<std::vector<int>> &components) {
            std::vector<int> polygonRoots(polygons.size());
            for (size_t i = 0; i < polygons.size(); ++i)
                polygonRoots[i] = static_cast<int>(i);
            std::unordered_map<uint64_t, int> edgeTable;
            for (size_t i = 0; i < polygons.size(); ++i) {
                const int sz = static_cast<int>(polygons[i].size());
                for (int j = 0; j < sz; ++j) {
                    const int j1 = j, j2 = (j + 1) % sz;
                    const int v1 = polygons[i][j1], v2 = polygons[i][j2];
                    const uint64_t eKey = trim_edge_key(v1, v2);
                    auto iter = edgeTable.find(eKey);
                    if (iter == edgeTable.end())
                        edgeTable[eKey] = static_cast<int>(i);
                    else {
                        int p = iter->second;
                        while (polygonRoots[p] != p) {
                            const int temp = polygonRoots[p];
                            polygonRoots[p] = static_cast<int>(i);
                            p = temp;
                        }
                        polygonRoots[p] = static_cast<int>(i);
                    }
                }
            }
            for (size_t i = 0; i < polygonRoots.size(); ++i) {
                int p = static_cast<int>(i);
                while (polygonRoots[p] != p)
                    p = polygonRoots[p];
                const int root = p;
                p = static_cast<int>(i);
                while (polygonRoots[p] != p) {
                    const int temp = polygonRoots[p];
                    polygonRoots[p] = root;
                    p = temp;
                }
            }
            int cCount = 0;
            std::unordered_map<int, int> vMap;
            for (int i = 0; i < static_cast<int>(polygonRoots.size()); ++i) {
                if (polygonRoots[i] == i)
                    vMap[i] = cCount++;
            }
            components.resize(cCount);
            for (int i = 0; i < static_cast<int>(polygonRoots.size()); ++i)
                components[vMap[polygonRoots[i]]].push_back(i);
        }

        void trim_remove_hanging_vertices(std::vector<TrimVertex> &vertices,
                                          std::vector<std::vector<int>> &polygons) {
            std::unordered_map<int, int> vMap;
            std::vector<bool> vertexFlags(vertices.size(), false);
            for (const auto &polygon : polygons)
                for (int idx : polygon)
                    vertexFlags[idx] = true;
            int vCount = 0;
            for (int i = 0; i < static_cast<int>(vertices.size()); ++i)
                if (vertexFlags[i])
                    vMap[i] = vCount++;
            for (auto &polygon : polygons)
                for (int &idx : polygon)
                    idx = vMap[idx];

            std::vector<TrimVertex> kept(vCount);
            for (int i = 0; i < static_cast<int>(vertices.size()); ++i)
                if (vertexFlags[i])
                    kept[vMap[i]] = vertices[i];
            vertices = std::move(kept);
        }

        void trim_mesh(std::vector<TrimVertex> &vertices,
                       std::vector<std::vector<int>> &polygons,
                       Real trim_value,
                       Real area_ratio,
                       bool triangulate) {
            std::unordered_map<uint64_t, int> vertexTable;
            std::vector<std::vector<int>> ltPolygons, gtPolygons;
            std::vector<bool> ltFlags, gtFlags;

            for (const auto &polygon : polygons)
                trim_split_polygon(polygon, vertices, &ltPolygons, &gtPolygons, &ltFlags, &gtFlags,
                                   vertexTable, trim_value);

            if (area_ratio > 0) {
                std::vector<std::vector<int>> _ltPolygons, _gtPolygons;
                std::vector<std::vector<int>> ltComponents, gtComponents;
                trim_connected_components(ltPolygons, ltComponents);
                trim_connected_components(gtPolygons, gtComponents);
                std::vector<double> ltAreas(ltComponents.size(), 0.0), gtAreas(gtComponents.size(), 0.0);
                std::vector<bool> ltComponentFlags(ltComponents.size(), false),
                        gtComponentFlags(gtComponents.size(), false);
                double area = 0.0;
                for (size_t i = 0; i < ltComponents.size(); ++i) {
                    for (int polyIdx : ltComponents[i]) {
                        ltAreas[i] += trim_polygon_area(vertices, ltPolygons[polyIdx]);
                        ltComponentFlags[i] = ltComponentFlags[i] || ltFlags[polyIdx];
                    }
                    area += ltAreas[i];
                }
                for (size_t i = 0; i < gtComponents.size(); ++i) {
                    for (int polyIdx : gtComponents[i]) {
                        gtAreas[i] += trim_polygon_area(vertices, gtPolygons[polyIdx]);
                        gtComponentFlags[i] = gtComponentFlags[i] || gtFlags[polyIdx];
                    }
                    area += gtAreas[i];
                }
                for (size_t i = 0; i < ltComponents.size(); ++i) {
                    const bool flip = ltAreas[i] < area * area_ratio && ltComponentFlags[i];
                    for (int polyIdx : ltComponents[i])
                        (flip ? _gtPolygons : _ltPolygons).push_back(ltPolygons[polyIdx]);
                }
                for (size_t i = 0; i < gtComponents.size(); ++i) {
                    const bool flip = gtAreas[i] < area * area_ratio && gtComponentFlags[i];
                    for (int polyIdx : gtComponents[i])
                        (flip ? _ltPolygons : _gtPolygons).push_back(gtPolygons[polyIdx]);
                }
                ltPolygons = std::move(_ltPolygons);
                gtPolygons = std::move(_gtPolygons);
            }

            if (triangulate) {
                std::vector<std::vector<int>> triangles;
                trim_triangulate(vertices, ltPolygons, triangles);
                ltPolygons = std::move(triangles);
                trim_triangulate(vertices, gtPolygons, triangles);
                gtPolygons = std::move(triangles);
            }

            trim_remove_hanging_vertices(vertices, gtPolygons);
            polygons = std::move(gtPolygons);
        }

    } // namespace


    PoissonReconstruction::PoissonReconstruction()
            : depth_(8), samples_per_node_(1.0f), triangulate_mesh_(true) {
        // other default parameters
        full_depth_ = 5;
        base_depth_ = 0;
        scale_ = 1.1f;
        pointWeight_ = 4.0f;
        gsIter_ = 8;

        verbose_ = false;
    }

    PoissonReconstruction::~PoissonReconstruction() = default;

    std::shared_ptr<SurfaceMesh>
    PoissonReconstruction::apply(const PointCloud *cloud, const std::string &density_attr_name) const {
        if (!cloud) {
            LOG(ERROR) << "nullptr point cloud";
            return nullptr;
        }

        if (cloud->n_vertices() == 0) {
            LOG(ERROR) << "empty point cloud";
            return nullptr;
        }

        PointCloud::VertexProperty<vec3> normals = cloud->get_vertex_property<vec3>("v:normal");
        if (!normals) {
            LOG(ERROR) << "normal information not exist for Poisson surface reconstruction method";
            return nullptr;
        }

        LOG(INFO) << "Screened Poisson Reconstruction (V" << ADAPTIVE_SOLVERS_VERSION << ")";
        StopWatch w;

        PoissonRecon::Reconstructor::Poisson::SolutionParameters<Real> sParams;
        sParams.verbose = verbose_;
        sParams.scale = scale_;
        sParams.samplesPerNode = samples_per_node_;
        sParams.pointWeight = pointWeight_;
        sParams.depth = static_cast<unsigned int>(std::max(depth_, 0));
        sParams.solveDepth = sParams.depth;
        sParams.fullDepth = static_cast<unsigned int>(std::max(full_depth_, 0));
        sParams.kernelDepth = sParams.depth > 2 ? sParams.depth - 2 : 0;
        sParams.iters = static_cast<unsigned int>(std::max(gsIter_, 0));
        sParams.cgSolverAccuracy = 1e-3f;
        sParams.baseDepth = base_depth_ > 0
                            ? static_cast<unsigned int>(base_depth_)
                            : static_cast<unsigned int>(-1);
        sParams.alignDir = Dim - 1;

        PoissonRecon::Reconstructor::LevelSetExtractionParameters meParams;
        meParams.linearFit = false;
        meParams.outputGradients = false;
        meParams.forceManifold = true;
        meParams.polygonMesh = !triangulate_mesh_;
        meParams.gridCoordinates = false;
        meParams.outputDensity = true;
        meParams.verbose = verbose_;

        std::vector<ReconVertex> vertices;
        std::vector<std::vector<PoissonRecon::node_index_type>> polygons;
        PointCloud::VertexProperty<vec3> colors = cloud->get_vertex_property<vec3>("v:color");
        const bool has_colors = static_cast<bool>(colors);
        if (has_colors)
            reconstruct<true>(cloud, sParams, meParams, vertices, polygons);
        else
            reconstruct<false>(cloud, sParams, meParams, vertices, polygons);

        if (polygons.empty()) {
            LOG(ERROR) << "reconstructed mesh has 0 facet";
            return nullptr;
        }

        auto result = std::make_shared<SurfaceMesh>();
        SurfaceMesh::VertexProperty<float> density = result->add_vertex_property<float>(density_attr_name);
        SurfaceMesh::VertexProperty<vec3> color;
        if (has_colors)
            color = result->add_vertex_property<vec3>("v:color");

        std::vector<SurfaceMesh::Vertex> all_vertices;
        all_vertices.reserve(vertices.size());
        float min_density = std::numeric_limits<float>::max();
        float max_density = -std::numeric_limits<float>::max();
        int non_finite_density = 0;
        for (const auto &v : vertices) {
            SurfaceMesh::Vertex vv = result->add_vertex(v.point);
            all_vertices.push_back(vv);
            float density_value = v.density;
            if (!std::isfinite(density_value)) {
                density_value = 1.0f;
                ++non_finite_density;
            }
            density[vv] = density_value;
            min_density = std::min(min_density, density_value);
            max_density = std::max(max_density, density_value);
            if (has_colors)
                color[vv] = v.color;
        }
        if (non_finite_density > 0)
            LOG(WARNING) << "replaced " << non_finite_density << " non-finite density values";

        for (const auto &poly : polygons) {
            std::vector<SurfaceMesh::Vertex> face_vts;
            face_vts.reserve(poly.size());
            for (auto idx : poly) {
                if (idx >= all_vertices.size())
                    continue;
                face_vts.push_back(all_vertices[static_cast<size_t>(idx)]);
            }
            if (face_vts.size() >= 3)
                result->add_face(face_vts);
        }
        if (result->n_faces() == 0) {
            LOG(ERROR) << "reconstructed mesh has 0 facet";
            return nullptr;
        }

        LOG(INFO) << "vertex property '" << density_attr_name << "' added with range ["
                  << min_density << ", " << max_density << "]";
        if (has_colors)
            LOG(INFO) << "vertex property 'v:color' added.";

        const std::string &file_name = file_system::name_less_extension(cloud->name()) + "_Poisson.ply";
        result->set_name(file_name);
        LOG(INFO) << "total reconstruction time: " << w.time_string();

        return result;
    }


    std::shared_ptr<SurfaceMesh> PoissonReconstruction::trim(
            SurfaceMesh *mesh,
            float trim_value,
            float area_ratio,
            bool triangulate,
            const std::string &density_attr_name) {
        if (!mesh)
            return nullptr;

        auto density = mesh->get_vertex_property<float>(density_attr_name);
        if (!density) {
            LOG(ERROR) << "density is not available";
            return nullptr;
        }

        auto color = mesh->get_vertex_property<vec3>("v:color");
        const bool has_color = static_cast<bool>(color);

        std::vector<TrimVertex> vertices;
        std::vector<std::vector<int>> polygons;

        // faces refer to vertices by handle, which only equals the position in 'vertices' on a mesh without
        // uncollected garbage, so translate the handles explicitly
        auto points = mesh->get_vertex_property<vec3>("v:point");
        std::vector<int> vertex_index(mesh->vertices_size(), -1);
        for (auto vv : mesh->vertices()) {
            const vec3 &p = points[vv];
            TrimVertex v;
            v.point = PoissonRecon::Point<Real, Dim>(p.x, p.y, p.z);
            v.value = density[vv];
            v.color = has_color ? color[vv] : vec3(0.0f);
            vertex_index[vv.idx()] = static_cast<int>(vertices.size());
            vertices.push_back(v);
        }

        for (auto f : mesh->faces()) {
            std::vector<int> plg;
            SurfaceMesh::VertexAroundFaceCirculator cir(mesh, f);
            SurfaceMesh::VertexAroundFaceCirculator end = cir;
            do {
                int id = vertex_index[(*cir).idx()];
                plg.push_back(id);
                ++cir;
            } while (cir != end);
            polygons.push_back(plg);
        }

        LOG(INFO) << "Surface Trimmer (V" << ADAPTIVE_SOLVERS_VERSION << ")";
        trim_mesh(vertices, polygons, Real(trim_value), Real(area_ratio), triangulate);

        //////////////////////////////////////////////////////////////////////////

        auto trimmed_mesh = std::make_shared<SurfaceMesh>();
        const std::string &file_name = file_system::name_less_extension(mesh->name()) + "_trimmed.ply";
        trimmed_mesh->set_name(file_name);

        density = trimmed_mesh->add_vertex_property<float>(density_attr_name);
        if (has_color)
            color = trimmed_mesh->add_vertex_property<vec3>("v:color");

        std::vector<SurfaceMesh::Vertex> all_vertices;
        all_vertices.reserve(vertices.size());
        for (const auto &vert : vertices) {
            const PoissonRecon::Point<Real, Dim> &pt = vert.point;
            SurfaceMesh::Vertex v = trimmed_mesh->add_vertex(vec3(pt.coords[0], pt.coords[1], pt.coords[2]));
            all_vertices.push_back(v);
            density[v] = vert.value;

            if (has_color)
                color[v] = vert.color;
        }

        for (const auto &plg : polygons) {
            std::vector<SurfaceMesh::Vertex> face_vts;
            face_vts.reserve(plg.size());
            for (auto idx : plg) {
                if (idx >= 0 && idx < static_cast<int>(all_vertices.size()))
                    face_vts.push_back(all_vertices[static_cast<size_t>(idx)]);
            }
            if (face_vts.size() >= 3)
                trimmed_mesh->add_face(face_vts);
        }

        return trimmed_mesh;
    }

} // namespace easy3d
