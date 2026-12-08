# test adding soil increment with fv3-jedi_soil_inc

file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/test/testrun/anl")
# copy config file
file(COPY "${CMAKE_SOURCE_DIR}/test/soil/fv3jedi_soil_incr.yaml" DESTINATION "${${PROJECT_BINARY_DIR}/test/testrun}")
# link input files to test directory
file(CREATE_LINK ${PROJECT_SOURCE_DIR}/test/testdata/soil/bkg ${PROJECT_BINARY_DIR}/test/testrun/bkg SYMBOLIC)
file(CREATE_LINK ${PROJECT_SOURCE_DIR}/test/testdata/soil/inc ${PROJECT_BINARY_DIR}/test/testrun/inc SYMBOLIC)

add_test(NAME test_fv3jedi_soil_incr
         COMMAND ${PROJECT_SOURCE_DIR}/test/soil/fv3jedi_soil_incr.sh ${PROJECT_BINARY_DIR} ${PROJECT_SOURCE_DIR}
         WORKING_DIRECTORY ${PROJECT_BINARY_DIR}/test/testrun)
set_tests_properties(test_fv3jedi_soil_incr
    PROPERTIES ENVIRONMENT "GDASAPP_TESTDATA=$ENV{GDASAPP_TESTDATA}")

#add_test(NAME test_fv3jedi_soil_incr 
#        COMMAND ${CMAKE_BINARY_DIR}/bin/fv3jedi_soil_incr.x ${PROJECT_BINARY_DIR}/test/testinput/fv3jedi_soil_incr.yaml
#        WORKING_DIRECTORY ${PROJECT_BINARY_DIR}/test/)

