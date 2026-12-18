cmake_minimum_required(VERSION 3.21)
project(aicha_glb_pipeline VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(AICHA_GLB_BUILD_TESTS "Build standalone host unit tests" ON)

set(AICHA_GLB_SOURCES
    src/glb_error.cpp
    src/glb_vfs.cpp
    src/glb_loader.cpp
    src/glb_gles2_bridge.cpp
)

add_library(aicha_glb_pipeline STATIC ${AICHA_GLB_SOURCES})
add_library(aicha::glb_pipeline ALIAS aicha_glb_pipeline)

target_include_directories(aicha_glb_pipeline
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(TARGET glm::glm)
    target_link_libraries(aicha_glb_pipeline PUBLIC glm::glm)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glm/glm/glm.hpp")
    target_include_directories(aicha_glb_pipeline PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/glm>
    )
endif()

target_compile_definitions(aicha_glb_pipeline
    PRIVATE
        GLM_ENABLE_EXPERIMENTAL
        STBI_NO_HDR
        STBI_NO_LINEAR
        STBI_NO_PIC
        STBI_NO_PNM
)

if(MSVC)
    target_compile_options(aicha_glb_pipeline PRIVATE /W4 /WX)
else()
    target_compile_options(aicha_glb_pipeline PRIVATE
        -Wall -Wextra -Wpedantic -Werror
        -Wno-unused-parameter
    )
endif()


if(AICHA_GLB_BUILD_TESTS AND NOT ANDROID)
    enable_testing()
    add_executable(aicha_glb_tests
        tests/test_glb_pipeline.cpp
    )
    target_link_libraries(aicha_glb_tests PRIVATE aicha_glb_pipeline)
    target_include_directories(aicha_glb_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME aicha_glb_tests COMMAND aicha_glb_tests)
endif()
