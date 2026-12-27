cmake_minimum_required(VERSION 3.22.1)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/lib/c-api/include/clingcon.h" CLINGCON_VERSION_LINE REGEX "#define CLINGCON_VERSION ")
string(REGEX REPLACE "#define CLINGCON_VERSION[ \t]+\"([^\"]+)\"" "\\1" CLINGCON_VERSION "${CLINGCON_VERSION_LINE}")

project(CLINGCON VERSION "${CLINGCON_VERSION}" LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CMakeDependentOption)
include(CMakePackageConfigHelpers)
include(macros)

# the minimum clingo version required
set(CLINGCON_CLINGO_VERSION 6.0.0)

option(CLINGCON_CROSSCHECK "enable additional state checking" OFF)
cmake_dependent_option(CLINGCON_BUILD_WEB "compile to javascript with emscripten" OFF "NOT DEFINED SKBUILD" OFF)
cmake_dependent_option(CLINGCON_BUILD_SHARED "build shared library" ON "NOT EMSCRIPTEN" OFF)
cmake_dependent_option(CLINGCON_MANAGE_RPATH "manage rpath when installing" ON "NOT DEFINED SKBUILD" OFF)
cmake_dependent_option(CLINGCON_USE_VERSION_SCRIPT "use a version script to hide C++ symbols" ON "CLINGCON_BUILD_SHARED" OFF)
cmake_dependent_option(CLINGCON_USE_VISIBILITY "enable visibility attributes" ON "CLINGCON_BUILD_SHARED" OFF)
cmake_dependent_option(CLINGCON_PROFILE "profile the system" OFF "NOT DEFINED SKBUILD" OFF)
cmake_dependent_option(CLINGCON_BUILD_PYTHON "build python library" ON "NOT CLINGCON_BUILD_WEB" OFF)
cmake_dependent_option(CLINGCON_BUILD_APP "build app" ${PROJECT_IS_TOP_LEVEL} "NOT DEFINED SKBUILD;NOT CLINGCON_BUILD_WEB" OFF)
cmake_dependent_option(CLINGCON_INSTALL "install clingcon" ${PROJECT_IS_TOP_LEVEL} "NOT DEFINED SKBUILD" OFF)
cmake_dependent_option(CLINGCON_BUILD_TESTS "build tests" OFF "NOT DEFINED SKBUILD" OFF)
cmake_dependent_option(CLINGCON_USE_LOCAL_CATCH "use bundled catch." ON "CLINGCON_BUILD_TESTS" OFF)

set(PYCLINGCON_INSTALL "prefix" CACHE STRING "where to install python module: user, system, prefix")
set_property(CACHE PYCLINGCON_INSTALL PROPERTY STRINGS user system prefix)
if(NOT PYCLINGCON_INSTALL MATCHES "^(user|system|prefix)$")
    message(FATAL_ERROR "PYCLINGCON_INSTALL must be user, system, or prefix")
endif()
set(PYCLINGCON_INSTALL_DIR "" CACHE STRING "path where to install python module")

if(MSVC)
    # NOTE: sources and string literals are UTF-8 independent of the code page
    add_compile_options(/utf-8 /Zc:preprocessor)
    set(VC_RELEASE_LINK_OPTIONS /LTCG)
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE    "${CMAKE_EXE_LINKER_FLAGS_RELEASE}    ${VC_RELEASE_LINK_OPTIONS}")
    set(CMAKE_MODULE_LINKER_FLAGS_RELEASE "${CMAKE_MODULE_LINKER_FLAGS_RELEASE} ${VC_RELEASE_LINK_OPTIONS}")
    set(CMAKE_SHARED_LINKER_FLAGS_RELEASE "${CMAKE_SHARED_LINKER_FLAGS_RELEASE} ${VC_RELEASE_LINK_OPTIONS}")
    set(CMAKE_STATIC_LINKER_FLAGS_RELEASE "${CMAKE_STATIC_LINKER_FLAGS_RELEASE} ${VC_RELEASE_LINK_OPTIONS}")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(CLINGCON_USE_VISIBILITY)
    set(CMAKE_C_VISIBILITY_PRESET hidden)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
