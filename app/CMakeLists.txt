# [[[source: src
set(ide_source_group "Source Files")
set(source-group
    "src/app.hh"
    "src/main.cc")
source_group("${ide_source_group}" FILES ${source-group})
set(source
    ${source-group})
# ]]]

add_executable(clingcon-app)
target_sources(clingcon-app PRIVATE ${source})
if(MSVC)
    # NOTE: command line arguments are only UTF-8 encoded with this manifest
    target_sources(clingcon-app PRIVATE clingcon.manifest)
endif()
potassco_target_properties(TARGETS clingcon-app FOLDER exe)
if(CLINGCON_INSTALL)
    # NOTE: the application is not exported because it is not necessarily
    # installed together with the library
    install(TARGETS clingcon-app RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
target_link_libraries(clingcon-app PRIVATE clingcon clingo::clingo-cxx-api)
set_target_properties(clingcon-app PROPERTIES OUTPUT_NAME clingcon)

# NOTE: only available if clingo has been built with Python support
if(TARGET clingo::clingo-python)
    target_link_libraries(clingcon-app PRIVATE clingo::clingo-python)
    target_compile_definitions(clingcon-app PRIVATE CLINGCON_PYTHON_ENABLED)
endif()

if(CLINGCON_BUILD_TESTS)
    function(add_app_test name code output)
        add_test(NAME "test_app-${name}" COMMAND "${CMAKE_COMMAND}" "-DCODE=${code}" "-DOUTPUT=${output}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.cmake" -- "$<TARGET_FILE:clingcon-app>" ${ARGN})
    endfunction()
    set(tests "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_app_test(incmode 10 "x\\(3\\)=5.*Calls +: 4" "${tests}/incmode.lp")
    # check the results of the examples
    set(examples "${CLINGCON_SOURCE_DIR}/examples")
    set(fs "${examples}/flowshop")
    foreach(encoding fsD fsE fsT)
        add_app_test(${encoding} 30 "Cost: 16[\r\n]+SATISFIABLE"
            "${fs}/${encoding}.lp" "${fs}/fsI.lp" "${tests}/bound.lp" 0)
    endforeach()
    add_app_test(fsO 30 "Cost: 16[\r\n]+SATISFIABLE" "${fs}/fsO.lp" "${fs}/fsI.lp" 0)
    add_app_test(fsG-unsat 20 "UNSATISFIABLE" "${fs}/fsG.lp" "${fs}/fsI.lp" -c bound=15 0)
    add_app_test(fsG 30 "Models +: 13" "${fs}/fsG.lp" "${fs}/fsI.lp" -c bound=16 0)
    add_app_test(golomb-ruler 30 "Models +: 8" "${examples}/golomb-ruler/golomb.lp" -c l=18 -c o=6 0)
    add_app_test(knapsack 30 "Optimization: -13[\r\n]+OPTIMUM FOUND" "${examples}/knapsack/knapsack.lp" 0)
    add_app_test(false-objective 30 "Models +: 1[^0-9]" "${tests}/objective.lp" 0 -q --time-limit=20)
    add_app_test(false-objective-csp 30 "Models +: 1[^0-9]"
        "${tests}/objective.lp" 0 -q --time-limit=20 --translate-opt=0)
    add_app_test(move 30 "Optimization: 15[\r\n]+OPTIMUM FOUND" "${examples}/move/encoding.lp" 0)
    add_app_test(n-queens 30 "Models +: 4" "${examples}/n-queens/encoding.lp" -c n=6 0)
    add_app_test(priorities 30 "Cost: 14@2 3@1[\r\n]+SATISFIABLE"
        "${examples}/priorities/encoding.lp" 0 --translate-opt=0)
    add_app_test(priorities-separate 30 "Cost: 14@2 3@1[\r\n]+SATISFIABLE"
        "${examples}/priorities/encoding.lp" 0 --opt-scheme=levels)
    add_app_test(priorities-bisect 30 "Cost: 14@2 3@1[\r\n]+SATISFIABLE"
        "${examples}/priorities/encoding.lp" 0 --opt-scheme=bisect --opt-limit=1,1)
    add_app_test(priorities-translate 30 "Optimization: 14@2 3@1[\r\n]+OPTIMUM FOUND"
        "${examples}/priorities/encoding.lp" 0)
    add_app_test(send-more-money 30 "d=7 e=5 m=1 n=6 o=0 r=8 s=9 y=2.*Models +: 1"
        "${examples}/send-more-money/encoding.lp" 0)
    # NOTE: on macOS, applications in the build tree do not reliably find Python
    # if clingo has been installed with conda; there, the installed application
    # is tested (see scripts/conda/run_test.py)
    if(TARGET clingo::clingo-python AND NOT APPLE)
        add_app_test(python 10 "x=9" "${tests}/python.lp")
        add_app_test(python-enum 30 "modes: auto user auto user bt" "${tests}/enum.lp")
        add_app_test(python-enum-csp 30 "modes: auto user auto user bt" "${tests}/enum.lp" --translate-opt=0)
        add_app_test(python-watches 10 "modes: def,def lazy,lazy" "${tests}/watches.lp" -t2)
        add_app_test(python-watches-eager 10 "modes: eager eager" "${tests}/watches.lp" --remove-watches=eager)
        add_app_test(python-watches-asp 10 "modes: def def" "${tests}/watches.lp" -c csp=0)
        add_app_test(python-main 30 "^optimum -10[\r\n]+optimum -7[\r\n]+optimum -4[\r\n]+$"
            "${tests}/main.lp" 0 --outf=3)
    endif()
endif()
