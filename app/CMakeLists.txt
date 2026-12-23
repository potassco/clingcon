# [[[source: src
set(ide_source_group "Source Files")
set(source-group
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
    # NOTE: on macOS, applications in the build tree do not reliably find Python
    # if clingo has been installed with conda; there, the installed application
    # is tested (see scripts/conda/run_test.py)
    if(TARGET clingo::clingo-python AND NOT APPLE)
        add_app_test(python 10 "x=9" "${tests}/python.lp")
        add_app_test(python-main 30 "^optimum -10[\r\n]+optimum -7[\r\n]+optimum -4[\r\n]+$"
            "${tests}/main.lp" 0 --outf=3)
    endif()
endif()
