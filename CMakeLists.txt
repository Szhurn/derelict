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

# Copy assets/ next to the exe on EVERY build, not only when the exe relinks.
# A custom target with no OUTPUT is always out of date, so it always runs.
# The exe's folder is pinned to the build root (the $<0:> stops Visual Studio's
# multi-config builds adding a Debug/ subfolder), so the copy knows where to go
# without depending on the exe, which would be a cycle.
set_target_properties(derelict PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}$<0:>)
add_custom_target(copy_assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets ${CMAKE_BINARY_DIR}/assets
    COMMENT "Copying assets")
add_dependencies(derelict copy_assets)

if(MSVC)
    enable_language(ASM_MASM)
    target_compile_options(derelict PRIVATE /W4)
    target_sources(derelict PRIVATE src/palette_x64.asm)
else()
    target_compile_options(derelict PRIVATE -Wall -Wextra)
    target_link_libraries(derelict PRIVATE m)
endif()

target_link_libraries(derelict PRIVATE SDL3::SDL3)