endif()

if(EMSCRIPTEN)
    # NOTE: the flag has to match the one used to build clingo
    add_compile_options(-fwasm-exceptions)
    add_link_options(-fwasm-exceptions)
endif()

if(CLINGCON_BUILD_WEB)
    message(STATUS "Configuring for web")
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR "CLINGCON_BUILD_WEB requires the emscripten toolchain (use emcmake)")
    endif()
    add_link_options(-sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1)
endif()

if(CLINGCON_MANAGE_RPATH)
    list(FIND CMAKE_PLATFORM_IMPLICIT_LINK_DIRECTORIES "${CMAKE_INSTALL_FULL_LIBDIR}" isSystemDir)
    if(isSystemDir EQUAL -1)
        # NOTE: relative paths keep the installation relocatable; the first
        # one is for libraries and the second one for applications
        set(rpath_origin "$ORIGIN")
        if(APPLE)
            set(rpath_origin "@loader_path")
        endif()
        file(RELATIVE_PATH rpath_libdir "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
        set(CMAKE_INSTALL_RPATH "${rpath_origin}" "${rpath_origin}/${rpath_libdir}")
    endif()
endif()

if(CLINGCON_BUILD_PYTHON)
    set(PYTHON_COMPONENTS Interpreter Development.Module)
    set(PYTHON_OPTIONAL_COMPONENTS "")
    if(DEFINED SKBUILD)
        list(APPEND PYTHON_COMPONENTS ${SKBUILD_SABI_COMPONENT})
    elseif(${CMAKE_VERSION} VERSION_GREATER_EQUAL "3.26")
        list(APPEND PYTHON_OPTIONAL_COMPONENTS Development.SABIModule)
    endif()
    find_package(Python 3.11 REQUIRED COMPONENTS ${PYTHON_COMPONENTS} OPTIONAL_COMPONENTS ${PYTHON_OPTIONAL_COMPONENTS})
endif()

if(DEFINED SKBUILD)
    message(STATUS "Configuring for skbuild")
    execute_process(
        COMMAND "${Python_EXECUTABLE}" -c "import importlib.util, os; print(os.path.dirname(importlib.util.find_spec('clingo').origin))"
        OUTPUT_VARIABLE sp_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    add_library(clingo-interface INTERFACE)
    target_include_directories(clingo-interface INTERFACE ${sp_dir}/clingo-include)
    target_link_directories(clingo-interface INTERFACE ${sp_dir})
    target_link_libraries(clingo-interface INTERFACE clingo)
    add_library(clingo::clingo ALIAS clingo-interface)
    add_library(clingo::clingo-cxx-api ALIAS clingo-interface)
elseif(NOT TARGET clingo::clingo)
    find_package(clingo ${CLINGCON_CLINGO_VERSION} REQUIRED)
endif()

if(CLINGCON_BUILD_TESTS)
    enable_testing()
endif()

if(CLINGCON_PROFILE)
    find_package(Gperftools REQUIRED)
endif()

add_subdirectory(third_party)
add_subdirectory(lib libclingcon)
if(CLINGCON_BUILD_APP)
    add_subdirectory(app)
endif()
if(CLINGCON_BUILD_WEB)
    add_subdirectory(web)
endif()

if(CLINGCON_INSTALL)
    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/clingcon-config.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/clingcon-config.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/clingcon")
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/clingcon-config-version.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion)
    install(
        FILES
            "${CMAKE_CURRENT_BINARY_DIR}/clingcon-config.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/clingcon-config-version.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/clingcon")
    install(EXPORT clingcon-targets
        FILE clingcon-targets.cmake
        NAMESPACE clingcon::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/clingcon")
endif()
