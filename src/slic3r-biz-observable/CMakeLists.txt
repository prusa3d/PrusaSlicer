project(slic3r-biz-observable)

add_library(slic3r-biz-observable INTERFACE)

target_include_directories(slic3r-biz-observable INTERFACE include)
target_link_libraries(slic3r-biz-observable INTERFACE slic3r-domain slic3r-platform)

if(SLIC3R_BUILD_TESTS)
    add_executable(slic3r-biz-observable-tests
        test/Slic3r/Biz/WeakerPointerTests.cpp
    )
    target_link_libraries(slic3r-biz-observable-tests PRIVATE slic3r-biz-observable Catch2::Catch2WithMain)

    add_test(NAME slic3r-biz-observable-tests
        COMMAND slic3r-biz-observable-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
endif()
