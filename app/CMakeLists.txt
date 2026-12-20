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
potassco_target_properties(TARGETS clingcon-app FOLDER "exe" TYPE default)
target_link_libraries(clingcon-app PRIVATE clingcon)
set_target_properties(clingcon-app PROPERTIES OUTPUT_NAME clingcon)
