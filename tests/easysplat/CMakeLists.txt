# EasySplat math and rendering tests compare SplatModel against the independent
# CPU reference in tests/easysplat/reference_rasterizer.py. The reference
# fixtures and images are generated into the build directory.
find_package(Python3 COMPONENTS Interpreter REQUIRED)
execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import numpy, PIL"
        RESULT_VARIABLE EASYSPLAT_PYTHON_MODULES
        OUTPUT_QUIET ERROR_QUIET)
if(NOT EASYSPLAT_PYTHON_MODULES EQUAL 0)
    message(FATAL_ERROR "EasySplat tests need Python 3 with numpy and Pillow (PIL) installed.")
endif()
set(EASYSPLAT_REFERENCE_DIR ${CMAKE_CURRENT_BINARY_DIR}/reference)
set(EASYSPLAT_EXTERNAL_REFERENCE_DIR ${CMAKE_CURRENT_BINARY_DIR}/external_reference)
set(EASYSPLAT_REFERENCE_FILES
        alpha_edge.ply alpha_edge.png alpha_edge.txt
        all_invalid.ply
        background_dark.png background_dark.txt
        background_light.png background_light.txt
        clamp.ply clamp.png clamp.txt
        invisible.ply
        large_radius.ply large_radius.png large_radius.txt
        near_plane.ply near_plane.png near_plane.txt
        outliers.ply
        overlap.ply overlap.png overlap_portrait.png overlap_portrait.txt overlap.txt
        rotated.ply rotated.png rotated.txt rotated_wide.png rotated_wide.txt
        sh0.ply sh0.png sh0.txt sh0_dark.png
        sh1.ply sh1.png sh1.txt
        sh2.ply sh2.png sh2.txt
        sh3.ply sh3_a.png sh3_a.txt sh3_b.png sh3_b.txt
        tie.ply tie.png tie.txt
        validation.ply
        variant_graphdeco_sh3.ply
        variant_postshot_sh3.ply
        variant_nerfstudio_sh2_ascii.ply
        variant_brush_sh1.ply
        variant_nerfstudio_sh0_ascii.ply
        sh_missing.ply sh_partial_ascii.ply sh_noncontiguous.ply
        sh_malformed_name.ply sh_duplicate.ply)
set(EASYSPLAT_REFERENCE_OUTPUTS)
foreach(name IN LISTS EASYSPLAT_REFERENCE_FILES)
    list(APPEND EASYSPLAT_REFERENCE_OUTPUTS ${EASYSPLAT_REFERENCE_DIR}/${name})
endforeach()
add_custom_command(
        OUTPUT ${EASYSPLAT_REFERENCE_OUTPUTS}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/reference_rasterizer.py
                --out-dir ${EASYSPLAT_REFERENCE_DIR}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/reference_rasterizer.py
        COMMENT "Generating EasySplat reference data"
        VERBATIM)
add_custom_target(easysplat_reference DEPENDS ${EASYSPLAT_REFERENCE_OUTPUTS})

# Optional developer target: render the same fixtures with Inria's original
# 3DGS CUDA rasterizer. It needs PyTorch CUDA and diff-gaussian-rasterization,
# so normal builds and CI do not run it. EasySplat's model test compares
# against these images automatically when the output directory exists.
add_custom_target(easysplat_external_reference
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/external_reference.py
                --reference-dir ${EASYSPLAT_REFERENCE_DIR}
                --out-dir ${EASYSPLAT_EXTERNAL_REFERENCE_DIR} --write
        DEPENDS easysplat_reference ${CMAKE_CURRENT_SOURCE_DIR}/external_reference.py
        COMMENT "Generating EasySplat original-rasterizer reference images"
        VERBATIM)

add_executable(easy3d_easysplat_test
        splat_model_test.cpp
        ../../applications/EasySplat/splat_model.cpp
        ../../applications/EasySplat/splat_math.cpp
        ../../applications/EasySplat/splat_renderer.cpp
        )
