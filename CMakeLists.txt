cmake_minimum_required(VERSION 3.16)
project(derelict C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# SDL3 is downloaded and built automatically the first time you configure.
# We build it statically so the game ships as a single executable.
# ---------------------------------------------------------------------------
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-3.4.20
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(SDL3)

add_executable(derelict
    src/main.c      # platform layer: window, input, timing, presenting the frame
    src/gfx.c       # drawing primitives: pixels, lines 
    src/game.c
    src/model.c
)

add_custom_command(TARGET derelict POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:derelict>/assets)

if(MSVC)
    enable_language(ASM_MASM)
    target_compile_options(derelict PRIVATE /W4)
    target_sources(derelict PRIVATE src/palette_x64.asm)
else()
    target_compile_options(derelict PRIVATE -Wall -Wextra)
    target_link_libraries(derelict PRIVATE m)
endif()

target_link_libraries(derelict PRIVATE SDL3::SDL3)
