get_filename_component(module ${CMAKE_CURRENT_SOURCE_DIR} NAME)

set(${module}_HEADERS
    Allocator.h
    Array.h
    Array.inl
    BSplineData.h
    BSplineData.inl
    BinaryNode.h
    DataStream.h
    DataStream.imp.h
    DataStream.imp.inl
    DataStream.inl
    FEMTree.Evaluation.inl
    FEMTree.Initialize.inl
    FEMTree.LevelSet.2D.inl
    FEMTree.LevelSet.3D.inl
    FEMTree.LevelSet.inl
    FEMTree.SortedTreeNodes.inl
    FEMTree.System.inl
    FEMTree.WeightedSamples.inl
    FEMTree.h
    FEMTree.inl
    Factor.h
    Geometry.h
    Geometry.inl
    MAT.h
    MAT.inl
    MarchingCubes.h
    MultiThreading.h
    MyAtomic.h
    MyExceptions.h
    MyMiscellany.h
    NestedVector.h
    PPolynomial.h
    PPolynomial.inl
    ParameterPack.h
    Ply.h
    Ply.inl
    PlyFile.h
    PlyFile.inl
    PointExtent.h
    PointExtent.inl
    Polynomial.h
    Polynomial.inl
    PreProcessor.h
    Rasterizer.h
    Rasterizer.inl
    Reconstructors.h
    Reconstructors.streams.h
    RegularGrid.h
    RegularGrid.inl
    RegularTree.h
    RegularTree.inl
    SparseMatrix.h
    SparseMatrix.inl
    SparseMatrixInterface.h
    SparseMatrixInterface.inl
    Streams.h
    VertexFactory.h
    VertexFactory.inl
    Window.h
    Window.inl
    )

set(${module}_SOURCES
    poisson.cpp
    )

add_3rdparty_module(3rd_${module} "${${module}_SOURCES}" "${${module}_HEADERS}")


if (NOT ${Easy3D_BUILD_SHARED_LIBS})
	install(TARGETS 3rd_${module}
			# IMPORTANT: Add the library to the "export-set"
			EXPORT Easy3DTargets
			LIBRARY DESTINATION "${Easy3D_INSTALL_LIB_DIR}" COMPONENT lib
			COMPONENT dev)
endif ()
