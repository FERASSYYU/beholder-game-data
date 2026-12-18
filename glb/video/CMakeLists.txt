cmake_minimum_required(VERSION 3.22)
project(aicha_video_player LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Third-party root and the FFmpeg prefix (include/ and lib/) are supplied by the workflow.
set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
set(FFMPEG_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg CACHE PATH "FFmpeg install prefix (include/, lib/)")
set(VIDEO ${CMAKE_CURRENT_SOURCE_DIR}/video)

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

# Prebuilt minimal FFmpeg (see the workflow): demuxers, decoders, swscale, swresample.
foreach(lib avformat avcodec swresample swscale avutil)
    add_library(ff_${lib} STATIC IMPORTED GLOBAL)
    set_target_properties(ff_${lib} PROPERTIES
        IMPORTED_LOCATION ${FFMPEG_ROOT}/lib/lib${lib}.a
        INTERFACE_INCLUDE_DIRECTORIES ${FFMPEG_ROOT}/include)
endforeach()

add_library(media_reader STATIC ${VIDEO}/src/media_reader.cpp)
target_include_directories(media_reader PUBLIC ${VIDEO}/include)
target_link_libraries(media_reader PUBLIC ff_avformat ff_avcodec ff_swresample ff_swscale ff_avutil z)

add_library(main SHARED ${VIDEO}/viewer/app_video.cpp)
target_include_directories(main PRIVATE ${TP}/imgui ${TP}/imgui/backends)
target_link_libraries(main PRIVATE SDL3::SDL3 imgui media_reader GLESv2 log)
