cmake_minimum_required(VERSION 3.22)
project(aicha_cabin LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Third-party root, the GLB reader, the world model code and the cabin sources are supplied by the workflow.
set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
set(READER ${CMAKE_CURRENT_SOURCE_DIR}/aicha_glb_pipeline)
set(WORLD ${CMAKE_CURRENT_SOURCE_DIR}/world)
set(CABIN ${CMAKE_CURRENT_SOURCE_DIR}/cabin)

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(${TP}/SDL SDL)

add_library(imgui STATIC
    ${TP}/imgui/imgui.cpp
    ${TP}/imgui/imgui_draw.cpp
    ${TP}/imgui/imgui_tables.cpp
    ${TP}/imgui/imgui_widgets.cpp
    ${TP}/imgui/backends/imgui_impl_sdl3.cpp
    ${TP}/imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${TP}/imgui ${TP}/imgui/backends)
target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES2)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

add_library(aicha_glb STATIC
    ${READER}/src/glb_error.cpp
    ${READER}/src/glb_vfs.cpp
    ${READER}/src/glb_loader.cpp
    ${READER}/src/glb_gles2_bridge.cpp)
target_include_directories(aicha_glb PUBLIC ${READER}/include)
target_include_directories(aicha_glb PRIVATE ${TP} ${TP}/glm)
target_compile_definitions(aicha_glb PRIVATE GLM_ENABLE_EXPERIMENTAL STBI_NO_HDR STBI_NO_LINEAR STBI_NO_PIC STBI_NO_PNM)

# Gameplay (pure C++) and the GLES 2.0 renderer.
add_library(cabin_core STATIC
    ${CABIN}/src/collision.cpp
    ${CABIN}/src/fps_controller.cpp
    ${CABIN}/src/touch_input.cpp
    ${CABIN}/src/cabin_scene.cpp
    ${CABIN}/src/cabin_renderer.cpp
    ${WORLD}/src/world_model.cpp
    ${WORLD}/src/world_layout.cpp)
target_include_directories(cabin_core PUBLIC ${CABIN}/src ${WORLD}/src)
target_include_directories(cabin_core PRIVATE ${TP} ${TP}/glm)
target_compile_definitions(cabin_core PRIVATE GLM_ENABLE_EXPERIMENTAL)
target_link_libraries(cabin_core PUBLIC aicha_glb GLESv2)

add_library(main SHARED ${CABIN}/viewer/app_cabin.cpp)
target_include_directories(main PRIVATE ${TP} ${TP}/glm ${TP}/imgui ${TP}/imgui/backends)
target_compile_definitions(main PRIVATE GLM_ENABLE_EXPERIMENTAL)
target_link_libraries(main PRIVATE SDL3::SDL3 imgui cabin_core aicha_glb GLESv2 log)
