idf_component_register(SRCS "rb_draw.cpp"
    INCLUDE_DIRS "include"
    REQUIRES app_rb_display)
set_source_files_properties(rb_draw.cpp PROPERTIES COMPILE_OPTIONS "-O2")
