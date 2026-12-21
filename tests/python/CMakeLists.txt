if(Easy3D_BUILD_PYTHON_BINDINGS)
    # pybind11 3.x can use FindPython (new mode), which sets Python_EXECUTABLE
    # instead of the classic PYTHON_EXECUTABLE.
    if(NOT PYTHON_EXECUTABLE)
        if(Python_EXECUTABLE)
            set(PYTHON_EXECUTABLE "${Python_EXECUTABLE}")
        elseif(Python3_EXECUTABLE)
            set(PYTHON_EXECUTABLE "${Python3_EXECUTABLE}")
        endif()
    endif()
    add_test(NAME python.rendering
        COMMAND "${PYTHON_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/rendering.py" "${Easy3D_PYTHON_PACKAGE_DIR}")
    set_tests_properties(python.rendering PROPERTIES TIMEOUT 120 LABELS desktop)
endif()

include(../properties.cmake)
