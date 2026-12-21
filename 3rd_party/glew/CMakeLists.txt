get_filename_component(module ${CMAKE_CURRENT_SOURCE_DIR} NAME)

set(${module}_HEADERS
    include/GL/eglew.h
    include/GL/glew.h
    include/GL/glxew.h
    include/GL/wglew.h
    )
set(${module}_SOURCES
    src/glew.c
    )

add_3rdparty_module(3rd_${module} "${${module}_SOURCES}" "${${module}_HEADERS}")

target_include_directories(3rd_${module} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include")
if (WIN32 AND Easy3D_BUILD_SHARED_LIBS)
    # Export GLEW symbols from easy3d_renderer so other Windows targets can use them.
    target_compile_definitions(3rd_${module} PRIVATE GLEW_BUILD)
else ()
    target_compile_definitions(3rd_${module} PRIVATE GLEW_STATIC)
endif ()
target_compile_definitions(3rd_${module} PRIVATE GLEW_NO_GLU)

if (NOT ${Easy3D_BUILD_SHARED_LIBS})
	install(TARGETS 3rd_${module}
			# IMPORTANT: Add the library to the "export-set"
			EXPORT Easy3DTargets
			LIBRARY DESTINATION "${Easy3D_INSTALL_LIB_DIR}" COMPONENT lib
			COMPONENT dev)
endif ()
