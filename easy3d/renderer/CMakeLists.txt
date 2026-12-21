set(module renderer)
set(private_dependencies)
if (NOT Easy3D_ENABLE_VULKAN)
    list(APPEND private_dependencies 3rd_glew)
endif ()
set(backend_sources)
set(backend_headers)
if(Easy3D_ENABLE_VULKAN)
    list(APPEND backend_sources backends/vulkan/clipping_plane.cpp)
    include(backends/vulkan/CMakeLists.txt)
endif()
set(public_dependencies easy3d::util easy3d::core easy3d::fileio easy3d::algo)

list(APPEND renderer_headers
        obj_materials.h
        camera.h
        clipping_plane.h
        constraint.h
        drawable.h
        drawable_renderer.h
        drawable_lines.h
        drawable_lines_2D.h
        drawable_points.h
        drawable_triangles.h
        frame.h
        frustum.h
        keyframe_interpolator.h
        manipulator.h
        manipulated_camera_frame.h
        manipulated_frame.h
        shape.h
        render_device.h
        render_settings.h
        text_layout.h
        buffer.h
        renderer.h
        state.h
        texture.h
        texture_manager.h
        transform.h
        transform_decompose.h
)
list(APPEND renderer_sources
        obj_materials.cpp
        camera.cpp
        clipping_plane.cpp
        constraint.cpp
        drawable.cpp
        drawable_renderer.cpp
        drawable_lines.cpp
        drawable_lines_2D.cpp
        drawable_points.cpp
        drawable_triangles.cpp
        frame.cpp
        frustum.cpp
        keyframe_interpolator.cpp
        manipulator.cpp
        manipulated_camera_frame.cpp
        manipulated_frame.cpp
        shape.cpp
        render_device.cpp
        render_settings.cpp
        text_layout.cpp
        buffer.cpp
        renderer.cpp
        state.cpp
        texture.cpp
        texture_manager.cpp
        transform.cpp
        transform_decompose.cpp
)

if(Easy3D_ENABLE_VULKAN)
    list(APPEND renderer_sources ${backend_sources})
else()
# OpenGL helper headers are private to the backend and are not installed.
list(APPEND renderer_sources
        backends/clipping.cpp
        backends/opengl/framebuffer_object.h
        backends/opengl/opengl.h
        backends/opengl/opengl_error.h
        backends/opengl/opengl_util.h
        backends/opengl/shader_program.h
        backends/opengl/overlay_renderer.cpp
        backends/opengl/render_device.cpp
        backends/opengl/framebuffer_object.cpp
        backends/opengl/opengl_error.cpp
        backends/opengl/opengl_util.cpp
        backends/opengl/shader_program.cpp
)

endif()
list(APPEND renderer_headers ${backend_headers})

add_module(${module} "${${module}_headers}" "${${module}_sources}" "${private_dependencies}" "${public_dependencies}")

if(Easy3D_ENABLE_VULKAN)
    # The private OpenGL backend still includes GLEW through opengl.h, so suppress its
    # optional GLU include here too; Easy3D does not use GLU and Linux installs omit it.
    target_compile_definitions(easy3d_renderer PUBLIC
            EASY3D_HAS_VULKAN
            EASY3D_BACKEND_VULKAN
            "$<BUILD_INTERFACE:GLEW_NO_GLU>"
            )
    target_include_directories(easy3d_renderer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/backends/vulkan" ${Vulkan_INCLUDE_DIRS})
    if(UNIX)
        # Optional last-resort lookup hint, never a load-time dependency or rpath.
        target_compile_definitions(easy3d_renderer PRIVATE EASY3D_VULKAN_LOADER_HINT="$<TARGET_FILE:Vulkan::Vulkan>")
    endif()
else ()
    if (WIN32 AND Easy3D_BUILD_SHARED_LIBS)
        target_compile_definitions(easy3d_${module} PRIVATE GLEW_BUILD)
    elseif (NOT Easy3D_BUILD_SHARED_LIBS)
        # Build-tree static consumers include glew.h directly, so they need static declarations.
        target_compile_definitions(easy3d_${module} PUBLIC "$<BUILD_INTERFACE:GLEW_STATIC>")
    endif ()
    target_compile_definitions(easy3d_${module} PUBLIC
            EASY3D_BACKEND_OPENGL
            "$<BUILD_INTERFACE:GLEW_NO_GLU>"
            )

    # prefer GLVND
    set(OpenGL_GL_PREFERENCE GLVND)
    find_package(OpenGL REQUIRED)
    if (OPENGL_opengl_LIBRARY)
        set(FOUND_GL_LIBRARIES ${OPENGL_opengl_LIBRARY})
    else ()
        set(FOUND_GL_LIBRARIES ${OPENGL_gl_LIBRARY})
    endif ()
    if (OPENGL_glx_LIBRARY)
        list(APPEND FOUND_GL_LIBRARIES ${OPENGL_glx_LIBRARY})
    endif ()
    message(STATUS "OpenGL libraries: ${FOUND_GL_LIBRARIES}")
    target_link_libraries(easy3d_${module} PUBLIC ${FOUND_GL_LIBRARIES})
endif()


install_module(${module})
if(Easy3D_ENABLE_VULKAN)
    # Install surface.h to the installation directory.
    # Ordinary clients do not need it. But it is currently a documented advanced Vulkan interop header. The installed
    # consumer test and some other tests require it in Vulkan builds. Removing its install rule is possible, but it
    # removes that supported interop API.
    install(FILES backends/vulkan/surface.h
            DESTINATION "${Easy3D_INSTALL_INCLUDE_DIR}/easy3d/renderer/backends/vulkan")
endif()
