cmake_minimum_required(VERSION 3.24)
project(sfa2g_recomp C CXX)
set(CMAKE_C_STANDARD 11)

include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
  URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz)
FetchContent_MakeAvailable(SDL3)

file(GLOB GEN_SOURCES ${CMAKE_SOURCE_DIR}/gen/*.c)
set_source_files_properties(${GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

set(SFA2G_RES "")
if(WIN32 AND EXISTS ${CMAKE_SOURCE_DIR}/src/sfa2g.ico)   # optional: put your own icon at src/sfa2g.ico
  set(SFA2G_RES src/sfa2g.rc)
endif()
add_executable(sfa2g WIN32 ${SFA2G_RES} src/main.c src/osdwin.c src/game.c src/boot_state.c src/kernel.c src/hle.c src/video.c src/qsound.c src/disc.c src/adx.c src/audio.c src/overlay.c src/spu.c ${GEN_SOURCES})
target_include_directories(sfa2g PRIVATE src gen)
target_link_libraries(sfa2g PRIVATE SDL3::SDL3-static)
if(WIN32)
  target_link_libraries(sfa2g PRIVATE user32 gdi32)
endif()
if(WIN32)
  target_link_options(sfa2g PRIVATE /STACK:16777216)
endif()
