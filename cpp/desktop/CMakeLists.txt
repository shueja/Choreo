cmake_minimum_required(VERSION 3.26)
project(choreo_desktop_native LANGUAGES CXX)

set(BUILD_TESTING OFF CACHE BOOL "Build native tests")
include(CTest)
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../generator" generator)
if(NOT TARGET choreo::document_app)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../choreo_app" choreo-app)
endif()

foreach(target generator choreo_server)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "Missing desktop executable target: ${target}")
    endif()
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    )
endforeach()

string(CONCAT runtime_script
    "file(MAKE_DIRECTORY \"${CMAKE_BINARY_DIR}/runtime\")\n"
    "set(libraries \"$<TARGET_RUNTIME_DLLS:generator>;$<TARGET_RUNTIME_DLLS:choreo_server>\")\n"
    "foreach(library IN LISTS libraries)\n"
    "  if(NOT library STREQUAL \"\")\n"
    "    file(COPY \"\${library}\" DESTINATION \"${CMAKE_BINARY_DIR}/runtime\")\n"
    "  endif()\n"
    "endforeach()\n"
)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/collect-runtime-$<CONFIG>.cmake"
    CONTENT "${runtime_script}")
