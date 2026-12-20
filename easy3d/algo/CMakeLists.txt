set(module algo)
set(private_dependencies 3rd_poisson 3rd_ransac 3rd_kdtree 3rd_triangle 3rd_tetgen 3rd_polypartition 3rd_glutess 3rd_opcode)
set(public_dependencies easy3d::util easy3d::core easy3d::kdtree)

set(${module}_headers
        collider.h
        delaunay.h
        delaunay_2d.h
        delaunay_3d.h
        extrusion.h
        surface_mesh_geometry.h
        gaussian_noise.h
        graph_minimum_spanning_tree.h
        point_cloud_normals.h
        point_cloud_poisson_reconstruction.h
        point_cloud_ransac.h
        point_cloud_simplification.h
        polygon_partition.h
        surface_mesh_components.h
        surface_mesh_curvature.h
        surface_mesh_ambient_occlusion.h
        surface_mesh_enumerator.h
        surface_mesh_factory.h
        surface_mesh_fairing.h
        surface_mesh_features.h
        surface_mesh_geodesic.h
        surface_mesh_hole_filling.h
        surface_mesh_parameterization.h
        surface_mesh_polygonization.h
        surface_mesh_remeshing.h
        surface_mesh_sampler.h
        surface_mesh_simplification.h
        surface_mesh_smoothing.h
        surface_mesh_stitching.h
        surface_mesh_subdivision.h
        surface_mesh_tetrahedralization.h
        surface_mesh_topology.h
        surface_mesh_triangulation.h
        tessellator.h
        text_mesher.h
        triangle_mesh_kdtree.h
        )

set(${module}_sources
        collider.cpp
        delaunay.cpp
        delaunay_2d.cpp
        delaunay_3d.cpp
        extrusion.cpp
        surface_mesh_geometry.cpp
        gaussian_noise.cpp
        graph_minimum_spanning_tree.cpp
        point_cloud_normals.cpp
        point_cloud_poisson_reconstruction.cpp
        point_cloud_ransac.cpp
        point_cloud_simplification.cpp
        polygon_partition.cpp
        surface_mesh_components.cpp
        surface_mesh_curvature.cpp
        surface_mesh_ambient_occlusion.cpp
        surface_mesh_enumerator.cpp
        surface_mesh_factory.cpp
        surface_mesh_fairing.cpp
        surface_mesh_features.cpp
        surface_mesh_geodesic.cpp
        surface_mesh_hole_filling.cpp
        surface_mesh_parameterization.cpp
        surface_mesh_polygonization.cpp
        surface_mesh_remeshing.cpp
        surface_mesh_sampler.cpp
        surface_mesh_simplification.cpp
        surface_mesh_smoothing.cpp
        surface_mesh_stitching.cpp
        surface_mesh_subdivision.cpp
        surface_mesh_tetrahedralization.cpp
        surface_mesh_topology.cpp
        surface_mesh_triangulation.cpp
        tessellator.cpp
        text_mesher.cpp
        triangle_mesh_kdtree.cpp
        )

add_module(${module} "${${module}_headers}" "${${module}_sources}" "${private_dependencies}" "${public_dependencies}")
target_include_directories(easy3d_${module} PRIVATE ${Easy3D_THIRD_PARTY}/eigen ${Easy3D_THIRD_PARTY}/ransac)
# The Poisson reconstruction headers require C++17. Public headers remain C++11 compatible.
target_compile_features(easy3d_${module} PRIVATE cxx_std_17)

install_module(${module})