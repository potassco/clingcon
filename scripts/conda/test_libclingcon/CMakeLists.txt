# Test that the libclingcon package is complete without the other packages.
cmake_minimum_required(VERSION 3.22)
project(test-libclingcon NONE)

file(TO_CMAKE_PATH "$ENV{PREFIX}" prefix)
# NOTE: this also checks that the files of all exported targets exist
find_package(clingcon REQUIRED CONFIG NO_DEFAULT_PATH PATHS "${prefix}" "${prefix}/Library")

get_target_property(include_dirs clingcon::clingcon INTERFACE_INCLUDE_DIRECTORIES)
find_file(header clingcon.h NO_DEFAULT_PATH PATHS ${include_dirs})
if(NOT header)
    message(FATAL_ERROR "the header is missing")
endif()
