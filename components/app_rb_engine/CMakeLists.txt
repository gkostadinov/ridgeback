# The games engine (a 3D software renderer and its modules: light, effects, sky,
# terrain, models, vehicles) and Ridgeback, copied from Glimdock's Games app by
# tools/sync_engine.py. Edit the engine there and sync; see README.md.
set(srcs src/games_common.cpp src/games_3d.cpp src/games_light.cpp src/games_fx.cpp src/games_sky.cpp src/games_terrain.cpp
    src/games_model.cpp src/games_vehicle.cpp src/games_vehicle_fx.cpp src/ridgeback_world.cpp src/ridgeback_truck.cpp
    src/ridgeback_draw.cpp src/game_ridgeback.cpp)
idf_component_register(SRCS ${srcs}
    INCLUDE_DIRS "src"
    LDFRAGMENTS "linker.lf"
    PRIV_REQUIRES log esp_timer)
# The drawing is the hot loop: full optimisation, relaxed float rules.
set_source_files_properties(${srcs} PROPERTIES COMPILE_OPTIONS "-O3;-ffast-math")
