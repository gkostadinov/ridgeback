# Ridgeback, the off-road expedition, on the games engine.
set(srcs ridgeback_world.cpp ridgeback_land.cpp ridgeback_truck.cpp ridgeback_draw.cpp game_ridgeback.cpp)
idf_component_register(SRCS ${srcs} INCLUDE_DIRS "." REQUIRES games_engine)
set_source_files_properties(${srcs} PROPERTIES COMPILE_OPTIONS "-O3;-ffast-math")
