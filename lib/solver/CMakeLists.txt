# [[[header: include
set(ide_header_group "Header Files")
set(header-group-clingcon
    "include/clingcon/clause_creator.hh"
    "include/clingcon/config.hh"
    "include/clingcon/constraints.hh"
    "include/clingcon/cycles.hh"
    "include/clingcon/directives.hh"
    "include/clingcon/domain.hh"
    "include/clingcon/interval_set.hh"
    "include/clingcon/lexicographic.hh"
    "include/clingcon/objective.hh"
    "include/clingcon/parsing.hh"
    "include/clingcon/preferences.hh"
    "include/clingcon/propagator.hh"
    "include/clingcon/rewriting.hh"
    "include/clingcon/solver.hh"
    "include/clingcon/statistics.hh"
    "include/clingcon/types.hh"
    "include/clingcon/view.hh")
source_group("${ide_header_group}\\clingcon" FILES ${header-group-clingcon})
set(header
    ${header-group-clingcon})
# ]]]
# [[[source: src
set(ide_source_group "Source Files")
set(source-group
    "src/cycles.cc"
    "src/directives.cc"
    "src/disjoint.cc"
    "src/distinct.cc"
    "src/domain.cc"
    "src/linear.cc"
    "src/nonlinear.cc"
    "src/objective.cc"
    "src/parsing.cc"
    "src/preferences.cc"
    "src/propagator.cc"
    "src/rewriting.cc"
    "src/solver.cc")
source_group("${ide_source_group}" FILES ${source-group})
set(source
    ${source-group})
# ]]]
# [[[test: tests
set(ide_test_group "Test Files")
set(test-group
    "tests/assumptions.cc"
    "tests/csp.cc"
    "tests/cycles.cc"
    "tests/directives.cc"
    "tests/domain.cc"
    "tests/fs.cc"
    "tests/interval_set.cc"
    "tests/lexicographic.cc"
    "tests/money.cc"
    "tests/objective.cc"
    "tests/parsing.cc"
    "tests/preferences.cc"
    "tests/solve.hh"
    "tests/solver.cc"
    "tests/split.cc"
    "tests/types.cc")
source_group("${ide_test_group}" FILES ${test-group})
set(test
    ${test-group})
# ]]]

add_library(clingcon-solver OBJECT)
potassco_target_properties(TARGETS clingcon-solver FOLDER "lib" TYPE extra)
potassco_check_headers(TARGET clingcon-solver HEADERS ${header})
target_sources(clingcon-solver PRIVATE ${header} ${source})
target_include_directories(clingcon-solver PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(clingcon-solver PUBLIC clingo::clingo-cxx-api)
if(CLINGCON_PROFILE)
    target_compile_definitions(clingcon-solver PUBLIC CLINGCON_PROFILE)
    target_link_libraries(clingcon-solver PUBLIC Gperftools::Profiler)
endif()

if(CLINGCON_BUILD_TESTS)
    add_library(clingcon-solver_t STATIC)
    potassco_target_properties(TARGETS clingcon-solver_t FOLDER "lib")
    target_sources(clingcon-solver_t PRIVATE ${header} ${source})
    target_link_libraries(clingcon-solver_t PUBLIC clingo::clingo-cxx-api)
    target_include_directories(clingcon-solver_t PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_definitions(clingcon-solver_t PUBLIC CLINGCON_CROSSCHECK)

    add_executable(test_clingcon-solver)
    potassco_target_properties(TARGETS test_clingcon-solver FOLDER "test" SUBDIR "tests")
    target_sources(test_clingcon-solver PRIVATE ${test})
    target_link_libraries(test_clingcon-solver PRIVATE clingcon-solver_t Catch2::Catch2WithMain)
    catch_discover_tests(test_clingcon-solver DL_PATH "$<TARGET_FILE_DIR:clingo::clingo>")
endif()
