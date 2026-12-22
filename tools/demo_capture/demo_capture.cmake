# The README's demo capture (tools/demo_capture/demo_capture.cpp). Built only
# with -DATLAS_DEMO_CAPTURE=ON; scripts/make_demo_gif.sh does this. Included
# from the root CMakeLists.txt, as verification/probes/probes.cmake is, so the
# generated resource sources in APP_RESOURCES are in scope.
add_executable(atlas_demo_capture
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/demo_capture/demo_capture.cpp
    ${APP_RESOURCES})
target_link_libraries(atlas_demo_capture PRIVATE atlas_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(atlas_demo_capture PRIVATE -Wall -Wextra -pedantic)
endif()
