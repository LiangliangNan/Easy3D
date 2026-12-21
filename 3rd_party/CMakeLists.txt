function(add_3rdparty_module module sources headers)
    add_library(${module} STATIC ${sources} ${headers})
    set_target_properties(${module} PROPERTIES FOLDER "3rd_party")
    set_target_properties(${module} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if (WIN32 OR MSVC)
        # define Windows-specific preprocessor definitions, and get a clean windows
        target_compile_definitions(${module} PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN VC_EXTRALEAN _CRT_SECURE_NO_WARNINGS _CRT_SECURE_NO_DEPRECATE)
    endif ()
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${module} PRIVATE -Wno-deprecated-declarations)
    endif ()
    if (APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${module} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wno-c++11-narrowing>")
    endif ()
endfunction()


add_subdirectory(glfw)
add_subdirectory(imgui)
if (NOT Easy3D_ENABLE_VULKAN)
    add_subdirectory(glew)
endif ()
add_subdirectory(spdlog)

add_subdirectory(rply)
add_subdirectory(lastools)

add_subdirectory(kdtree)

add_subdirectory(ransac)
add_subdirectory(poisson)

add_subdirectory(triangle)
add_subdirectory(tetgen)
add_subdirectory(glutess)
add_subdirectory(opcode)
add_subdirectory(polypartition)

if (Easy3D_BUILD_PYTHON_BINDINGS)
    add_subdirectory(pybind11)
endif ()


