# [[[source: src
set(ide_source_group "Source Files")
set(source-group
    "src/clingcon.cc")
source_group("${ide_source_group}" FILES ${source-group})
set(source
    ${source-group})
# ]]]

if(TARGET Python::SABIModule)
    set(pyclingcon_sabi USE_SABI 3.11)
else()
    set(pyclingcon_sabi)
endif()
Python_add_library(pyclingcon MODULE WITH_SOABI ${pyclingcon_sabi} "${source}")
# FindPython may pick the abi3t suffix for Python 3.15 and later but the
# module targets abi3, which is only compatible with GIL-enabled builds
get_target_property(pyclingcon_suffix pyclingcon SUFFIX)
if(pyclingcon_sabi AND pyclingcon_suffix AND NOT Python_FREE_THREADED)
    string(REPLACE ".abi3t" ".abi3" pyclingcon_suffix "${pyclingcon_suffix}")
    set_target_properties(pyclingcon PROPERTIES SUFFIX "${pyclingcon_suffix}")
endif()
potassco_target_properties(TARGETS pyclingcon FOLDER "lib" SUBDIR "python")
set_target_properties(pyclingcon PROPERTIES
    OUTPUT_NAME "clingcon"
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
target_link_libraries(pyclingcon PRIVATE clingcon)
if(CLINGCON_USE_VERSION_SCRIPT AND UNIX AND NOT APPLE)
    set_target_properties(pyclingcon PROPERTIES LINK_FLAGS "-Wl,--version-script='${CMAKE_SOURCE_DIR}/cmake/pyclingcon.map'")
endif()
if(WIN32)
    # rely on CMake for linking instead of the pragma in pyconfig.h (Python 3.14+)
    target_compile_definitions(pyclingcon PRIVATE Py_NO_LINK_LIB)
endif()

if(CLINGCON_INSTALL_WHEEL)
    install(TARGETS pyclingcon
        RUNTIME DESTINATION "."
        LIBRARY DESTINATION ".")
    if(CLINGCON_BUILD_SHARED AND UNIX AND NOT APPLE)
        set_target_properties(pyclingcon
            PROPERTIES INSTALL_RPATH "$ORIGIN"
            BUILD_WITH_INSTALL_RPATH TRUE)
    endif()
elseif(CLINGCON_INSTALL_DEFAULT)
    if(PYCLINGCON_INSTALL_DIR STREQUAL "")
        if(PYCLINGCON_INSTALL STREQUAL "user")
            execute_process(
                COMMAND "${Python_EXECUTABLE}" "${CLINGCON_SOURCE_DIR}/cmake/python-site.py" target --user
                OUTPUT_VARIABLE _python_install_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
        elseif(PYCLINGCON_INSTALL STREQUAL "prefix")
            execute_process(
                COMMAND "${Python_EXECUTABLE}" "${CLINGCON_SOURCE_DIR}/cmake/python-site.py" target --prefix "${CMAKE_INSTALL_PREFIX}"
                OUTPUT_VARIABLE _python_install_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
        else()
            execute_process(
                COMMAND "${Python_EXECUTABLE}" "${CLINGCON_SOURCE_DIR}/cmake/python-site.py" target
                OUTPUT_VARIABLE _python_install_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
        endif()
        file(TO_CMAKE_PATH "${_python_install_dir}" python_install_dir)
    else()
        file(TO_CMAKE_PATH "${PYCLINGCON_INSTALL_DIR}" python_install_dir)
    endif()
    message(STATUS "Python module path: ${python_install_dir}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/INSTALLER" "pip\n")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/METADATA" "Metadata-Version: 1.1\nName: clingcon\nVersion: ${CLINGCON_VERSION}\n")
    install(
        FILES "${CMAKE_CURRENT_BINARY_DIR}/INSTALLER" "${CMAKE_CURRENT_BINARY_DIR}/METADATA"
        DESTINATION "${python_install_dir}/clingcon-${CLINGCON_VERSION}.dist-info")
    install(
        TARGETS pyclingcon
        RUNTIME DESTINATION "${python_install_dir}"
        LIBRARY DESTINATION "${python_install_dir}")
endif()

if(CLINGCON_BUILD_TESTS)
    # NOTE: clingo does not export its Python module; the one installed together
    # with the library is preferred
    execute_process(
        COMMAND "${Python_EXECUTABLE}" "${CLINGCON_SOURCE_DIR}/cmake/python-site.py" target --prefix "${clingo_DIR}/../../.."
        OUTPUT_VARIABLE pyclingo_dir OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${Python_EXECUTABLE}" -c
            "import sys; sys.path.insert(0, sys.argv[1]); import importlib.util; print(importlib.util.find_spec('clingo').origin)"
            "${pyclingo_dir}"
        OUTPUT_VARIABLE pyclingo_file OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    cmake_path(CONVERT "${pyclingo_file}" TO_CMAKE_PATH_LIST pyclingo_file NORMALIZE)
    cmake_path(GET pyclingo_file PARENT_PATH pyclingo_dir)
    # NOTE: the tests have to be discovered again if one of the files changes
    set(pyclingcon_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_app.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_solve.py")
    if(WIN32)
        # NOTE: python from conda-forge with more than one element in the path fails for whatever reason
        set(python_subdir "${CMAKE_BINARY_DIR}/bin/python/")
        get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
        if(is_multi_config)
            set(python_subdir "${python_subdir}$<CONFIG>/")
        endif()
        add_custom_command(
            TARGET pyclingcon POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${python_subdir}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:pyclingcon>" "${python_subdir}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${pyclingo_file}" "${python_subdir}")
        pytest_discover_tests(
            test_pyclingcon
            PYTHON_PATH_PREPEND "${python_subdir}"
            WORKING_DIRECTORY "tests"
            DEPENDS pyclingcon ${pyclingcon_tests})
    else()
        pytest_discover_tests(
            test_pyclingcon
            PYTHON_PATH_PREPEND "$<TARGET_FILE_DIR:pyclingcon>" "${pyclingo_dir}"
            LIBRARY_PATH_PREPEND "$<TARGET_FILE_DIR:clingcon>" "$<TARGET_FILE_DIR:clingo::clingo>"
            WORKING_DIRECTORY "tests"
            DEPENDS pyclingcon ${pyclingcon_tests})
    endif()
endif()