add_dependencies(easy3d_easysplat_test easysplat_reference)
target_include_directories(easy3d_easysplat_test PRIVATE ../../applications/EasySplat)
target_compile_definitions(easy3d_easysplat_test PRIVATE
        EASYSPLAT_REFERENCE_DIR="${EASYSPLAT_REFERENCE_DIR}"
        EASYSPLAT_EXTERNAL_REFERENCE_DIR="${EASYSPLAT_EXTERNAL_REFERENCE_DIR}")
target_link_libraries(easy3d_easysplat_test PRIVATE
        easy3d::renderer
        easy3d::fileio
        easy3d::core
        easy3d::util
        )
add_executable(easy3d_easysplat_viewer_test
        splat_viewer_test.cpp
        ../../applications/EasySplat/splat_viewer.cpp
        ../../applications/EasySplat/splat_model.cpp
        ../../applications/EasySplat/splat_math.cpp
        ../../applications/EasySplat/splat_renderer.cpp
        )
add_dependencies(easy3d_easysplat_viewer_test easysplat_reference)
target_include_directories(easy3d_easysplat_viewer_test PRIVATE
        ../../applications/EasySplat
        ../viewer)
target_compile_definitions(easy3d_easysplat_viewer_test PRIVATE
        EASYSPLAT_REFERENCE_DIR="${EASYSPLAT_REFERENCE_DIR}")
target_link_libraries(easy3d_easysplat_viewer_test PRIVATE
        easy3d::viewer
        easy3d::renderer
        easy3d::fileio
        easy3d::core
        easy3d::util
        3rd_glfw
        )

file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/stress)
add_executable(easy3d_easysplat_stress
        stress_test.cpp
        ../../applications/EasySplat/splat_model.cpp
        ../../applications/EasySplat/splat_math.cpp
        )
add_dependencies(easy3d_easysplat_stress easysplat_reference)
target_include_directories(easy3d_easysplat_stress PRIVATE ../../applications/EasySplat)
target_compile_definitions(easy3d_easysplat_stress PRIVATE
        EASYSPLAT_STRESS_DIR="${CMAKE_CURRENT_BINARY_DIR}/stress")
target_link_libraries(easy3d_easysplat_stress PRIVATE
        easy3d::fileio
        easy3d::core
        easy3d::util
        )

add_executable(easy3d_easysplat_benchmark
        splat_benchmark.cpp
        ../../applications/EasySplat/splat_model.cpp
        ../../applications/EasySplat/splat_math.cpp
        ../../applications/EasySplat/splat_renderer.cpp
        )
target_include_directories(easy3d_easysplat_benchmark PRIVATE ../../applications/EasySplat)
target_link_libraries(easy3d_easysplat_benchmark PRIVATE
        easy3d::renderer
        easy3d::fileio
        easy3d::core
        easy3d::util
        )
if(Easy3D_ENABLE_VULKAN)
    add_test(NAME vulkan.easysplat COMMAND easy3d_easysplat_test ${validation_args})
    set_tests_properties(vulkan.easysplat PROPERTIES TIMEOUT 120)
    add_test(NAME vulkan.easysplatviewer COMMAND easy3d_easysplat_viewer_test)
    set_tests_properties(vulkan.easysplatviewer PROPERTIES TIMEOUT 120 LABELS desktop)
else()
    target_compile_definitions(easy3d_easysplat_test PRIVATE EASY3D_TEST_OPENGL)
    target_compile_definitions(easy3d_easysplat_benchmark PRIVATE EASY3D_TEST_OPENGL)
    target_link_libraries(easy3d_easysplat_test PRIVATE easy3d::viewer)
    target_link_libraries(easy3d_easysplat_benchmark PRIVATE easy3d::viewer)
    add_test(NAME opengl.easysplat COMMAND easy3d_easysplat_test)
    set_tests_properties(opengl.easysplat PROPERTIES TIMEOUT 120 LABELS desktop)
    add_test(NAME opengl.easysplatviewer COMMAND easy3d_easysplat_viewer_test)
    set_tests_properties(opengl.easysplatviewer PROPERTIES TIMEOUT 120 LABELS desktop)
endif()
include(../properties.cmake)
