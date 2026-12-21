get_filename_component(module ${CMAKE_CURRENT_SOURCE_DIR} NAME)

set(${module}_SOURCES
        src/spdlog.cpp
        src/async.cpp
        src/bundled_fmtlib_format.cpp
        src/color_sinks.cpp
        src/file_sinks.cpp
        )

add_3rdparty_module(3rd_${module} "${${module}_SOURCES}" "")

target_include_directories(3rd_${module} PUBLIC
        "$<BUILD_INTERFACE:${Easy3D_THIRD_PARTY}/spdlog/include>"
        )
if (MSVC)
    # spdlog's bundled fmt uses UTF-8 string literals and comments.
    target_compile_options(3rd_${module} PUBLIC /utf-8)
endif ()
target_compile_definitions(3rd_${module} PRIVATE SPDLOG_COMPILED_LIB)
# The logging implementation is private to easy3d_util; keep its symbols local.
set_target_properties(3rd_${module} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)


if (NOT ${Easy3D_BUILD_SHARED_LIBS})
	install(TARGETS 3rd_${module}
			# IMPORTANT: Add the library to the "export-set"
			EXPORT Easy3DTargets
			LIBRARY DESTINATION "${Easy3D_INSTALL_LIB_DIR}" COMPONENT lib
			COMPONENT dev)
endif ()
