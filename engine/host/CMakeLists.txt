# The engine and the game on a desktop (macOS, Linux): the libraries, a headless
# run of Ridgeback's demo that writes frames and times them, its self-check, and
# its lands made in bulk (a check before a release).
#   cmake -S host -B build-host && cmake --build build-host
#   build-host/ridgeback-check && build-host/ridgeback-demo && build-host/ridgeback-lands
# -DRIDGEBACK_SANITIZE=ON builds all of it with AddressSanitizer and
# UndefinedBehaviorSanitizer: a stray read or write, or undefined behaviour,
# stops the run (slower; in a build directory of its own).
cmake_minimum_required(VERSION 3.16)
project(ridgeback_host CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
option(RIDGEBACK_SANITIZE "build with -fsanitize=address,undefined" OFF)
if(RIDGEBACK_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()
set(E "${CMAKE_CURRENT_LIST_DIR}/../components/games_engine")
set(R "${CMAKE_CURRENT_LIST_DIR}/../components/game_ridgeback")
add_library(games_engine STATIC ${E}/games_common.cpp ${E}/games_3d.cpp ${E}/games_light.cpp ${E}/games_fx.cpp ${E}/games_sky.cpp
    ${E}/games_sky_tables.cpp ${E}/games_terrain.cpp ${E}/games_model.cpp ${E}/games_vehicle.cpp ${E}/games_vehicle_fx.cpp ${E}/games_audio.cpp ${E}/games_calls.cpp)
target_include_directories(games_engine PUBLIC ${E})
target_compile_options(games_engine PRIVATE -ffast-math)
add_library(game_ridgeback STATIC ${R}/ridgeback_world.cpp ${R}/ridgeback_land.cpp ${R}/ridgeback_truck.cpp ${R}/ridgeback_draw.cpp ${R}/game_ridgeback.cpp ${R}/ridgeback_drive.cpp ${R}/ridgeback_jobs.cpp ${R}/ridgeback_menus.cpp ${R}/ridgeback_map.cpp)
target_include_directories(game_ridgeback PUBLIC ${R})
target_link_libraries(game_ridgeback PUBLIC games_engine)
target_compile_options(game_ridgeback PRIVATE -ffast-math)
add_executable(ridgeback-demo ridgeback_demo.cpp)
target_link_libraries(ridgeback-demo PRIVATE game_ridgeback)
add_executable(ridgeback-check ridgeback_check.cpp)
target_link_libraries(ridgeback-check PRIVATE game_ridgeback)
add_executable(ridgeback-lands ridgeback_lands.cpp)
target_link_libraries(ridgeback-lands PRIVATE game_ridgeback)
