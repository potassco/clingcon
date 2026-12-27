# [[[source: .
set(ide_source_group "Source Files")
set(source-group
    "main.cc")
source_group("${ide_source_group}" FILES ${source-group})
set(source
    ${source-group})
# ]]]

add_executable(clingcon-web)
target_sources(clingcon-web PRIVATE ${source})
potassco_target_properties(TARGETS clingcon-web FOLDER exe SUBDIR web)
set_target_properties(clingcon-web PROPERTIES OUTPUT_NAME clingcon)
target_include_directories(clingcon-web PRIVATE "${CLINGCON_SOURCE_DIR}/app/src")
target_link_libraries(clingcon-web PRIVATE clingcon clingo::clingo-cxx-api embind)
# NOTE: the default stack size of 64KB is too small for nested terms
target_link_options(clingcon-web PRIVATE
    -sSTACK_SIZE=8MB
    -sMODULARIZE=1
    -sFORCE_FILESYSTEM=1
    -sEXPORTED_RUNTIME_METHODS=FS)

if(CLINGCON_BUILD_TESTS)
    add_test(NAME test_web COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.cjs" "$<TARGET_FILE:clingcon-web>" "${CLINGCON_SOURCE_DIR}/examples")
endif()
