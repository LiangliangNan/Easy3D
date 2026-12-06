set(module algo_ext)
set(private_dependencies)
set(public_dependencies easy3d::core)

set(${module}_headers
        overlapping_faces.h
        surfacer.h
        self_intersection.h
        )

set(${module}_sources
        overlapping_faces.cpp
        surfacer.cpp
        self_intersection.cpp
        )

add_module(${module} "${${module}_headers}" "${${module}_sources}" "${private_dependencies}" "${public_dependencies}")
# overlapping_faces.h includes CGAL headers, so CGAL's usage requirements (its include directories and
# the C++ standard it needs) must reach the consumers of this module as well: link it PUBLIC.
target_link_libraries(easy3d_${module} PUBLIC ${CGAL_LIBRARIES} ${CGAL_3RD_PARTY_LIBRARIES})
target_compile_definitions(easy3d_${module} PUBLIC HAS_CGAL)
if (MINGW)
#     set(CMAKE_CXX_FLAGS ${CMAKE_CXX_FLAGS} "-O3") # solves "file too big" and "too many sections (81167)" with MinGW
     target_compile_options(easy3d_${module} PRIVATE -O3)   # solves "file too big" and "too many sections (81167)" with MinGW
endif ()
install_module(${module})