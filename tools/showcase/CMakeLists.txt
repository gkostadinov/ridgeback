# rb-showcase: Ridgeback's pictures for the docs, drawn on a desktop (macOS, Linux) from the game, the land's own data
# and the app's HUD drawing. Built on request, out of tree; make_media.py builds it and runs it:
#   cmake -S tools/showcase -B build-showcase/tool && cmake --build build-showcase/tool
# The game and the engine come from engine/components today. GAMES_ENGINE_DIR and GAME_RIDGEBACK_DIR point elsewhere
# (another checkout of them, say) without a change here.
cmake_minimum_required(VERSION 3.16)
project(rb_showcase CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
get_filename_component(RB_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(GAMES_ENGINE_DIR "${RB_ROOT}/engine/components/games_engine" CACHE PATH "the games engine's sources")
set(GAME_RIDGEBACK_DIR "${RB_ROOT}/engine/components/game_ridgeback" CACHE PATH "the game's sources")
set(RB_COMPONENTS "${RB_ROOT}/components")

# the engine and the game, as engine/host builds them
file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS "${GAMES_ENGINE_DIR}/*.cpp")
file(GLOB GAME_SOURCES CONFIGURE_DEPENDS "${GAME_RIDGEBACK_DIR}/*.cpp")
add_library(games_engine STATIC ${ENGINE_SOURCES})
target_include_directories(games_engine PUBLIC "${GAMES_ENGINE_DIR}")
target_compile_options(games_engine PRIVATE -ffast-math)
add_library(game_ridgeback STATIC ${GAME_SOURCES})
target_include_directories(game_ridgeback PUBLIC "${GAME_RIDGEBACK_DIR}")
target_link_libraries(game_ridgeback PUBLIC games_engine)
target_compile_options(game_ridgeback PRIVATE -ffast-math)

# the app's HUD drawing (portable: only its layer's header wants esp_err.h, which host_stub gives)
add_library(rb_hud_draw STATIC "${RB_COMPONENTS}/app_rb_hud/rb_draw.cpp")
target_include_directories(rb_hud_draw PUBLIC "${RB_COMPONENTS}/app_rb_hud/include" "${RB_COMPONENTS}/app_rb_display/include"
    "${CMAKE_CURRENT_LIST_DIR}/host_stub")
target_compile_options(rb_hud_draw PRIVATE -O2)

add_executable(rb-showcase rb_showcase.cpp)
target_include_directories(rb-showcase PRIVATE "${RB_COMPONENTS}/app_rb_play")  # (rb_icons.h: the HUD's pixel art)
target_link_libraries(rb-showcase PRIVATE game_ridgeback rb_hud_draw)
target_compile_options(rb-showcase PRIVATE -Wall -Wextra)
